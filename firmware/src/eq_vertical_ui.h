/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MS_VERTICAL_UI_H
#define MS_VERTICAL_UI_H
#include <stdint.h>
/* 240x240 LCD, top/header and bottom/footer unchanged. Four independently
 * blitted columns map left to right to K1..K4. */
enum { MS_BAR_W=56, MS_BAR_H=190, MS_BAR_Y=27, MS_BAR_TOP=39,
       MS_BAR_LEN=126, MS_BAR_LEFT=23, MS_BAR_WIDTH=29, MS_BAR_KNOB_Y=172 };
#define MS_BAR_X(c) (3+(int32_t)(c)*59)
enum { MS_BAR_UNIPOLAR, MS_BAR_BIPOLAR, MS_BAR_SELECTOR, MS_BAR_TOGGLE, MS_BAR_TEXT };
typedef struct { int32_t y,height; } ms_bar_geometry;
/* ratio is 0..1000. The interior is kept inside the outline. Bipolar
 * zero is exactly 500, positive fills up and negative fills down. */
static inline ms_bar_geometry ms_bar_geometry_of(unsigned kind,int32_t ratio)
{
    if(ratio<0) ratio=0;
    if(ratio>1000) ratio=1000;
    int32_t lo=MS_BAR_TOP+2,hi=MS_BAR_TOP+MS_BAR_LEN-2;
    int32_t middle=MS_BAR_TOP+MS_BAR_LEN/2;
    ms_bar_geometry g={hi,0};
    if(kind==MS_BAR_UNIPOLAR) {
        g.height=(hi-lo)*ratio/1000; g.y=hi-g.height;
    } else if(kind==MS_BAR_BIPOLAR) {
        int32_t n=ratio-500;
        if(n>=0) { g.height=(middle-lo)*n/500; g.y=middle-g.height; }
        else { g.y=middle+1; g.height=(hi-g.y)*(-n)/500; }
    } else if(kind==MS_BAR_SELECTOR) {
        g.height=5; g.y=hi-g.height-(hi-lo-g.height)*ratio/1000;
    }
    return g;
}
#endif
