// Homework 3: LCD acquisition (Core 1), SD persistence (Core 0).
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include "pico/stdlib.h"
#include "pico/multicore.h"
#include "pico/sync.h"
#include "hardware/rtc.h"
#include "ff.h"
#include "sd_card.h"
#include "f_util.h"
#include "hw_config.h"
#include "LCD_Driver.h"
#include "LCD_GUI.h"
#include "touch_capture.h"
#include "context.h"
#include "lab12_sd.h"
#include "lab12_filters.h"

extern "C" { extern LCD_DIS sLCD_DIS; }
static constexpr int N = 128;
static uint8_t pixels[N*N]; // 0=background, 1=ink
static mutex_t capture_mutex;
static constexpr uint32_t SAVE = 0xA2200011u, LOGOUT = 0xA2200012u;
static constexpr uint32_t SAVE_OK = 0xA2200021u, SAVE_FAIL = 0xA2210000u;
static FATFS fs;
static const char *drive = nullptr;
static bool sd_ready = false;

static bool mount_card() {
    if (!sd_ready) {
        if (!sd_init_driver()) return false;
        sd_card_t *sd = sd_get_by_num(0);
        if (!sd) return false;
        drive = sd_get_drive_prefix(sd);
        if (!drive) return false;
        sd_ready = true;
    }
    return f_mount(&fs, drive, 1) == FR_OK;
}

static FRESULT write_all(FIL *file, const void *data, UINT len)
{
    UINT bw = 0;
    FRESULT fr = f_write(file, data, len, &bw);

    if (fr != FR_OK) {
        return fr;
    }

    if (bw != len) {
        return FR_DISK_ERR;
    }

    return FR_OK;
}

static void le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
}

static void le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFF);
    p[1] = (uint8_t)((v >> 8) & 0xFF);
    p[2] = (uint8_t)((v >> 16) & 0xFF);
    p[3] = (uint8_t)((v >> 24) & 0xFF);
}

static FRESULT write_bitmap_as_bmp(
    FIL *file,
    const uint8_t *bitmap,
    uint32_t width,
    uint32_t height
)
{
    if (file == NULL || bitmap == NULL || width == 0 || height == 0) {
        return FR_INVALID_OBJECT;
    }

    // BMP 24 bits : 3 octets par pixel (B, G, R)
    uint32_t row_bytes_no_pad = width * 3;
    uint32_t row_padding = (4 - (row_bytes_no_pad % 4)) % 4;
    uint32_t row_stride = row_bytes_no_pad + row_padding;
    uint32_t pixel_data_size = row_stride * height;
    uint32_t file_size = 54 + pixel_data_size;

    uint8_t header[54];
    memset(header, 0, sizeof(header));

    // BMP Signature
    header[0] = 'B';
    header[1] = 'M';

    // File size
    le32(&header[2], file_size);

    // Offset to pixels
    le32(&header[10], 54);

    // DIB header size
    le32(&header[14], 40);

    // Width / height
    le32(&header[18], width);
    le32(&header[22], height);

    // Plans
    le16(&header[26], 1);

    // Bits by pixel
    le16(&header[28], 24);

    // Pixel data size
    le32(&header[34], pixel_data_size);

    FRESULT fr = write_all(file, header, sizeof(header));
    if (fr != FR_OK) {
        return fr;
    }

    uint8_t *row = (uint8_t *)malloc(row_stride);
    if (row == NULL) {
        return FR_NOT_ENOUGH_CORE;
    }

    for (int32_t y = (int32_t)height - 1; y >= 0; y--) {

        for (uint32_t x = 0; x < width; x++) {
            uint8_t pixel = bitmap[(uint32_t)y * width + x];

            // 1 = black (drawn), 0 = white
            uint8_t c = pixel ? 0x00 : 0xFF;

            row[x * 3 + 0] = c; // B
            row[x * 3 + 1] = c; // G
            row[x * 3 + 2] = c; // R
        }

        for (uint32_t p = 0; p < row_padding; p++) {
            row[row_bytes_no_pad + p] = 0x00;
        }

        fr = write_all(file, row, row_stride);
        if (fr != FR_OK) {
            free(row);
            return fr;
        }
    }

    free(row);
    return FR_OK;
}



