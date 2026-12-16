/**
 * @file batt_port_stm32.h
 * @brief battery sensing port for STM32 HAL (any family): HAL ADC + GPIO
 *
 * Uses only HAL_ADC_Start / PollForConversion / GetValue / Stop & HAL_GPIO_WritePin. The ADC must have the
 * battery channel selected b4 the read & be calibrated once after init, the enable pin is a push-pull output.
 * Needs the HAL ADC module.
 *
 * batt_stm32_ctx_t adc_ctx = { .hadc = &hadc1, .en_port = GPIOB, .en_pin = GPIO_PIN_0 };
 * batt_port_t port;
 * batt_stm32_port(&adc_ctx, &port);
 * batt_t batt = { .r1_ohm = ..., .r2_ohm = ..., .s_rating = 1, .en_polarity = BATT_EN_ACTIVE_HIGH, .port = &port };
 */
#ifndef BATT_PORT_STM32_H
#define BATT_PORT_STM32_H

// main.h pulls in the right HAL header, or set BATT_STM32_HAL_INCLUDE e.g. "stm32f4xx_hal.h"
#ifdef BATT_STM32_HAL_INCLUDE
#  include BATT_STM32_HAL_INCLUDE
#else
#  include "main.h"
#endif
#ifndef HAL_ADC_MODULE_ENABLED
#  error "batt_port_stm32: needs the HAL ADC module"
#endif

#include "batt_sense.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief STM32 hardware, fill hadc (+ en_port / en_pin if there is a MOSFET) */
typedef struct {
    ADC_HandleTypeDef *hadc;       // battery channel selected by the caller
    GPIO_TypeDef *en_port;         // enable pin port, must be a push-pull output, NULL = no MOSFET
    uint16_t      en_pin;          // GPIO_PIN_x
    uint32_t vref_mv;              // reference voltage in mV, 0 = 3300
    uint32_t full_scale;           // ADC full scale, 0 = 4095 (12 bit)
    void (*delay_ms)(uint32_t ms); // optional, NULL = HAL_Delay(), use osDelay() under an RTOS
} batt_stm32_ctx_t;

/**
 * @brief fills a port 4 the HAL ADC + GPIO backend
 * @param ctx hardware, must stay valid while the port is used
 * @param port output, set it as batt_t::port
 */
void batt_stm32_port(batt_stm32_ctx_t *ctx, batt_port_t *port);

#ifdef __cplusplus
}
#endif

#endif // BATT_PORT_STM32_H
