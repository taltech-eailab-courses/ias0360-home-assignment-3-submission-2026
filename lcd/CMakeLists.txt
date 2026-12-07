# == DO NOT EDIT THE FOLLOWING LINES for the Raspberry Pi Pico VS Code Extension to work ==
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
# ====================================================================================
set(PICO_BOARD pico_w)
# set(PICO_BOARD pico2_w CACHE STRING "Board type")

set(PROGRAM_NAME main)

cmake_minimum_required(VERSION 3.12)
include(pico_sdk_import.cmake)
project(${PROGRAM_NAME} C CXX ASM)
set(PICO_CYW43_ARCH lwip_sys_freertos CACHE STRING "" FORCE)

set(_ocr_default_url "http://taltech-mles-app.ngrok.io:80/api/v1/ocr_chunked")
set(_ocr_legacy_path "/api/v1/ocr_chunked")

if(DEFINED OCR_SERVER_URL)
    set(_ocr_url_was_configured TRUE)
else()
    set(_ocr_url_was_configured FALSE)
endif()

if(NOT _ocr_url_was_configured AND DEFINED OCR_SERVER_HOST
   AND NOT OCR_SERVER_HOST STREQUAL "")
    if(NOT DEFINED OCR_SERVER_PORT OR OCR_SERVER_PORT STREQUAL "")
        set(OCR_SERVER_PORT 80)
    endif()
    set(OCR_SERVER_URL
        "http://${OCR_SERVER_HOST}:${OCR_SERVER_PORT}${_ocr_legacy_path}"
        CACHE STRING "Full HTTP URL for the OCR endpoint" FORCE)
else()
    set(OCR_SERVER_URL "${_ocr_default_url}" CACHE STRING "Full HTTP URL for the OCR endpoint")
endif()

if(OCR_SERVER_URL MATCHES "^/")
    if(DEFINED OCR_SERVER_HOST AND NOT OCR_SERVER_HOST STREQUAL "")
        if(NOT DEFINED OCR_SERVER_PORT OR OCR_SERVER_PORT STREQUAL "")
            set(OCR_SERVER_PORT 80)
        endif()
        set(OCR_SERVER_URL
            "http://${OCR_SERVER_HOST}:${OCR_SERVER_PORT}${OCR_SERVER_URL}"
            CACHE STRING "Full HTTP URL for the OCR endpoint" FORCE)
    elseif("${OCR_SERVER_URL}" STREQUAL "${_ocr_legacy_path}")
        set(OCR_SERVER_URL "${_ocr_default_url}"
            CACHE STRING "Full HTTP URL for the OCR endpoint" FORCE)
    else()
        message(FATAL_ERROR
            "OCR_SERVER_URL must be a full HTTP URL, for example "
            "'http://taltech-mles-app.ngrok.io:80/api/v1/ocr_chunked'.")
    endif()
endif()

string(REGEX MATCH "^http://([^/:?#]+)(:([0-9]+))?(/[^#]*)?$"
    _ocr_url_match "${OCR_SERVER_URL}")
if(NOT _ocr_url_match)
    message(FATAL_ERROR
        "Invalid OCR_SERVER_URL '${OCR_SERVER_URL}'. Use a full HTTP URL "
        "with a hostname, optional port, and endpoint path.")
endif()

set(_ocr_server_host "${CMAKE_MATCH_1}")
set(_ocr_server_port "${CMAKE_MATCH_3}")
set(_ocr_server_path "${CMAKE_MATCH_4}")
if(_ocr_server_port STREQUAL "")
    set(_ocr_server_port 80)
endif()
if(_ocr_server_path STREQUAL "")
    set(_ocr_server_path "/")
endif()
if(_ocr_server_port LESS 1 OR _ocr_server_port GREATER 65535)
    message(FATAL_ERROR "OCR_SERVER_URL port must be between 1 and 65535.")
endif()

unset(OCR_SERVER_HOST CACHE)
unset(OCR_SERVER_PORT CACHE)
set(OCR_WIFI_SSID "" CACHE STRING "Wi-Fi network name")
set(OCR_WIFI_PASSWORD "" CACHE STRING "Wi-Fi password")
include(config/wifi.cmake)
set(OCR_STUDENT_ID "student" CACHE STRING "Request ID prefix")
set(OCR_CHUNK_SIZE 1024 CACHE STRING "Image bytes sent per OCR request")
set(OCR_CHUNK_DELAY_MS 100 CACHE STRING "Delay between OCR chunk requests")
if(OCR_CHUNK_SIZE LESS 1)
    message(FATAL_ERROR "OCR_CHUNK_SIZE must be greater than zero")
endif()
if(OCR_CHUNK_DELAY_MS LESS 0)
    message(FATAL_ERROR "OCR_CHUNK_DELAY_MS must not be negative")
endif()


pico_sdk_init()


add_subdirectory(lib/config)
add_subdirectory(lib/lcd)
add_subdirectory(lib/font)
add_subdirectory(lib/context)
add_subdirectory(lib/http_client)
add_subdirectory(lib/model)
add_subdirectory(lib/pico-tflmicro)
add_subdirectory(lib/sd_card_driver)

include_directories(./lib/config)
include_directories(./lib/lcd)
include_directories(./lib/font)
include_directories(./lib/context)
include_directories(./lib/http_client)
include_directories(./lib/model)
include_directories(./lib/pico-tflmicro)
include_directories(./lib/sd_card_driver)


add_library(sd_card_wrapper
    src/sd_card_wrapper.cpp
    config/hw_config.c
)

