#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <time.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HMI_NODE_COUNT          4U
#define HMI_WIFI_SCAN_MAX       5U
#define HMI_ALARM_LOG_MAX       50U
#define HMI_ENERGY_DAYS         7U
#define HMI_NODE_OFFLINE_MS     12000U
#define HMI_GW_TIMEOUT_MS       10000U

/* Muc do su kien lich su canh bao */
#define HMI_LOG_SEV_INFO        0U
#define HMI_LOG_SEV_WARN        1U
#define HMI_LOG_SEV_ALARM       2U
#define HMI_LOG_SEV_OFFLINE     3U

/* Bitmask bat/tat va canh bao 5 nguong */
#define HMI_MASK_VOLT           (1U << 0)
#define HMI_MASK_AMP            (1U << 1)
#define HMI_MASK_WATT           (1U << 2)
#define HMI_MASK_TEMP           (1U << 3)
#define HMI_MASK_HUM            (1U << 4)
#define HMI_MASK_ALL            0x1FU

/* Co loi cam bien tu byte status STM32 (0x00 = OK) */
#define HMI_ST_PZEM_ERR         (1U << 0)
#define HMI_ST_DHT_ERR          (1U << 1)

/* 7 trang thai cua tung Node */
typedef enum {
    HMI_NODE_STANDBY = 0,   /* Du phong (chua lap phan cung) */
    HMI_NODE_WAIT,          /* Cho goi LoRa dau tien */
    HMI_NODE_ONLINE,        /* An toan (< 85% nguong) */
    HMI_NODE_WARNING,       /* Gan nguong (85% - 99%) */
    HMI_NODE_ALARM,         /* Qua nguong (>= 100%) */
    HMI_NODE_SENSOR_ERR,    /* Loi cam bien PZEM/DHT */
    HMI_NODE_OFFLINE,       /* Mat ket noi (> 30s) */
} hmi_node_state_t;

/* 4 che do mang Uplink Gateway */
typedef enum {
    HMI_NET_MODE_OFF  = 0,
    HMI_NET_MODE_WIFI = 1,
    HMI_NET_MODE_4G   = 2,
    HMI_NET_MODE_AUTO = 3,
} hmi_net_mode_t;

/* Kenh mang dang hoat dong thuc te */
typedef enum {
    HMI_NET_ACT_NONE = 0,
    HMI_NET_ACT_WIFI = 1,
    HMI_NET_ACT_4G   = 2,
} hmi_net_active_t;

/* 6 trang thai mang Gateway & UART */
typedef enum {
    HMI_NET_WIFI_OK = 0,
    HMI_NET_4G_OK,
    HMI_NET_CONNECTING,
    HMI_NET_MQTT_ERR,
    HMI_NET_OFFLINE_LOCAL,
    HMI_NET_GW_LOST,
} hmi_net_state_t;

/* Hanh dong bo sung trong lenh NETSET */
typedef enum {
    HMI_NET_ACTION_APPLY          = 0,
    HMI_NET_ACTION_RECONNECT_WIFI = 1,
    HMI_NET_ACTION_RESET_4G       = 2,
    HMI_NET_ACTION_MUTE_BUZZER    = 3,
} hmi_net_action_t;

/* Che do dieu khien Relay (den duong / tai) cho tung Node */
typedef enum {
    HMI_RELAY_OFF  = 0,     /* Tat thu cong */
    HMI_RELAY_ON   = 1,     /* Bat thu cong */
    HMI_RELAY_AUTO = 2,     /* Tu dong theo lich RTC noi */
} hmi_relay_mode_t;

typedef struct {
    hmi_relay_mode_t mode;
    bool             actual_on;  /* Trang thai vat ly cua Relay PB12 */
    bool             tripped;    /* 1 = Da tu ngat bao ve do qua tai */
    bool             auto_cut;   /* 1 = Bat che do tu ngat bao ve */
    uint16_t         on_min;     /* Phut bat (0..1439), vd 18:00 = 1080 */
    uint16_t         off_min;    /* Phut tat (0..1439), vd 05:30 = 330 */
} hmi_relay_t;

typedef struct {
    uint16_t period_s;      /* 1..3600 s, mac dinh 10 s */
    uint16_t volt_max;      /* 200..300 V, mac dinh 250 V */
    uint16_t amp_max_x10;   /* 5..300 (0.5..30.0 A), mac dinh 100 (10.0 A) */
    uint16_t watt_max;      /* 100..6000 W, mac dinh 2000 W */
    uint16_t temp_max;      /* 20..100 C, mac dinh 60 C */
    uint16_t hum_max;       /* 30..100 %, mac dinh 90 % */
    uint8_t en_mask;        /* bit0..4 bat/tat tung nguong */
    uint8_t buzzer_node;    /* 0/1 coi tai Node */
    uint8_t buzzer_gw;      /* 0/1 coi tai Gateway */
} hmi_node_limits_t;

