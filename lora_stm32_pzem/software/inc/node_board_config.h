#ifndef NODE_BOARD_CONFIG_H_
#define NODE_BOARD_CONFIG_H_

#include "stm32f1xx_hal.h"

/* Product LEDs are wired to GND through their LED/resistor path, so a high
 * GPIO level turns them on. */
#define NODE_LED_SYSTEM_PORT      GPIOC
#define NODE_LED_SYSTEM_PIN       GPIO_PIN_15
#define NODE_LED_LINK_PORT        GPIOA
#define NODE_LED_LINK_PIN         GPIO_PIN_0
#define NODE_LED_ALARM_PORT       GPIOA
#define NODE_LED_ALARM_PIN        GPIO_PIN_1
#define NODE_LED_ACTIVE_STATE     GPIO_PIN_SET
#define NODE_LED_IDLE_STATE       GPIO_PIN_RESET

/* Coi canh bao Node tren PC14 (dieu khien bang co buzzer_node tu HMI/Node-RED).
 * LSE da tat nen PC14/PC15 hoat dong nhu GPIO Output Push-Pull (toc do LOW <= 2MHz). */
#define NODE_BUZZER_ENABLED       1
#define NODE_BUZZER_PORT          GPIOC
#define NODE_BUZZER_PIN           GPIO_PIN_14
#define NODE_BUZZER_ACTIVE_STATE  GPIO_PIN_SET
#define NODE_BUZZER_IDLE_STATE    GPIO_PIN_RESET

/* Relay dong/cat tai (den chieu sang cong cong) tren PB12 (chan trong, chiu ap 5V).
 * Dat NODE_RELAY_ACTIVE_LOW = 1 neu dung module relay kich muc THAP (opto-isolated).
 * Dat NODE_RELAY_ACTIVE_LOW = 0 neu kich qua transistor NPN / module kich muc CAO. */
#define NODE_RELAY_ENABLED        1
#define NODE_RELAY_PORT           GPIOB
#define NODE_RELAY_PIN            GPIO_PIN_12
#define NODE_RELAY_ACTIVE_LOW     0

#if NODE_RELAY_ACTIVE_LOW
#define NODE_RELAY_ACTIVE_STATE   GPIO_PIN_RESET
#define NODE_RELAY_IDLE_STATE     GPIO_PIN_SET
#else
#define NODE_RELAY_ACTIVE_STATE   GPIO_PIN_SET
#define NODE_RELAY_IDLE_STATE     GPIO_PIN_RESET
#endif

#endif
