#ifndef LCD_DIGIT_TOUCH_H_
#define LCD_DIGIT_TOUCH_H_

#ifdef __cplusplus
extern "C" {
#endif

#include <math.h>
#include <stdbool.h>
#include <stdio.h>

#include "DEV_Config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "pico/float.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"
#include "pico/sync.h"

#define TP_PRESS_DOWN           0x80
#define TP_PRESSED              0x40

#define INPUT_IMAGE_SIZE              28
#define MULTICORE_RUN_INFERENCE_FLAG  123
#define UNKNOWN_PREDICTION            100

#define IGNORE_INTERVAL_MS      250
#define DIGIT_INPUT_COUNT       3
#define BOX_SIZE                112
#define BOX_START_Y             110
#define BORDER_THICKNESS        2
#define BOX_PADDING             3
#define WINDOW_SIZE             4
#define SPACE_BETWEEN_BOXES     18

#define CORE1_EXIT_ACK_FLAG     0xDEADBEEFu

// Touch screen state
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
    LCD_SCAN_DIR TP_Scan_Dir;
} TP_DEV;

// Brush state
typedef struct {
    POINT Xpoint;
    POINT Ypoint;
    COLOR Color;
    DOT_PIXEL DotPixel;
} TP_DRAW;

typedef struct {
    uint8_t InputData[INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE];
    int8_t PredictedDigit;
    bool HasStroke;
} USER_INPUT;

typedef struct {
    volatile bool IsProcessing;
    volatile bool RequestExit;
    volatile bool StatusDirty;
    COLOR StatusColor;
    char StatusMsg[48];
    USER_INPUT UserInputs[DIGIT_INPUT_COUNT];
} INFERENCE;

typedef struct {
    int start_x;
    int start_y;
    int end_x;
    int end_y;
    uint8_t content[BOX_SIZE][BOX_SIZE];
} BOX_REFERENCE;

void TP_GetAdFac(void);
void TP_DrawBoard(void);
void TP_Init(LCD_SCAN_DIR Lcd_ScanDir);

void set_gui_header(const char* title, const char* subtitle);
void init_gui(void);
void reset_inference(INFERENCE* _inference);
void clear_drawing(void);
void draw_inference_result(void);
int find_box_by_point(void);

#ifdef __cplusplus
}
#endif

#endif  // LCD_DIGIT_TOUCH_H_
