# BatteryLib: Li-Ion battery sensing driver

[![Version](https://img.shields.io/github/v/tag/Krzysiek-Mistrz/BatteryLib) ![CI](https://github.com/Krzysiek-Mistrz/BatteryLib/actions/workflows/ci.yml/badge.svg)](https://github.com/Krzysiek-Mistrz/BatteryLib/actions/workflows/ci.yml) ![License](https://img.shields.io/badge/license-Modified%20MIT-blue) ![C11](https://img.shields.io/badge/C-11-informational)

Measures the Li-Ion pack through a switchable resistor divider and reports either the
**pack voltage** or an **estimated state of charge (0–100 %)**. The same API runs on STM32
and ESP32. The core is **platform independent** (no HAL, no ESP-IDF, no RTOS), the ADC, the enable pin and
the delay come in through a `batt_port_t` (callbacks + a context pointer, same idea as MeshLib). Ready-made
ports for STM32 and ESP32 are in `ports/`, for any other MCU you fill the struct yourself.
Part of the same family as [PortaLoRa](https://github.com/Krzysiek-Mistrz/PortaLoRa), written 4 a forest fire detection hackathon project. STM32L412 was the tested target

The architecture diagram is in [docs/architecture.puml](docs/architecture.puml), start there if u want 2 read the code.

| File | What it is |
|---|---|
| `include/batt_sense.h` | Common API, `batt_t` module description, `batt_port_t` |
| `src/batt_sense.c` | Shared logic: divider scaling, averaging, enable-pin polarity, Li-Ion SoC curve |
| `ports/stm32/batt_port_stm32.[ch]` | STM32 port (any family, HAL ADC + GPIO) |
| `ports/esp32/batt_port_esp32.[ch]` | ESP32 port (ESP-IDF, adc_oneshot + calibration) |
| `tests/` | Host tests of the core against a mock port, `tests/run.sh` |
| `CMakeLists.txt` | Builds the core + the chosen port |

## Features

- pack voltage in mV or an estimated state of charge 0..100 % in Q8.8
- switchable resistor divider, enable pin w/ either polarity, no MOSFET blip on init
- averaged ADC samples, divider is always switched off again, also after an ADC error
- platform independent core, hardware comes in through `batt_port_t`

## Architecture

![architecture](docs/img/architecture.png)

Source in [docs/architecture.puml](docs/architecture.puml).

## Supported platforms and requirements

| Platform | Port | Status |
|---|---|---|
| STM32, any family | `ports/stm32`, HAL ADC + GPIO | tested on STM32L412 |
| ESP32 | `ports/esp32`, adc_oneshot + calibration | builds in ESP-IDF, not verified on hardware |
| anything else | your own `batt_port_t` | host tests run it against a mock |

Requirements: a C11 compiler, one ADC channel, a resistor divider, an optional MOSFET on a GPIO. CMake 3.16+ if u use
the provided `CMakeLists.txt`, ESP-IDF 5.x for the ESP32 port, the vendor HAL for the STM32 port.

## Installation

```bash
git submodule add https://github.com/Krzysiek-Mistrz/BatteryLib.git
```

```cmake
# STM32 or any CMake firmware
add_subdirectory(BatteryLib)
target_link_libraries(firmware PRIVATE batt_sense)

# ESP-IDF, before include($ENV{IDF_PATH}/tools/cmake/project.cmake)
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/BatteryLib")
```

Usage for both is in the STM32 and ESP32 sections below.

## The port

```c
typedef struct {
    void *ctx;                                                  /* passed to every callback */
    batt_status_t (*init)(void *ctx, bool en_idle_level);       /* optional: ADC + enable pin setup */
    void          (*write_en)(void *ctx, bool level);           /* optional: NULL = no MOSFET */
    batt_status_t (*read_mv)(void *ctx, uint32_t *adc_mv);      /* one ADC sample, mV on the pin */
    uint32_t      (*max_input_mv)(void *ctx);                   /* ADC range in mV */
    void          (*delay_ms)(void *ctx, uint32_t ms);          /* settle wait */
} batt_port_t;
```

`read_mv`, `max_input_mv` and `delay_ms` are required, `batt_init()` returns `BATT_ERR_ARG` otherwise.
`en_idle_level` in `init` is the pin level that keeps the divider off (derived from `en_polarity`), set it
before switching the pin to output so the MOSFET does not blip. The port struct must stay valid while the
module is used. A port for a new MCU = one `.c` file implementing these callbacks.

## Port selection (CMake)

`BATT_PORT` picks which ready-made port is compiled next to the core:

| `BATT_PORT` | Sources compiled |
|---|---|
| `STM32` | `batt_sense.c` + `ports/stm32/batt_port_stm32.c` |
| `ESP32` | `batt_sense.c` + `ports/esp32/batt_port_esp32.c` |
| `NONE` | `batt_sense.c` only, bring your own `batt_port_t` |
| empty (default) | auto: ESP-IDF build → `ESP32`, anything else → `STM32` |

Without CMake just add the files you need by hand, there are no platform macros anymore.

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
| `en_polarity` | `BATT_EN_ACTIVE_HIGH` or `BATT_EN_ACTIVE_LOW` |
| `port` | Hardware access, a `batt_port_t` (the enable pin & ADC input are configured in the port's ctx, see each platform below) |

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

You can also add `src/batt_sense.c` and `ports/stm32/batt_port_stm32.c` to `target_sources` by hand
(include dirs `include` and `ports/stm32`).

### 3. Use it

```c
#include "batt_sense.h"
#include "batt_port_stm32.h"
#include "adc.h"                       /* hadc1 from CubeMX */

static void rtos_delay(uint32_t ms) { osDelay(ms); }   /* optional, default is HAL_Delay() */

static batt_stm32_ctx_t batt_ctx = {
    .hadc = &hadc1, .vref_mv = 3300, .full_scale = 4095,
    .en_port = GPIOA, .en_pin = GPIO_PIN_1,            /* en_port = NULL if there is no MOSFET */
    .delay_ms = rtos_delay,
};
static batt_port_t batt_port;
static batt_t batt = {
    .r1_ohm      = 100000,
    .r2_ohm      = 100000,
    .s_rating    = 1,
    .en_polarity = BATT_EN_ACTIVE_HIGH,
    .port        = &batt_port,
};

void battery_task(void *arg)
{
    batt_stm32_port(&batt_ctx, &batt_port);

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
`vref_mv` to the real VDDA. The settle wait uses `batt_stm32_ctx_t::delay_ms` (default `HAL_Delay()`),
in FreeRTOS set it to a function calling `osDelay()` as above.

---

## ESP32-S3

### 1. Add the component -> project `CMakeLists.txt`, before `include($ENV{IDF_PATH}/...)`

```cmake
list(APPEND EXTRA_COMPONENT_DIRS "${CMAKE_CURRENT_LIST_DIR}/../BatteryLib")
```

ESP-IDF registers this folder as a component named `BatteryLib` (core + ESP32 port, `-DBATT_PORT=NONE` gives the core only). It needs `esp_adc` and `esp_driver_gpio`.

### 2. Use it

Use an **ADC1** pin. ADC2 is shared with Wi-Fi. E.g. **GPIO1** & **GPIO2**.

```c
#include "batt_sense.h"
#include "batt_port_esp32.h"
#include "esp_log.h"

static batt_esp32_ctx_t batt_ctx = {
    .adc_pin = GPIO_NUM_1,
    .en_pin  = GPIO_NUM_2,         /* GPIO_NUM_NC if there is no MOSFET */
    /* .unit = existing adc_oneshot unit handle to share, NULL = create */
};
static batt_port_t batt_port;
static batt_t batt = {
    .r1_ohm      = 100000,
    .r2_ohm      = 100000,
    .s_rating    = 1,
    .en_polarity = BATT_EN_ACTIVE_HIGH,
    .port        = &batt_port,
};

void battery_task(void *arg)
{
    batt_esp32_port(&batt_ctx, &batt_port);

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

## Tests

`tests/run.sh` builds the core with `-Wall -Wextra -Wpedantic -Werror` + ASan/UBSan and runs it against a
mock `batt_port_t` (divider math, polarity, enable sequencing, error paths). Needs only a C compiler.

```bash
tests/run.sh                                                    # ASan + UBSan, only a C compiler
cmake -S . -B build -DBATT_PORT=NONE -DBATT_BUILD_TESTS=ON      # same tests through CTest + the host demo
cmake --build build && ctest --test-dir build --output-on-failure
build/battery_demo
```

## Examples

| Folder | What it is |
|---|---|
| `examples/host/` | whole flow against a fake ADC, built & run in CI |
| STM32 and ESP32 sections above | copy-paste code 4 the ready-made ports |

## Return codes

| Code | Meaning |
|---|---|
| `BATT_OK` | Success |
| `BATT_ERR_ARG` | NULL pointer, zero R1/R2/S, an incomplete port, a non-ADC pin, or a full pack would exceed the ADC range |
| `BATT_ERR_ADC` | An ADC driver call failed |
| `BATT_ERR_GPIO` | The enable pin could not be configured |

---

## Contributing

Issues & PRs welcome, see [CONTRIBUTING.md](CONTRIBUTING.md).

## License

Built w/ ❤️ using pure C. Krzychu_Mistrz @ 2026 & See [LICENSE](LICENSE).
#BigShoutout 2 **@konpferd** 4 helping me w/ this lib!