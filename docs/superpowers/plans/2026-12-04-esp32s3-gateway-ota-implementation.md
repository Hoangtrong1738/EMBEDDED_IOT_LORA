# ESP32-S3 Gateway OTA Implementation Plan

> **For implementer:** Use `superpowers:executing-plans` to execute this plan task-by-task.

**Goal:** Add a secure, observable A/B OTA workflow to the ESP32-S3 LoRa gateway, initiated from its HMI and able to download through Wi-Fi or an A7670C 4G modem, with boot-time rollback if the new firmware is not confirmed healthy.

**Architecture:** A new `gw_ota` ESP-IDF component owns the OTA state machine, signed-manifest validation, image streaming, partition selection, reboot, and boot confirmation. It reports a small, transport-neutral status model to `main.c`; existing HMI UART and MQTT layers only translate and publish that model. Wi-Fi uses ESP-IDF HTTPS OTA. 4G is isolated behind a modem-owned download interface so it cannot race the current CMQTT session or UART parser.

**Tech Stack:** ESP-IDF/PlatformIO, `esp_ota_ops`, `esp_https_ota`, `app_update`, `mbedtls`, ESP-IDF event loop/NVS, A7670C AT commands, existing UART-line HMI protocol, LVGL HMI app.

## Safety decisions carried into implementation

- The first migration to OTA partitions is performed by serial flashing. It must never be attempted by OTA from the current factory-only partition layout.
- A release is accepted only after HTTPS certificate validation, a manifest signature check, and the streamed image SHA-256 check. An empty manifest URL or missing public key disables OTA.
- The bootloader rollback feature remains enabled until `gw_ota_mark_running_image_valid()` is called after the gateway has started its core tasks, restored configuration, and completed the configured health window.
- Firmware downloaded through 4G is not attempted while CMQTT is active. If the installed modem firmware lacks the required HTTPS download commands, the UI receives `4G_UNSUPPORTED`; it does not silently fall back to plaintext HTTP.
- HMI firmware screens are changed in this scope, but updating the HMI firmware itself is out of scope. MQTT can report status but cannot start OTA in this release.

## Task 1: Establish OTA partitioning and build-time security configuration

**Files:**
- Modify: `lora/partitions_16mb.csv`
- Modify: `lora/sdkconfig.freenove_esp32_s3_wroom`
- Modify: `lora/platformio.ini`
- Modify: `lora/src/CMakeLists.txt`
- Create: `lora/components/gw_ota/CMakeLists.txt`
- Create: `lora/components/gw_ota/include/gw_ota.h`

**Step 1: Write the failing configuration checks.**

Add a PowerShell verification script at `lora/tools/verify_ota_layout.ps1` that reads `partitions_16mb.csv` and fails unless it finds `otadata`, `ota_0`, and `ota_1`, with two equal-sized app slots and no overlapping offsets. It must also reject a total layout beyond 16 MiB.

**Step 2: Run the check to verify the present layout fails.**

Run: `powershell -ExecutionPolicy Bypass -File lora/tools/verify_ota_layout.ps1`

Expected: failure explaining that the current factory-only partition table has no OTA slots.

**Step 3: Add the smallest working partition and SDK configuration.**

Replace the factory partition with this fixed 16 MiB layout from the approved design:

```csv
nvs,      data, nvs,     0x9000,   0x6000,
otadata,  data, ota,     0xf000,   0x2000,
phy_init, data, phy,     0x11000,  0x1000,
ota_0,    app,  ota_0,   0x20000,  0x500000,
ota_1,    app,  ota_1,   0x520000, 0x500000,
storage,  data, spiffs,  0xA20000, 0x5E0000,
```

Enable app rollback and the HTTPS certificate bundle in the project SDK configuration. Keep secure boot and flash encryption disabled: enabling eFuses needs a separate production-provisioning decision. Add the new component to the source application's private requirements.

Create the public `gw_ota.h` contract:

