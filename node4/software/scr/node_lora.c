#include <stdio.h>
#include <string.h>

#include "FreeRTOS.h"
#include "queue.h"
#include "semphr.h"
#include "task.h"
#include "dht11.h"
#include "iwdg.h"
#include "LoRa.h"
#include "lora_data.h"
#include "node_lora.h"
#include "node_board_config.h"
#include "node_state.h"
#include "pzem004t.h"
#include "spi.h"
#include "usart.h"

#define NODE_ACK_TIMEOUT_MS         1500U
#define NODE_TX_PERIOD_MS          10000U
#define NODE_SENSOR_PERIOD_MS       1000U
#define NODE_DHT_PERIOD_MS          2000U
#define NODE_PZEM_ADDR              0x01U
#define NODE_PZEM_FAIL_LIMIT           3U
#define NODE_DHT_FAIL_LIMIT            3U
#define NODE_DHT_WARMUP_MS          1200U
#define NODE_DHT_START_LOW_MS         20U
#define NODE_DHT_CAPTURE_TIMEOUT_MS   10U
#define NODE_ALARM_FAST_BLINK_MS     300U
#define NODE_LINK_BLINK_MS           700U
#define NODE_ALARM_DHT_BLINK_MS     1000U
#define NODE_ALARM_UPDATE_MS          20U
#define NODE_RX_BUFFER_SIZE           32U

/* USART1 (PA9/PA10, 9600 baud) danh rieng cho PZEM-004T Modbus RTU.
 * Khong in chuoi debug ASCII len huart1 de tranh nhieu khung Modbus. */
#define NODE_UART_LOG_ENABLED          0

enum { TX_REASON_PERIODIC = 1U, TX_REASON_STATE_CHANGE = 2U };

static LoRa node_radio;
static PZEM_t node_pzem;
static node_state_t node_state;
static SemaphoreHandle_t state_mutex;
static QueueHandle_t tx_queue;
static TaskHandle_t radio_task_handle;
static TaskHandle_t monitor_task_handle;
static uint16_t packet_sequence;
static uint8_t radio_init_fault;
static uint8_t gateway_connected;

static void uart_log(const char *message)
{
#if NODE_UART_LOG_ENABLED
    (void)HAL_UART_Transmit(&huart1, (uint8_t *)message,
                            (uint16_t)strlen(message), 1000U);
#else
    (void)message;
#endif
}

static void update_buzzer(uint8_t status, uint8_t buzzer_node_en)
{
#if NODE_BUZZER_ENABLED
    const uint8_t active = (uint8_t)(buzzer_node_en != 0U &&
                                     (status & ST_OVER_ANY_MASK) != 0U);
    HAL_GPIO_WritePin(NODE_BUZZER_PORT, NODE_BUZZER_PIN,
                      active ? NODE_BUZZER_ACTIVE_STATE
                             : NODE_BUZZER_IDLE_STATE);
#else
    (void)status;
    (void)buzzer_node_en;
#endif
}

static void update_relay(uint8_t relay_state)
{
#if NODE_RELAY_ENABLED
    const uint8_t on = (uint8_t)((relay_state & NODE_RELAY_ST_ON) != 0U);
    HAL_GPIO_WritePin(NODE_RELAY_PORT, NODE_RELAY_PIN,
                      on ? NODE_RELAY_ACTIVE_STATE : NODE_RELAY_IDLE_STATE);
#else
    (void)relay_state;
#endif
}

static void set_leds(uint8_t acknowledged, uint8_t status, uint8_t buzzer_node_en,
                     uint8_t relay_state)
{
    HAL_GPIO_WritePin(NODE_LED_LINK_PORT, NODE_LED_LINK_PIN,
                      acknowledged ? NODE_LED_ACTIVE_STATE
                                   : NODE_LED_IDLE_STATE);
    update_buzzer(status, buzzer_node_en);
    update_relay(relay_state);
}

