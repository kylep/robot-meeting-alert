cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w)
include(pico_sdk_import.cmake)

project(rma4_mictest C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# Push-to-talk test: button -> beep -> 5 s of mic -> low double-beep -> recording to the laptop.
add_executable(rma4_mictest main.cpp ${CMAKE_CURRENT_SOURCE_DIR}/../../shared/rma4/ld2450.cpp)
pico_generate_pio_header(rma4_mictest ${CMAKE_CURRENT_SOURCE_DIR}/pdm_mic.pio)
target_include_directories(rma4_mictest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../../shared)
target_compile_options(rma4_mictest PRIVATE -Wall -Wextra -O2)
target_compile_definitions(rma4_mictest PRIVATE PICO_STDIO_USB_STDOUT_TIMEOUT_US=50000)
target_link_libraries(rma4_mictest pico_stdlib hardware_pio hardware_dma hardware_pwm hardware_uart)

pico_enable_stdio_usb(rma4_mictest 1)
pico_enable_stdio_uart(rma4_mictest 0)
pico_add_extra_outputs(rma4_mictest)