typedef struct {
    uint8_t id;             /* 1..4 */
    bool provisioned;       /* true voi Node 01 mac dinh; Node 02..04 tu dong bat khi co goi */
    bool has_data;
    uint16_t seq;
    uint16_t voltage_x10;   /* 2245 = 224.5 V */
    uint32_t current_ma;    /* 2450 = 2.45 A */
    uint32_t power_mw;      /* 549000 = 549 W */
    uint32_t energy_wh;     /* 12480 = 12.48 kWh */
    int16_t temp_x10;       /* 315 = 31.5 C */
    uint16_t hum_pct;       /* 68 = 68 % */
    uint8_t status;         /* 0x00 = OK; bit0=PZEM err, bit1=DHT err */
    int16_t rssi;           /* dBm */
    int16_t snr_x10;        /* 85 = 8.5 dB */
    bool has_rf;
    uint32_t last_rx_ms;
    hmi_node_limits_t limits;
    hmi_relay_t relay;
    bool config_synced;
    bool gw_reported_offline;
    hmi_node_state_t state;
    uint8_t warn_mask;
    uint8_t alarm_mask;
} hmi_node_t;

typedef struct {
    hmi_net_mode_t mode;
    hmi_net_active_t active;
    bool wifi_ok;
    int16_t wifi_rssi;
    bool g4_ok;
    uint8_t g4_csq;
    bool mqtt_en;
    bool mqtt_ok;
    bool gw_buzzer_en;
    bool gw_buzzer_sounding;
    char ssid[33];
    char ip[24];
    char operator_name[24];
    uint32_t last_gw_rx_ms;
    bool gw_seen;
    bool time_valid;
    hmi_net_state_t state;
} hmi_net_info_t;

typedef struct {
    char cmd[16];
    uint8_t id;
    uint8_t err;
    uint32_t rx_ms;
    uint32_t counter;
} hmi_ack_info_t;

typedef struct {
    uint16_t period_s;      /* 2..60 s, mac dinh 5 s */
    uint16_t temp_max;      /* 20..100 C, mac dinh 55 C */
    uint16_t hum_max;       /* 30..100 %, mac dinh 85 % */
    uint8_t en_mask;        /* HMI_MASK_TEMP | HMI_MASK_HUM */
} hmi_gw_limits_t;

typedef struct {
    bool has_dht;           /* true khi Gateway co cam bien DHT gui len */
    int16_t temp_x10;       /* 325 = 32.5 C */
    uint16_t hum_pct;       /* 65 = 65 % */
    uint8_t status;         /* 0x00 = OK; HMI_ST_DHT_ERR neu loi cam bien */
    uint8_t warn_mask;
    uint8_t alarm_mask;
    hmi_gw_limits_t limits;
} hmi_gw_env_t;

typedef struct {
    int64_t epoch_s;        /* 0 neu chua dong bo RTC */
    uint32_t uptime_ms;     /* Moc thoi gian tu luc khoi dong de tu dien lai gio khi RTC dong bo */
    uint8_t severity;       /* HMI_LOG_SEV_* */
    uint8_t source_id;      /* 0=GW, 1..4=Node */
    char text[44];          /* Noi dung su kien tieng Viet ngan gon */
} hmi_alarm_log_entry_t;

typedef struct {
    hmi_node_t nodes[HMI_NODE_COUNT];
    hmi_net_info_t net;
    hmi_gw_env_t gw_env;
    hmi_ack_info_t last_ack;
    bool demo_mode;
    bool dark_theme;
    uint8_t brightness_pct;
    uint8_t alarm_log_count;
    uint32_t alarm_log_seq;
    uint32_t revision;      /* Tang moi khi du lieu thay doi */
} hmi_model_t;

typedef struct {
    char ssid[33];
    int16_t rssi;
} hmi_wifi_ap_t;

typedef struct {
    bool scanning;
    uint8_t count;
    uint32_t seq;
    hmi_wifi_ap_t aps[HMI_WIFI_SCAN_MAX];
} hmi_wifi_scan_t;

/* Khoi tao mo hinh & mutex */
esp_err_t hmi_model_init(void);

/* Gia tri mac dinh va gioi han bien cho nguong */
void hmi_limits_defaults(hmi_node_limits_t *lim);
void hmi_limits_clamp(hmi_node_limits_t *lim);
void hmi_relay_defaults(uint8_t node_id, hmi_relay_t *r);
void hmi_relay_clamp(hmi_relay_t *r);
void hmi_gw_limits_defaults(hmi_gw_limits_t *lim);
void hmi_gw_limits_clamp(hmi_gw_limits_t *lim);

/* Lay ban sao an toan (thread-safe) de LVGL hien thi */
void hmi_model_get_snapshot(hmi_model_t *out);
uint32_t hmi_model_get_revision(void);

