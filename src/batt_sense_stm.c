/**
 * @file batt_sense_stm.c
 * @brief battery sensing, STM32 HAL backend 4 any family
 * Uses only HAL_ADC_Start / PollForConversion / GetValue / Stop & HAL_GPIO_WritePin. The ADC must have the
 * battery channel selected b4 the call & be calibrated once after init, the enable pin is a push-pull output.
 */

#include "batt_sense.h"

#if defined(BATT_PLATFORM_STM32)

#define BATT_STM32_DEFAULT_VREF_MV    3300U // default reference voltage in mV, if batt_adc_t::vref_mv is 0
#define BATT_STM32_DEFAULT_FULL_SCALE 4095U // 12 bit val 4m 12b adc 
#define BATT_STM32_TIMEOUT_MS         10U // timeout in ms 4 HAL_ADC_PollForConversion()

batt_status_t batt_port_init(batt_t *batt)
{
    // we init all the vals 4 adc in batt struct as in esp32 type shit....
    if (batt->adc.hadc == NULL) {
        return BATT_ERR_ARG;
    }
    if (batt->adc.vref_mv == 0) {
        batt->adc.vref_mv = BATT_STM32_DEFAULT_VREF_MV;
    }
    if (batt->adc.full_scale == 0) {
        batt->adc.full_scale = BATT_STM32_DEFAULT_FULL_SCALE;
    }

    return BATT_OK;
}

void batt_port_write_en(batt_t *batt, bool level)
{
    // if we have specified en_pin in batt struct, we set the level of the en_pin to the specified level
    if (batt->en_pin.port != NULL) {
        HAL_GPIO_WritePin(batt->en_pin.port, batt->en_pin.pin, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
    }
}

batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv)
{
    // we specify the hadc handle from the batt struct, which is used to access the ADC peripheral
    ADC_HandleTypeDef *hadc = batt->adc.hadc;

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
    *adc_mv = (uint32_t)(((uint64_t)raw * batt->adc.vref_mv + batt->adc.full_scale / 2U) /
                         batt->adc.full_scale);

    return BATT_OK;
}

uint32_t batt_port_max_input_mv(const batt_t *batt)
{
    // hbow much voltage can the adc input measure
    return batt->adc.vref_mv;
}

__weak void batt_stm32_delay_ms(uint32_t ms)
{
    // implement as u want tyoe shit....
    HAL_Delay(ms);
}

void batt_port_delay_ms(uint32_t ms)
{
    batt_stm32_delay_ms(ms);
}

#endif // BATT_PLATFORM_STM32
