cmake_minimum_required(VERSION 3.20)
project(rma4_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)

add_library(rma4_shared STATIC ${ROOT}/shared/rma4/ld2450.cpp ${ROOT}/shared/rma4/tracker.cpp)
target_include_directories(rma4_shared PUBLIC ${ROOT}/shared)

enable_testing()

add_executable(test_ld2450 test_ld2450.cpp)
target_link_libraries(test_ld2450 rma4_shared)
add_test(NAME test_ld2450 COMMAND test_ld2450)

add_executable(test_tracker test_tracker.cpp)
target_link_libraries(test_tracker rma4_shared)
add_test(NAME test_tracker COMMAND test_tracker)

add_executable(test_pdm test_pdm.cpp)
target_include_directories(test_pdm PRIVATE ${ROOT}/shared)
add_test(NAME test_pdm COMMAND test_pdm)
