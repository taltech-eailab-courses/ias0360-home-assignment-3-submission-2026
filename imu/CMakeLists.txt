# Based on HA2 working CMakeLists.txt, adapted for two applications

if(WIN32)
    set(USERHOME $ENV{USERPROFILE})
else()
    set(USERHOME $ENV{HOME})
endif()
set(sdkVersion 2.2.0)
set(toolchainVersion 14_2_Rel1)
set(picotoolVersion 2.2.0)
set(picoVscode ${USERHOME}/.pico-sdk/cmake/pico-vscode.cmake)
if (EXISTS ${picoVscode})
    include(${picoVscode})
endif()

set(PICO_BOARD pico_w)

cmake_minimum_required(VERSION 3.12)
include(pico_sdk_import.cmake)
project(ha3_imu_air_writing C CXX ASM)
set(PICO_CYW43_ARCH lwip_sys_freertos CACHE STRING "" FORCE)

pico_sdk_init()

# Air-writing server and Wi-Fi settings, passed on the cmake configure command line:
#   cmake -S . -B build -DPICO_BOARD=pico_w -DAW_SERVER_HOST=<VM IP> -DAW_WIFI_SSID=<name> -DAW_WIFI_PASSWORD=<password>
set(AW_SERVER_HOST "" CACHE STRING "IP address of the machine running the air-writing server")
set(AW_SERVER_PORT 5001 CACHE STRING "Port of the air-writing server on that machine")
set(AW_WIFI_SSID "" CACHE STRING "Wi-Fi network name")
set(AW_WIFI_PASSWORD "" CACHE STRING "Wi-Fi password")
set(AW_LPF_CUTOFF_HZ 50 CACHE STRING "Low-pass cutoff (Hz) for trajectory estimation")
# Optional at configure time: sub-application 1 and the tests build without them.
if("${AW_SERVER_HOST}" STREQUAL "" OR "${AW_WIFI_SSID}" STREQUAL "")
    message(WARNING "AW_SERVER_HOST / AW_WIFI_SSID are not set; application2 will use the defaults in lib/http_client/request.hpp and cannot connect to Wi-Fi")
endif()

# Add subdirectories for libraries (same as HA2)
add_subdirectory(lib/config)
add_subdirectory(lib/model)
add_subdirectory(lib/imu)
add_subdirectory(lib/pico-tflmicro)
add_subdirectory(lib/http_client)
add_subdirectory(lib/font)
add_subdirectory(lib/lcd)

# SD card for application 2: FatFs + SDIO driver and the SD wrapper (copied from the example layout)
add_subdirectory(lib/sd_card_driver)
add_library(sd_card_wrapper STATIC
    src/sd_card_wrapper.cpp
    config/hw_config.c
)
target_include_directories(sd_card_wrapper PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_SOURCE_DIR}/lib/sd_card_driver)
target_link_libraries(sd_card_wrapper PUBLIC pico_stdlib sd_custom_driver)

