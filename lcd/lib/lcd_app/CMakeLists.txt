add_library(lcd_app
    LCD_Touch.c
    LCD_utils.cpp
    LCD_app.cpp
)

target_include_directories(lcd_app PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(lcd_app PUBLIC
    lcd_core
    config
    font
    pico_stdlib
    pico_multicore
)
