#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/* Khoi tao chan GATEWAY_DHT11_PIN (GPIO47, Open-Drain + Pull-Up noi) cho cam bien DHT11 tren Gateway. */
esp_err_t gw_dht11_init(void);

/* Doc nhiet do (x10, vd 275 = 27.5 C) va do am (%). Tra ve true neu checksum hop le. */
bool gw_dht11_read(int16_t *out_temp_x10, uint16_t *out_hum_pct);
