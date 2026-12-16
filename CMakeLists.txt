# Li-Ion battery voltage / SoC sensing driver.
#
# The core (src/batt_sense.c) is platform independent, hardware comes in through a batt_port_t.
# Ready-made ports live in ports/, pick one with -DBATT_PORT=STM32|ESP32|NONE:
#   STM32 : ports/stm32, HAL ADC + GPIO
#   ESP32 : ports/esp32, adc_oneshot + calibration (ESP-IDF)
#   NONE  : core only, bring your own batt_port_t (any MCU, host tests ...)
# Left empty it is detected: ESP-IDF build -> ESP32, anything else -> STM32.
#
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component
#           named like the folder, so keep it BatteryLib.
# others  : add_subdirectory() it and link the `batt_sense` INTERFACE library to the
#           firmware; the sources are compiled with the firmware's own include paths.

if(NOT CMAKE_BUILD_EARLY_EXPANSION)  # ESP-IDF evaluates this file once in script mode
    set(BATT_PORT "" CACHE STRING "Battery sensing port: STM32, ESP32 or NONE (empty = auto)")
    set_property(CACHE BATT_PORT PROPERTY STRINGS "" STM32 ESP32 NONE)
endif()

if(NOT BATT_PORT)
    if(ESP_PLATFORM OR COMMAND idf_component_register)
        set(_batt_port ESP32)
    else()
        set(_batt_port STM32)
    endif()
else()
    string(TOUPPER "${BATT_PORT}" _batt_port)
endif()

if(COMMAND idf_component_register)
    if(_batt_port STREQUAL "ESP32")
        idf_component_register(
            SRCS "src/batt_sense.c" "ports/esp32/batt_port_esp32.c"
            INCLUDE_DIRS "include" "ports/esp32"
            REQUIRES esp_adc esp_driver_gpio
            PRIV_REQUIRES freertos)
    elseif(_batt_port STREQUAL "NONE")
        idf_component_register(SRCS "src/batt_sense.c" INCLUDE_DIRS "include")
    else()
        message(FATAL_ERROR "BATT_PORT=${_batt_port} is not usable in an ESP-IDF build (ESP32 or NONE)")
    endif()

elseif(_batt_port STREQUAL "STM32" OR _batt_port STREQUAL "NONE")
    add_library(batt_sense INTERFACE)
    target_sources(batt_sense INTERFACE ${CMAKE_CURRENT_LIST_DIR}/src/batt_sense.c)
    target_include_directories(batt_sense INTERFACE ${CMAKE_CURRENT_LIST_DIR}/include)
    if(_batt_port STREQUAL "STM32")
        target_sources(batt_sense INTERFACE ${CMAKE_CURRENT_LIST_DIR}/ports/stm32/batt_port_stm32.c)
        target_include_directories(batt_sense INTERFACE ${CMAKE_CURRENT_LIST_DIR}/ports/stm32)
    endif()

else()
    message(FATAL_ERROR "BATT_PORT must be STM32, ESP32 or NONE, got '${BATT_PORT}'")
endif()