static void set_radio_init_fault(uint8_t fault)
{
    (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
    radio_init_fault = fault;
    (void)xSemaphoreGive(state_mutex);
}

static void update_alarm_led(uint8_t status, uint8_t radio_fault,
                             uint8_t link_lost,
                             TickType_t now, TickType_t *last_toggle,
                             TickType_t *active_interval, uint8_t *led_on)
{
    if (link_lost || radio_fault != 0U) {
        *active_interval = 0U;
        *led_on = 1U;
        HAL_GPIO_WritePin(NODE_LED_ALARM_PORT, NODE_LED_ALARM_PIN,
                          NODE_LED_ACTIVE_STATE);
        return;
    }

    const uint8_t fast_fault = (uint8_t)(
        (status & (ST_OVER_VOLTAGE | ST_OVER_CURRENT | ST_OVER_POWER |
                   ST_PZEM_FAIL | ST_WDG_RESET)) != 0U);
    const uint8_t dht_fault = (uint8_t)(
        (status & (ST_DHT_FAIL | ST_OVER_TEMP | ST_OVER_HUMIDITY)) != 0U);
    TickType_t interval = 0U;

    if (fast_fault) {
        interval = pdMS_TO_TICKS(NODE_ALARM_FAST_BLINK_MS);
    } else if (dht_fault) {
        interval = pdMS_TO_TICKS(NODE_ALARM_DHT_BLINK_MS);
    }

    if (interval == 0U) {
        *active_interval = 0U;
        *led_on = 0U;
        HAL_GPIO_WritePin(NODE_LED_ALARM_PORT, NODE_LED_ALARM_PIN,
                          NODE_LED_IDLE_STATE);
    } else if (interval != *active_interval) {
        *active_interval = interval;
        *last_toggle = now;
        *led_on = 1U;
        HAL_GPIO_WritePin(NODE_LED_ALARM_PORT, NODE_LED_ALARM_PIN,
                          NODE_LED_ACTIVE_STATE);
    } else if ((TickType_t)(now - *last_toggle) >= interval) {
        *last_toggle = now;
        *led_on = (uint8_t)!(*led_on);
        HAL_GPIO_WritePin(NODE_LED_ALARM_PORT, NODE_LED_ALARM_PIN,
                          *led_on ? NODE_LED_ACTIVE_STATE
                                  : NODE_LED_IDLE_STATE);
    }
}

static void update_system_led(uint8_t connected, TickType_t now,
                              TickType_t *last_toggle, uint8_t *led_on,
                              uint8_t *blink_started)
{
    /* LED PC15: nhap nhay 700ms khi ket noi thanh cong voi Gateway, tat han khi mat ket noi */
    if (!connected) {
        *blink_started = 0U;
        *led_on = 0U;
        HAL_GPIO_WritePin(NODE_LED_SYSTEM_PORT, NODE_LED_SYSTEM_PIN,
                          NODE_LED_IDLE_STATE);
    } else if (*blink_started == 0U) {
        *blink_started = 1U;
        *last_toggle = now;
        *led_on = 1U;
        HAL_GPIO_WritePin(NODE_LED_SYSTEM_PORT, NODE_LED_SYSTEM_PIN,
                          NODE_LED_ACTIVE_STATE);
    } else if ((TickType_t)(now - *last_toggle) >=
               pdMS_TO_TICKS(NODE_LINK_BLINK_MS)) {
        *last_toggle = now;
        *led_on = (uint8_t)!(*led_on);
        HAL_GPIO_WritePin(NODE_LED_SYSTEM_PORT, NODE_LED_SYSTEM_PIN,
                          *led_on ? NODE_LED_ACTIVE_STATE
                                  : NODE_LED_IDLE_STATE);
    }
}

static void queue_telemetry(uint8_t reason)
{
    if (tx_queue != 0) (void)xQueueSend(tx_queue, &reason, 0U);
}

static uint8_t radio_init(void)
{
    node_radio = newLoRa();
    node_radio.CS_port = GPIOA;
    node_radio.CS_pin = GPIO_PIN_4;
    node_radio.reset_port = GPIOB;
    node_radio.reset_pin = GPIO_PIN_0;
    node_radio.DIO0_port = GPIOB;
    node_radio.DIO0_pin = GPIO_PIN_1;
    node_radio.hSPIx = &hspi1;
    node_radio.frequency = 433;
    node_radio.spreadingFactor = LORA_SF_7;
    node_radio.bandwidth = LORA_BW_125_KHZ;
    node_radio.codingRate = LORA_CR_4_5;
    node_radio.preamble = 8;
    node_radio.power = LORA_POWER_17DBM;
    node_radio.overCurrentProtection = 120;
    if (LoRa_init(&node_radio) != LORA_OK) return 0U;
    LoRa_setSyncWord(&node_radio, 0x12U);
    LoRa_startReceiving(&node_radio);
    return 1U;
}

static void create_telemetry_packet(lora_data_pkt_t *packet)
{
    node_snapshot_t sample;
    (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
    node_state_snapshot(&node_state, &sample);
    (void)xSemaphoreGive(state_mutex);

    memset(packet, 0, sizeof(*packet));
    packet->magic   = PKT_MAGIC;
    packet->node_id = Node_ID;
    packet->seq     = packet_sequence++;
    packet->volt    = sample.voltage_v;
    packet->mA      = sample.current_ma;
    packet->pwr     = sample.power_mw;
    packet->Wh      = sample.energy_wh;
    packet->temp        = sample.temperature_c;
    packet->hum         = sample.humidity_percent;
    packet->status      = sample.status;
    packet->relay_state = sample.relay_state;
    packet->crc16       = crc16_modbus((const u8 *)packet,
                                       (u8)(sizeof(*packet) - sizeof(packet->crc16)));
}

static void transmit_control(const uint8_t *frame, uint8_t length)
{
    if (length > 0U) {
        (void)LoRa_transmit(&node_radio, (uint8_t *)frame, length, 1000U);
        LoRa_startReceiving(&node_radio);
    }
}

static void handle_config(const uint8_t *frame, uint8_t length)
{
    node_config_cmd_t command;
    node_limits_t limits;
    uint8_t reply[NODE_CONTROL_REPLY_SIZE];
    uint8_t changed;
    uint8_t status;
    uint8_t buzzer_node_en;
    uint8_t relay_state;
    uint8_t reset_trip;

    if (!lora_decode_config(frame, length, &command)) return;
    limits.voltage_limit_v        = command.voltage_limit;
    limits.current_limit_ma       = command.current_limit_ma;
    limits.power_limit_mw         = command.power_limit_mw;
    limits.temperature_limit_c    = command.temp_limit;
    limits.humidity_limit_percent = command.hum_limit;
    limits.period_s               = command.period_s;
    limits.en_mask                = command.en_mask;
    limits.buzzer_node            = (u8)((command.control_flags & NODE_CTRL_BUZZER) ? 1U : 0U);
    limits.relay_cmd              = (u8)((command.control_flags & NODE_CTRL_RELAY_ON) ? 1U : 0U);
    limits.relay_auto_cut         = (u8)((command.control_flags & NODE_CTRL_AUTO_CUT) ? 1U : 0U);
    reset_trip                    = (u8)((command.control_flags & NODE_CTRL_RESET_TRIP) ? 1U : 0U);

    (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
    node_state_apply_limits(&node_state, &limits, reset_trip);
    changed        = node_state_evaluate(&node_state);
    gateway_connected = 1U;
    status         = node_state.sample.status;
    buzzer_node_en = node_state.limits.buzzer_node;
    relay_state    = node_state.sample.relay_state;
    (void)xSemaphoreGive(state_mutex);

    /* Cap nhat LED, coi PC14 & Relay PB12 ngay lap tuc khi nhan lenh cau hinh */
    set_leds(1U, status, buzzer_node_en, relay_state);
    xTaskNotifyGive(monitor_task_handle);

    /* Cho 35ms de Gateway kip thoat lora_send_packet() va chuyen sang RX_CONTINUOUS truoc khi phat 0xC2 */
    vTaskDelay(pdMS_TO_TICKS(35U));
    transmit_control(reply, lora_encode_control_reply(reply, sizeof(reply),
                                                       MSG_NODE_CONFIG_ACK,
                                                       command.seq,
                                                       NODE_REPLY_OK));
    if (changed) {
        vTaskDelay(pdMS_TO_TICKS(80U));
        queue_telemetry(TX_REASON_STATE_CHANGE);
    }
    uart_log("Node limits updated\r\n");
}

static void handle_heartbeat(const uint8_t *frame, uint8_t length)
{
    node_heartbeat_t heartbeat;
    uint8_t reply[NODE_HEARTBEAT_FRAME_SIZE];
    if (!lora_decode_heartbeat(frame, length, MSG_NODE_HEARTBEAT, &heartbeat)) return;
    (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
    gateway_connected = 1U;
    (void)xSemaphoreGive(state_mutex);
    xTaskNotifyGive(monitor_task_handle);
    vTaskDelay(pdMS_TO_TICKS(35U));
    transmit_control(reply, lora_encode_heartbeat(reply, sizeof(reply),
                                                   MSG_NODE_HEARTBEAT_ACK,
                                                   heartbeat.seq));
}

static uint8_t process_received_frame(const uint8_t *frame, uint8_t length,
                                      uint16_t expected_ack)
{
    if (length == sizeof(ack_t)) {
        ack_t ack;
        memcpy(&ack, frame, sizeof(ack));
        if (ack.magic == PKT_MAGIC && ack.node_id == Node_ID &&
            ack.seq == expected_ack) return 1U;
    } else if (length == NODE_CONFIG_FRAME_SIZE) {
        handle_config(frame, length);
    } else if (length == NODE_HEARTBEAT_FRAME_SIZE) {
        handle_heartbeat(frame, length);
    }
    return 0U;
}

static uint8_t wait_for_ack(uint16_t expected_sequence)
{
    uint8_t frame[NODE_RX_BUFFER_SIZE];
    const TickType_t start = xTaskGetTickCount();
    const TickType_t timeout = pdMS_TO_TICKS(NODE_ACK_TIMEOUT_MS);
    const TickType_t poll_slice = pdMS_TO_TICKS(50U);
    LoRa_startReceiving(&node_radio);
    while ((xTaskGetTickCount() - start) < timeout) {
        const TickType_t elapsed = xTaskGetTickCount() - start;
        const TickType_t remain = timeout - elapsed;
        const TickType_t wait_ticks = (remain < poll_slice) ? remain : poll_slice;
        (void)ulTaskNotifyTake(pdTRUE, wait_ticks);
        {
            const uint8_t length = LoRa_receive(&node_radio, frame, sizeof(frame));
            if (length > 0U && process_received_frame(frame, length,
                                                       expected_sequence)) return 1U;
        }
        (void)HAL_IWDG_Refresh(&hiwdg);
    }
    return 0U;
}

static uint8_t send_with_ack(const lora_data_pkt_t *packet)
{
    uint8_t attempt;
    for (attempt = 1U; attempt <= ACK_RETRIES; attempt++) {
        if (LoRa_transmit(&node_radio, (uint8_t *)packet,
                          (uint8_t)sizeof(*packet), 1000U) &&
            wait_for_ack(packet->seq)) return 1U;
        LoRa_startReceiving(&node_radio);
        if (attempt < ACK_RETRIES) {
            /* Giam va cham 4 Node khi retry bang jitter theo Node_ID + seq */
            const uint32_t jitter_ms =
                150U + (((uint32_t)Node_ID * 97U + (uint32_t)packet->seq * 53U +
                         (uint32_t)attempt * 71U) % 300U);
            vTaskDelay(pdMS_TO_TICKS(jitter_ms));
        }
    }
    return 0U;
}

static void dht_task(void *argument)
{
    uint8_t consecutive_fails = NODE_DHT_FAIL_LIMIT;
    (void)argument;

    /* Cho DHT11 on dinh sau khi cap nguon (>1s theo datasheet) */
    vTaskDelay(pdMS_TO_TICKS(NODE_DHT_WARMUP_MS));
    TickType_t wake = xTaskGetTickCount();

    for (;;) {
        dht11_data_t data = {0};
        int read_result = dht11_start();
        if (read_result == 0) {
            vTaskDelay(pdMS_TO_TICKS(NODE_DHT_START_LOW_MS));
            read_result = dht11_capture_start();
            if (read_result == 0) {
                if (ulTaskNotifyTake(pdTRUE,
                                     pdMS_TO_TICKS(NODE_DHT_CAPTURE_TIMEOUT_MS)) > 0U) {
                    read_result = dht11_capture_finish(&data);
                } else {
                    dht11_abort();
                    read_result = -2;
                }
            } else {
                dht11_abort();
            }
        }
        if (read_result == 0) {
            consecutive_fails = 0U;
            (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
            node_state_update_dht(&node_state, 1U, (i16)data.temp, data.hum);
            (void)xSemaphoreGive(state_mutex);
            xTaskNotifyGive(monitor_task_handle);
        } else {
            if (consecutive_fails < NODE_DHT_FAIL_LIMIT) {
                consecutive_fails++;
            }
            if (consecutive_fails >= NODE_DHT_FAIL_LIMIT) {
                (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
                node_state_update_dht(&node_state, 0U, 0, 0U);
                (void)xSemaphoreGive(state_mutex);
                xTaskNotifyGive(monitor_task_handle);
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(NODE_DHT_PERIOD_MS));
    }
}

static void power_task(void *argument)
{
    TickType_t wake = xTaskGetTickCount();
    uint8_t consecutive_fails = NODE_PZEM_FAIL_LIMIT;
    (void)argument;

    PZEM_Init(&node_pzem, &huart1, NODE_PZEM_ADDR);

    for (;;) {
        if (PZEM_ReadAll(&node_pzem)) {
            const float v   = PZEM_Voltage(&node_pzem);
            const float a   = PZEM_Current(&node_pzem);
            const float w   = PZEM_Power(&node_pzem);
            const float kwh = PZEM_Energy(&node_pzem);

            const u16 volt_v    = (v > 0.0f)   ? (u16)(v + 0.5f) : 0U;
            const u32 curr_ma   = (a > 0.0f)   ? (u32)(a * 1000.0f + 0.5f) : 0U;
            const u32 pwr_mw    = (w > 0.0f)   ? (u32)(w * 1000.0f + 0.5f) : 0U;
            const u32 energy_wh = (kwh > 0.0f) ? (u32)(kwh * 1000.0f + 0.5f) : 0U;

            consecutive_fails = 0U;
            (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
            node_state_update_power(&node_state, volt_v, curr_ma, pwr_mw, energy_wh, 1U);
            (void)xSemaphoreGive(state_mutex);
            xTaskNotifyGive(monitor_task_handle);
        } else {
            if (consecutive_fails < NODE_PZEM_FAIL_LIMIT) {
                consecutive_fails++;
            }
            if (consecutive_fails >= NODE_PZEM_FAIL_LIMIT) {
                (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
                node_state_update_power(&node_state, 0U, 0U, 0U, 0U, 0U);
                (void)xSemaphoreGive(state_mutex);
                xTaskNotifyGive(monitor_task_handle);
            }
        }
        vTaskDelayUntil(&wake, pdMS_TO_TICKS(NODE_SENSOR_PERIOD_MS));
    }
}

static void monitor_task(void *argument)
{
    /* Lech pha khoi dong theo Node_ID de tranh 4 Node phat trung nhip khi bat nguon cung luc */
    const uint32_t phase_offset_ms = (Node_ID > 1U) ? ((uint32_t)(Node_ID - 1U) * 1500U) : 0U;
    TickType_t last_periodic = xTaskGetTickCount() + pdMS_TO_TICKS(phase_offset_ms);
    TickType_t last_led_toggle = 0U;
    TickType_t active_led_interval = 0U;
    TickType_t last_link_toggle = 0U;
    uint8_t alarm_led_on = 0U;
    uint8_t system_led_on = 0U;
    uint8_t link_blink_started = 0U;
    (void)argument;
    for (;;) {
        uint8_t changed;
        uint8_t status;
        uint8_t radio_fault;
        uint8_t connected;
        uint16_t period_s;
        uint8_t buzzer_node_en;
        uint8_t relay_state;

        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(NODE_ALARM_UPDATE_MS));
        const TickType_t now = xTaskGetTickCount();
        (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
        changed        = node_state_evaluate(&node_state);
        status         = node_state.sample.status;
        radio_fault    = radio_init_fault;
        connected      = gateway_connected;
        period_s       = node_state.limits.period_s;
        buzzer_node_en = node_state.limits.buzzer_node;
        relay_state    = node_state.sample.relay_state;
        (void)xSemaphoreGive(state_mutex);

        update_system_led((uint8_t)(connected && !radio_fault), now,
                          &last_link_toggle, &system_led_on,
                          &link_blink_started);
        update_alarm_led(status, radio_fault, (uint8_t)!connected, now,
                         &last_led_toggle, &active_led_interval,
                         &alarm_led_on);
        update_buzzer(status, buzzer_node_en);
        update_relay(relay_state);

        if (changed) queue_telemetry(TX_REASON_STATE_CHANGE);
        const uint32_t tx_period_ms = (period_s >= 1U)
                                          ? ((uint32_t)period_s * 1000U)
                                          : NODE_TX_PERIOD_MS;
        if ((int32_t)(now - last_periodic) >= (int32_t)pdMS_TO_TICKS(tx_period_ms)) {
            last_periodic = now;
            queue_telemetry(TX_REASON_PERIODIC);
        }
    }
}

static void radio_task(void *argument)
{
    uint8_t frame[NODE_RX_BUFFER_SIZE];
    uint8_t reason;
    uint8_t consecutive_no_ack = 0U;
    (void)argument;
    set_leds(0U, 0U, 0U, 0U);
    while (!radio_init()) {
        set_radio_init_fault(1U);
        uart_log("SX127x init failed\r\n");
        vTaskDelay(pdMS_TO_TICKS(2000U));
    }
    set_radio_init_fault(0U);
    uart_log("Node 1 ready\r\n");

    for (;;) {
        if (xQueueReceive(tx_queue, &reason, 0U) == pdTRUE) {
            lora_data_pkt_t packet;
            node_snapshot_t sample;
            uint8_t acknowledged;
            uint8_t buzzer_node_en;
            (void)reason;
            create_telemetry_packet(&packet);
            acknowledged = send_with_ack(&packet);
            if (acknowledged) {
                consecutive_no_ack = 0U;
            } else if (++consecutive_no_ack >= 6U) {
                /* Tu reset cung SX1278 neu mat ACK 6 chu ky lien tiep (phong nhieu AC lam treo SPI) */
                consecutive_no_ack = 0U;
                (void)radio_init();
            }
            (void)xSemaphoreTake(state_mutex, portMAX_DELAY);
            gateway_connected = acknowledged;
            if (acknowledged) {
                /* Xoa co WDG_RESET sau khi da bao cao thanh cong goi dau tien ve Gateway */
                node_state_set_wdg_reset(&node_state, 0U);
            }
            node_state_snapshot(&node_state, &sample);
            buzzer_node_en = node_state.limits.buzzer_node;
            (void)xSemaphoreGive(state_mutex);
            set_leds(acknowledged, sample.status, buzzer_node_en, sample.relay_state);
            xTaskNotifyGive(monitor_task_handle);
#if NODE_UART_LOG_ENABLED
            {
                char message[112];
                (void)snprintf(message, sizeof(message),
                               "TX seq=%u T=%dC H=%u%% status=0x%02X %s\r\n",
                               packet.seq, packet.temp, packet.hum, packet.status,
                               acknowledged ? "ACK" : "NO_ACK");
                uart_log(message);
            }
#endif
        }
        /* Cho DIO0 ngat ngay lap tuc + fallback poll moi 50ms tranh treo RxDone */
        (void)ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(50U));
        {
            const uint8_t length = LoRa_receive(&node_radio, frame, sizeof(frame));
            if (length > 0U) (void)process_received_frame(frame, length, 0xFFFFU);
        }
        (void)HAL_IWDG_Refresh(&hiwdg);
    }
}

void node_lora_dio0_isr(void)
{
    BaseType_t higher_priority_task_woken = pdFALSE;
    if (radio_task_handle != 0) {
        vTaskNotifyGiveFromISR(radio_task_handle, &higher_priority_task_woken);
        portYIELD_FROM_ISR(higher_priority_task_woken);
    }
}

uint8_t node_init(void)
{
    node_state_init(&node_state);
    if (__HAL_RCC_GET_FLAG(RCC_FLAG_IWDGRST) != RESET) {
        node_state_set_wdg_reset(&node_state, 1U);
    }
    __HAL_RCC_CLEAR_RESET_FLAGS();
    state_mutex = xSemaphoreCreateMutex();
    tx_queue = xQueueCreate(4U, sizeof(uint8_t));
    if (state_mutex == 0 || tx_queue == 0) return 0U;

    if (xTaskCreate(monitor_task, "monitor", 192U, 0,
                    tskIDLE_PRIORITY + 2U, &monitor_task_handle) != pdPASS ||
        xTaskCreate(dht_task, "dht", 192U, 0,
                    tskIDLE_PRIORITY + 2U, 0) != pdPASS ||
        xTaskCreate(power_task, "power", 224U, 0,
                    tskIDLE_PRIORITY + 1U, 0) != pdPASS ||
        xTaskCreate(radio_task, "radio", 512U, 0,
                    tskIDLE_PRIORITY + 3U, &radio_task_handle) != pdPASS) return 0U;
    return 1U;
}
