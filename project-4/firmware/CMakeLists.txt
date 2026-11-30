cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w)
include(pico_sdk_import.cmake)

project(rma4_firmware C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Bring-up firmware: screen, touch and radar check with live eyes and radar dots.
# No Wi-Fi; it never writes flash, so project 3's saved Wi-Fi settings survive.
add_executable(rma4_firmware
  src/main.cpp
  ${ROOT}/shared/rma4/ld2450.cpp
)
target_include_directories(rma4_firmware PRIVATE ${ROOT}/shared ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(rma4_firmware PRIVATE -Wall -Wextra)
target_compile_definitions(rma4_firmware PRIVATE
  PICO_STDIO_USB_STDOUT_TIMEOUT_US=20000
  RMA_FW_VERSION="4.0.0-bringup"
)
target_link_libraries(rma4_firmware pico_stdlib pico_rand hardware_spi hardware_i2c hardware_uart
  hardware_pwm hardware_irq)

pico_enable_stdio_usb(rma4_firmware 1)
pico_enable_stdio_uart(rma4_firmware 0)
pico_add_extra_outputs(rma4_firmware)
