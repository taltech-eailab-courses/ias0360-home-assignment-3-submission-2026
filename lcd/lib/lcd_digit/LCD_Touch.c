/*****************************************************************************
* | File        : LCD_Touch.c
* | Author      : Waveshare team
* | Function    : LCD Touch Pad Driver and Draw
* | Info        : Image scanning: Please use progressive scanning to
*                 generate images or fonts
*----------------
* | This version: V1.0
* | Date        : 2017-08-16
* | Info        : Basic version
******************************************************************************/
#include "LCD_Touch.h"

#include <stdlib.h>
#include <string.h>
#include "pico/multicore.h"
#include "pico/sync.h"
#include "DEV_Config.h"

void set_box_content(void);

extern LCD_DIS sLCD_DIS;
extern uint8_t id;
static TP_DEV sTP_DEV;
static TP_DRAW sTP_Draw;

static int total_width = DIGIT_INPUT_COUNT * (BOX_SIZE + 2 * BORDER_THICKNESS) +
                         (DIGIT_INPUT_COUNT - 1) * SPACE_BETWEEN_BOXES;
static int start_y = BOX_START_Y;
static int start_x;

static BOX_REFERENCE box_refs[DIGIT_INPUT_COUNT];
static INFERENCE* inference = NULL;
static uint32_t last_login_button_touch_time = 0;
static uint32_t last_clear_button_touch_time = 0;

static const char* gui_title = "AUTHENTICATION";
static const char* gui_subtitle = "Draw 3 digits and tap LOGIN";

static int prev_box_index = -1;
static int prev_local_x = 0;
static int prev_local_y = 0;
static uint8_t sTP_OutlierCount = 0;
static int sTP_CandidateX = 0;
static int sTP_CandidateY = 0;

// Shared button layout so drawing and hit-testing match exactly
#define BTN_WIDTH   110
#define BTN_HEIGHT  40
#define BTN_SPACE   24
#define BTN_Y       (BOX_START_Y + BOX_SIZE + 26)
#define STATUS_Y0   60
#define STATUS_Y1   84
static int login_btn_x = 0;
static int clear_btn_x = 0;

#define TP_CMD_X              0xD0  // differential X position
#define TP_CMD_Y              0x90  // differential Y position
#define TP_CMD_Z1             0xB0  // differential Z1 touch pressure
#define TP_CMD_Z2             0xC0  // differential Z2 touch pressure

#define TP_TOUCH_SPI_BAUDRATE 1000000                  // 1.0 MHz for settling SAR ADC
#define TP_LCD_SPI_BAUDRATE   (125 * 1000 * 1000 / 6)  // 20.833 MHz for ILI9488

#define TP_ADC_VALID_MIN      80
#define TP_ADC_VALID_MAX      4015
#define TP_SAMPLES_COUNT      5
#define TP_ERR_RANGE          30
#define TP_Z1_MIN             90
#define TP_X_PLATE_OHMS       400
#define TP_R_TOUCH_MAX        1500
#define TP_SCREEN_MARGIN      20
#define TP_POINT_JITTER       2
#define TP_POINT_SMOOTH_RANGE 30
#define TP_MAX_STROKE_STEP    35
#define TP_MAX_STROKE_STEP_SQ (TP_MAX_STROKE_STEP * TP_MAX_STROKE_STEP)

static bool sTP_DrawValid = false;
static POINT sTP_LastXpoint = 0;
static POINT sTP_LastYpoint = 0;

static void TP_Reset_Stroke(void)
{
    prev_box_index = -1;
    sTP_OutlierCount = 0;
}

static void TP_Reset_Draw_Filter(void)
{
    sTP_DrawValid = false;
    TP_Reset_Stroke();
}

static POINT TP_Clamp_To_Screen(int32_t Value, POINT Max)
{
    if (Value <= 0 || Max == 0) return 0;
    if (Value >= Max) return Max - 1;
    return (POINT)Value;
}

static int32_t TP_Round_Float(float Value)
{
    return (Value >= 0.0f) ? (int32_t)(Value + 0.5f) : (int32_t)(Value - 0.5f);
}

static uint16_t TP_AbsDiff(uint16_t Value1, uint16_t Value2);

