# Trang thai OTA ESP32-S3 Gateway

**Cap nhat:** 2026-12-04  
**Pham vi:** chi firmware ESP32-S3 Gateway. Khong ap dung cho STM32 LoRa Node
hay firmware HMI.

## Ket luan van hanh

**Chua duoc cap nhat OTA qua Wi-Fi hoac 4G.** Ban firmware hien tai moi co
nen tang A/B va rollback; cac API bat dau cap nhat van tra ve
`ESP_ERR_NOT_SUPPORTED`. Chi duoc nap ban migration dau tien qua USB/Serial.

## Phan da hoan thanh

| Hang muc | Trang thai | Ghi chu |
|---|---|---|
| Thiet ke va ke hoach OTA | Hoan thanh | Xem `specs/` va `plans/`. |
| Partition A/B | Hoan thanh | `ota_0` va `ota_1` deu 5,242,880 byte. |
| Kiem tra partition | Dat | Script `lora/tools/verify_ota_layout.ps1` da xac nhan layout dung 16 MB, khong chong lap. |
| Rollback bootloader | Bat | `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`. |
| Health gate sau boot | Da them | `main.c` goi `gw_ota_mark_running_image_valid()` sau cua so health 30 giay. |
| Mo hinh state va callback OTA | Da them | Component `lora/components/gw_ota/`. |
| So sanh version `x.y.z` | Da them | Chi chap nhan version cao hon. |
| Cau hinh release | Da tao cho dat | `GW_OTA_MANIFEST_URL` va `GW_OTA_RELEASE_PUBLIC_KEY_PEM` dang rong de OTA bi khoa an toan. |

## Phan chua hoan thanh

1. Doc va xac minh `manifest.json`, bao gom chu ky va SHA-256.
2. Tai firmware HTTPS qua Wi-Fi, ghi streaming vao OTA partition va chuyen boot
   partition.
3. Modem A7670C: khoa quyen truy cap modem, HTTPS download va phuc hoi CMQTT.
4. Giao thuc UART voi HMI: `CHECK`, `START`, xac nhan nonce, tien trinh va ket
   qua.
5. Publish trang thai chi-doc cho MQTT/Node-RED.
6. Kich ban build/release ky firmware va upload Cloudflare R2.
7. Thu nghiem phan cung: cap nhat thanh cong, mat Wi-Fi/4G, hash/chuky sai,
   mat nguon va rollback.

## Dieu kien truoc khi mo khoa OTA

- Cloudflare R2 custom domain HTTPS dang hoat dong, vi du
  `https://ota.example.com/manifest.json`.
- Private key ky release duoc luu ngoai repository va ngoai ESP32.
- Public key PEM va URL manifest duoc cap qua cau hinh board rieng.
- Manifest phai co version, HTTPS image URL, kich thuoc, SHA-256 va chu ky.
- Firmware dau tien co partition A/B phai duoc nap qua USB/Serial.
- A7670C chi duoc bat OTA sau khi kiem chung dung firmware/AT command tren
  module that.

## Thu tu cong viec tiep theo

1. Tao bucket Cloudflare R2, custom domain va tao cap khoa ky release.
2. Cai dat manifest co chu ky va Wi-Fi OTA manager.
3. Build, nap USB ban migration va kiem thu rollback bang thiet bi that.
4. Them xac nhan OTA tren HMI va telemetry status Node-RED.
5. Kiem chung A7670C, sau do moi bat OTA qua 4G.

## Cach kiem tra hien tai

```powershell
powershell -ExecutionPolicy Bypass -File lora/tools/verify_ota_layout.ps1
```

Ket qua mong doi:

```text
OTA partition layout valid: two 5,242,880-byte slots, ending at 0x1000000.
```

De build, mo terminal PlatformIO (hoac them `pio` vao `PATH`), sau do chay:

```powershell
pio run -d lora
```

Khong chay `pio run -t upload` tren thiet bi van hanh chi de thu OTA; day la
buoc nap USB/Serial va chi thuc hien sau khi build da dat va sao luu cau hinh.
