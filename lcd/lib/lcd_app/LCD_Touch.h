#ifndef LCD_APP_TOUCH_H_
#define LCD_APP_TOUCH_H_

#include <math.h>
#include <stdio.h>
#include "pico/stdlib.h"
#include "pico/float.h"

#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"

#define TP_PRESS_DOWN           0x80
#define TP_PRESSED              0x40

#define LCD_W 480
#define LCD_H 320

#define IGNORE_INTERVAL_MS 200

#ifdef __cplusplus
extern "C" {
#endif

extern LCD_DIS sLCD_DIS;
extern uint8_t id;

// Touch screen structure
typedef struct {
	POINT Xpoint0;
	POINT Ypoint0;
	POINT Xpoint;
	POINT Ypoint;
	uint16_t Z1;
	uint8_t chStatus;
	uint8_t chType;
	int16_t iXoff;
	int16_t iYoff;
	float fXfac;
	float fYfac;
	// Select the coordinates of the XPT2046 touch
	// Screen relative to what scan direction
	LCD_SCAN_DIR TP_Scan_Dir;
}TP_DEV;

// Brush structure
typedef struct{
	POINT Xpoint;
	POINT Ypoint;
	COLOR Color;
	DOT_PIXEL DotPixel;
}TP_DRAW;

void TP_GetAdFac(void);
uint8_t TP_Scan(uint8_t tp);
void TP_Init(LCD_SCAN_DIR Lcd_ScanDir, TP_DEV* tp_dev, TP_DRAW* tp_draw);

#ifdef __cplusplus
}
#endif

#endif  // LCD_APP_TOUCH_H_
