cmake_minimum_required(VERSION 3.13)

project(radiolib-unittest)

#set(CMAKE_BUILD_TYPE Debug)

# add RadioLib sources
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../../../RadioLib" "${CMAKE_CURRENT_BINARY_DIR}/RadioLib")

# add test sources
file(GLOB_RECURSE TEST_SOURCES
  "tests/main.cpp"
  "tests/ModuleFixture.cpp"
  "tests/TestModule.cpp"
  "tests/TestCalculateTimeOnAir.cpp"
  "tests/TestPhyComplete.cpp"
  "tests/TestCrypto.cpp"
  "tests/TestReedSolomon.cpp"
  "tests/TestCRC.cpp"
  "tests/TestUtils.cpp"
  "tests/TestConvCode.cpp"
  "tests/TestBCH.cpp"
  "tests/TestPrint.cpp"
  "tests/TestMorse.cpp"
  "tests/TestPager.cpp"
  "tests/TestLoRaWANHelpers.cpp"
  "tests/TestAX25Frame.cpp"
  "tests/TestAX25Receiver.cpp"
  "tests/TestADSB.cpp"
)

# create the executable
add_executable(${PROJECT_NAME} ${TEST_SOURCES})

# include directories
target_include_directories(${PROJECT_NAME} PUBLIC include)

# link RadioLib
target_link_libraries(${PROJECT_NAME} RadioLib fmt gcov)

# set target properties and options
set_property(TARGET ${PROJECT_NAME} PROPERTY CXX_STANDARD 20)
set(BUILD_FLAGS -Wall -Wextra -fprofile-arcs -ftest-coverage -O0)
target_compile_options(${PROJECT_NAME} PRIVATE ${BUILD_FLAGS})
target_compile_options(RadioLib PRIVATE ${BUILD_FLAGS})

# enable GodMode to access the private/protected members
target_compile_definitions(RadioLib PUBLIC -DRADIOLIB_GODMODE=1)

# enable basic debug, so that rlb_hexdump() and rlb_printf() are compiled in and can be unit tested
target_compile_definitions(RadioLib PUBLIC -DRADIOLIB_DEBUG_BASIC=1)
