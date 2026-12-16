/**
 * @file batt_port_esp32.h
 * @brief battery sensing port for ESP32 (ESP-IDF): adc_oneshot + curve-fitting calibration
 * 12 dB attenuation (~0..3.1 V), w/o eFuse data the raw value is scaled linearly. The pin must be on ADC1, ADC2
 * is shared w/ Wi-Fi. If other code already uses the unit, pass its handle in batt_esp32_ctx_t::unit.
 * batt_esp32_ctx_t adc_ctx = { .adc_pin = GPIO_NUM_5, .en_pin = GPIO_NUM_6 };
 * batt_port_t port;
 * batt_esp32_port(&adc_ctx, &port);
 * batt_t batt = { .r1_ohm = ..., .r2_ohm = ..., .s_rating = 1, .en_polarity = BATT_EN_ACTIVE_HIGH, .port = &port };
 */

#ifndef BATT_PORT_ESP32_H
#define BATT_PORT_ESP32_H

#include "driver/gpio.h"
#include "esp_adc/adc_cali.h"
#include "esp_adc/adc_oneshot.h"
#include "batt_sense.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief ESP32 hardware, fill adc_pin & en_pin, optionally unit */
typedef struct {
    gpio_num_t adc_pin;             // ADC1 pin (GPIO1..10 on the S3)
    gpio_num_t en_pin;              // enable pin, GPIO_NUM_NC = no MOSFET
    adc_oneshot_unit_handle_t unit; // existing oneshot unit to share (a unit can be created only once), NULL = create
    adc_channel_t channel;          // private, derived from adc_pin
    adc_cali_handle_t cali;         // private, calibration handle
} batt_esp32_ctx_t;

/**
 * @brief fills a port 4 the adc_oneshot backend
 * @param ctx hardware, must stay valid while the port is used. Set en_pin to GPIO_NUM_NC if unused.
 * @param port output, set it as batt_t::port
 */
void batt_esp32_port(batt_esp32_ctx_t *ctx, batt_port_t *port);

#ifdef __cplusplus
}
#endif

#endif // BATT_PORT_ESP32_H
