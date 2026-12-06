# OTA an toan cho ESP32-S3 Gateway qua Wi-Fi va 4G

## Muc dich

Cho phep cap nhat firmware cua **ESP32-S3 Gateway** tu xa qua Wi-Fi hoac modem
A7670C 4G, khong can cam USB trong van hanh thuong ngay. Cap nhat phai khong
lam brick Gateway: firmware moi duoc ghi vao slot khong dang chay, chi duoc
chap nhan sau khi khoi dong va tu kiem tra thanh cong; neu khong thi bootloader
quay lai firmware truoc do.

STM32F103 LoRa Node, firmware cua HMI ESP32, giao thuc LoRa Node-Gateway va
logic relay cua Node khong nam trong pham vi OTA nay.

## Hien trang va rang buoc

- Gateway la ESP32-S3 16 MB, ESP-IDF/PlatformIO, da co Wi-Fi STA, A7670C va
  giao tiep UART hai chieu voi HMI.
- Bang partition hien tai chi co `factory` 4 MB va SPIFFS; chua co `otadata`
  hay hai OTA app slot, nen khong the rollback.
- 4G hien dung MQTT noi bo modem qua `AT+CMQTT*`; chua co PPP netif hay HTTP(S)
  download trong firmware.
- MQTT hien tai khong duoc coi la kenh uy quyen OTA. Lenh OTA tu xa qua MQTT
  la non-goal cua phien ban nay.
- Khi Gateway reboot, Node STM32 van do va bao ve relay tai cho. Gateway se
  tam mat LoRa/MQTT/HMI trong luc tai va reboot.

## Cach tiep can da can nhac

1. **Gui binary qua MQTT.** Loai bo: broker hien tai va MQTT khong phu hop cho
   binary lon, reconnect/chunk/retry phuc tap, va tang be mat tan cong.
2. **Wi-Fi OTA rieng, 4G de sau.** Don gian hon nhung khong dap ung yeu cau
   cap nhat o diem chi co 4G.
3. **OTA pull qua HTTPS, A/B + rollback, Wi-Fi va 4G cung dung mot OTA
   manager.** Duoc chon. Wi-Fi dung `esp_https_ota`; 4G dung dich vu HTTPS cua
   A7670C de lay cung manifest/binary, roi ESP32 ghi vao OTA slot. Cung mot
   manifest, state machine, kiem tra hash/signature va rollback.

## Thiet ke duoc chon

### Partition va buoc chuyen doi dau tien

OTA can hai app slot 5 MB va giu 5.875 MB cho SPIFFS:

```csv
# Name,    Type, SubType, Offset,   Size
nvs,       data, nvs,     0x9000,   0x6000
otadata,   data, ota,     0xf000,   0x2000
phy_init,  data, phy,     0x11000,  0x1000
ota_0,     app,  ota_0,   0x20000,  0x500000
ota_1,     app,  ota_1,   0x520000, 0x500000
storage,   data, spiffs,  0xA20000, 0x5E0000
```

Lan chuyen doi dau tien bat buoc nap bang USB/serial tai hien truong. Phai backup
NVS truoc khi doi partition va xac nhan kich thuoc binary nho hon 5 MB. `factory`
khong duoc giu lai; `ota_0` la firmware co so khoi phuc. Khong bat Secure Boot
hay Flash Encryption tu dong trong migration vi eFuse la khong the dao nguoc.

### Nguon firmware va chuoi tin cay

Release server cung cap mot manifest HTTPS va file `.bin` tuong ung. Manifest
gom: `target=esp32s3-gateway`, version SemVer, build ID, URL HTTPS, image size,
SHA-256 va chu ky release. Firmware chi chap nhan manifest dung target, version
moi hon firmware hien tai, kich thuoc nam trong slot va hash trung khop.

Firmware phai kiem tra chu ky release bang public key nap san trong firmware;
HTTPS bat buoc kiem tra CA certificate. Key ky release nam ngoai repository.
Trong deployment san xuat, Secure Boot V2 va Flash Encryption se duoc kich hoat
sau pilot da co quy trinh flash/recovery duoc phe duyet; khi do chi image da ky
duoc bootloader chap nhan. Khong co "bo qua kiem tra" hay HTTP thuong.

Manifest URL va CA bundle la cau hinh deployment, khong hard-code mot URL hay
secret cua khach hang trong source. OTA khong co resume download o phien ban
dau: mat mang thi xoa image dang tai va thu lai tu dau theo yeu cau nguoi dung.

### OTA manager tren Gateway

Them mot component OTA so huu mot state machine don nhiem:

`IDLE -> CHECKING -> READY -> DOWNLOADING -> VERIFYING -> PENDING_REBOOT ->
REBOOTING -> BOOT_VALID | ROLLED_BACK | FAILED`.

- Chi bat dau sau xac nhan cuc bo tren HMI. HMI gui request, Gateway tu lay
  manifest; HMI khong truyen URL, binary hay secret.
