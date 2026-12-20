// host demo of BatteryLib: a fake ADC behind batt_port_t, shows the whole flow w/o any hardware
// build & run: cmake -S . -B build -DBATT_PORT=NONE -DBATT_BUILD_TESTS=ON && cmake --build build && build/battery_demo

#include <stdio.h>
#include "batt_sense.h"

// we pretend a 2S pack at 7.4 V behind a 100k / 100k divider, so the ADC pin sees half of it
static batt_status_t fake_read_mv(void *ctx, uint32_t *adc_mv)
{
    (void)ctx;
    *adc_mv = 3700;

    return BATT_OK;
}

static uint32_t fake_max_mv(void *ctx)
{
    (void)ctx;

    return 3300 * 2;
}

static void fake_delay_ms(void *ctx, uint32_t ms)
{
    (void)ctx;
    (void)ms;
}

int main(void)
{
    // init & write_en are optional, we have no enable pin here
    const batt_port_t port = {
        .read_mv = fake_read_mv,
        .max_input_mv = fake_max_mv,
        .delay_ms = fake_delay_ms,
    };
    batt_t batt = {
        .r1_ohm = 100000,
        .r2_ohm = 100000,
        .s_rating = 2,
        .en_polarity = BATT_EN_ACTIVE_HIGH,
        .port = &port,
    };
    uint32_t pack_mv;
    uint16_t soc;

    if (batt_init(&batt) != BATT_OK) {
        printf("init failed\n");

        return 1;
    }
    if (batt_read(&batt, &pack_mv, &soc) != BATT_OK) {
        printf("read failed\n");

        return 1;
    }

    printf("pack: %u mV, soc: %.1f %%\n", (unsigned)pack_mv, BATT_SOC_TO_FLOAT(soc));

    return 0;
}
