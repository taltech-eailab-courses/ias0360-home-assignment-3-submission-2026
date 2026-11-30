add_library(lcd_digit
    LCD_Touch.c
)

target_include_directories(lcd_digit PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(lcd_digit PUBLIC
    lcd_core
    config
    font
    pico_stdlib
    pico_multicore
)