static FRESULT save_capture() {
    if (!mount_card()) return FR_NOT_READY; // Never format the card.
    char dir[64], path[96];
    FRESULT fr = FR_EXIST;
    static unsigned next = 0;
    while (next < 100000u && fr == FR_EXIST) {
        snprintf(dir,sizeof dir,"%s/CAP%05u",drive,next++);
        fr = f_mkdir(dir);
    }
    if (fr != FR_OK) return fr;
    FIL f;
    snprintf(path,sizeof path,"%s/raw.bmp",dir);
    fr = f_open(&f,path,FA_CREATE_NEW|FA_WRITE);
    if (fr != FR_OK) return fr;
    fr = write_bitmap_as_bmp(&f,pixels,N,N);
    FRESULT close_fr = f_close(&f);
    if (fr == FR_OK) fr = close_fr;
    if (fr != FR_OK) return fr;

    snprintf(path,sizeof path,"%s/pixels.csv",dir);
    fr = f_open(&f,path,FA_CREATE_NEW|FA_WRITE);
    if (fr != FR_OK) return fr;
    char row[N*2];
    for (int y=0;y<N && fr==FR_OK;y++) {
        for (int x=0;x<N;x++) {
            row[2*x] = pixels[y*N+x] ? '1' : '0';
            row[2*x+1] = x==N-1 ? '\n' : ',';
        }
        fr = write_all(&f,row,sizeof row);
    }
    close_fr = f_close(&f);
    if (fr == FR_OK) fr = close_fr;
    if (fr != FR_OK) return fr;

    // Diagnostic build: only persist the raw BMP and pixel CSV.
    // Re-enable Lab 1.2 processing individually after repeated saves work.
    return FR_OK;
}

