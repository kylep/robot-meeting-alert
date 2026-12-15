cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico2_w)
include(pico_sdk_import.cmake)

project(rma4_servotest C CXX ASM)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

pico_sdk_init()

# Power-switch load test: both servos slam end to end so the switch carries their peak current.
add_executable(rma4_servotest main.cpp)
target_compile_options(rma4_servotest PRIVATE -Wall -Wextra -O2)
target_link_libraries(rma4_servotest pico_stdlib hardware_pwm)

pico_enable_stdio_usb(rma4_servotest 1)
pico_enable_stdio_uart(rma4_servotest 0)
pico_add_extra_outputs(rma4_servotest)
