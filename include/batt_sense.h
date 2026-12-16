/**
 * @file batt_sense.h
 * @brief Li-Ion pack voltage & SoC sensing, common API
 * R1 / R2 divider 4m PACK+ 2 an ADC pin. A MOSFET on the enable pin connects it only while
 * measuring, so it doesnt drain the cells.
 * PACK+ --[MOSFET]--+-- R1 --+-- R2 --+-- GND, enable pin on the MOSFET gate, ADC pin between R1 & R2
 * The core (batt_sense.c) knows nothing about MCUs: no HAL, no ESP-IDF, no RTOS. The ADC, the enable pin &
 * the delay come in through a batt_port_t, a small table of callbacks + a context pointer (same idea as the
 * callbacks of MeshLib). Fill one for your platform, or use a ready one from ports/:
 *  - ports/stm32/batt_port_stm32.h: HAL ADC + GPIO
 *  - ports/esp32/batt_port_esp32.h: adc_oneshot + curve-fitting calibration
 */

#ifndef BATT_SENSE_H
#define BATT_SENSE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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

/**
 * @brief hardware access, implemented by the platform (see ports/)
 * @note every callback gets ctx as its first argument. Required: read_mv, max_input_mv, delay_ms.
 */
typedef struct {
    void *ctx; // platform private data, passed to every callback

    /**
     * @brief preps the ADC input & the enable pin, optional, may be NULL
     * @param ctx platform data
     * @param en_idle_level enable pin level that keeps the divider OFF (set it first, no blip)
     */
    batt_status_t (*init)(void *ctx, bool en_idle_level);

    /** @brief drives the enable pin, true = high, optional, NULL = no MOSFET */
    void (*write_en)(void *ctx, bool level);

    /** @brief takes one ADC sample, *adc_mv = voltage on the ADC pin in mV */
    batt_status_t (*read_mv)(void *ctx, uint32_t *adc_mv);

    /** @brief highest voltage the ADC input measures in mV */
    uint32_t (*max_input_mv)(void *ctx);

    /** @brief delay 4 the settle time, under an RTOS it should yield */
    void (*delay_ms)(void *ctx, uint32_t ms);
} batt_port_t;

/** @brief battery sensing module */
typedef struct {
    uint32_t r1_ohm; // pack side
    uint32_t r2_ohm; // GND side
    uint8_t  s_rating; // cells in series
    batt_en_polarity_t en_polarity;
    const batt_port_t *port; // must stay valid while used
} batt_t;

/**
 * @brief validates the config, preps the ADC & switches the divider off
 * @param batt module, must stay valid while used
 * @return BATT_OK, BATT_ERR_ARG if R1/R2/S is 0, the port is incomplete or a full pack puts more than the ADC range on the pin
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

#ifdef __cplusplus
}
#endif

#endif // BATT_SENSE_H
