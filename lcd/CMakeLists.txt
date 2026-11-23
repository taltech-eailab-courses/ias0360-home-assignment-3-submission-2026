cmake_minimum_required(VERSION 3.13)

set(PICO_BOARD pico_w CACHE STRING "Pico board")
include(pico_sdk_import.cmake)
project(ias0360_h3_lcd C CXX ASM)
set(CMAKE_CXX_STANDARD 17)
pico_sdk_init()

if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/lib/pico-tflmicro/CMakeLists.txt")
    message(FATAL_ERROR "Run git submodule update --init --recursive before configuring.")
endif()

add_subdirectory(lib/config)
add_subdirectory(lib/font)
add_subdirectory(lib/lcd)
add_subdirectory(lib/context)
add_subdirectory(lib/pico-tflmicro EXCLUDE_FROM_ALL)
add_subdirectory(lib/sd_card_driver)

add_library(h3_digit_model STATIC
    src/h3/digit_model.cpp
    src/h3/preprocess.cpp
    src/h3/dense_per_channel.cpp
)
target_include_directories(h3_digit_model PUBLIC src/h3)
target_compile_options(h3_digit_model PRIVATE -fno-rtti -fno-exceptions)
target_link_libraries(h3_digit_model PRIVATE pico-tflmicro pico_stdlib)

add_library(h3_board_ui STATIC src/ui/board_ui.cpp)
target_include_directories(h3_board_ui PUBLIC src/ui lib/lcd lib/config lib/font)
target_link_libraries(h3_board_ui PUBLIC lcd pico_stdlib)

add_executable(digit_recognition digit_recognition.cpp)
target_link_libraries(digit_recognition PRIVATE h3_board_ui h3_digit_model context)
pico_set_linker_script(digit_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/digit_recognition_memmap.ld)

add_executable(letter_recognition letter_recognition.cpp)
target_link_libraries(letter_recognition PRIVATE h3_board_ui context)
pico_set_linker_script(letter_recognition ${CMAKE_CURRENT_SOURCE_DIR}/ldscripts/letter_recognition_memmap.ld)

add_library(h3_capture_touch STATIC src/h3/LCD_Touch.c lib/lcd/LCD_Driver.c lib/lcd/LCD_GUI.c)
target_include_directories(h3_capture_touch BEFORE PUBLIC src/h3 lib/config lib/lcd lib/font)
target_link_libraries(h3_capture_touch PUBLIC config font pico_stdlib)

add_executable(digit_recognition_test test/digit_recognition_test.cpp src/h3/digit_log.cpp)
target_link_libraries(digit_recognition_test PRIVATE h3_capture_touch h3_digit_model)

set(H3_RUN_NAME "RUN001" CACHE STRING "SD folder for this digit test")
string(LENGTH "${H3_RUN_NAME}" H3_RUN_NAME_LENGTH)
if(NOT H3_RUN_NAME MATCHES "^[A-Z0-9]+$" OR H3_RUN_NAME_LENGTH GREATER 8)
    message(FATAL_ERROR "H3_RUN_NAME must use 1 to 8 uppercase letters or digits")
endif()
target_compile_definitions(digit_recognition_test PRIVATE H3_RUN_NAME="${H3_RUN_NAME}")

foreach(target digit_recognition_test letter_recognition)
    target_sources(${target} PRIVATE config/hw_config.c)
    target_link_libraries(${target} PRIVATE sd_custom_driver pico_multicore pico_util)
    target_compile_definitions(${target} PRIVATE PICO_CORE1_STACK_SIZE=0x1000 FF_USE_LFN=1 FF_FS_NORTC=1)
endforeach()

foreach(target digit_recognition letter_recognition digit_recognition_test)
    target_compile_definitions(${target} PRIVATE PICO_STACK_SIZE=0x1000)
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:-fno-rtti;-fno-exceptions>")
    target_link_options(${target} PRIVATE "-Wl,--print-memory-usage")
    pico_enable_stdio_usb(${target} 1)
    pico_enable_stdio_uart(${target} 0)
    pico_add_extra_outputs(${target})
endforeach()
