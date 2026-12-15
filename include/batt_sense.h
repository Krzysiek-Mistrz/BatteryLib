/**
 * @file batt_sense.h
 * @brief Li-Ion pack voltage & SoC sensing, common API
 * R1 / R2 divider 4m PACK+ 2 an ADC pin. A MOSFET on the enable pin connects it only while
 * measuring, so it doesnt drain the cells.
 * PACK+ --[MOSFET]--+-- R1 --+-- R2 --+-- GND, enable pin on the MOSFET gate, ADC pin between R1 & R2
 * Backend picked at build time -> BATT_PLATFORM_STM32 / BATT_PLATFORM_ESP32, set by the CMakeLists from
 * -DBATT_TARGET, fallback ESP_PLATFORM / USE_HAL_DRIVER:
 *  - batt_sense_stm.c: HAL ADC + GPIO
 *  - batt_sense_esp.c: adc_oneshot + curve-fitting calibration
 */

#ifndef BATT_SENSE_H
#define BATT_SENSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// pick the backend if not set by the build system
#if !defined(BATT_PLATFORM_STM32) && !defined(BATT_PLATFORM_ESP32)
#  if defined(ESP_PLATFORM)
#    define BATT_PLATFORM_ESP32
#  elif defined(USE_HAL_DRIVER)
#    define BATT_PLATFORM_STM32
#  endif
#endif

#if defined(BATT_PLATFORM_STM32) && defined(BATT_PLATFORM_ESP32)
#  error "batt_sense: define only one of BATT_PLATFORM_STM32 / BATT_PLATFORM_ESP32"
#endif

#if defined(BATT_PLATFORM_STM32)
// main.h pulls in the right HAL header, or set BATT_STM32_HAL_INCLUDE e.g. "stm32f4xx_hal.h"
#  ifdef BATT_STM32_HAL_INCLUDE
#    include BATT_STM32_HAL_INCLUDE
#  else
#    include "main.h"
#  endif
#  ifndef HAL_ADC_MODULE_ENABLED
#    error "batt_sense: STM32 backend needs the HAL ADC module"
#  endif
#elif defined(BATT_PLATFORM_ESP32)
#  include "driver/gpio.h"
#  include "esp_adc/adc_cali.h"
#  include "esp_adc/adc_oneshot.h"
#else
#  error "batt_sense: no backend selected - define BATT_PLATFORM_STM32 or BATT_PLATFORM_ESP32"
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifndef BATT_SETTLE_MS
#  define BATT_SETTLE_MS     10U // wait after switching the divider on
#endif
#ifndef BATT_ADC_SAMPLES
#  define BATT_ADC_SAMPLES   8U  // averaged per measurement
#endif

#define BATT_CELL_FULL_MV    4200U
#define BATT_CELL_NOMINAL_MV 3700U
#define BATT_CELL_EMPTY_MV   3000U // 0 %

// SoC (State of Charge) is in Q8.8 percent: 0 % = 0x0000, 50 % = 0x3200, 100 % = 0x6400
// where Q8.8 notation means 8 bits integer + 8 bits fraction, so 1 % = 0x0100
#define BATT_SOC_FRAC_BITS   8U
#define BATT_SOC_ONE_PCT     (1U << BATT_SOC_FRAC_BITS)
#define BATT_SOC_FULL        (100U * BATT_SOC_ONE_PCT)
#define BATT_SOC_TO_PCT(q)   ((q) >> BATT_SOC_FRAC_BITS) // integer percent used 4 prints type shit...
#define BATT_SOC_TO_FLOAT(q) ((float)(q) / (float)BATT_SOC_ONE_PCT) // float percent

/** @brief driver return codes */
typedef enum {
    BATT_OK = 0,
    BATT_ERR_ARG,  // NULL, bad R1/R2/S or the divider output is above the ADC range
    BATT_ERR_ADC,
    BATT_ERR_GPIO,
} batt_status_t;

/** @brief level that turns the divider MOSFET on */
typedef enum {
    BATT_EN_ACTIVE_LOW  = 0, // e.g. P-MOSFET high side
    BATT_EN_ACTIVE_HIGH = 1, // e.g. N-MOSFET low side
} batt_en_polarity_t;

#if defined(BATT_PLATFORM_STM32)
/** @brief STM32 enable pin, port NULL = no MOSFET */
typedef struct {
    GPIO_TypeDef *port; // must be a push-pull output
    uint16_t      pin;  // GPIO_PIN_x
} batt_pin_t;