```c
typedef enum {
    GW_OTA_IDLE, GW_OTA_CHECKING, GW_OTA_READY, GW_OTA_DOWNLOADING,
    GW_OTA_VERIFYING, GW_OTA_PENDING_REBOOT, GW_OTA_REBOOTING,
    GW_OTA_BOOT_VALID, GW_OTA_ROLLED_BACK, GW_OTA_FAILED
} gw_ota_state_t;

typedef enum { GW_OTA_TRANSPORT_NONE, GW_OTA_TRANSPORT_WIFI,
               GW_OTA_TRANSPORT_4G } gw_ota_transport_t;

typedef struct { gw_ota_state_t state; gw_ota_transport_t transport;
                 uint8_t progress_pct; uint32_t received_bytes;
                 uint32_t total_bytes; int error_code; } gw_ota_status_t;
```

Include APIs for initialization, asynchronous check/start, reading a snapshot, setting a status callback, and marking the current application valid.

**Step 4: Run configuration checks.**

Run: `powershell -ExecutionPolicy Bypass -File lora/tools/verify_ota_layout.ps1`

Expected: successful partition report with two 5 MiB OTA slots.

Run the project configuration/build command available in the local PlatformIO environment.

Expected: partition table and new empty component are accepted.

**Step 5: Commit only this task's files.**

Do not include pre-existing user edits. Commit message: `feat(gateway): add OTA partition foundation`.

## Task 2: Implement manifest parsing, signature and version policy as pure code

**Files:**
- Create: `lora/components/gw_ota/gw_ota_manifest.c`
- Create: `lora/components/gw_ota/include/gw_ota_manifest.h`
- Create: `lora/components/gw_ota/test/test_gw_ota_manifest.c`
- Modify: `lora/components/gw_ota/CMakeLists.txt`
- Modify: `lora/components/board_config/include/board_config.h`

**Step 1: Write failing manifest tests first.**

Use the ESP-IDF Unity component-test convention to test parsing and validation of a bounded JSON manifest. Cover: valid signed manifest, omitted required field, image size over 5 MiB, malformed SHA-256, expired `min_version` policy, an unchanged version, a signature mismatch, and a canonicalization mismatch.

**Step 2: Run the tests and verify they fail for missing implementation.**

Use the repository's ESP-IDF/PlatformIO test entry point; if PlatformIO cannot run component tests, document and run the equivalent `idf.py -C lora/components/gw_ota/test build flash monitor` test-app command without modifying production sources.

Expected: compilation failure until parser/validator exists.

**Step 3: Implement a bounded manifest contract.**

Define a fixed canonical JSON payload containing `version`, `image_url`, `image_size`, `sha256`, `min_version`, and `release_notes`; `signature` is detached and covers exactly that canonical payload. Use an embedded, versioned release public key from board configuration and reject unknown key IDs. Verify with a supported mbedTLS public-key primitive selected from the installed ESP-IDF configuration; do not invent a custom cryptographic implementation.

Expose:

```c
esp_err_t gw_ota_manifest_parse_and_verify(const char *json, size_t length,
                                           gw_ota_manifest_t *out);
bool gw_ota_version_is_newer(const char *candidate, const char *running);
```

Treat invalid, oversized, unsigned, or non-newer manifests as explicit check errors. Add disabled-by-default constants for the manifest endpoint and public key; production values must be supplied through a private board configuration or secure build configuration, never committed as credentials.

**Step 4: Run manifest tests.**

Expected: all acceptance and rejection cases pass, including signature tampering.

**Step 5: Commit only this task's files.**

Commit message: `feat(gateway): validate signed OTA manifests`.

## Task 3: Build the Wi-Fi A/B OTA manager and rollback health gate

**Files:**
- Create: `lora/components/gw_ota/gw_ota.c`
- Create: `lora/components/gw_ota/gw_ota_wifi.c`
- Create: `lora/components/gw_ota/include/gw_ota_internal.h`
- Modify: `lora/components/gw_ota/CMakeLists.txt`
- Modify: `lora/src/main.c`
- Modify: `lora/components/board_config/include/board_config.h`

**Step 1: Write failing state-machine tests.**

Test legal and illegal transitions: idle/check/start/download/verify/reboot; cancellation before write; loss of Wi-Fi; HTTP/TLS failure; SHA mismatch; and inability to start a second update. Stub image streaming and partition calls behind `gw_ota_internal.h` so transition tests do not write flash.

**Step 2: Run tests to verify the manager is absent.**

Expected: missing symbols or failed transition assertions.

**Step 3: Implement the Wi-Fi manager.**