static void TP_Filter_Draw_Point(void)
{
    if (!sTP_DrawValid || 0 == (sTP_DEV.chStatus & TP_PRESS_DOWN)) {
        sTP_DrawValid = true;
        sTP_LastXpoint = sTP_Draw.Xpoint;
        sTP_LastYpoint = sTP_Draw.Ypoint;
        return;
    }

    uint16_t Dx = TP_AbsDiff(sTP_Draw.Xpoint, sTP_LastXpoint);
    uint16_t Dy = TP_AbsDiff(sTP_Draw.Ypoint, sTP_LastYpoint);

    if (Dx <= TP_POINT_JITTER && Dy <= TP_POINT_JITTER) {
        sTP_Draw.Xpoint = sTP_LastXpoint;
        sTP_Draw.Ypoint = sTP_LastYpoint;
    } else if (Dx <= TP_POINT_SMOOTH_RANGE && Dy <= TP_POINT_SMOOTH_RANGE) {
        uint32_t nx = (uint32_t)sTP_LastXpoint + (uint32_t)sTP_Draw.Xpoint * 2;
        uint32_t ny = (uint32_t)sTP_LastYpoint + (uint32_t)sTP_Draw.Ypoint * 2;
        sTP_Draw.Xpoint = (POINT)(nx / 3);
        sTP_Draw.Ypoint = (POINT)(ny / 3);
    }

    sTP_LastXpoint = sTP_Draw.Xpoint;
    sTP_LastYpoint = sTP_Draw.Ypoint;
}

static bool TP_Update_Draw_Point(int32_t Xpoint, int32_t Ypoint)
{
    if (Xpoint < -TP_SCREEN_MARGIN || Ypoint < -TP_SCREEN_MARGIN ||
        Xpoint > sLCD_DIS.LCD_Dis_Column + TP_SCREEN_MARGIN ||
        Ypoint > sLCD_DIS.LCD_Dis_Page + TP_SCREEN_MARGIN) {
        return false;
    }

    sTP_Draw.Xpoint = TP_Clamp_To_Screen(Xpoint, sLCD_DIS.LCD_Dis_Column);
    sTP_Draw.Ypoint = TP_Clamp_To_Screen(Ypoint, sLCD_DIS.LCD_Dis_Page);
    TP_Filter_Draw_Point();
    return true;
}

static uint16_t TP_AbsDiff(uint16_t Value1, uint16_t Value2)
{
    return (Value1 > Value2) ? (Value1 - Value2) : (Value2 - Value1);
}

static void TP_Sort_ADC(uint16_t *pData, uint8_t Count)
{
    uint8_t i, j;
    uint16_t Temp;

    if (Count < 2)
        return;

    for (i = 0; i < Count - 1; i++)
    {
        for (j = i + 1; j < Count; j++)
        {
            if (pData[i] > pData[j])
            {
                Temp = pData[i];
                pData[i] = pData[j];
                pData[j] = Temp;
            }
        }
    }
}

static bool TP_Is_ADC_Valid(uint16_t Xpoint, uint16_t Ypoint)
{
    return Xpoint > TP_ADC_VALID_MIN && Xpoint < TP_ADC_VALID_MAX &&
           Ypoint > TP_ADC_VALID_MIN && Ypoint < TP_ADC_VALID_MAX;
}

static uint16_t TP_Read_ADC(uint8_t CMD)
{
    uint8_t tx[3] = {CMD, 0x00, 0x00};
    uint8_t rx[3] = {0, 0, 0};

    DEV_Digital_Write(TP_CS_PIN, 0);
    spi_write_read_blocking(SPI_PORT, tx, rx, 3);
    DEV_Digital_Write(TP_CS_PIN, 1);

    uint16_t Data = ((uint16_t)rx[1] << 8) | rx[2];
    Data >>= 3;
    return Data;
}

