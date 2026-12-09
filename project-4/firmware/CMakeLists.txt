cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w)
include(pico_sdk_import.cmake)

project(rma4_firmware C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

# Project 3's meeting alert (shared/rma3, used as-is) plus the desk buddy screen.
# Same flash record as project 3, so the saved Wi-Fi settings and pairing carry over.
set(P3 ${ROOT}/../project-3/shared/rma3)
add_executable(rma4_firmware
  src/main.cpp
  src/buddy.cpp
  ${ROOT}/shared/rma4/ld2450.cpp
  ${ROOT}/shared/rma4/tracker.cpp
  ${P3}/auth.cpp
  ${P3}/device.cpp
  ${P3}/knob.cpp
  ${P3}/melodies.cpp
  ${P3}/schedule.cpp
  ${P3}/sequencer.cpp
  ${P3}/wifi.cpp
)
target_include_directories(rma4_firmware PRIVATE ${ROOT}/shared ${ROOT}/../project-3/shared
  ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_compile_options(rma4_firmware PRIVATE -Wall -Wextra)
target_compile_definitions(rma4_firmware PRIVATE
  PICO_STDIO_USB_STDOUT_TIMEOUT_US=20000
  CFG_TUD_CDC_RX_BUFSIZE=16384  # room for ~0.7 s of streamed speech while the loop draws the screen
  RMA_FW_VERSION="0.5.0"
  CYW43_HOST_NAME="rma"
)
target_link_libraries(rma4_firmware pico_stdlib pico_rand hardware_spi hardware_i2c hardware_uart
  hardware_pwm hardware_irq hardware_watchdog hardware_flash pico_flash pico_cyw43_arch_lwip_poll
  pico_lwip_mdns)

pico_enable_stdio_usb(rma4_firmware 1)
pico_enable_stdio_uart(rma4_firmware 0)
pico_add_extra_outputs(rma4_firmware)
