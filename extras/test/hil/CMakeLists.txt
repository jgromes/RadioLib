cmake_minimum_required(VERSION 3.18)

project(radiolib-hil LANGUAGES CXX)

# Build RadioLib and the hardware runner in an isolated coverage-enabled tree.
add_subdirectory(
  "${CMAKE_CURRENT_SOURCE_DIR}/../../.."
  "${CMAKE_CURRENT_BINARY_DIR}/RadioLib"
)

add_executable(radiolib-hil-runner src/hil_runner.cpp)

target_link_libraries(radiolib-hil-runner RadioLib lgpio gcov)
target_include_directories(radiolib-hil-runner PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/../../../src")
set_property(TARGET radiolib-hil-runner PROPERTY CXX_STANDARD 20)

set(HIL_COVERAGE_FLAGS -fprofile-arcs -ftest-coverage -O0)
target_compile_options(RadioLib PRIVATE ${HIL_COVERAGE_FLAGS})
target_compile_options(radiolib-hil-runner PRIVATE -Wall -Wextra -Wpedantic ${HIL_COVERAGE_FLAGS})
target_link_options(radiolib-hil-runner PRIVATE -fprofile-arcs -ftest-coverage)
