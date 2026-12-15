# BatteryLib: Li-Ion battery sensing driver

Measures the Li-Ion pack through a switchable resistor divider and reports either the
**pack voltage** or an **estimated state of charge (0–100 %)**. The same API runs on STM32
and ESP32; the backend is picked at build time.
Part of the same family as [PortaLoRa](https://github.com/Krzysiek-Mistrz/PortaLoRa), written 4 a forest fire detection hackathon project. STM32L412 was the tested target

Diagrams r in [docs/architecture.puml](docs/architecture.puml), start there if u want 2 read the code.

| File | What it is |
|---|---|
| `include/batt_sense.h` | Common API, `batt_t` module description, backend selection |
| `src/batt_sense.c` | Shared logic: divider scaling, averaging, enable-pin polarity, Li-Ion SoC curve |
| `src/batt_sense_stm.c` | STM32 backend |
| `src/batt_sense_esp.c` | ESP32-S3 backend |
| `CMakeLists.txt` | Builds the right pair of sources and defines the backend macro |

## Hardware

```
PACK+ ──[MOSFET]──┬── R1 ──┬── R2 ──┬── GND
           ▲               │
      enable pin        ADC pin   (optional 10 nF from ADC pin to GND)
```

The MOSFET connects the divider only while measuring, so it does not slowly drain the cells.
Switch the **high side**, as drawn. If the MOSFET sits under R2 instead, the ADC pin is pulled
up to the full pack voltage through R1 while it is off. A 3.3 V GPIO cannot fully turn off a
P-MOSFET whose source is at the pack voltage, so drive the gate through a small NPN or
N-MOSFET. That stage usually makes the enable pin **active high**.

The `batt_t` structure describes the module:

| Field | Meaning |
|---|---|
| `r1_ohm` | Divider top resistor (pack side) |
| `r2_ohm` | Divider bottom resistor (GND side) |
| `s_rating` | Number of Li-Ion cells in series -> 1 = 1S, 2 = 2S, ..., which sets the expected voltage |
| `en_pin` | Pin driving the MOSFET. Set it to `NULL` port stm32 or `GPIO_NUM_NC` 4 esp if there is none |
| `en_polarity` | `BATT_EN_ACTIVE_HIGH` or `BATT_EN_ACTIVE_LOW` |
| `adc` | Platform ADC input (see each target below) |

`batt_init()` rejects a configuration where a full pack would put more than the
ADC range on the ADC pin. That range is VREF (usually 3.3 V) on STM32 and 3.1 V on the
ESP32-S3.

| Pack | Example divider | ADC pin at 4.2 V/cell |
|---|---|---|
| 1S | R1 = 100 k, R2 = 100 k | 2.10 V |
| 2S | R1 = 220 k, R2 = 100 k | 2.63 V |
| 3S | R1 = 330 k, R2 = 100 k | 2.93 V |

Large resistors keep the leakage low but make the ADC input high-impedance. A 10 nF capacitor
from the ADC pin to GND helps, and so does a long ADC sampling time on STM32. With a larger
capacitor, raise `BATT_SETTLE_MS` to at least 5 × (R1 ∥ R2) × C.

## Reading options

| Function | Result |
|---|---|
| `batt_read_voltage_mv(&batt, &mv)` | Pack voltage in mV, all cells in series, scaled by (R1 + R2) / R2 |
| `batt_read_soc(&batt, &soc)` | State of charge, `uint16_t` Q8.8 percent |
| `batt_read(&batt, &mv, &soc)` | Both 4m one measurement, either pointer may be `NULL` |
| `batt_soc_from_cell_mv(cell_mv)` | Pure conversion, cell voltage to Q8.8 SoC |

### State-of-charge format

The SoC is an unsigned **Q8.8 fixed-point percent**: `value / 256 = %`.

| % | Q8.8 | Hex |
|---|---|---|
| 0 | 0 | `0x0000` |
| 50 | 12800 | `0x3200` |
| 100 | 25600 | `0x6400` |

The header provides helpers: `BATT_SOC_TO_PCT(q)` gives whole percent, `BATT_SOC_TO_FLOAT(q)`
gives a float, and `BATT_SOC_ONE_PCT` and `BATT_SOC_FULL` are constants.

### Li-Ion model

The SoC is estimated from the average cell voltage pack mV / `s_rating` using a typical
Li-Ion open-circuit voltage curve, interpolated between points every 5 %:

| SoC | 0 | 10 | 20 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| mV/cell | 3000 | 3610 | 3730 | 3770 | 3800 | 3840 | 3870 | 3950 | 4020 | 4110 | 4200 |

Constants: full 4.20 V, nominal 3.70 V, empty cut-off 3.00 V per cell. The curve holds for
a cell **at rest or under light load**. While the device transmits, or while the solar charger is
pushing current in, the voltage reads high or low, so measure when the radio is idle.

## Build-time tuning

| Macro | Default | Meaning |
|---|---|---|
| `BATT_SETTLE_MS` | 10 | Wait after switching the divider on |
| `BATT_ADC_SAMPLES` | 8 | Samples averaged per measurement |

---

## STM32 

### 1. CubeMX setup

1. Enable an ADC channel on a free analog pin
   - Scan conversion off, continuous off, software trigger, 12-bit, one regular conversion.
   - Use a long sampling time for a high-resistance divider (for example 247.5 cycles on L4).
2. Set the enable pin as **GPIO_Output** on any free pin.
   Set its initial level to the *inactive* level.
3. Generate code. After `MX_ADC1_Init()`, run the family's calibration once, for example on L4:
   ```c
   HAL_ADCEx_Calibration_Start(&hadc1, ADC_SINGLE_ENDED);
   ```

The driver only calls `HAL_ADC_Start` / `PollForConversion` / `GetValue` / `Stop` and
`HAL_GPIO_WritePin`, so it works on any STM32 family. Don't share the ADC with other channels
unless you reconfigure it between reads.

### 2. Add 2 build

```cmake
add_subdirectory(../BatteryLib ${CMAKE_BINARY_DIR}/battery)
target_link_libraries(${CMAKE_PROJECT_NAME} batt_sense)
```

You can also add `batt_sense.c` and `batt_sense_stm.c` to `target_sources` by hand and define
`BATT_PLATFORM_STM32`.

### 3. Use it

```c
#include "batt_sense.h"
#include "adc.h"                       /* hadc1 from CubeMX */

static batt_t batt = {
    .r1_ohm      = 100000,
    .r2_ohm      = 100000,
    .s_rating    = 1,
    .en_pin      = { .port = GPIOA, .pin = GPIO_PIN_1 },
    .en_polarity = BATT_EN_ACTIVE_HIGH,
    .adc         = { .hadc = &hadc1, .vref_mv = 3300, .full_scale = 4095 },
};

void battery_task(void *arg)
{
    if (batt_init(&batt) != BATT_OK) {
        /* bad config: check R1/R2/S against the ADC range */
    }

    for (;;) {
        uint32_t mv;
        uint16_t soc;
        
        if (batt_read(&batt, &mv, &soc) == BATT_OK) {
            /* mv = pack voltage, BATT_SOC_TO_PCT(soc) = % */
        }

        osDelay(60000);
    }
}
```

`vref_mv` and `full_scale` default to 3300 and 4095 when left at 0. For accurate results, set
`vref_mv` to the real VDDA. The settle wait uses the `__weak` function `batt_stm32_delay_ms()`
(default `HAL_Delay()`). In FreeRTOS, override it:

```c
void batt_stm32_delay_ms(uint32_t ms) { osDelay(ms); }
```

---

## ESP32-S3

### 1. Add the component -> project `CMakeLists.txt`, before `include($ENV{IDF_PATH}/...)`

```cmake
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../BatteryLib")
```

ESP-IDF registers this folder as a component named `BatteryLib`. It needs `esp_adc` and `esp_driver_gpio`.

### 2. Use it

Use an **ADC1** pin. ADC2 is shared with Wi-Fi. E.g. **GPIO1** & **GPIO2**.

```c
#include "batt_sense.h"
#include "esp_log.h"

static batt_t batt = {
    .r1_ohm      = 100000,
    .r2_ohm      = 100000,
    .s_rating    = 1,
    .en_pin      = GPIO_NUM_2,
    .en_polarity = BATT_EN_ACTIVE_HIGH,
    .adc         = { .pin = GPIO_NUM_1 },
};

void battery_task(void *arg)
{
    if (batt_init(&batt) != BATT_OK) {
        ESP_LOGE("batt", "bad config: check R1/R2/S and the ADC pin");
        vTaskDelete(NULL);
    }

    for (;;) {
        uint32_t mv;
        uint16_t soc;

        if (batt_read(&batt, &mv, &soc) == BATT_OK) {
            ESP_LOGI("batt", "%lu mV, %.1f %%", (unsigned long)mv, BATT_SOC_TO_FLOAT(soc));
        }
        
        vTaskDelay(pdMS_TO_TICKS(60000));
    }
}
```

---

## Return codes

| Code | Meaning |
|---|---|
| `BATT_OK` | Success |
| `BATT_ERR_ARG` | NULL pointer, zero R1/R2/S, a non-ADC pin, or a full pack would exceed the ADC range |
| `BATT_ERR_ADC` | An ADC driver call failed |
| `BATT_ERR_GPIO` | The enable pin could not be configured |

---

## License

Built w/ ❤️ using pure C. Krzychu_Mistrz @ 2026 & See [LICENSE](LICENSE).
#BigShoutout 2 **@konpferd** 4 helping me w/ this lib!