static int width, height, bx, by, menu_x, button_y, save_x, clear_x;
static bool menu_open=false, ink=false;
static bool hit(int x,int y,int x0,int y0,int w,int h) {
    return x>=x0 && x<x0+w && y>=y0 && y<y0+h;
}
static void rectangle(int x,int y,int w,int h,COLOR color) {
    LCD_SetArealColor(x,y,x+w,y+h,color);
}
static void button(int x,int y,int w,const char *label) {
    rectangle(x,y,w,32,BLACK);
    GUI_DisString_EN(x+7,y+6,label,&Font16,BLACK,WHITE);
}
static void status(const char *msg,COLOR color=BLACK) {
    rectangle(3,button_y-27,width-6,23,WHITE);
    GUI_DisString_EN(5,button_y-25,msg,&Font16,WHITE,color);
}
static void draw_menu() {
    rectangle(menu_x,8,90,64,WHITE);
    button(menu_x,8,90,menu_open?"MENU ^":"MENU v");
    if(menu_open) button(menu_x,40,90,"LOGOUT");
}
static void clear_canvas() {
    memset(pixels,0,sizeof pixels); ink=false;
    rectangle(bx-1,by-1,N+2,N+2,BLACK);
    rectangle(bx,by,N,N,WHITE);
}
static void stamp(int x,int y) {
    for(int dy=-1;dy<=1;dy++) for(int dx=-1;dx<=1;dx++) {
        int px=x+dx, py=y+dy;
        if(px<0 || px>=N || py<0 || py>=N) continue;
        if(!pixels[py*N+px]) {
            pixels[py*N+px]=1; ink=true;
            LCD_SetPointlColor(bx+px,by+py,BLACK);
        }
    }
}
static void stroke(int x0,int y0,int x1,int y1) {
    int dx=abs(x1-x0), sx=x0<x1?1:-1;
    int dy=-abs(y1-y0), sy=y0<y1?1:-1, e=dx+dy;
    for(;;) { stamp(x0,y0); if(x0==x1 && y0==y1) break;
        int e2=2*e; if(e2>=dy) { e+=dy; x0+=sx; }
        if(e2<=dx) { e+=dx; y0+=sy; }
    }
}
static void core1_entry() {
    width=sLCD_DIS.LCD_Dis_Column; height=sLCD_DIS.LCD_Dis_Page;
    bx=(width-N)/2; by=76; menu_x=width-96;
    button_y=height-45; save_x=width/2-98; clear_x=width/2+8;
    LCD_Clear(WHITE);
    GUI_DisString_EN(5,12,"DATA CAPTURE",&Font16,WHITE,BLACK);
    draw_menu(); clear_canvas();
    button(save_x,button_y,90,"SAVE"); button(clear_x,button_y,90,"CLEAR");
    status("BMP + CSV test");
    bool held=true, drawing=false; int last_x=0,last_y=0;
    for(;;) {
        int x,y; int touch=capture_touch_read(&x,&y);
        if(touch==0) { held=false; drawing=false; sleep_ms(5); continue; }
        if(touch<0) { drawing=false; sleep_ms(5); continue; }
        bool first=!held; held=true;
        if(first && hit(x,y,menu_x,8,90,32)) {
            menu_open=!menu_open; draw_menu(); drawing=false;
        } else if(first && menu_open && hit(x,y,menu_x,40,90,32)) {
            status("Logging out...");
            multicore_fifo_push_blocking(LOGOUT);
            while(true) tight_loop_contents();
        } else if(first && hit(x,y,save_x,button_y,90,32)) {
            if(!ink) { status("Draw first",RED); continue; }
            status("Saving to SD...");
            // Publish completed writes before Core 0 reads pixels.
            mutex_enter_blocking(&capture_mutex);
            mutex_exit(&capture_mutex);
            multicore_fifo_push_blocking(SAVE);
            uint32_t reply=multicore_fifo_pop_blocking();
            // Core 0 has finished all SD operations before this reply.
            if (reply == SAVE_OK) {
                status("SAVED TO SD", GREEN);
            } else if ((reply & 0xFFFF0000u) == SAVE_FAIL) {
                char error[24];
                snprintf(error, sizeof error, "SD ERROR %u", (unsigned)(reply & 0xFFFFu));
                status(error, RED);
            } else {
                status("FIFO ERROR", RED);
            }
            drawing = false;
            // Require a release before accepting another button press.
            held = true;
        } else if(first && hit(x,y,clear_x,button_y,90,32)) {
            clear_canvas(); status("Draw, then SAVE");
        } else if(hit(x,y,bx,by,N,N) && (first || drawing)) {
            int px=x-bx,py=y-by;
            if(first || !drawing) stamp(px,py); else stroke(last_x,last_y,px,py);
            last_x=px; last_y=py; drawing=true;
        } else { drawing=false; }
        sleep_ms(2);
    }
}
int main() {
    System_Init(); rtc_init(); mutex_init(&capture_mutex);
    LCD_Init(SCAN_DIR_DFT,1000); capture_touch_init();
    multicore_launch_core1(core1_entry);
    for(;;) {
        uint32_t msg=multicore_fifo_pop_blocking();
        if(msg==SAVE) {
            mutex_enter_blocking(&capture_mutex);
            FRESULT fr=save_capture();
            mutex_exit(&capture_mutex);
            if (drive) {
                FRESULT unmount_fr = f_mount(nullptr, drive, 0);
                if (fr == FR_OK) fr = unmount_fr;
            }
            multicore_fifo_push_blocking(fr == FR_OK ? SAVE_OK : (SAVE_FAIL | (uint32_t)fr));
        } else if(msg==LOGOUT) {
            if(drive) f_mount(nullptr,drive,0);
            multicore_reset_core1();
            jump_to_image(APP1_OFFSET);
        }
    }
}