static bool TP_Read_TwiceADC(uint16_t *pXCh_Adc, uint16_t *pYCh_Adc)
{
    uint16_t x_buf[TP_SAMPLES_COUNT];
    uint16_t y_buf[TP_SAMPLES_COUNT];

    if (DEV_Digital_Read(TP_IRQ_PIN))
        return false;

    spi_set_baudrate(SPI_PORT, TP_TOUCH_SPI_BAUDRATE);

    (void)TP_Read_ADC(TP_CMD_Z1);
    Driver_Delay_us(30);
    uint16_t z1 = TP_Read_ADC(TP_CMD_Z1);

    (void)TP_Read_ADC(TP_CMD_Z2);
    Driver_Delay_us(30);
    uint16_t z2 = TP_Read_ADC(TP_CMD_Z2);

    if (z1 < TP_Z1_MIN || z2 <= z1) {
        (void)TP_Read_ADC(TP_CMD_X);
        spi_set_baudrate(SPI_PORT, TP_LCD_SPI_BAUDRATE);
        return false;
    }

    (void)TP_Read_ADC(TP_CMD_X);
    Driver_Delay_us(40);
    for (uint8_t i = 0; i < TP_SAMPLES_COUNT; i++) {
        x_buf[i] = TP_Read_ADC(TP_CMD_X);
        Driver_Delay_us(20);
    }

    (void)TP_Read_ADC(TP_CMD_Y);
    Driver_Delay_us(40);
    for (uint8_t i = 0; i < TP_SAMPLES_COUNT; i++) {
        y_buf[i] = TP_Read_ADC(TP_CMD_Y);
        Driver_Delay_us(20);
    }

    (void)TP_Read_ADC(TP_CMD_Z1);
    Driver_Delay_us(20);
    uint16_t z1_post = TP_Read_ADC(TP_CMD_Z1);

    (void)TP_Read_ADC(TP_CMD_X);
    spi_set_baudrate(SPI_PORT, TP_LCD_SPI_BAUDRATE);

    if (DEV_Digital_Read(TP_IRQ_PIN) || z1_post < TP_Z1_MIN)
        return false;

    TP_Sort_ADC(x_buf, TP_SAMPLES_COUNT);
    if ((x_buf[3] - x_buf[1]) > TP_ERR_RANGE)
        return false;
    uint16_t x_avg = (uint16_t)(((uint32_t)x_buf[1] + x_buf[2] + x_buf[3]) / 3);

    TP_Sort_ADC(y_buf, TP_SAMPLES_COUNT);
    if ((y_buf[3] - y_buf[1]) > TP_ERR_RANGE)
        return false;
    uint16_t y_avg = (uint16_t)(((uint32_t)y_buf[1] + y_buf[2] + y_buf[3]) / 3);

    if (!TP_Is_ADC_Valid(x_avg, y_avg))
        return false;

    uint32_t r_touch = (uint32_t)(((uint64_t)(z2 - z1) *
                                   (uint64_t)x_avg * TP_X_PLATE_OHMS) /
                                  ((uint64_t)z1 * 4096));
    sTP_DEV.Z1 = (r_touch > 65535) ? 65535 : (uint16_t)r_touch;

    if (r_touch > TP_R_TOUCH_MAX)
        return false;

    *pXCh_Adc = x_avg;
    *pYCh_Adc = y_avg;
    return true;
}

static void TP_Read_ADC_XY(uint16_t *pXCh_Adc, uint16_t *pYCh_Adc)
{
    TP_Read_TwiceADC(pXCh_Adc, pYCh_Adc);
}

