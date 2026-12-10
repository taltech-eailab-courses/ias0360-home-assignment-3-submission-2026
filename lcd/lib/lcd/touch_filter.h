#pragma once
#ifdef __cplusplus
#define TOUCH_FN static constexpr
#else
#define TOUCH_FN static inline
#endif
typedef struct {
    int x,y,candidate_x,candidate_y,count,ready;
} TouchFilter;
TOUCH_FN int touch_abs(int value) { return value<0?-value:value; }
TOUCH_FN int touch_accept(TouchFilter *f,int x,int y,int valid,int down) {
    if(!down){f->count=0;f->ready=0;return 0;}
    if(!valid){f->count=0;return 0;}
    if(f->ready && touch_abs(x-f->x)<=32 && touch_abs(y-f->y)<=32){
        f->x=x;f->y=y;f->count=0;return 1;
    }
    if(f->count && touch_abs(x-f->candidate_x)<=12 && touch_abs(y-f->candidate_y)<=12){
        f->x=x;f->y=y;f->ready=1;f->count=0;return 1;
    }
    f->candidate_x=x;f->candidate_y=y;f->count=1;return 0;
}
#undef TOUCH_FN
