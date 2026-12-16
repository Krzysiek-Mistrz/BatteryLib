/**
 * @file batt_port_esp32.c
 * @brief battery sensing port, ESP32 (ESP-IDF)
 * adc_oneshot at 12 dB (~0..3.1 V) + curve-fitting calibration, w/o eFuse data the raw value is scaled linearly.
 * The pin must be on ADC1, ADC2 is shared w/ Wi-Fi. If other code already uses the unit, pass its handle in
 * batt_esp32_ctx_t::unit.
 */

#include "batt_port_esp32.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define BATT_ESP_ATTEN        ADC_ATTEN_DB_12 // is 4 the default, ~0..3.1 V, ~1 mV resolution, 12 bit
#define BATT_ESP_MAX_INPUT_MV 3100U // max voltae which adc can measure
#define BATT_ESP_RAW_MAX      4095U // max val of the 12 bit adc

/** @brief batt_port_t::init */
static batt_status_t port_init(void *ctx, bool en_idle_level)
{
    batt_esp32_ctx_t *adc = ctx;

    // if en_pin which is for mosfet isnt gpionumnc where gpionumnc is a constant 
    // which is used 2 indicate that the pin is not connected
    if (adc->en_pin != GPIO_NUM_NC) {
        // if the en_pin is not a valid output gpio pin, return an error code
        if (!GPIO_IS_VALID_OUTPUT_GPIO(adc->en_pin)) {
            return BATT_ERR_ARG;
        }

        // we select en_pin as an output pin
        gpio_config_t en_cfg = {
            .pin_bit_mask = 1ULL << adc->en_pin,
            .mode         = GPIO_MODE_OUTPUT,
            .pull_up_en   = GPIO_PULLUP_DISABLE,
            .pull_down_en = GPIO_PULLDOWN_DISABLE,
            .intr_type    = GPIO_INTR_DISABLE,
        };

        // we set the en_pin to the inactive level first, so that there is no blip when we configure the pin
        gpio_set_level(adc->en_pin, en_idle_level ? 1 : 0); // inactive level 1st, no blip
        
        // we configure the en_pin as an output pin type shit...
        if (gpio_config(&en_cfg) != ESP_OK) {
            return BATT_ERR_GPIO;
        }
    }

    adc_unit_t unit_id;

    // we convert the adc pin to the corresponding adc channel and unit id
    if (adc_oneshot_io_to_channel(adc->adc_pin, &unit_id, &adc->channel) != ESP_OK) {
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

/** @brief batt_port_t::write_en */
static void port_write_en(void *ctx, bool level)
{
    batt_esp32_ctx_t *hw = ctx;

    // if the en_pin is not gpionumnc, we set the level of the en_pin to the specified level
    if (hw->en_pin != GPIO_NUM_NC) {
        gpio_set_level(hw->en_pin, level ? 1 : 0);
    }
}

/** @brief batt_port_t::read_mv */
static batt_status_t port_read_mv(void *ctx, uint32_t *adc_mv)
{
    batt_esp32_ctx_t *hw = ctx;
    int raw = 0;

    // we read the raw adc value & save it into raw...
    if (adc_oneshot_read(hw->unit, hw->channel, &raw) != ESP_OK) {
        return BATT_ERR_ADC;
    }

    // if we have a calibration handle, we convert the raw adc value to millivolts using the calibration data
    if (hw->cali != NULL) {
        int mv = 0;

        if (adc_cali_raw_to_voltage(hw->cali, raw, &mv) != ESP_OK) {
            return BATT_ERR_ADC;
        }

        *adc_mv = (mv > 0) ? (uint32_t)mv : 0U;
    } else {
        // if we dont have a calibration handle, we convert the raw adc value to millivolts using linear scaling
        *adc_mv = ((uint32_t)raw * BATT_ESP_MAX_INPUT_MV + BATT_ESP_RAW_MAX / 2U) / BATT_ESP_RAW_MAX;
    }

    return BATT_OK;
}

/** @brief batt_port_t::max_input_mv */
static uint32_t port_max_input_mv(void *ctx)
{
    (void)ctx;

    return BATT_ESP_MAX_INPUT_MV;
}

/** @brief batt_port_t::delay_ms */
static void port_delay_ms(void *ctx, uint32_t ms)
{
    (void)ctx;

    TickType_t ticks = pdMS_TO_TICKS(ms);

    // portTICK_PERIOD_MS is the number of milliseconds per tick
    if (ticks * portTICK_PERIOD_MS < ms) {
        ticks++; // round up, the settle time must not be cut short
    }

    vTaskDelay(ticks > 0 ? ticks : 1);
}

void batt_esp32_port(batt_esp32_ctx_t *ctx, batt_port_t *port)
{
    port->ctx          = ctx;
    port->init         = port_init;
    port->write_en     = port_write_en;
    port->read_mv      = port_read_mv;
    port->max_input_mv = port_max_input_mv;
    port->delay_ms     = port_delay_ms;
}
