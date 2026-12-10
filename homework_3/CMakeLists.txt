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

cmake_minimum_required(VERSION 3.12)
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
include(pico_sdk_import.cmake)
project(homework_3 C CXX ASM)
set(PICO_CYW43_ARCH lwip_sys_freertos CACHE STRING "" FORCE)

pico_sdk_init()

# --- Libraries ---
add_subdirectory(lib/config)
add_subdirectory(lib/lcd)
add_subdirectory(lib/font)
add_subdirectory(lib/context)
add_subdirectory(lib/http_client)
add_subdirectory(lib/sd_card_driver)
add_subdirectory(lib/pico-tflmicro)

include_directories(
    ${CMAKE_CURRENT_LIST_DIR}/lib/config
    ${CMAKE_CURRENT_LIST_DIR}/lib/lcd
    ${CMAKE_CURRENT_LIST_DIR}/lib/font
    ${CMAKE_CURRENT_LIST_DIR}/lib/context
    ${CMAKE_CURRENT_LIST_DIR}/lib/http_client
    ${CMAKE_CURRENT_LIST_DIR}/lib/sd_card_driver
    ${CMAKE_CURRENT_LIST_DIR}/lib/pico-tflmicro
)

add_library(sd_card_wrapper
    src/sd_card_wrapper.cpp
    config/hw_config.c
)
target_include_directories(sd_card_wrapper PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}/lib/sd_card_driver
)
target_link_libraries(sd_card_wrapper pico_stdlib sd_custom_driver)

# --- Application 1: digit recognition (LCD + TFLite Micro) ---
add_executable(application1
    application1.cpp
    src/model.cpp
    src/model_settings.cpp
    models/mnist_model_data.cpp
)
target_include_directories(application1 PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src
    ${CMAKE_CURRENT_LIST_DIR}/models
)
set_target_properties(application1 PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
pico_set_linker_script(application1 ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/application1_memmap.ld)
target_link_libraries(application1
    lcd font config context
    pico-tflmicro
    pico_stdlib hardware_spi hardware_pwm hardware_adc pico_multicore
)
set_property(TARGET application1 APPEND_STRING PROPERTY LINK_FLAGS "-Wl,--print-memory-usage")
pico_enable_stdio_usb(application1 1)
pico_enable_stdio_uart(application1 0)
pico_add_extra_outputs(application1)

# --- Application 2: letter recognition (LCD + SD + networking) ---
add_executable(application2 application2.cpp)
target_include_directories(application2 PRIVATE
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/src
)
set_target_properties(application2 PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics -nostdlib"
)
pico_set_linker_script(application2 ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/application2_memmap.ld)
target_link_libraries(application2
    lcd font config context
    sd_card_wrapper http_client
    pico_stdlib hardware_spi hardware_pwm hardware_adc pico_multicore
    pico_cyw43_arch_lwip_threadsafe_background
    pico_lwip_http pico_lwip_mbedtls pico_mbedtls pico_lwip_sntp
)
set_property(TARGET application2 APPEND_STRING PROPERTY LINK_FLAGS "-Wl,--print-memory-usage")
pico_enable_stdio_usb(application2 1)
pico_enable_stdio_uart(application2 0)
pico_add_extra_outputs(application2)