/********************************************************************************
function: Calculation
parameter:
    chCoordType:
        1 : calibration
        0 : relative position
********************************************************************************/
static uint8_t TP_Scan(uint8_t chCoordType)
{
    bool CoordOk = false;

    if (!DEV_Digital_Read(TP_IRQ_PIN)) {
        if (TP_Read_TwiceADC(&sTP_DEV.Xpoint, &sTP_DEV.Ypoint)) {
            if (chCoordType) {
                CoordOk = true;
            } else {
                int32_t Draw_Xpoint;
                int32_t Draw_Ypoint;

                if (LCD_2_8 == id) {
                    float fx = sTP_DEV.fXfac * sTP_DEV.Xpoint;
                    float fy = sTP_DEV.fYfac * sTP_DEV.Ypoint;
                    Draw_Xpoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Column - fx - sTP_DEV.iXoff);
                    Draw_Ypoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Page - fy - sTP_DEV.iYoff);
                } else {
                    if (sTP_DEV.TP_Scan_Dir == R2L_D2U) {
                        float fx = sTP_DEV.fXfac * sTP_DEV.Xpoint;
                        float fy = sTP_DEV.fYfac * sTP_DEV.Ypoint;
                        Draw_Xpoint = TP_Round_Float(fx + sTP_DEV.iXoff);
                        Draw_Ypoint = TP_Round_Float(fy + sTP_DEV.iYoff);
                    } else if (sTP_DEV.TP_Scan_Dir == L2R_U2D) {
                        float fx = sTP_DEV.fXfac * sTP_DEV.Xpoint;
                        float fy = sTP_DEV.fYfac * sTP_DEV.Ypoint;
                        Draw_Xpoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Column - fx - sTP_DEV.iXoff);
                        Draw_Ypoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Page - fy - sTP_DEV.iYoff);
                    } else if (sTP_DEV.TP_Scan_Dir == U2D_R2L) {
                        float fx = sTP_DEV.fXfac * sTP_DEV.Ypoint;
                        float fy = sTP_DEV.fYfac * sTP_DEV.Xpoint;
                        Draw_Xpoint = TP_Round_Float(fx + sTP_DEV.iXoff);
                        Draw_Ypoint = TP_Round_Float(fy + sTP_DEV.iYoff);
                    } else {
                        float fx = sTP_DEV.fXfac * sTP_DEV.Ypoint;
                        float fy = sTP_DEV.fYfac * sTP_DEV.Xpoint;
                        Draw_Xpoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Column - fx - sTP_DEV.iXoff);
                        Draw_Ypoint = TP_Round_Float(sLCD_DIS.LCD_Dis_Page - fy - sTP_DEV.iYoff);
                    }
                }

                CoordOk = TP_Update_Draw_Point(Draw_Xpoint, Draw_Ypoint);
            }
        }
        if (CoordOk) {
            if (0 == (sTP_DEV.chStatus & TP_PRESS_DOWN)) {
                sTP_DEV.chStatus = TP_PRESS_DOWN | TP_PRESSED;
                sTP_DEV.Xpoint0 = sTP_Draw.Xpoint;
                sTP_DEV.Ypoint0 = sTP_Draw.Ypoint;
            }
        } else {
            TP_Reset_Draw_Filter();
            sTP_DEV.chStatus = 0;
        }
    } else {
        if (sTP_DEV.chStatus & TP_PRESS_DOWN) {
            sTP_DEV.chStatus &= ~(1 << 7);
        } else {
            sTP_DEV.Xpoint0 = 0;
            sTP_DEV.Ypoint0 = 0;
            sTP_DEV.Xpoint = 0xffff;
            sTP_DEV.Ypoint = 0xffff;
        }
        TP_Reset_Draw_Filter();
    }

    return (sTP_DEV.chStatus & TP_PRESS_DOWN);
}

/********************************************************************************
function: Use the default calibration factor
********************************************************************************/
void TP_GetAdFac(void)
{
    if (LCD_2_8 == id)
    {
        sTP_DEV.fXfac = 0.066626;
        sTP_DEV.fYfac = 0.089779;
        sTP_DEV.iXoff = -20;
        sTP_DEV.iYoff = -34;
    }
    else
    {
        if (sTP_DEV.TP_Scan_Dir == D2U_L2R)
        {  // SCAN_DIR_DFT = D2U_L2R
            sTP_DEV.fXfac = -0.132443;
            sTP_DEV.fYfac = 0.089997;
            sTP_DEV.iXoff = 516;
            sTP_DEV.iYoff = -22;
        }
        else if (sTP_DEV.TP_Scan_Dir == L2R_U2D)
        {
            sTP_DEV.fXfac = 0.089697;
            sTP_DEV.fYfac = 0.134792;
            sTP_DEV.iXoff = -21;
            sTP_DEV.iYoff = -39;
        }
        else if (sTP_DEV.TP_Scan_Dir == R2L_D2U)
        {
            sTP_DEV.fXfac = 0.089915;
            sTP_DEV.fYfac = 0.133178;
            sTP_DEV.iXoff = -22;
            sTP_DEV.iYoff = -38;
        }
        else if (sTP_DEV.TP_Scan_Dir == U2D_R2L)
        {
            sTP_DEV.fXfac = -0.132906;
            sTP_DEV.fYfac = 0.087964;
            sTP_DEV.iXoff = 517;
            sTP_DEV.iYoff = -20;
        }
        else
        {
            LCD_Clear(LCD_BACKGROUND);
            GUI_DisString_EN(0, 60, "Does not support touch-screen \
							calibration in this direction",
                             &Font16, FONT_BACKGROUND, RED);
        }
    }
}

static void stamp_brush(int box_index, int lx, int ly)
{
    for (int dy = -3; dy <= 3; dy++) {
        int ny = ly + dy;
        if (ny < 0 || ny >= BOX_SIZE) continue;
        for (int dx = -3; dx <= 3; dx++) {
            if (dx * dx + dy * dy > 9) continue;
            int nx = lx + dx;
            if (nx >= 0 && nx < BOX_SIZE) {
                box_refs[box_index].content[ny][nx] = 1;
            }
        }
    }
}