/** @brief STM32 ADC input */
typedef struct {
    ADC_HandleTypeDef *hadc; // battery channel selected by the caller
    uint32_t vref_mv; // reference voltage in mV, 0 = HAL_ADC_GetVoltageRange() * 1000
    uint32_t full_scale; // ADC full scale, 0 = HAL_ADC_GetFullScale() - 1
    // note: vref_mv is used specificaklly 2 tell ADC what voltage corresponds to the full 
    // scale reading. if vref_mv is 0, the code will use HAL_ADC_GetVoltageRange() * 1000 to 
    // determine the reference voltage. full_scale is used to determine the maximum ADC reading, 
    // and if it is 0, the code will use HAL_ADC_GetFullScale() - 1 to 
    // determine the full scale value.
} batt_adc_t;
#elif defined(BATT_PLATFORM_ESP32)
/** @brief ESP32 enable pin, GPIO_NUM_NC = no MOSFET */
typedef gpio_num_t batt_pin_t;

/** @brief ESP32 ADC input, fill pin & optionally unit */
typedef struct {
    gpio_num_t pin; // ADC1 pin (GPIO1..10 on the S3)
    adc_oneshot_unit_handle_t unit; // existing oneshot unit to share unit can be created only once, NULL = create
    adc_channel_t channel; // ADC1 channel, derived from the pin if unit is NULL
    adc_cali_handle_t cali; // optional calibration handle, NULL = create
} batt_adc_t;
#endif

/** @brief battery sensing module */
typedef struct {
    uint32_t r1_ohm; // pack side
    uint32_t r2_ohm; // GND side
    uint8_t  s_rating; // cells in series
    batt_pin_t en_pin;
    batt_en_polarity_t en_polarity;
    batt_adc_t adc;
} batt_t;

/**
 * @brief validates the config, preps the ADC & switches the divider off
 * @param batt module, must stay valid while used
 * @return BATT_OK, BATT_ERR_ARG if R1/R2/S is 0 or a full pack puts more than the ADC range on the pin
 */
batt_status_t batt_init(batt_t *batt);

/**
 * @brief measures the pack voltage: divider on, wait BATT_SETTLE_MS, average BATT_ADC_SAMPLES, divider off
 * @param batt initialised module
 * @param pack_mv pack voltage in mV
 * @return BATT_OK or an error code
 */
batt_status_t batt_read_voltage_mv(batt_t *batt, uint32_t *pack_mv);

/**
 * @brief estimates SoC 4m the measured voltage
 * @param batt initialised module
 * @param soc 0..100 % in Q8.8
 * @return BATT_OK or an error code
 */
batt_status_t batt_read_soc(batt_t *batt, uint16_t *soc);

/**
 * @brief one measurement, both results
 * @param batt initialised module
 * @param pack_mv pack voltage in mV, may be NULL
 * @param soc 0..100 % in Q8.8, may be NULL
 * @return BATT_OK or an error code
 */
batt_status_t batt_read(batt_t *batt, uint32_t *pack_mv, uint16_t *soc);

/**
 * @brief cell open-circuit voltage 2 SoC, piecewise-linear typical Li-Ion curve, where 4.20 V = 100 %, 3.00 V = 0 %
 * @param cell_mv cell voltage in mV, accurate only at rest or under light load
 * @return 0..100 % in Q8.8, clamped
 */
uint16_t batt_soc_from_cell_mv(uint32_t cell_mv);

// backend interface, implemented by batt_sense_stm.c / batt_sense_esp.c, not 4 the app

/**
 * @brief preps the ADC input & the enable pin
 * @param batt module
 * @return BATT_OK or an error code
 */
batt_status_t batt_port_init(batt_t *batt);

/**
 * @brief drives the enable pin, no-op w/o one
 * @param batt module
 * @param level true = high
 */
void batt_port_write_en(batt_t *batt, bool level);

/**
 * @brief takes one ADC sample
 * @param batt module
 * @param adc_mv voltage on the ADC pin in mV
 * @return BATT_OK or an error code
 */
batt_status_t batt_port_read_mv(batt_t *batt, uint32_t *adc_mv);

/**
 * @brief highest voltage the ADC input measures
 * @param batt module
 * @return range in mV
 */
uint32_t batt_port_max_input_mv(const batt_t *batt);

/**
 * @brief delay 4 the settle time
 * @param ms delay in ms
 */
void batt_port_delay_ms(uint32_t ms);

#if defined(BATT_PLATFORM_STM32)
/**
 * @brief STM32 delay hook of batt_port_delay_ms(), weak, HAL_Delay() by default
 * @param ms delay in ms, override w/ osDelay() under RTOS
 */
void batt_stm32_delay_ms(uint32_t ms);
#endif

#ifdef __cplusplus
}
#endif

#endif // BATT_SENSE_H
