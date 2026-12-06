#pragma once
/* Tat ca chan va thong so phan cung Gateway ESP32-S3. */

/* So luong Node LoRa ho tro (Node 01..04) */
#define GW_NODE_COUNT            4U

/* SX1278 LoRa tren SPI3 theo schematic gateway_esp32_lora.kicad_sch:
 * SCK=GPIO4, MISO=GPIO5, MOSI=GPIO6, NSS(CS)=GPIO7, RST=GPIO2, DIO0=GPIO1 */
#define LORA_SCK_PIN             4
#define LORA_MISO_PIN            5
#define LORA_MOSI_PIN            6
#define LORA_CS_PIN              7
#define LORA_RST_PIN             2
#define LORA_DIO0_PIN            1

/* 3 LED trang thai (active high): D1=IO45 (Wi-Fi/4G 700ms), D2=IO46 (Alarm), D3=IO38 (System) */
#define GATEWAY_LED_SYSTEM_PIN         38
#define GATEWAY_LED_LINK_PIN           45
#define GATEWAY_LED_ALARM_PIN          46
#define GATEWAY_LED_ACTIVE_LEVEL       1
#define GATEWAY_LED_IDLE_LEVEL         0
#define GATEWAY_LINK_BLINK_MS          700U
#define GATEWAY_OFFLINE_ALARM_BLINK_MS 600U
#define GATEWAY_ALERT_BLINK_MS         400U
#define GATEWAY_SYS_ALERT_BLINK_MS     300U

/* Coi bao dong BZ1 qua Q1 (2N3904) + R4 (1k) tai IO3 */
#define GATEWAY_BUZZER_PIN       3

/* UART0 Debug (neu can noi USB-TTL ngoai; console mac dinh dung USB-Serial-JTAG) */
#define GATEWAY_UART_TX_PIN      43
#define GATEWAY_UART_RX_PIN      44
#define GATEWAY_UART_BAUD_RATE   115200U

/* Module 4G SIM7670C (J3 - 7 pin) tren UART1 (du phong khi lap module 4G) */
#define SIM7670_UART_NUM         UART_NUM_1
#define SIM7670_UART_TX_PIN      17
#define SIM7670_UART_RX_PIN      18
#define SIM7670_PEN_PIN          42
#define SIM7670_DTR_PIN          41
#define SIM7670_NET_PIN          39

/* UART2 noi 2 chieu voi DOIT ESP32 HMI:
 * S3 TX2 (GPIO15) <-> HMI RX2 (GPIO16)
 * S3 RX2 (GPIO16) <-> HMI TX2 (GPIO17)
 * Noi chung GND */
#define GATEWAY_HMI_UART_NUM     UART_NUM_2
#define GATEWAY_UART2_TX_PIN     15
#define GATEWAY_UART2_RX_PIN     16
#define GATEWAY_HMI_BAUD_RATE    115200U
#define GATEWAY_HMI_NET_PERIOD_MS 2500U

/* Cam bien nhiet do - do am DHT11 tren tu Gateway tai GPIO47 (J1, tranh LED RGB tren IO48) */
#define GATEWAY_DHT11_PIN        47

/* Bus I2C0 tren J1 (du phong) */
#define GATEWAY_I2C_SCL_PIN      48
#define GATEWAY_I2C_SDA_PIN      47

/* Cau hinh MQTT EMQX khop voi Node-RED 4-Node */
#define GW_MQTT_BROKER_HOST      "broker.emqx.io"
#define GW_MQTT_BROKER_PORT      1883
#define GW_MQTT_TOPIC_PREFIX     "lora_pzem_s3_2026"
#define GW_MQTT_KEEPALIVE_S      60U

/* Wi-Fi du phong (chi dung khi NVS chua co Wi-Fi tu HMI).
 * De rong "" de nhap Wi-Fi tu ban phim cam ung HMI roi tu luu NVS,
 * hoac dien SSID/PASS vao day neu muon test nhanh khong can HMI. */
#define GW_FALLBACK_WIFI_SSID    ""
#define GW_FALLBACK_WIFI_PASS    ""

/* OTA release provisioning. Keep both values empty in source control.
 * A production build must inject the HTTPS manifest endpoint and the release
 * public key through a private board configuration before OTA is enabled. */
#ifndef GW_OTA_MANIFEST_URL
#define GW_OTA_MANIFEST_URL       ""
#endif

#ifndef GW_OTA_RELEASE_KEY_ID
#define GW_OTA_RELEASE_KEY_ID     ""
#endif

#ifndef GW_OTA_RELEASE_PUBLIC_KEY_PEM
#define GW_OTA_RELEASE_PUBLIC_KEY_PEM ""
#endif