/* Cap nhat tu ban tin UART2 Gateway -> HMI */
void hmi_model_apply_tlm(uint8_t node_id, uint16_t seq, uint16_t voltage_x10,
                         uint32_t current_ma, uint32_t power_mw, uint32_t energy_wh,
                         int16_t temp_x10, uint16_t hum_pct, uint8_t status,
                         bool has_rf, int16_t rssi, int16_t snr_x10, uint32_t now_ms);

void hmi_model_apply_lim(uint8_t node_id, const hmi_node_limits_t *lim, uint32_t now_ms);
void hmi_model_apply_relay(uint8_t node_id, hmi_relay_mode_t mode,
                           bool actual_on, bool tripped, bool auto_cut,
                           uint16_t on_min, uint16_t off_min, uint32_t now_ms);

void hmi_model_apply_net(hmi_net_mode_t mode, hmi_net_active_t active,
                         bool wifi_ok, int16_t wifi_rssi,
                         bool g4_ok, uint8_t g4_csq,
                         bool mqtt_ok, bool gw_buzzer_en,
                         const char *ssid, const char *ip, const char *op,
                         bool has_mqtt_en, bool mqtt_en,
                         uint32_t now_ms);

void hmi_model_apply_ack(const char *cmd, uint8_t id, uint8_t err, uint32_t now_ms);
void hmi_model_apply_node_offline(uint8_t node_id, uint32_t now_ms);
void hmi_model_apply_time(int64_t epoch_sec, uint32_t now_ms);
void hmi_model_apply_kwh(uint8_t idx, uint32_t ymd, const uint32_t wh[HMI_NODE_COUNT], uint32_t now_ms);
bool hmi_model_get_local_time(struct tm *out_tm);
void hmi_model_begin_wifi_scan(bool demo_mode);
void hmi_model_apply_ap(uint8_t idx, uint8_t total, int16_t rssi, const char *ssid, uint32_t now_ms);
void hmi_model_get_wifi_scan(hmi_wifi_scan_t *out);

typedef struct {
    uint32_t yyyymmdd;                  /* VD: 20261201, 0 neu chua co RTC */
    uint32_t wh[HMI_NODE_COUNT];        /* San luong ngay (Wh) cho Node 01..04 */
} hmi_energy_day_t;

typedef struct {
    hmi_energy_day_t days[HMI_ENERGY_DAYS]; /* days[0] cu nhat -> days[6] hom nay */
    uint32_t cum_wh[HMI_NODE_COUNT];        /* Tich luy PZEM hien tai (Wh) */
} hmi_energy_7d_t;

/* Lich su canh bao (toi da HMI_ALARM_LOG_MAX su kien, moi nhat dung dau) */
uint8_t hmi_model_get_alarm_log(hmi_alarm_log_entry_t *out, uint8_t max_entries);
void hmi_model_clear_alarm_log(void);
void hmi_model_clear_alarm_log_source(uint8_t source_id);

/* Thong ke san luong dien nang 7 ngay gan nhat (luu NVS chong mat dien) */
void hmi_model_get_energy_7d(hmi_energy_7d_t *out);

/* Cap nhat cuc bo ngay khi nguoi dung thao tac tren giao dien */
void hmi_model_set_local_limits(uint8_t node_id, const hmi_node_limits_t *lim, uint32_t now_ms);
void hmi_model_set_local_relay(uint8_t node_id, const hmi_relay_t *r, uint32_t now_ms);
void hmi_model_set_gw_limits(const hmi_gw_limits_t *lim);
void hmi_model_apply_gw_env(int16_t temp_x10, uint16_t hum_pct, uint8_t status, uint32_t now_ms);
void hmi_model_set_local_net(hmi_net_mode_t mode, bool mqtt_en, bool gw_bz,
                             hmi_net_action_t action, uint32_t now_ms);
void hmi_model_set_local_wifi_ssid(const char *ssid);
void hmi_model_set_demo_mode(bool enable, uint32_t now_ms);
void hmi_model_set_dark_theme(bool dark);
void hmi_model_set_brightness(uint8_t pct);

/* Watchdog timeout (10s GW, 30s Node) + mo phong DEMO MODE; tra ve true neu vua phuc hoi GW */
bool hmi_model_tick(uint32_t now_ms);

/* Kiem tra co phai vua ket noi lai GW tu GW_LOST hay chua */
bool hmi_model_is_gw_connected(void);

/* Chuoi hien thi tieng Viet cho trang thai Node / Mang */
const char *hmi_node_state_label(hmi_node_state_t st);
const char *hmi_net_state_label(hmi_net_state_t st);
const char *hmi_net_mode_label(hmi_net_mode_t mode);

#ifdef __cplusplus
}
#endif