add_library(ocr_pipeline src/ocr_pipeline.cpp)
target_include_directories(ocr_pipeline PUBLIC ${CMAKE_CURRENT_LIST_DIR}/src)
target_link_libraries(ocr_pipeline PUBLIC http_client sd_card_wrapper PRIVATE lcd pico_rand)
target_compile_definitions(ocr_pipeline PUBLIC
    OCR_STUDENT_ID="${OCR_STUDENT_ID}"
    OCR_CHUNK_SIZE=${OCR_CHUNK_SIZE}
    OCR_CHUNK_DELAY_MS=${OCR_CHUNK_DELAY_MS}
)
target_compile_definitions(http_client PUBLIC
    LCD_OCR_HOST="${_ocr_server_host}"
    LCD_OCR_URL="${_ocr_server_path}"
    LCD_OCR_PORT=${_ocr_server_port}
    LCD_OCR_WIFI_SSID="${OCR_WIFI_SSID}"
    LCD_OCR_WIFI_PASSWORD="${OCR_WIFI_PASSWORD}"
)

target_include_directories(sd_card_wrapper PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/lib/sd_card_driver
)

target_link_libraries(sd_card_wrapper
    pico_stdlib
    sd_custom_driver
)



add_executable(digit_recognition digit_recognition.cpp) # to test hand written digit recognition with static test data.
add_executable(letter_recognition letter_recognition.cpp) # to test hand written letter recognition with static test data.
add_executable(tensor_arena_test test/arena_size_test.cpp) # to check arena size for a given model.
add_executable(local_inference_test test/inference_test.cpp) # to test hand written digit recognition with static test data.
add_executable(digit_recognition_test test/digit_recognition_test.cpp) # to test hand written digit recognition with static test data.
add_executable(letter_recognition_test test/letter_recognition_test.cpp) # to test hand written letter recognition with static test data.


target_include_directories(digit_recognition
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
    ${CMAKE_CURRENT_LIST_DIR}/src
)
target_include_directories(letter_recognition
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
    ${CMAKE_CURRENT_LIST_DIR}/src
)

target_include_directories(tensor_arena_test
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
)
target_include_directories(local_inference_test
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
    ${CMAKE_CURRENT_LIST_DIR}/src
)
target_include_directories(digit_recognition_test
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
    ${CMAKE_CURRENT_LIST_DIR}/src
)
target_include_directories(letter_recognition_test
    PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}/.
    ${CMAKE_CURRENT_LIST_DIR}/src
)

set_target_properties(digit_recognition
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
set_target_properties(letter_recognition
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)

set_target_properties(tensor_arena_test
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
set_target_properties(local_inference_test
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
set_target_properties(digit_recognition_test
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
set_target_properties(letter_recognition_test
    PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)

pico_set_linker_script(digit_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/digit_recognition_memmap.ld)
pico_set_linker_script(letter_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/letter_recognition_memmap.ld)


target_link_libraries(
    digit_recognition
    lcd 
    font 
    config
    model
    context
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    pico-tflmicro
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_mbedtls
    pico_mbedtls
)
target_link_libraries(
    letter_recognition 
    lcd 
    font 
    config
    context
    ocr_pipeline
    http_client
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    sd_card_wrapper
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_http
    pico_lwip_mbedtls
    pico_mbedtls
    pico_lwip_sntp
)


target_link_libraries(
    tensor_arena_test 
    config
    model
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    pico-tflmicro
)
target_link_libraries(
    local_inference_test 
    config
    model
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_http
    pico_lwip_mbedtls
    pico_mbedtls
    pico_lwip_sntp
)

# MNIST
target_link_libraries(
    digit_recognition_test
    lcd 
    font 
    config
    model
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    pico-tflmicro
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_mbedtls
    pico_mbedtls
)

# OCR
target_link_libraries(
    letter_recognition_test
    lcd 
    font 
    config
    ocr_pipeline
    http_client
    pico_stdlib
    hardware_spi 
    hardware_pwm 
    pico_multicore 
    hardware_adc
    sd_card_wrapper
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_http
    pico_lwip_mbedtls
    pico_mbedtls
    pico_lwip_sntp
)

                        
set_property(TARGET digit_recognition APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)
set_property(TARGET letter_recognition APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)
set_property(TARGET tensor_arena_test APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)
set_property(TARGET local_inference_test APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)
set_property(TARGET digit_recognition_test APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)
set_property(TARGET letter_recognition_test APPEND_STRING PROPERTY LINK_FLAGS 
    "-Wl,--print-memory-usage"
)

# enable usb output, disable uart output

pico_enable_stdio_usb(digit_recognition 1)
pico_enable_stdio_uart(digit_recognition 0)

pico_enable_stdio_usb(letter_recognition 1)
pico_enable_stdio_uart(letter_recognition 0)

pico_enable_stdio_usb(tensor_arena_test 1)
pico_enable_stdio_uart(tensor_arena_test 1)

pico_enable_stdio_usb(local_inference_test 1)
pico_enable_stdio_uart(local_inference_test 1)

pico_enable_stdio_usb(digit_recognition_test 1)
pico_enable_stdio_uart(digit_recognition_test 0)

pico_enable_stdio_usb(letter_recognition_test 1)
pico_enable_stdio_uart(letter_recognition_test 0)


# create map/bin/hex/uf2 file etc.

pico_add_extra_outputs(digit_recognition)

pico_add_extra_outputs(letter_recognition)

pico_add_extra_outputs(tensor_arena_test)

pico_add_extra_outputs(local_inference_test)

pico_add_extra_outputs(digit_recognition_test)

pico_add_extra_outputs(letter_recognition_test)