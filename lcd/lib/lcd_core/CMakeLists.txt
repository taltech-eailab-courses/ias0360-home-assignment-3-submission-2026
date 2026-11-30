add_library(lcd_core
    LCD_Driver.c
    LCD_GUI.c
)

target_include_directories(lcd_core PUBLIC
    ${CMAKE_CURRENT_LIST_DIR}
)

target_link_libraries(lcd_core PUBLIC
    config
    font
    pico_stdlib
    hardware_spi
    hardware_pwm
)
