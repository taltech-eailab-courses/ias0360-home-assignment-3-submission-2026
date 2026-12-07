#pragma once
#ifdef __cplusplus
extern "C" {
#endif
void capture_touch_init(void);
int capture_touch_read(int *x, int *y);
#ifdef __cplusplus
}
#endif
