cmake_minimum_required(VERSION 3.31)
project(gd32_board_bringup LANGUAGES C ASM)
find_package(Nexus 0.3.0 EXACT CONFIG REQUIRED)

set(GD32_BACKEND
    "baremetal"
    CACHE STRING
    "Execution backend for the diagnostic"
)
set(GD32_DEMO "bringup" CACHE STRING "Board diagnostic to build")
set_property(CACHE GD32_DEMO PROPERTY STRINGS bringup eeprom-read rgb-bars)
set(GD32_BOARD "" CACHE STRING "Exact GD32 board running this diagnostic")
if(GD32_BOARD STREQUAL "gd32f403z_eval")
    set(_assembly "gd32f403z_eval/assemblies/user-led.toml")
elseif(GD32_BOARD STREQUAL "gd32f470_liangshan")
    set(_assembly "gd32f470_liangshan/assemblies/led-console.toml")
    set(_console_sources
        ../../apps/platform_reference/finite_uart.c
        ../../apps/platform_reference/rx_policy.c
    )
else()
    message(
        FATAL_ERROR
        "Select gd32f403z_eval or gd32f470_liangshan in GD32_BOARD"
    )
endif()
if(GD32_BACKEND STREQUAL "freertos")
    set(_assembly "${GD32_BOARD}/assemblies/freertos-led.toml")
    set(_entry freertos_led.c)
    unset(_console_sources)
elseif(GD32_BACKEND STREQUAL "baremetal")
    set(_entry main.c)
else()
    message(FATAL_ERROR "Select baremetal or freertos in GD32_BACKEND")
endif()
if(GD32_DEMO STREQUAL "eeprom-read")
    if(
        NOT GD32_BOARD STREQUAL "gd32f403z_eval"
        OR NOT GD32_BACKEND STREQUAL "baremetal"
    )
        message(
            FATAL_ERROR
            "eeprom-read requires gd32f403z_eval with the baremetal backend"
        )
    endif()
    set(_assembly "${GD32_BOARD}/assemblies/eeprom-read.toml")
    set(_entry ../storage/at24c02/eeprom_read.c)
    set(_libraries LIBRARIES Nexus::AT24C02)
elseif(GD32_DEMO STREQUAL "rgb-bars")
    if(
        NOT GD32_BOARD STREQUAL "gd32f470_liangshan"
        OR NOT GD32_BACKEND STREQUAL "baremetal"
    )
        message(
            FATAL_ERROR
            "rgb-bars requires gd32f470_liangshan with the baremetal backend"
        )
    endif()
    set(_assembly "${GD32_BOARD}/assemblies/rgb-panel.toml")
    set(_entry rgb_bars.c)
    unset(_console_sources)
elseif(NOT GD32_DEMO STREQUAL "bringup")
    message(FATAL_ERROR "Select bringup, eeprom-read or rgb-bars in GD32_DEMO")
endif()
nexus_add_platform(ASSEMBLY "${Nexus_SOURCE_DIR}/boards/${_assembly}")
nexus_add_firmware(gd32_board_bringup SOURCES ${_entry} ${_console_sources} ${_libraries})
if(_console_sources)
    target_include_directories(
        gd32_board_bringup
        PRIVATE ../../apps/platform_reference
    )
endif()
