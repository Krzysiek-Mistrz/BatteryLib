/**
 * @file batt_port_stm32.c
 * @brief battery sensing port, STM32 HAL 4 any family
 * Uses only HAL_ADC_Start / PollForConversion / GetValue / Stop & HAL_GPIO_WritePin. The ADC must have the
 * battery channel selected b4 the call & be calibrated once after init, the enable pin is a push-pull output.
 */

#include "batt_port_stm32.h"

#define BATT_STM32_DEFAULT_VREF_MV    3300U // default reference voltage in mV, if batt_stm32_ctx_t::vref_mv is 0
#define BATT_STM32_DEFAULT_FULL_SCALE 4095U // 12 bit val 4m 12b adc 
#define BATT_STM32_TIMEOUT_MS         10U // timeout in ms 4 HAL_ADC_PollForConversion()

/** @brief batt_port_t::init, fills in the ADC defaults & parks the enable pin at its idle level */
static batt_status_t port_init(void *ctx, bool en_idle_level)
{
    batt_stm32_ctx_t *hw = ctx;

    if (hw->hadc == NULL) {
        return BATT_ERR_ARG;
    }
    if (hw->vref_mv == 0) {
        hw->vref_mv = BATT_STM32_DEFAULT_VREF_MV;
    }
    if (hw->full_scale == 0) {
        hw->full_scale = BATT_STM32_DEFAULT_FULL_SCALE;
    }
    if (hw->en_port != NULL) {
        HAL_GPIO_WritePin(hw->en_port, hw->en_pin, en_idle_level ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }

    return BATT_OK;
}

/** @brief batt_port_t::write_en */
static void port_write_en(void *ctx, bool level)
{
    batt_stm32_ctx_t *hw = ctx;

    // if we have specified en_port in the ctx, we set the level of the enable pin
    if (hw->en_port != NULL) {
        HAL_GPIO_WritePin(hw->en_port, hw->en_pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

/** @brief batt_port_t::read_mv */
static batt_status_t port_read_mv(void *ctx, uint32_t *adc_mv)
{
    batt_stm32_ctx_t *hw = ctx;
    // hadc is used to access the ADC peripheral
    ADC_HandleTypeDef *hadc = hw->hadc;

    if (HAL_ADC_Start(hadc) != HAL_OK) {
        return BATT_ERR_ADC;
    }
    // we try 2 poll 4 the conversion 
    if (HAL_ADC_PollForConversion(hadc, BATT_STM32_TIMEOUT_MS) != HAL_OK) {
        HAL_ADC_Stop(hadc);

        return BATT_ERR_ADC;
    }

    uint32_t raw = HAL_ADC_GetValue(hadc);
    HAL_ADC_Stop(hadc);
    // using here linear scaling, we convert the raw adc value to millivolts using the reference voltage and full scale values
    *adc_mv = (uint32_t)(((uint64_t)raw * hw->vref_mv + hw->full_scale / 2U) / hw->full_scale);

    return BATT_OK;
}

/** @brief batt_port_t::max_input_mv */
static uint32_t port_max_input_mv(void *ctx)
{
    batt_stm32_ctx_t *hw = ctx;

    // how much voltage can the adc input measure
    return hw->vref_mv;
}

/** @brief batt_port_t::delay_ms */
static void port_delay_ms(void *ctx, uint32_t ms)
{
    batt_stm32_ctx_t *hw = ctx;

    if (hw->delay_ms != NULL) {
        hw->delay_ms(ms);
    } else {
        HAL_Delay(ms);
    }
}

void batt_stm32_port(batt_stm32_ctx_t *ctx, batt_port_t *port)
{
    port->ctx          = ctx;
    port->init         = port_init;
    port->write_en     = port_write_en;
    port->read_mv      = port_read_mv;
    port->max_input_mv = port_max_input_mv;
    port->delay_ms     = port_delay_ms;
}