static void draw_stroke_line(int box_index, int x0, int y0, int x1, int y1)
{
    int dx = abs(x1 - x0);
    int sx = (x0 < x1) ? 1 : -1;
    int dy = -abs(y1 - y0);
    int sy = (y0 < y1) ? 1 : -1;
    int err = dx + dy;

    while (1) {
        stamp_brush(box_index, x0, y0);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx) {
            err += dx;
            y0 += sy;
        }
    }
}

static void draw_centered_text(int bx, int by, int bw, int bh,
                               const char* text, sFONT* font,
                               COLOR bg, COLOR fg)
{
    int text_w = (int)strlen(text) * font->Width;
    int tx = bx + (bw - text_w) / 2;
    int ty = by + (bh - font->Height) / 2;
    if (tx < 2) tx = 2;
    if (ty < 0) ty = 0;
    GUI_DisString_EN(tx, ty, text, font, bg, fg);
}

static void draw_status_banner(void)
{
    if (inference == NULL || !inference->StatusDirty) {
        return;
    }

    draw_inference_result();
    GUI_DrawRectangle(10, STATUS_Y0, sLCD_DIS.LCD_Dis_Column - 10, STATUS_Y1,
                      WHITE, DRAW_FULL, DOT_PIXEL_1X1);

    if (inference->StatusMsg[0] != '\0') {
        draw_centered_text(0, STATUS_Y0, sLCD_DIS.LCD_Dis_Column,
                           STATUS_Y1 - STATUS_Y0, inference->StatusMsg,
                           &Font16, WHITE, inference->StatusColor);
    }

    inference->StatusDirty = false;
}

void set_gui_header(const char* title, const char* subtitle)
{
    if (title != NULL) gui_title = title;
    if (subtitle != NULL) gui_subtitle = subtitle;
}

