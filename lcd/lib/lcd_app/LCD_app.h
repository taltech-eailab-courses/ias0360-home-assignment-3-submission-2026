#ifndef LCD_APP_H_
#define LCD_APP_H_

#include "DEV_Config.h"
#include "LCD_Touch.h"
#include "LCD_utils.hpp"

#define CORE1_EXIT_FLAG 0xDEADBEEFu

void LCD_screen_init(LCD_SCAN_DIR lcd_scan_dir, const char* title);
void LCD_reset_screen(const char* title);
void TP_DrawBoard(void);

#endif  // LCD_APP_H_
