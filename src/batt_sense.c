/**
 * @file batt_sense.c
 * @brief battery sensing, platform independent part: divider math, averaging, SoC curve
 * @note public API is documented in batt_sense.h, hardware only through batt_port_t
 */

#include "batt_sense.h"
#include <stddef.h>

// 0 %, 5 % .. 100 % ocv_points is bvasically the number of 
// points in the ocv_table, which is used to estimate the state of charge (SoC) 
#define OCV_POINTS   21U
// ocv_step_pct is the percentage step between each point in the ocv_table, 
// which is also used to estimate the state of charge (SoC) 
#define OCV_STEP_PCT 5U

// typical Li-Ion open-circuit mV per cell, index i = i * 5 % SoC
// 1) You measure the voltage of an individual Li-Ion cell eg., via an ADC on an STM32.
// 2) You look up in a table which points the measured voltage falls between.
// 3) index ~ percentage
static const uint16_t ocv_table[OCV_POINTS] = {
    3000, 3450, 3610, 3690, 3730, 3750, 3770, 3790, 3800, 3820, //  0 .. 45 %
    3840, 3850, 3870, 3910, 3950, 3980, 4020, 4080, 4110, 4150, // 50 .. 95 %
    4200,                                                       // 100 %
};

/**
 * @brief switches the divider MOSFET, honours the pin polarity
 * @param batt module
 * @param on true = divider connected
 */
static void divider_enable(batt_t *batt, bool on)
{
    // determine the active level based on the enable polarity and set the enable pin accordingly
    bool active_high = (batt->en_polarity == BATT_EN_ACTIVE_HIGH);
    // if on is true and the active polarity is high, we want to set the pin high else we want to set low
    if (batt->port->write_en != NULL) {
        batt->port->write_en(batt->port->ctx, on ? active_high : !active_high);
    }
}

uint16_t batt_soc_from_cell_mv(uint32_t cell_mv)
{
    // empty
    if (cell_mv <= ocv_table[0]) {
        return 0;
    }
    // full tyope shit...
    if (cell_mv >= ocv_table[OCV_POINTS - 1]) {
        return (uint16_t)BATT_SOC_FULL;
    }

    uint32_t i = 0;

    // we identify the two points in the ocv_table that the measured cell voltage falls between
    while (cell_mv >= ocv_table[i + 1]) {
        i++;
    }

    uint32_t lo   = ocv_table[i]; // the lower voltage point in the ocv_table
    uint32_t span = (uint32_t)ocv_table[i + 1] - lo; // the voltage difference between the two points in the ocv_table
    uint32_t base = i * OCV_STEP_PCT * BATT_SOC_ONE_PCT; // the base SoC value corresponding to the lower voltage point in the ocv_table
    // the fractional SoC value corresponding to the measured cell voltage, 
    // calculated using linear interpolation between the two points in the ocv_table
    uint32_t frac = (OCV_STEP_PCT * BATT_SOC_ONE_PCT * (cell_mv - lo) + span / 2U) / span; 

    // calculated as SoC=i⋅5%+ (V_measured - V_i) / (V_i+1 - V_i) ⋅ 5%
    return (uint16_t)(base + frac);
}

batt_status_t batt_init(batt_t *batt)
{
    // if wer havent given proiper batt configuration -> return an error code
    if (batt == NULL || batt->r1_ohm == 0 || batt->r2_ohm == 0 || batt->s_rating == 0 ||
        batt->port == NULL || batt->port->read_mv == NULL || batt->port->max_input_mv == NULL ||
        batt->port->delay_ms == NULL) {
        return BATT_ERR_ARG;
    }

    // the port preps the ADC & the enable pin, it is an optional callback, the idle level keeps the divider off
    if (batt->port->init != NULL) {
        bool idle_level = (batt->en_polarity != BATT_EN_ACTIVE_HIGH);
        batt_status_t st = batt->port->init(batt->port->ctx, idle_level);

        if (st != BATT_OK) {
            return st;
        }
    }

    // switch the divider off after initialization 4 safety, so we dont have a voltage divider connected to the ADC input when not measuring
    divider_enable(batt, false);

    // a full pack must stay inside the ADC range
    // calculate the full pack voltage in millivolts based on the number of cells in series & the nominal voltage of a single cell
    uint64_t full_pack_mv = (uint64_t)batt->s_rating * BATT_CELL_FULL_MV; 
    // calculate the voltage at the ADC input when the full pack voltage is applied to the voltage divider
    // calc over simple formula 4 volt divider: V_adc = V_full * R2 / (R1 + R2)
    uint64_t adc_full_mv  = full_pack_mv * batt->r2_ohm / ((uint64_t)batt->r1_ohm + batt->r2_ohm);
    
    // check if the calculated ADC input voltage exceeds the maximum input voltage of the ADC, if so return an error code
    if (adc_full_mv > batt->port->max_input_mv(batt->port->ctx)) {
        return BATT_ERR_ARG;
    }

    return BATT_OK;
}

batt_status_t batt_read_voltage_mv(batt_t *batt, uint32_t *pack_mv)
{
    if (batt == NULL || batt->port == NULL || pack_mv == NULL) {
        return BATT_ERR_ARG;
    }

    // we open up mosfet divider, wait for the voltage to settle
    divider_enable(batt, true);
    batt->port->delay_ms(batt->port->ctx, BATT_SETTLE_MS);
    uint32_t sum = 0;
    batt_status_t st = BATT_OK;

    // we get multiple samples from the ADC and average them to reduce noise and improve accuracy
    for (uint32_t i = 0; i < BATT_ADC_SAMPLES; i++) {
        uint32_t mv = 0;
        st = batt->port->read_mv(batt->port->ctx, &mv);

        if (st != BATT_OK) {
            break;
        }
        
        sum += mv;
    }

    // we switch off divider mosfet 
    divider_enable(batt, false);

    if (st != BATT_OK) {
        return st;
    }

    // we calculate adc_mv as the average of the ADC readings, rounded 2 the nearest integer
    // we add BATT_ADC_SAMPLES / 2U to the sum before dividing by BATT_ADC_SAMPLES to achieve rounding instead of truncation
    uint64_t adc_mv = (sum + BATT_ADC_SAMPLES / 2U) / BATT_ADC_SAMPLES;
    // we calculate the pack voltage in millivolts based on the measured ADC voltage and the resistor values of the voltage divider
    uint64_t total = (uint64_t)batt->r1_ohm + batt->r2_ohm;
    // pack_mv calculated using the voltage divider formula: V_pack = V_adc * (R1 + R2) / R2
    *pack_mv = (uint32_t)((adc_mv * total + batt->r2_ohm / 2U) / batt->r2_ohm);

    return BATT_OK;
}

batt_status_t batt_read(batt_t *batt, uint32_t *pack_mv, uint16_t *soc)
{
    uint32_t mv = 0;
    // we read the pack voltage in millivolts using the batt_read_voltage_mv func
    batt_status_t st = batt_read_voltage_mv(batt, &mv);

    if (st != BATT_OK) {
        return st;
    }
    if (pack_mv != NULL) {
        *pack_mv = mv;
    }
    if (soc != NULL) {
        // we calculate the state of charge based on the measured pack voltage & the number of cells in series
        // we divide the measured pack voltage by the number of cells in series to get the average cell voltage
        *soc = batt_soc_from_cell_mv(mv / batt->s_rating);
    }

    return BATT_OK;
}

batt_status_t batt_read_soc(batt_t *batt, uint16_t *soc)
{
    if (soc == NULL) {
        return BATT_ERR_ARG;
    }

    return batt_read(batt, NULL, soc);
}
