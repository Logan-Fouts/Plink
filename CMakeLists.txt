cmake_minimum_required(VERSION 3.13)

# Needs the PICO_SDK_PATH environment variable (see README).
include(pico_sdk_import.cmake)

project(plink C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

pico_sdk_init()

set(PLINK_SOURCES
    src/main.c
    src/usb/usb_descriptors.c
    src/usb/bootloader.c
    src/midi/midi_out.c
    src/midi/jingle.c
    src/midi/looper.c
    src/midi/ghost.c
    src/midi/player.c
    src/debug/debug.c
    src/debug/board_test.c
    src/input/button.c
    src/input/keys.c
    src/input/mux.c
    src/input/controls.c
    src/input/encoder.c
    src/input/push_button.c
    src/leds/leds.c
    src/hal/rp2040/input_hw_rp2040.c
    src/hal/rp2040/leds_hw_rp2040.c
    src/hal/rp2040/mux_hw_rp2040.c
    src/hal/rp2040/utils_hw_rp2040.c
)

add_executable(plink ${PLINK_SOURCES})

# Warnings for this project's sources only. The Pico SDK's own sources are
# compiled into the same target and are left at the SDK's settings.
set_source_files_properties(${PLINK_SOURCES} PROPERTIES COMPILE_OPTIONS "-Wall;-Wextra;-Wundef")

pico_generate_pio_header(plink ${CMAKE_CURRENT_LIST_DIR}/src/leds/ws2812.pio)

target_include_directories(plink PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/src/usb
)

target_link_libraries(plink
    pico_stdlib
    tinyusb_device
    hardware_adc
    hardware_pio
    pico_multicore
)

# GP0/GP1 are used as mux select lines (S0/S1), so keep the UART off them.
pico_enable_stdio_uart(plink 0)

pico_add_extra_outputs(plink)
