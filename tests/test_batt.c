// host tests of the battery core: a mock port instead of a real ADC, no hardware needed
// build & run: tests/run.sh

#include <stdio.h>
#include <string.h>
#include "batt_sense.h"

#define CHECK(cond) do { if (!(cond)) { printf("  FAIL line %d: %s\n", __LINE__, #cond); failures++; } } while (0)

static int failures;

typedef struct {
    uint32_t adc_mv;        // what the "ADC" returns
    uint32_t max_mv;
    int fail_after;         // read_mv fails from this sample on, -1 = never
    int reads, inits, delays, settle_ms;
    int en_log[8]; int en_count;   // every level written to the enable pin
    bool en_level;
    bool idle_level_seen;
    bool init_fails;
} mock_t;

static batt_status_t m_init(void *c, bool idle) { mock_t *m = c; m->inits++; m->idle_level_seen = idle; return m->init_fails ? BATT_ERR_GPIO : BATT_OK; }
static void m_en(void *c, bool level) { mock_t *m = c; if (m->en_count < 8) m->en_log[m->en_count++] = level; m->en_level = level; }
static batt_status_t m_read(void *c, uint32_t *mv)
{
    mock_t *m = c;
    if (m->fail_after >= 0 && m->reads >= m->fail_after) return BATT_ERR_ADC;
    m->reads++; *mv = m->adc_mv; return BATT_OK;
}
static uint32_t m_max(void *c) { return ((mock_t *)c)->max_mv; }
static void m_delay(void *c, uint32_t ms) { mock_t *m = c; m->delays++; m->settle_ms += (int)ms; }

static void mock_init(mock_t *m, batt_port_t *p)
{
    memset(m, 0, sizeof(*m));
    m->max_mv = 4500; m->fail_after = -1;
    p->ctx = m; p->init = m_init; p->write_en = m_en; p->read_mv = m_read; p->max_input_mv = m_max; p->delay_ms = m_delay;
}

static void test_soc_curve(void)
{
    printf("soc curve\n");
    CHECK(batt_soc_from_cell_mv(0) == 0);
    CHECK(batt_soc_from_cell_mv(3000) == 0);
    CHECK(batt_soc_from_cell_mv(4200) == BATT_SOC_FULL);
    CHECK(batt_soc_from_cell_mv(5000) == BATT_SOC_FULL);
    CHECK(BATT_SOC_TO_PCT(batt_soc_from_cell_mv(3750)) == 25); // table point 5 = 25 %
    CHECK(BATT_SOC_TO_PCT(batt_soc_from_cell_mv(3820)) == 45);
    // monotonic
    uint16_t prev = 0;
    for (uint32_t mv = 3000; mv <= 4200; mv += 7) {
        uint16_t soc = batt_soc_from_cell_mv(mv);
        CHECK(soc >= prev);
        prev = soc;
    }
}

static void test_voltage(void)
{
    printf("voltage & enable pin\n");
    mock_t m; batt_port_t port; mock_init(&m, &port);
    // 2S pack, R1 = 100k, R2 = 100k -> adc sees half of the pack
    batt_t b = { .r1_ohm = 100000, .r2_ohm = 100000, .s_rating = 2, .en_polarity = BATT_EN_ACTIVE_HIGH, .port = &port };

    CHECK(batt_init(&b) == BATT_OK);
    CHECK(m.inits == 1 && m.idle_level_seen == false);     // active high -> idle low
    CHECK(m.en_count == 1 && m.en_log[0] == 0);            // divider forced off

    m.adc_mv = 1850; // pack 3700 mV
    uint32_t pack = 0; uint16_t soc = 0;
    CHECK(batt_read(&b, &pack, &soc) == BATT_OK);
    CHECK(pack == 3700);
    CHECK(BATT_SOC_TO_PCT(soc) == BATT_SOC_TO_PCT(batt_soc_from_cell_mv(1850)));
    CHECK(m.reads == (int)BATT_ADC_SAMPLES);
    CHECK(m.settle_ms == (int)BATT_SETTLE_MS);
    CHECK(m.en_count == 3 && m.en_log[1] == 1 && m.en_log[2] == 0); // on, then off
    CHECK(m.en_level == false);

    CHECK(batt_read_soc(&b, &soc) == BATT_OK);
    CHECK(batt_read_voltage_mv(&b, &pack) == BATT_OK);
    CHECK(batt_read_voltage_mv(&b, NULL) == BATT_ERR_ARG);
    CHECK(batt_read_soc(&b, NULL) == BATT_ERR_ARG);
}