Create one OTA worker task and a serialized command queue. `GW_OTA_CHECKING` obtains the manifest through TLS only, validates it, and caches only bounded display data. `GW_OTA_START` invokes `esp_https_ota` or its streaming equivalent against the validated image URL, limits the download to manifest size, verifies SHA-256 before switching boot partition, publishes progress at most once per percent or per second, then reboots only after the HMI has received `PENDING_REBOOT`.

In `main.c`, call `gw_ota_init()` after NVS/network initialization. After radio, control, HMI, and configuration startup all complete, arm a health timer. Call `gw_ota_mark_running_image_valid()` only when that timer expires without fatal boot faults. If the app resets before confirmation, ESP-IDF rollback restores the prior slot.

**Step 4: Run unit and build verification.**

Expected: state tests pass and the gateway builds. On a test board, confirm a deliberately invalid image never changes the boot partition, and a valid staged image remains pending until the health timer confirms it.

**Step 5: Commit only this task's files.**

Commit message: `feat(gateway): add Wi-Fi OTA with rollback gate`.

## Task 4: Add A7670C 4G OTA transport with exclusive modem ownership

**Files:**
- Create: `lora/components/gw_ota/gw_ota_4g.c`
- Modify: `lora/components/gw_ota/include/gw_ota_internal.h`
- Modify: `lora/src/gw_modem_a7670.c`
- Modify: `lora/src/gw_modem_a7670.h`
- Modify: `lora/src/gw_net_mqtt.c`
- Modify: `lora/src/CMakeLists.txt`

**Step 1: Add failing transport-facade tests.**

Mock the modem facade and assert: CMQTT disconnect happens before HTTPS session open; chunk callbacks are bounded and preserve byte count; no fallback to HTTP is permitted; an unsupported HTTPS command set reports `GW_OTA_ERR_4G_UNSUPPORTED`; and every error restores the MQTT/parser ownership state.

**Step 2: Run tests to confirm the facade has no implementation.**

Expected: failing mocks/undefined symbols.

**Step 3: Implement the modem session boundary before AT download commands.**

Add `gw_modem_ota_begin()`, `gw_modem_ota_read()`, `gw_modem_ota_end()`, and `gw_modem_ota_is_supported()` as the only OTA-facing modem APIs. They acquire the modem lock, stop/release CMQTT, flush stale UART input, and restore normal MQTT operation on every exit path.

Map the verified command set of the installed A7670C firmware to this facade: capability query, HTTPS URL/TLS configuration, response status/length query, bounded binary read, and explicit close. Validate the exact commands against the module's AT manual and a real module trace before enabling `GW_OTA_TRANSPORT_4G`. Until that probe succeeds, return the visible unsupported state rather than issuing guessed AT commands.

`gw_ota_4g.c` must stream these blocks directly to `esp_ota_write`, calculate SHA-256 concurrently, enforce manifest length, preserve the same manifest/signature policy as Wi-Fi, and never keep the whole image in RAM.

**Step 4: Verify on modem simulation and hardware.**

Expected: facade tests pass. On hardware, confirm the UI shows `4G_UNSUPPORTED` for a non-capable firmware; for supported firmware, test a TLS failure, a mid-download PDP drop, a correct image, and CMQTT recovery after each.

**Step 5: Commit only this task's files.**

Commit message: `feat(gateway): stream OTA through A7670C`.

## Task 5: Expose OTA controls and status through the gateway HMI UART protocol

**Files:**
- Modify: `lora/src/gw_hmi_uart.h`
- Modify: `lora/src/gw_hmi_uart.c`
- Modify: `lora/src/main.c`
- Modify: `lora/src/gateway_protocol.h`
- Modify: `lora/src/gateway_protocol.c`

**Step 1: Write parser/serializer tests.**

Cover valid `OTA,CHECK`, `OTA,START,WIFI`, `OTA,START,4G`, and `OTA,CONFIRM,<nonce>` commands plus checksum failure, unknown transport, command while busy, and a stale nonce. Verify output formatting for `OTA,INFO`, `OTA,STATE`, `OTA,PROGRESS`, and `OTA,RESULT` remains within the current UART-line size limit.

**Step 2: Run tests and observe failures.**

Expected: unsupported messages until callbacks are added.

**Step 3: Implement protocol translation only.**