/********************************************************************************
function: Draw Board
********************************************************************************/
void TP_DrawBoard(void)
{
    TP_Scan(0);

    if (inference != NULL && !inference->IsProcessing) {
        draw_status_banner();

        if (inference->RequestExit) {
            sleep_ms(800);
            multicore_fifo_push_blocking(CORE1_EXIT_ACK_FLAG);
            while (1) {
                tight_loop_contents();
            }
        }
    }

    if (sTP_DEV.chStatus & TP_PRESS_DOWN)
    {
        if (sTP_Draw.Xpoint < sLCD_DIS.LCD_Dis_Column &&
            sTP_Draw.Ypoint < sLCD_DIS.LCD_Dis_Page)
        {
            if (sLCD_DIS.LCD_Dis_Column > sLCD_DIS.LCD_Dis_Page &&
                inference != NULL && !inference->IsProcessing)
            {
                if (sTP_Draw.Xpoint >= login_btn_x &&
                    sTP_Draw.Xpoint <= login_btn_x + BTN_WIDTH &&
                    sTP_Draw.Ypoint >= BTN_Y &&
                    sTP_Draw.Ypoint <= BTN_Y + BTN_HEIGHT)
                {
                    // --- LOGIN BUTTON PRESSED ---
                    TP_Reset_Stroke();
                    uint32_t current_time = to_ms_since_boot(get_absolute_time());
                    if (current_time - last_login_button_touch_time < IGNORE_INTERVAL_MS) {
                        return;
                    }
                    last_login_button_touch_time = current_time;
                    printf("Login button pressed\n");

                    set_box_content();
                    inference->IsProcessing = true;
                    __dmb();
                    multicore_fifo_push_blocking(MULTICORE_RUN_INFERENCE_FLAG);
                }
                else if (sTP_Draw.Xpoint >= clear_btn_x &&
                         sTP_Draw.Xpoint <= clear_btn_x + BTN_WIDTH &&
                         sTP_Draw.Ypoint >= BTN_Y &&
                         sTP_Draw.Ypoint <= BTN_Y + BTN_HEIGHT)
                {
                    // --- CLEAR BUTTON PRESSED ---
                    TP_Reset_Stroke();
                    uint32_t current_time = to_ms_since_boot(get_absolute_time());
                    if (current_time - last_clear_button_touch_time < IGNORE_INTERVAL_MS) {
                        return;
                    }
                    last_clear_button_touch_time = current_time;
                    clear_drawing();
                }
                else
                {
                    int box_index = find_box_by_point();
                    if (box_index >= 0)
                    {
                        int lx = (int)sTP_Draw.Xpoint - box_refs[box_index].start_x;
                        int ly = (int)sTP_Draw.Ypoint - box_refs[box_index].start_y;
                        if (lx < 0) lx = 0;
                        if (lx >= BOX_SIZE) lx = BOX_SIZE - 1;
                        if (ly < 0) ly = 0;
                        if (ly >= BOX_SIZE) ly = BOX_SIZE - 1;

                        // Two-sample outlier rejection (from HW1 TP_DrawStroke)
                        if (prev_box_index == box_index) {
                            int32_t dx = lx - prev_local_x;
                            int32_t dy = ly - prev_local_y;
                            uint32_t dist_sq = (uint32_t)(dx * dx + dy * dy);
                            if (dist_sq > TP_MAX_STROKE_STEP_SQ) {
                                if (sTP_OutlierCount == 0) {
                                    sTP_CandidateX = lx;
                                    sTP_CandidateY = ly;
                                    sTP_OutlierCount = 1;
                                    return;
                                } else {
                                    int32_t cdx = lx - sTP_CandidateX;
                                    int32_t cdy = ly - sTP_CandidateY;
                                    uint32_t cdist_sq = (uint32_t)(cdx * cdx + cdy * cdy);
                                    if (cdist_sq <= TP_MAX_STROKE_STEP_SQ) {
                                        prev_box_index = -1;
                                        sTP_OutlierCount = 0;
                                    } else {
                                        sTP_CandidateX = lx;
                                        sTP_CandidateY = ly;
                                        return;
                                    }
                                }
                            } else {
                                sTP_OutlierCount = 0;
                            }
                        }

                        if (prev_box_index == box_index) {
                            GUI_DrawLine(box_refs[box_index].start_x + prev_local_x,
                                         box_refs[box_index].start_y + prev_local_y,
                                         box_refs[box_index].start_x + lx,
                                         box_refs[box_index].start_y + ly,
                                         sTP_Draw.Color, LINE_SOLID, DOT_PIXEL_3X3);
                            draw_stroke_line(box_index, prev_local_x, prev_local_y, lx, ly);
                        } else {
                            GUI_DrawPoint(box_refs[box_index].start_x + lx,
                                          box_refs[box_index].start_y + ly,
                                          sTP_Draw.Color, DOT_PIXEL_3X3, DOT_FILL_AROUND);
                            stamp_brush(box_index, lx, ly);
                        }

                        prev_box_index = box_index;
                        prev_local_x = lx;
                        prev_local_y = ly;
                    }
                    else
                    {
                        TP_Reset_Stroke();
                    }
                }
            }
        }
    }
    else
    {
        TP_Reset_Stroke();
    }
}

/**
 * Convert handwritten 112x112 box into MNIST-aligned 28x28 grayscale vector.
 * Crops to bounding box and scales aspect-preserving into a 20x20 window
 * centered in 28x28 (matching MNIST preprocessing) via 4x4 area supersampling.
 */
