# Li-Ion battery voltage / SoC sensing driver.
# Backend is chosen with -DBATT_TARGET=STM32|ESP32.
# Left empty it is detected: ESP-IDF build -> ESP32, anything else -> STM32.
# ESP-IDF : add this directory to EXTRA_COMPONENT_DIRS, it registers itself as a component
#           named like the folder, so keep it BatteryLib.
# STM32   : add_subdirectory() it and link the `batt_sense` INTERFACE library to the
#           firmware; the sources are compiled with the firmware's own include paths.

if(NOT CMAKE_BUILD_EARLY_EXPANSION)  # ESP-IDF evaluates this file once in script mode
    set(BATT_TARGET "" CACHE STRING "Battery sensing backend: STM32 or ESP32 (empty = auto)")
    set_property(CACHE BATT_TARGET PROPERTY STRINGS "" STM32 ESP32)
endif()

if(NOT BATT_TARGET)
    if(ESP_PLATFORM OR COMMAND idf_component_register)
        set(_batt_target ESP32)
    else()
        set(_batt_target STM32)
    endif()
else()
    string(TOUPPER "${BATT_TARGET}" _batt_target)
endif()

if(_batt_target STREQUAL "ESP32")
    if(NOT COMMAND idf_component_register)
        message(FATAL_ERROR "BATT_TARGET=ESP32 needs an ESP-IDF build (add the dir to EXTRA_COMPONENT_DIRS)")
    endif()

    idf_component_register(
        SRCS "src/batt_sense.c" "src/batt_sense_esp.c"
        INCLUDE_DIRS "include"
        REQUIRES esp_adc esp_driver_gpio
        PRIV_REQUIRES freertos)

    if(NOT CMAKE_BUILD_EARLY_EXPANSION)
        target_compile_definitions(${COMPONENT_LIB} PUBLIC BATT_PLATFORM_ESP32)
    endif()

elseif(_batt_target STREQUAL "STM32")
    add_library(batt_sense INTERFACE)
    target_sources(batt_sense INTERFACE
        ${CMAKE_CURRENT_LIST_DIR}/src/batt_sense.c
        ${CMAKE_CURRENT_LIST_DIR}/src/batt_sense_stm.c)
    target_include_directories(batt_sense INTERFACE ${CMAKE_CURRENT_LIST_DIR}/include)
    target_compile_definitions(batt_sense INTERFACE BATT_PLATFORM_STM32)

else()
    message(FATAL_ERROR "BATT_TARGET must be STM32 or ESP32, got '${BATT_TARGET}'")
endif()
