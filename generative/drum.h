/* SPDX-License-Identifier: GPL-3.0-only
 * GENERATIVE unified 16-pad kit prototype. Exact GM note mapping; per-pad
 * timbre and independent per-hit state using the imported classic kernels.
 * Host-only until integrated with the FM1 voice allocator and DRUM-AC.
 */
#ifndef GENERATIVE_DRUM_H
#define GENERATIVE_DRUM_H
#include "../firmware/src/classic/classic_api.h"
/* The target single translation unit already supplies freestanding libc. */
#if !defined(MASHINA_GENERATIVE_TARGET) || !MASHINA_GENERATIVE_TARGET
#include <string.h>
#endif
#define GD_PADS 16u
#define GD_VOICES 12u
#define GD_TRACKS 4u
#define GD_BLOCK 32u
enum { GD_KICK, GD_SNARE, GD_CLAP, GD_RIM, GD_CH, GD_OH, GD_PEDAL, GD_RIDE,
       GD_CRASH, GD_SPLASH, GD_LT, GD_MT, GD_HT, GD_COWBELL, GD_SHAKER, GD_CLAVE };
enum { GD_AC=7, GD_808=8, GD_909=9 };
typedef struct {uint8_t model,kind,level,pan,edit[UD_CLASSIC_COUNT];} gd_pad;
typedef struct {gd_pad pad[GD_PADS];} gd_kit;
typedef struct {
    ud_classic_state_t state;
    uint8_t active,pad,model,level,pan,fade,track;
    uint32_t age;
} gd_hit;
typedef struct {gd_hit hit[GD_VOICES];uint32_t serial,seed;} gd_engine;
static const uint8_t gd_note[GD_PADS]={36,38,39,37,42,46,44,51,49,55,45,47,50,56,70,75};
/* Imported classic_hit.h enum order, guarded in the regression. */
static const uint8_t gd_909_kind[GD_PADS]={0,1,6,5,7,8,13,10,9,15,2,3,4,12,10,5};
static const uint8_t gd_808_kind[GD_PADS]={0,1,11,8,13,14,13,15,15,15,2,3,4,12,10,9};
static unsigned gd_index(unsigned note){
    unsigned i;for(i=0;i<GD_PADS;i++)if(gd_note[i]==note)return i;return GD_PADS;
}
static void gd_default(gd_kit *k,unsigned vintage){
    unsigned i;const uint8_t neutral[UD_CLASSIC_COUNT]=UD_CLASSIC_DEFAULTS;
    for(i=0;i<GD_PADS;i++){
        gd_pad *p=&k->pad[i];unsigned use8=i>=GD_COWBELL||(vintage&&i<=GD_RIM)||(vintage&&i>=GD_LT&&i<=GD_HT);
        p->model=(uint8_t)(use8?GD_808:GD_909);
        p->kind=use8?gd_808_kind[i]:gd_909_kind[i];
        p->level=100;p->pan=64;memcpy(p->edit,neutral,sizeof neutral);
    }
}
/* One visible engine, not sixteen separate presets. This is an alternate
 * tweakable kit starting point, not a claim of acoustic drum fidelity. */
static void gd_natural(gd_kit *k){
    gd_default(k,0);
    k->pad[GD_KICK].edit[4]=76;k->pad[GD_KICK].edit[5]=48;
    k->pad[GD_SNARE].edit[4]=78;k->pad[GD_SNARE].edit[5]=72;
    for(unsigned i=GD_LT;i<=GD_HT;i++){k->pad[i].edit[1]=48;k->pad[i].edit[4]=82;}
    k->pad[GD_RIDE].edit[1]=80;k->pad[GD_CRASH].edit[1]=76;
    k->pad[GD_OH].edit[1]=55;k->pad[GD_CH].level=84;
}
/* AC body voicings are delegated to the inherited synth allocator.
 * Native AC kind values: kick, snare, low/mid/high tom. */