# Preprocessing used by application1 and the tests
add_library(data_preprocessor STATIC src/data_preprocessor.cpp)
target_include_directories(data_preprocessor PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(data_preprocessor PUBLIC pico_stdlib)

add_library(position_estimator STATIC src/position_estimator.cpp)
target_include_directories(position_estimator PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

include_directories(./lib/config)
include_directories(./lib/model)
include_directories(./lib/imu)
include_directories(./lib/pico-tflmicro)
include_directories(./src)
include_directories(./config)

# APPLICATION 1: Gesture Recognition with Context Switching
add_executable(application1 application1.cpp)

pico_generate_pio_header(application1 ${CMAKE_CURRENT_SOURCE_DIR}/src/ws2812.pio)

set_target_properties(application1
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)

target_link_libraries(application1
    config
    model
    icm20948
    data_preprocessor
    pico_stdlib
    pico_multicore
    hardware_pio
    hardware_gpio
    hardware_adc
    pico-tflmicro
)

target_include_directories(application1 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/config
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/model
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/imu
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/pico-tflmicro
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

# APPLICATION 2: Air-Writing with Wi-Fi and HTTP to the air-writing server
add_executable(application2 application2.cpp)

pico_generate_pio_header(application2 ${CMAKE_CURRENT_SOURCE_DIR}/src/ws2812.pio)

set_target_properties(application2
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)

target_link_libraries(application2
    config
    icm20948
    position_estimator
    http_client
    lcd
    sd_card_wrapper
    pico_stdlib
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_http
    pico_lwip_mbedtls
    pico_mbedtls
    pico_lwip_sntp
    hardware_pio
    hardware_gpio
    hardware_spi
    hardware_adc
    hardware_i2c
)

target_include_directories(application2 PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/config
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/imu
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/http_client
    ${CMAKE_CURRENT_SOURCE_DIR}/lib/font
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

foreach(var AW_SERVER_HOST AW_WIFI_SSID AW_WIFI_PASSWORD)
    if(NOT "${${var}}" STREQUAL "")
        target_compile_definitions(application2 PRIVATE ${var}="${${var}}")
    endif()
endforeach()
if(NOT "${AW_SERVER_PORT}" STREQUAL "")
    target_compile_definitions(application2 PRIVATE AW_SERVER_PORT=${AW_SERVER_PORT})
endif()
if(NOT "${AW_LPF_CUTOFF_HZ}" STREQUAL "")
    target_compile_definitions(application2 PRIVATE AW_LPF_CUTOFF_HZ=${AW_LPF_CUTOFF_HZ})
endif()

# Each app is linked for its own flash region (app1 @ 0x10000000, app2 @ 0x10140000)
pico_set_linker_script(application1 ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/application1_memmap.ld)
pico_set_linker_script(application2 ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/application2_memmap.ld)

# USB serial output (without this the Pico never enumerates as a serial port)
pico_enable_stdio_usb(application1 1)
pico_enable_stdio_uart(application1 0)
pico_enable_stdio_usb(application2 1)
pico_enable_stdio_uart(application2 0)

set_property(TARGET application1 APPEND_STRING PROPERTY LINK_FLAGS "-Wl,--print-memory-usage")
set_property(TARGET application2 APPEND_STRING PROPERTY LINK_FLAGS "-Wl,--print-memory-usage")

# Generate UF2 and BIN files for flashing
pico_add_extra_outputs(application1)
pico_add_extra_outputs(application2)

# TEST APPLICATIONS (same targets as example/imu): arena size, preprocessing and inference checks
set(AW_TEST_COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib")

add_executable(tensor_arena_test test/arena_size_test.cpp)
add_executable(local_inference_test test/local_inference_test.cpp)
add_executable(local_inference_raw_test test/local_inference_raw_test.cpp)
add_executable(gesture_recognition_test test/gesture_recognition_test.cpp)
add_executable(letter_recognition_test test/letter_recognition_test.cpp)

foreach(t tensor_arena_test local_inference_test local_inference_raw_test gesture_recognition_test letter_recognition_test)
    set_target_properties(${t} PROPERTIES COMPILE_FLAGS "${AW_TEST_COMPILE_FLAGS}")
    target_include_directories(${t} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/src)
    set_property(TARGET ${t} APPEND_STRING PROPERTY LINK_FLAGS "-Wl,--print-memory-usage")
    pico_enable_stdio_usb(${t} 1)
    pico_enable_stdio_uart(${t} 0)
    pico_add_extra_outputs(${t})
endforeach()

target_link_libraries(tensor_arena_test config model pico_stdlib pico_multicore hardware_adc pico-tflmicro)

target_link_libraries(local_inference_test config model pico_stdlib pico_multicore hardware_adc data_preprocessor
    pico_cyw43_arch_lwip_threadsafe_background pico_lwip_http pico_lwip_mbedtls pico_mbedtls pico_lwip_sntp)
target_link_libraries(local_inference_raw_test config model pico_stdlib pico_multicore hardware_adc data_preprocessor
    pico_cyw43_arch_lwip_threadsafe_background pico_lwip_http pico_lwip_mbedtls pico_mbedtls pico_lwip_sntp)

target_link_libraries(gesture_recognition_test lcd font config model pico_stdlib hardware_pio hardware_i2c
    pico_util icm20948 data_preprocessor pico-tflmicro pico_multicore hardware_adc
    pico_cyw43_arch_lwip_threadsafe_background pico_lwip_mbedtls pico_mbedtls)
pico_generate_pio_header(gesture_recognition_test ${CMAKE_CURRENT_SOURCE_DIR}/src/ws2812.pio)

target_link_libraries(letter_recognition_test lcd font config http_client position_estimator icm20948
    hardware_i2c pico_util pico_stdlib pico_multicore hardware_adc sd_card_wrapper
    pico_cyw43_arch_lwip_threadsafe_background pico_lwip_http pico_lwip_mbedtls pico_mbedtls pico_lwip_sntp)
foreach(var AW_SERVER_HOST AW_WIFI_SSID AW_WIFI_PASSWORD)
    if(NOT "${${var}}" STREQUAL "")
        target_compile_definitions(letter_recognition_test PRIVATE ${var}="${${var}}")
    endif()
endforeach()
if(NOT "${AW_SERVER_PORT}" STREQUAL "")
    target_compile_definitions(letter_recognition_test PRIVATE AW_SERVER_PORT=${AW_SERVER_PORT})
endif()
if(NOT "${AW_LPF_CUTOFF_HZ}" STREQUAL "")
    target_compile_definitions(letter_recognition_test PRIVATE AW_LPF_CUTOFF_HZ=${AW_LPF_CUTOFF_HZ})
endif()

message(STATUS "Building HA3 IMU Air-Writing Application")
message(STATUS "App1 (Gesture Recognition) target: application1")
message(STATUS "App2 (Air-Writing) target: application2")
