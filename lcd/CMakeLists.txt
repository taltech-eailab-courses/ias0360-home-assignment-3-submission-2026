cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico_w CACHE STRING "Target board")
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)

include(pico_sdk_import.cmake)
project(lcd_auth C CXX ASM)
pico_sdk_init()

# Shared headers (lcd_digit and lcd_app expose their own LCD_Touch.h via PUBLIC dirs)
include_directories(
    ${CMAKE_CURRENT_LIST_DIR}/lib/config
    ${CMAKE_CURRENT_LIST_DIR}/lib/font
    ${CMAKE_CURRENT_LIST_DIR}/lib/lcd_core
)

# Libraries
add_subdirectory(lib/config)
add_subdirectory(lib/font)
add_subdirectory(lib/lcd_core)
add_subdirectory(lib/lcd_digit)
add_subdirectory(lib/lcd_app)
add_subdirectory(lib/context)
add_subdirectory(lib/pico-tflmicro EXCLUDE_FROM_ALL)
add_subdirectory(src)
add_subdirectory(models)

function(configure_app_target target_name)
    target_compile_options(${target_name} PRIVATE
        $<$<COMPILE_LANGUAGE:CXX>:-fno-rtti -fno-exceptions -fno-threadsafe-statics>
    )
    target_compile_definitions(${target_name} PRIVATE
        PICO_STACK_SIZE=0x1000
        PICO_CORE1_STACK_SIZE=0x1000
    )
    target_link_options(${target_name} PRIVATE "-Wl,--print-memory-usage")
    pico_enable_stdio_usb(${target_name} 1)
    pico_enable_stdio_uart(${target_name} 0)
    pico_add_extra_outputs(${target_name})
endfunction()

# Sub-application 1 (Flash 0x10000000, 1280 KB)
add_executable(digit_recognition digit_recognition.cpp)
pico_set_linker_script(digit_recognition
    ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/digit_recognition_memmap.ld
)
target_link_libraries(digit_recognition
    src
    models
    lcd_digit
    context
    pico-tflmicro
    pico_stdlib
    pico_multicore
    hardware_spi
    hardware_pwm
)
configure_app_target(digit_recognition)

# Sub-application 2 (Flash 0x10140000, 768 KB)
add_executable(letter_recognition letter_recognition.cpp)
pico_set_linker_script(letter_recognition
    ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/letter_recognition_memmap.ld
)
target_link_libraries(letter_recognition
    lcd_app
    context
    pico_stdlib
    pico_multicore
    hardware_spi
    hardware_pwm
)
configure_app_target(letter_recognition)

# Standalone Sub-application 1 test
add_executable(digit_recognition_test test/digit_recognition_test.cpp)
target_link_libraries(digit_recognition_test
    src
    models
    lcd_digit
    pico-tflmicro
    pico_stdlib
    pico_multicore
    hardware_spi
    hardware_pwm
)
configure_app_target(digit_recognition_test)

# Standalone Sub-application 2 test
add_executable(letter_recognition_test test/letter_recognition_test.cpp)
target_link_libraries(letter_recognition_test
    lcd_app
    pico_stdlib
    pico_multicore
    hardware_spi
    hardware_pwm
)
configure_app_target(letter_recognition_test)