void set_box_content(void) {
    for (int index = 0; index < DIGIT_INPUT_COUNT; index++) {
        uint8_t* dst = inference->UserInputs[index].InputData;

        int min_x = BOX_SIZE, max_x = -1;
        int min_y = BOX_SIZE, max_y = -1;
        for (int y = 0; y < BOX_SIZE; y++) {
            for (int x = 0; x < BOX_SIZE; x++) {
                if (box_refs[index].content[y][x]) {
                    if (x < min_x) min_x = x;
                    if (x > max_x) max_x = x;
                    if (y < min_y) min_y = y;
                    if (y > max_y) max_y = y;
                }
            }
        }

        if (max_x < min_x) {
            memset(dst, 0, INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE);
            inference->UserInputs[index].HasStroke = false;
            continue;
        }

        inference->UserInputs[index].HasStroke = true;

        int bw = max_x - min_x + 1;
        int bh = max_y - min_y + 1;
        int side = (bw > bh) ? bw : bh;

        if (side >= 18) {
            // MNIST-style: fit max(bw, bh) into 20x20 centered in 28x28
            const float scale = (float)side / 20.0f;
            const float cx = 0.5f * (float)(min_x + max_x + 1);
            const float cy = 0.5f * (float)(min_y + max_y + 1);

            for (int r = 0; r < INPUT_IMAGE_SIZE; r++) {
                for (int c = 0; c < INPUT_IMAGE_SIZE; c++) {
                    int hits = 0;
                    for (int sy = 0; sy < 4; sy++) {
                        float y_src = cy + ((float)r + (sy + 0.5f) * 0.25f - 14.0f) * scale;
                        int iy = (int)floorf(y_src);
                        if (iy < 0 || iy >= BOX_SIZE) continue;
                        for (int sx = 0; sx < 4; sx++) {
                            float x_src = cx + ((float)c + (sx + 0.5f) * 0.25f - 14.0f) * scale;
                            int ix = (int)floorf(x_src);
                            if (ix >= 0 && ix < BOX_SIZE && box_refs[index].content[iy][ix]) {
                                hits++;
                            }
                        }
                    }
                    dst[r * INPUT_IMAGE_SIZE + c] = (uint8_t)((hits * 255) / 16);
                }
            }
        } else {
            // Fallback for very small marks: direct 4x4 block averaging
            for (int i = 0; i < INPUT_IMAGE_SIZE; i++) {
                for (int j = 0; j < INPUT_IMAGE_SIZE; j++) {
                    int sum = 0;
                    for (int wi = 0; wi < WINDOW_SIZE; wi++) {
                        for (int wj = 0; wj < WINDOW_SIZE; wj++) {
                            sum += box_refs[index].content[i * WINDOW_SIZE + wi][j * WINDOW_SIZE + wj];
                        }
                    }
                    dst[i * INPUT_IMAGE_SIZE + j] = (uint8_t)((sum * 255) / (WINDOW_SIZE * WINDOW_SIZE));
                }
            }
        }
    }
}

/**
 * Check if point falls in any drawing box
 */
int find_box_by_point(void)
{
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        if (box_refs[i].start_x + BOX_PADDING <= sTP_Draw.Xpoint &&
            sTP_Draw.Xpoint <= box_refs[i].end_x - BOX_PADDING &&
            box_refs[i].start_y + BOX_PADDING <= sTP_Draw.Ypoint &&
            sTP_Draw.Ypoint <= box_refs[i].end_y - BOX_PADDING) {
            return i;
        }
    }
    return -1;
}

/**
 * Erase drawn contents inside all boxes and reset labels
 */
void clear_drawing(void)
{
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        GUI_DrawRectangle(box_refs[i].start_x, box_refs[i].start_y,
                          box_refs[i].end_x, box_refs[i].end_y,
                          WHITE, DRAW_FULL, DOT_PIXEL_1X1);
        GUI_DrawRectangle(box_refs[i].start_x - BORDER_THICKNESS,
                          box_refs[i].start_y - 20,
                          box_refs[i].end_x + BORDER_THICKNESS,
                          box_refs[i].start_y - BORDER_THICKNESS - 1,
                          WHITE, DRAW_FULL, DOT_PIXEL_1X1);
        memset(box_refs[i].content, 0, sizeof(box_refs[i].content));

        if (inference != NULL) {
            memset(inference->UserInputs[i].InputData, 0, INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE);
            inference->UserInputs[i].PredictedDigit = -1;
            inference->UserInputs[i].HasStroke = false;
        }
    }
    GUI_DrawRectangle(10, STATUS_Y0, sLCD_DIS.LCD_Dis_Column - 10, STATUS_Y1,
                      WHITE, DRAW_FULL, DOT_PIXEL_1X1);
    TP_Reset_Draw_Filter();
}

/**
 * Draw inference result centered right above each box
 */
void draw_inference_result(void)
{
    if (inference == NULL) return;
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        GUI_DrawRectangle(box_refs[i].start_x - BORDER_THICKNESS,
                          box_refs[i].start_y - 20,
                          box_refs[i].end_x + BORDER_THICKNESS,
                          box_refs[i].start_y - BORDER_THICKNESS - 1,
                          WHITE, DRAW_FULL, DOT_PIXEL_1X1);
        int8_t pred = inference->UserInputs[i].PredictedDigit;
        if (pred >= 0) {
            char result[20];
            if (pred == UNKNOWN_PREDICTION) {
                snprintf(result, sizeof(result), "Pred: -");
            } else {
                snprintf(result, sizeof(result), "Pred: %d", pred);
            }
            draw_centered_text(box_refs[i].start_x, box_refs[i].start_y - 20,
                               BOX_SIZE, 16, result, &Font12, WHITE, BLUE);
        }
    }
}

