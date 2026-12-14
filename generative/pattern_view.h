/* SPDX-License-Identifier: GPL-3.0-only
 * Pure integer viewport math. No framebuffer, allocation, or transport edits.
 */
#ifndef GENERATIVE_PATTERN_VIEW_H
#define GENERATIVE_PATTERN_VIEW_H
#include "pattern.h"
typedef struct {unsigned first,length,bar;} gv_time;
static gv_time gv_window(const gp_pattern *p,unsigned bars,unsigned focus){
    unsigned bar=gp_length(1,p->beats,p->unit),total=gp_length(p->bars,p->beats,p->unit);
    if(!bar||!total)return (gv_time){0,0,0};
    if(!bars||bars>p->bars)bars=p->bars;
    unsigned span=bars*bar;
    if(focus>=total)focus=total-1u;
    unsigned first=(focus/span)*span;
    if(first+span>total)span=total-first;
    return (gv_time){first,span,bar};
}
/* Clip note interval to viewport before scaling. A visible note is at least
 * one pixel, including sub-pixel events and notes crossing page boundaries. */
static int gv_rect(gv_time v,gg_note n,unsigned width,unsigned *x,unsigned *w){
    unsigned a=n.start,b=(unsigned)n.start+n.dur,end=v.first+v.length;
    if(!v.length||!width||!n.dur||b<=v.first||a>=end)return 0;
    if(a<v.first)a=v.first;
    if(b>end)b=end;
    *x=(a-v.first)*width/v.length;
    unsigned z=((b-v.first)*width+v.length-1u)/v.length;
    if(z>width)z=width;
    *w=z-*x;
    return *w!=0;
}
static unsigned gv_pitch_low(unsigned pitch){
    /* An octave around the selected note, clamped at the MIDI edges. */
    unsigned low=pitch>5u?pitch-5u:0;
    return low>116u?116u:low;
}
#endif
