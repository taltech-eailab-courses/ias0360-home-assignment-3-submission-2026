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
if(EXISTS ${picoVscode})
    include(${picoVscode})
endif()
# ====================================================================================

set(PICO_BOARD pico_w)
set(PROGRAM_NAME digit_recognition)

cmake_minimum_required(VERSION 3.12)
include(pico_sdk_import.cmake)
project(${PROGRAM_NAME} C CXX ASM)
set(PICO_CYW43_ARCH lwip_sys_freertos CACHE STRING "" FORCE)
pico_sdk_init()

add_subdirectory(lib/config)
add_subdirectory(lib/font)
add_subdirectory(lib/lcd)
add_subdirectory(lib/pico-tflmicro)

include_directories(
    ${CMAKE_CURRENT_LIST_DIR}
    ${CMAKE_CURRENT_LIST_DIR}/lib/config
    ${CMAKE_CURRENT_LIST_DIR}/lib/font
    ${CMAKE_CURRENT_LIST_DIR}/lib/lcd
    ${CMAKE_CURRENT_LIST_DIR}/lib/pico-tflmicro
    ${CMAKE_CURRENT_LIST_DIR}/model
)

add_executable(digit_recognition
    digit_recognition.cpp
    model/model.cpp
    model/mnist_model_data.cpp
)

target_link_libraries(digit_recognition PRIVATE
    lcd
    font
    config
    pico_stdlib
    hardware_spi
    hardware_pwm
    pico_multicore
    pico-tflmicro
)

set_target_properties(digit_recognition PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics"
)
pico_enable_stdio_usb(digit_recognition 1)
pico_enable_stdio_uart(digit_recognition 0)
pico_set_linker_script(digit_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/digit_recognition_memmap.ld)
pico_add_extra_outputs(digit_recognition)


add_executable(pin_recognition
    pin_recognition.cpp
    model/model.cpp
    model/mnist_model_data.cpp
)

target_link_libraries(pin_recognition PRIVATE
    lcd
    font
    config
    pico_stdlib
    hardware_spi
    hardware_pwm
    pico_multicore
    pico-tflmicro
)

set_target_properties(pin_recognition PROPERTIES
    COMPILE_FLAGS "-fno-rtti -fno-exceptions -fno-threadsafe-statics"
)
pico_enable_stdio_usb(pin_recognition 1)
pico_enable_stdio_uart(pin_recognition 0)
pico_set_linker_script(pin_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/digit_recognition_memmap.ld)
pico_add_extra_outputs(pin_recognition)
