cmake_minimum_required(VERSION 3.13)
set(PICO_BOARD pico_w CACHE STRING "Board")
set(PICO_NO_PICOTOOL 1 CACHE BOOL "Offline build")
set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
include(pico_sdk_import.cmake)
project(hw3_acquisition C CXX ASM)
pico_sdk_init()
if(NOT IS_DIRECTORY "${SD_PROJECT_DIR}/lib/sd_card_driver")
  message(FATAL_ERROR "Set SD_PROJECT_DIR to the original SD acquisition project")
endif()
add_subdirectory("${SD_PROJECT_DIR}/lib/config" config_lib)
add_subdirectory("${SD_PROJECT_DIR}/lib/font" font_lib)
add_subdirectory("${SD_PROJECT_DIR}/lib/sd_card_driver" sd_lib)
add_subdirectory(lib/context)
add_executable(application2 application2.cpp acquisition/touch_capture.c
  acquisition/LCD_Driver.c acquisition/LCD_GUI.c config/hw_config.c
  "${SD_PROJECT_DIR}/lib/lab12_integrated/lab12_filters.c"
  "${SD_PROJECT_DIR}/lib/lab12_integrated/lab12_sd.c")
target_include_directories(application2 PRIVATE acquisition
  "${SD_PROJECT_DIR}/lib/config" "${SD_PROJECT_DIR}/lib/font"
  "${SD_PROJECT_DIR}/lib/lab12_integrated" "${SD_PROJECT_DIR}/include"
  "${SD_PROJECT_DIR}")
target_compile_definitions(application2 PRIVATE PICO_STACK_SIZE=0x1000 PICO_CORE1_STACK_SIZE=0x800)
target_link_libraries(application2 PRIVATE context config font pico_stdlib
  pico_multicore pico_util sd_custom_driver hardware_i2c hardware_spi hardware_pwm
  hardware_clocks hardware_adc hardware_pio hardware_rtc m)
pico_enable_stdio_usb(application2 0)
pico_enable_stdio_uart(application2 0)
pico_set_linker_script(application2 ${CMAKE_CURRENT_LIST_DIR}/ldscripts/application2_memmap.ld)
target_link_options(application2 PRIVATE -Wl,--print-memory-usage)
pico_add_extra_outputs(application2)