static void test_polarity(void)
{
    printf("polarity\n");
    mock_t m; batt_port_t port; mock_init(&m, &port);
    batt_t b = { .r1_ohm = 100000, .r2_ohm = 100000, .s_rating = 2, .en_polarity = BATT_EN_ACTIVE_LOW, .port = &port };
    CHECK(batt_init(&b) == BATT_OK);
    CHECK(m.idle_level_seen == true);
    CHECK(m.en_log[0] == 1);              // off = high for a P-MOSFET
    uint32_t pack;
    m.adc_mv = 1000;
    CHECK(batt_read_voltage_mv(&b, &pack) == BATT_OK);
    CHECK(m.en_log[1] == 0 && m.en_log[2] == 1);
}

static void test_errors(void)
{
    printf("errors\n");
    mock_t m; batt_port_t port; mock_init(&m, &port);
    batt_t b = { .r1_ohm = 100000, .r2_ohm = 100000, .s_rating = 2, .en_polarity = BATT_EN_ACTIVE_HIGH, .port = &port };
    uint32_t pack = 0;

    CHECK(batt_init(NULL) == BATT_ERR_ARG);
    batt_t z = b; z.r1_ohm = 0; CHECK(batt_init(&z) == BATT_ERR_ARG);
    z = b; z.r2_ohm = 0; CHECK(batt_init(&z) == BATT_ERR_ARG);
    z = b; z.s_rating = 0; CHECK(batt_init(&z) == BATT_ERR_ARG);
    z = b; z.port = NULL; CHECK(batt_init(&z) == BATT_ERR_ARG);
    CHECK(batt_read_voltage_mv(&z, &pack) == BATT_ERR_ARG);

    batt_port_t bad = port; bad.read_mv = NULL;
    z = b; z.port = &bad; CHECK(batt_init(&z) == BATT_ERR_ARG);
    bad = port; bad.delay_ms = NULL; z.port = &bad; CHECK(batt_init(&z) == BATT_ERR_ARG);
    bad = port; bad.max_input_mv = NULL; z.port = &bad; CHECK(batt_init(&z) == BATT_ERR_ARG);

    // a full 4S pack through 100k/100k puts 8.4 V on the pin, far above 3.1 V
    z = b; z.s_rating = 4; CHECK(batt_init(&z) == BATT_ERR_ARG);
    // R1 big enough, 4S full = 16800 mV, 3100 / 16800 -> R2 / (R1 + R2) <= 0.184
    z = b; z.s_rating = 4; z.r1_ohm = 330000; z.r2_ohm = 68000; CHECK(batt_init(&z) == BATT_OK);

    m.init_fails = true; CHECK(batt_init(&b) == BATT_ERR_GPIO); m.init_fails = false;

    // optional callbacks: no init, no MOSFET
    batt_port_t minimal = port; minimal.init = NULL; minimal.write_en = NULL;
    z = b; z.port = &minimal;
    CHECK(batt_init(&z) == BATT_OK);
    m.adc_mv = 1000; CHECK(batt_read_voltage_mv(&z, &pack) == BATT_OK && pack == 2000);

    // an ADC failure mid-measurement must still switch the divider off
    CHECK(batt_init(&b) == BATT_OK);
    m.en_count = 0; m.reads = 0; m.fail_after = 3;
    CHECK(batt_read_voltage_mv(&b, &pack) == BATT_ERR_ADC);
    CHECK(m.en_level == false && m.en_count == 2);
}

int main(void)
{
    test_soc_curve();
    test_voltage();
    test_polarity();
    test_errors();

    if (failures) { printf("%d FAILED\n", failures); return 1; }
    printf("all ok\n");
    return 0;
}