- Wi-Fi: dung `esp_https_ota`/ESP HTTP client va OTA partition API.
- 4G: OTA manager xin quyen doc quyen modem. No dong phien `CMQTT`, tam dung
  parser MQTT, dung HTTPS AT service da duoc probe tren A7670C de lay manifest
  va binary block-wise, roi `esp_ota_write()` vao inactive slot. MQTT duoc ket
  noi lai khi OTA ket thuc hoac that bai.
- Neu firmware modem khong ho tro HTTPS AT can thiet, Gateway bao
  `4G_UNSUPPORTED`; Wi-Fi OTA van hoat dong. Khong thu tai qua HTTP khong ma hoa.
- Chi cho phep 4G khi nguoi dung bam xac nhan rieng, hien dung luong uoc tinh.
  Auto-check va auto-download chi dung Wi-Fi.
- Trong `DOWNLOADING` va `VERIFYING`, Gateway ngung gui lenh LoRa moi va publish
  trang thai "updating" neu con ket noi. Node da cau hinh tiep tuc hoat dong
  doc lap. Tai/reboot khong duoc thay doi cau hinh relay cua Node.
- Huy duoc phep truoc khi bat dau ghi image; sau khi ghi bat dau, UI chi hien
  tien trinh va khong co nut huy de tranh trang thai mo ho.

### Rollback va health check

Bootloader chay image pending mot lan. Firmware moi tu kiem tra NVS, khoi tao
application coordinator, UART HMI va radio task trong toi da 30 giay. Khi cac
thanh phan phan mem cot loi da song, goi API danh dau app valid. Khong doi hoi
Wi-Fi, 4G hoac Node LoRa dang online, de mot su co ngoai vi khong gay rollback
vo han.

Neu app reset/crash truoc khi valid, bootloader rollback slot cu. Firmware cu
gui trang thai `ROLLED_BACK` kem version va ma loi gan nhat den HMI khi lien lac
phuc hoi. OTA state va error code duoc luu NVS de song sot qua reboot.

### HMI

Them muc `CAP NHAT GATEWAY` vao trang Cai dat he thong hien co:

- Hien version dang chay, version san sang, release note ngan va dung luong.
- Nut `KIEM TRA` chi active khi Wi-Fi online; nut `CAP NHAT` cho Wi-Fi chi active
  sau khi manifest hop le.
- Khi 4G active, hien CSQ va dung luong du kien; nut `CAP NHAT QUA 4G` bat buoc
  xac nhan: gian doan 1-5 phut va tieu thu du lieu di dong.
- Progress determinate 0-100%, pha dang dien ra, bytes da tai/tong, va canh bao
  khong tat nguon.
- Sau reboot, HMI hien "Gateway dang khoi dong lai" toi da 90 giay. Ket qua cuoi
  cung la success, failed, hoac rollback va version dang chay.

Mo rong UART protocol:

```text
HMI -> Gateway: OTA,CHECK | OTA,START,WIFI | OTA,START,4G | OTA,CONFIRM,<nonce>
Gateway -> HMI: OTA,INFO,<current>,<available>,<bytes>,<notes>
Gateway -> HMI: OTA,STATE,<state>,<transport>,<error_code>
Gateway -> HMI: OTA,PROGRESS,<percent>,<received>,<total>
Gateway -> HMI: OTA,RESULT,<success|rollback|failed>,<running_version>,<reason>
```

`OTA,START,4G` chi mo dialog xac nhan; Gateway chi bat dau sau
`OTA,CONFIRM,<nonce>` do chinh Gateway sinh ra. Dong UART duy tri checksum nhu
protocol hien tai.

### Observability, quotas va handling loi

- HMI/MQTT state bao version, transport, phase, progress, error code va thoi
  diem cap nhat gan nhat; MQTT chi publish status, khong kich hoat OTA.
- 4G kiem tra CSQ toi thieu, data cap do cai dat va free OTA slot truoc khi bat
  dau. Data quota/disallow 4G la cau hinh NVS.
- Loi duong truyen co retry gioi han va exponential backoff; loi hash/chuky
  khong retry tu dong.
- IWDG/WDT duoc feed boi OTA task trong khi tai, nhung loi deadlock van de WDT
  reset va rollback neu app pending.

## Ke hoach kiem thu

1. Unit test parse/verify manifest, version ordering, hash mismatch, signature
   mismatch, partition size and state transitions.
2. Integration Wi-Fi: update thanh cong, mat mang, hash sai, reboot khi download,
   reboot truoc valid, rollback va NVS state recovery.
3. Integration 4G tren dung firmware A7670C: HTTPS capability probe, CSQ kem,
   mat song, modem MQTT release/reconnect va binary block integrity.
4. HMI: dialog Wi-Fi/4G, progress, gateway mat UART khi reboot, timeout 90 giay,
   success/failed/rollback.
5. Soak test toi thieu 20 lan doi slot lien tiep va kiem tra Node LoRa/relay
   khong nhan lenh thay doi trong suot OTA.

## Ngoai pham vi

- OTA STM32 qua LoRa.
- Tu dong cap nhat khong co tuong tac qua 4G.
- Lenh OTA remote qua MQTT trong phien ban nay.
- Kich hoat eFuse Secure Boot/Flash Encryption trong code change dau tien.