void reset_inference(INFERENCE* _inference)
{
    if (_inference != NULL) {
        inference = _inference;
    }
    if (inference == NULL) return;

    inference->IsProcessing = false;
    inference->RequestExit = false;
    inference->StatusDirty = false;
    inference->StatusColor = BLACK;
    inference->StatusMsg[0] = '\0';

    for (int i = 0; i < DIGIT_INPUT_COUNT; i++) {
        memset(inference->UserInputs[i].InputData, 0, INPUT_IMAGE_SIZE * INPUT_IMAGE_SIZE);
        inference->UserInputs[i].PredictedDigit = -1;
        inference->UserInputs[i].HasStroke = false;
    }
}

void init_gui(void)
{
    LCD_Clear(LCD_BACKGROUND);
    TP_Scan(0);

    // Add BORDER_THICKNESS so outer left/right borders are symmetrically centered
    start_x = (sLCD_DIS.LCD_Dis_Column - total_width) / 2 + BORDER_THICKNESS;
    TP_Reset_Draw_Filter();
    sTP_DEV.chStatus = 0;

    if (inference != NULL) {
        reset_inference(NULL);
    }

    sTP_Draw.Color = BLACK;

    // Centered header title & subtitle
    draw_centered_text(0, 10, sLCD_DIS.LCD_Dis_Column, Font24.Height,
                       gui_title, &Font24, WHITE, RED);
    draw_centered_text(0, 38, sLCD_DIS.LCD_Dis_Column, Font16.Height,
                       gui_subtitle, &Font16, WHITE, BLACK);

    // Draw DIGIT_INPUT_COUNT (3) boxes with black border and white interior
    for (int i = 0; i < DIGIT_INPUT_COUNT; i++)
    {
        int x = start_x + i * (BOX_SIZE + 2 * BORDER_THICKNESS + SPACE_BETWEEN_BOXES);
        int y = start_y;

        GUI_DrawRectangle(x - BORDER_THICKNESS, y - BORDER_THICKNESS,
                          x + BOX_SIZE + BORDER_THICKNESS, y + BOX_SIZE + BORDER_THICKNESS,
                          BLACK, DRAW_FULL, DOT_PIXEL_1X1);
        GUI_DrawRectangle(x, y, x + BOX_SIZE, y + BOX_SIZE,
                          WHITE, DRAW_FULL, DOT_PIXEL_1X1);

        box_refs[i].start_x = x;
        box_refs[i].start_y = y;
        box_refs[i].end_x = x + BOX_SIZE;
        box_refs[i].end_y = y + BOX_SIZE;
        memset(box_refs[i].content, 0, sizeof(box_refs[i].content));
    }

    // Buttons: LOGIN and CLEAR (horizontally centered pair, centered labels)
    int buttons_total_width = 2 * BTN_WIDTH + BTN_SPACE;
    login_btn_x = (sLCD_DIS.LCD_Dis_Column - buttons_total_width) / 2;
    clear_btn_x = login_btn_x + BTN_WIDTH + BTN_SPACE;

    GUI_DrawRectangle(login_btn_x, BTN_Y, login_btn_x + BTN_WIDTH, BTN_Y + BTN_HEIGHT,
                      BLUE, DRAW_FULL, DOT_PIXEL_1X1);
    draw_centered_text(login_btn_x, BTN_Y, BTN_WIDTH, BTN_HEIGHT,
                       "LOGIN", &Font20, BLUE, WHITE);

    GUI_DrawRectangle(clear_btn_x, BTN_Y, clear_btn_x + BTN_WIDTH, BTN_Y + BTN_HEIGHT,
                      RED, DRAW_FULL, DOT_PIXEL_1X1);
    draw_centered_text(clear_btn_x, BTN_Y, BTN_WIDTH, BTN_HEIGHT,
                       "CLEAR", &Font20, RED, WHITE);
}

/********************************************************************************
function: Touch pad initialization
********************************************************************************/
void TP_Init(LCD_SCAN_DIR Lcd_ScanDir)
{
    DEV_Digital_Write(TP_CS_PIN, 1);

    sTP_DEV.TP_Scan_Dir = Lcd_ScanDir;
    sTP_DEV.Z1 = 0;

    TP_Read_ADC_XY(&sTP_DEV.Xpoint, &sTP_DEV.Ypoint);
}