Extend the existing callback structure rather than letting UART code touch OTA internals. A check response includes the running/candidate version, byte count, and notes. A start creates a random confirmation nonce and reports `READY`; only matching `OTA,CONFIRM` starts the worker. Map `gw_ota_status_t` to the agreed line protocol:

```text
OTA,INFO,<current>,<available>,<bytes>,<notes>
OTA,STATE,<state>,<transport>,<error_code>
OTA,PROGRESS,<percent>,<received>,<total>
OTA,RESULT,<success|rollback|failed>,<running_version>,<reason>
```

Make all fields ASCII-safe and length-bounded; replace commas in release notes before transmission.

**Step 4: Run parser tests and integration build.**

Expected: all command/error cases pass and an update cannot begin without a fresh nonce.

**Step 5: Commit only this task's files.**

Commit message: `feat(gateway): add OTA HMI protocol`.

## Task 6: Build the HMI OTA screen and model binding

**Files:**
- Modify: `giaodien/components/hmi_proto/include/hmi_proto.h`
- Modify: `giaodien/components/hmi_proto/hmi_proto.c`
- Modify: `giaodien/components/hmi_model/include/hmi_model.h`
- Modify: `giaodien/components/hmi_model/hmi_model.c`
- Modify: `giaodien/components/ui_hmi/ui_home.c`

**Step 1: Write failing HMI protocol/model tests.**

Extend the existing HMI test harness with representative gateway lines for every OTA state and malformed OTA line. Assert the model clamps progress to 0–100, preserves a human-readable failure reason, and rejects an update while `DOWNLOADING` or `VERIFYING`.

**Step 2: Run tests to verify absent fields/handlers.**

Expected: compile or assertion failures for OTA model accessors.

**Step 3: Implement the visible workflow.**

Add an OTA section to the existing settings/network page with: running version, available version, selected transport, `KIỂM TRA`, `CẬP NHẬT`, progress bar/bytes, and a final success/rollback/failure label. `CẬP NHẬT` sends `OTA,START,<transport>`; the confirmation dialog displays version and size and sends the nonce only after the operator confirms. During download disable all update controls but retain cancel/back navigation. Preserve the current display style and Vietnamese labels.

**Step 4: Run HMI tests and build.**

Expected: HMI parses status safely and a simulated reboot leaves it showing a neutral reconnecting state until Gateway reports its result.

**Step 5: Commit only this task's files.**

Commit message: `feat(hmi): show and control gateway OTA`.

## Task 7: Publish read-only OTA observability and document field rollout

**Files:**
- Modify: `lora/src/gw_net_mqtt.c`
- Modify: `lora/src/gw_net_mqtt.h`
- Modify: `lora/src/main.c`
- Create: `docs/ota/esp32s3-gateway-rollout.md`
- Create: `docs/ota/manifest-example.json`

**Step 1: Write failing serialization tests.**

Test that status telemetry contains state, transport, progress, running/candidate version and error code but that no MQTT topic can invoke an OTA command.

**Step 2: Implement status-only reporting and documentation.**

Publish retained/non-secret OTA state using the existing telemetry path. Never include manifest URLs, credentials, signatures, or a command subscription. Document serial migration from factory layout, release-server TLS/key provisioning, a manifest example with placeholder signature, boot validation timing, tested rollback recovery, modem capability qualification, and operator steps for Wi-Fi/4G update.

**Step 3: Execute release acceptance checks.**

Run the partition checker, Gateway build, HMI build, all available unit tests, and on-target checks: malformed manifest, wrong signature, TLS failure, Wi-Fi interruption, 4G interruption, power loss while writing, failed health gate rollback, and successful confirmation. Record exact commands/results in the rollout document.

**Step 4: Commit only this task's files.**

Commit message: `docs(gateway): document OTA rollout and recovery`.

## Final integration/review checklist

- Inspect `git diff` before each task commit and exclude the user's existing unrelated modifications.
- Do not set secure-boot or flash-encryption eFuses during development or field migration.
- Do not accept MQTT-delivered update commands.
- Do not use plaintext HTTP, a hard-coded release credential, or an unbounded image buffer.
- Do not mark an image valid until the full gateway health gate has elapsed.
- Perform final code review focused on partition sizes, public-key verification, all modem ownership exits, HMI UART bounds, and rollback behavior.