static int gd_ac_kind(unsigned pad){
    switch(pad){case GD_KICK:return 0;case GD_SNARE:return 1;
    case GD_LT:return 6;case GD_MT:return 7;case GD_HT:return 8;default:return -1;}
}
static void gd_acoustic(gd_kit *k){
    gd_natural(k);
    for(unsigned i=0;i<GD_PADS;i++){
        int kind=gd_ac_kind(i);
        if(kind>=0){k->pad[i].model=GD_AC;k->pad[i].kind=(uint8_t)kind;}
    }
}
static int gd_valid(const gd_kit *k){
    if(!k)return 0;
    for(unsigned i=0;i<GD_PADS;i++){
        const gd_pad *p=&k->pad[i];
        if(p->level>127||p->pan>127)return 0;
        if(p->model==GD_AC){if((int)p->kind!=gd_ac_kind(i))return 0;}
        else if((p->model!=GD_808&&p->model!=GD_909)||p->kind>=16)return 0;
        for(unsigned j=0;j<UD_CLASSIC_COUNT;j++)if(p->edit[j]>127)return 0;
    }return 1;
}
static void gd_init(gd_engine *e,uint32_t seed){memset(e,0,sizeof *e);e->seed=seed;}
static uint32_t gd_rng(gd_engine *e){
    uint32_t x=e->seed?e->seed:0xa341316cu;
    x^=x<<13;x^=x>>17;x^=x<<5;return e->seed=x;
}
/* Core-0 foreground/audio owner only: imported setup scratch is shared.
 * A closed or pedal hat chokes open hats with a one-block fade.
 * Pool exhaustion prefers releasing/choked hits, then the oldest hit. */
static int gd_trigger_on(gd_engine *e,const gd_kit *k,unsigned track,unsigned note,unsigned velocity){
    unsigned i,pad=gd_index(note),slot=GD_VOICES;
    if(!e||track>=GD_TRACKS||!gd_valid(k)||pad==GD_PADS||!velocity||velocity>127||k->pad[pad].model==GD_AC)return 0;
    if(pad==GD_CH||pad==GD_PEDAL)for(i=0;i<GD_VOICES;i++)
        if(e->hit[i].active&&e->hit[i].track==track&&e->hit[i].pad==GD_OH)e->hit[i].fade=1;
    for(i=0;i<GD_VOICES;i++)if(!e->hit[i].active){slot=i;break;}
    if(slot==GD_VOICES){
        uint32_t oldest=0;
        for(i=0;i<GD_VOICES;i++){
            uint32_t age=e->serial-e->hit[i].age;
            if(slot==GD_VOICES||((e->hit[i].fade!=0)>(e->hit[slot].fade!=0))||
               (e->hit[i].fade==e->hit[slot].fade&&age>oldest)){slot=i;oldest=age;}
        }
    }
    {
        gd_hit *v=&e->hit[slot];const gd_pad *p=&k->pad[pad];
        memset(v,0,sizeof *v);v->pad=(uint8_t)pad;v->model=p->model;v->level=p->level;v->pan=p->pan;
        v->age=++e->serial;v->active=1;v->track=(uint8_t)track;
        if(p->model==GD_808)ud_classic_start8(&v->state,p->kind,velocity,gd_rng(e),p->edit,0);
        else ud_classic_start9(&v->state,p->kind,velocity,gd_rng(e),p->edit,0);
    }return 1;
}
static int gd_trigger(gd_engine *e,const gd_kit *k,unsigned note,unsigned velocity){
    return gd_trigger_on(e,k,0,note,velocity);
}
static unsigned gd_render(gd_engine *e,int32_t *stereo,unsigned n){
    unsigned i,j,live=0;
    if(!e||!stereo||!n||n>GD_BLOCK)return 0;
    memset(stereo,0,2u*n*sizeof *stereo);
    for(i=0;i<GD_VOICES;i++){
        gd_hit *v=&e->hit[i];int32_t mono[GD_BLOCK];int active;
        if(!v->active)continue;
        active=v->model==GD_808?ud_classic_render8(&v->state,mono,n):ud_classic_render9(&v->state,mono,n);
        for(j=0;j<n;j++){
            int32_t x=mono[j]*v->level/127;
            if(v->fade)x=x*(int32_t)(n-1u-j)/(int32_t)n;
            stereo[2u*j]+=x*(127-v->pan)/127;
            stereo[2u*j+1]+=x*v->pan/127;
        }
        v->active=(uint8_t)(active&&!v->fade);live+=v->active;
    }return live;
}
#endif
