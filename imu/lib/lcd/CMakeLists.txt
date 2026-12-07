aux_source_directory(. DIR_LCD_SRCS)

include_directories(../config)
include_directories(../font)

add_library(lcd ${DIR_LCD_SRCS})
target_include_directories(lcd PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(lcd PUBLIC config font pico_stdlib pico_multicore pico_util hardware_spi)
