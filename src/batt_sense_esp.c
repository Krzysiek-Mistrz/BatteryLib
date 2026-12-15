/**
 * @file batt_sense_esp.c
 * @brief battery sensing, ESP32-S3 backend
 * adc_oneshot at 12 dB (~0..3.1 V) + curve-fitting calibration, w/o eFuse data the raw value is scaled linearly.
 * The pin must be on ADC1, ADC2 is shared w/ Wi-Fi. If other code already uses the unit, pass its handle in
 * batt_adc_t::unit.
 */

#include "batt_sense.h"

#if defined(BATT_PLATFORM_ESP32)

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BATT_ESP_ATTEN        ADC_ATTEN_DB_12 // is 4 the default, ~0..3.1 V, ~1 mV resolution, 12 bit
#define BATT_ESP_MAX_INPUT_MV 3100U // max voltae which adc can measure
#define BATT_ESP_RAW_MAX      4095U // max val of the 12 bit adc

batt_status_t batt_port_init(batt_t *batt)
{
    batt_adc_t *adc = &batt->adc;

    // if en_pin which is for mosfet isnt gpionumnc where gpionumnc is a constant 
    // which is used 2 indicate that the pin is not connected
    if (batt->en_pin != GPIO_NUM_NC) {
        // if the en_pin is not a valid output gpio pin, return an error code
        if (!GPIO_IS_VALID_OUTPUT_GPIO(batt->en_pin)) {
            return BATT_ERR_ARG;
        }

        // we select en_pin as an output pin
        gpio_config_t en_cfg = {
            .pin_bit_mask = 1ULL << batt->en_pin,
            .mode         = GPIO_MODE_OUTPUT,
            .pull_up_en   = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };

        // we set the en_pin to the inactive level first, so that there is no blip when we configure the pin
        gpio_set_level(batt->en_pin, batt->en_polarity == BATT_EN_ACTIVE_HIGH ? 0 : 1); // inactive level 1st, no blip
        
        // we configure the en_pin as an output pin type shit...
        if (gpio_config(&en_cfg) != ESP_OK) {
            return BATT_ERR_GPIO;
        }
    }

    adc_unit_t unit_id;

    // we convert the adc pin to the corresponding adc channel and unit id
    if (adc_oneshot_io_to_channel(adc->pin, &unit_id, &adc->channel) != ESP_OK) {
        return BATT_ERR_ARG; // not an ADC pin
    }

    // if the adc unit is not already initialized, we initialize it with the specified unit id and default configuration
    if (adc->unit == NULL) {
        adc_oneshot_unit_init_cfg_t unit_cfg = {
            .unit_id  = unit_id,
            .ulp_mode = ADC_ULP_MODE_DISABLE,
        };

        // we create a new adc oneshot unit w/ the specified configuration & store the handle in adc->unit
        // oneshot mode is a mode where the adc takes a single sample when requested
        // we give it unit_cfg & adc->unit which is a pointer to the adc oneshot unit 
        // handle, which will be set to the newly created unit if the function succeeds
        if (adc_oneshot_new_unit(&unit_cfg, &adc->unit) != ESP_OK) {
            return BATT_ERR_ADC;
        }
    }

    adc_oneshot_chan_cfg_t chan_cfg = {
        .atten    = BATT_ESP_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    // we configure the adc channel with the specified attenuation and bit width
    if (adc_oneshot_config_channel(adc->unit, adc->channel, &chan_cfg) != ESP_OK) {
        return BATT_ERR_ADC;
    }

    // if the adc calibration handle is not already initialized, we create a new calibration handle for the specified unit id and channel
    adc->cali = NULL;
#if ADC_CALI_SCHEME_CURVE_FITTING_SUPPORTED
    // we create a new calibration handle for the specified unit id and channel using the curve-fitting calibration scheme
    adc_cali_curve_fitting_config_t cali_cfg = {
        .unit_id  = unit_id,
        .chan     = adc->channel,
        .atten    = BATT_ESP_ATTEN,
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };

    // if the calibration handle creation fails, we set the calibration handle to NULL, which 
    // indicates that no calibration data is available and linear scaling will be used instead
    if (adc_cali_create_scheme_curve_fitting(&cali_cfg, &adc->cali) != ESP_OK) {
        adc->cali = NULL; // no eFuse data -> linear scaling
    }
#endif

    return BATT_OK;
}

void batt_port_write_en(batt_t *batt, bool level)
{
    // if the en_pin is not gpionumnc, we set the level of the en_pin to the specified level
    if (batt->en_pin != GPIO_NUM_NC) {
        gpio_set_level(batt->en_pin, level ? 1 : 0);
    }
}

batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv)
{
    int raw = 0;

    // we read the raw adc value & save it into raw...
    if (adc_oneshot_read(batt->adc.unit, batt->adc.channel, &raw) != ESP_OK) {
        return BATT_ERR_ADC;
    }

    // if we have a calibration handle, we convert the raw adc value to millivolts using the calibration data
    if (batt->adc.cali != NULL) {
        int mv = 0;

        if (adc_cali_raw_to_voltage(batt->adc.cali, raw, &mv) != ESP_OK) {
            return BATT_ERR_ADC;
        }

        *adc_mv = (mv > 0) ? (uint32_t)mv : 0U;
    } else {
        // if we dont have a calibration handle, we convert the raw adc value to millivolts using linear scaling
        *adc_mv = ((uint32_t)raw * BATT_ESP_MAX_INPUT_MV + BATT_ESP_RAW_MAX / 2U) / BATT_ESP_RAW_MAX;
    }

    return BATT_OK;
}

uint32_t batt_port_max_input_mv(const batt_t *batt)
{
    (void)batt;

    return BATT_ESP_MAX_INPUT_MV;
}

void batt_port_delay_ms(uint32_t ms)
{
    // implement as u want tyoe shit....
    TickType_t ticks = pdMS_TO_TICKS(ms);

    // portTICK_PERIOD_MS is the number of milliseconds per tick
    if (ticks * portTICK_PERIOD_MS < ms) {
        ticks++; // round up, the settle time must not be cut short
    }

    vTaskDelay(ticks > 0 ? ticks : 1);
}

#endif // BATT_PLATFORM_ESP32
