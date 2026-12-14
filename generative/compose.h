/* SPDX-License-Identifier: GPL-3.0-only
 * GENERATIVE first portable composition core. No HAL, heap, audio or I/O.
 * All musical decisions occur in the foreground at generation time.
 * Notes use the same six-byte in-memory layout as STUDIO sm_note.
 * Prototype rules/seed version 1; no persistent wire format yet.
 */
#ifndef GENERATIVE_COMPOSE_H
#define GENERATIVE_COMPOSE_H
#include <stdint.h>
#include <stddef.h>
#define GG_TRACKS 4u
#define GG_PPQN 480u
#define GG_BARS 32u
#define GG_VERSION 1u
enum { GG_OK=0, GG_INVALID=-1, GG_FULL=-2 };
enum { GG_OFF, GG_BASS, GG_LEAD, GG_PAD, GG_CHORD, GG_ARP, GG_COUNTER, GG_TEXTURE, GG_DRUMS, GG_ROLE_N };
enum { GG_MAJOR, GG_MINOR, GG_DORIAN, GG_MIXOLYDIAN, GG_PHRYGIAN, GG_LYDIAN, GG_LOCRIAN, GG_SCALE_N };
typedef struct { uint16_t start,dur; uint8_t pitch,vel; } gg_note;
typedef struct {
    uint32_t seed;
    uint8_t root,scale,bars,beats,unit; /* meter numerator, denominator (4 or 8) */
    uint8_t harmony,changes; /* percent; seventh-chord chance, chord-change chance */
} gg_global;
typedef struct {
    uint8_t role,low,high,density,playfulness,gate,velocity,dynamics;
} gg_part;
typedef struct { uint8_t degree[GG_BARS],tones[GG_BARS]; uint16_t bar_ticks,length; } gg_harmony;
typedef struct { gg_note *notes; size_t capacity,count; } gg_buffer;
static const uint8_t gg_scales[GG_SCALE_N][7]={
    {0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,3,5,7,9,10},
    {0,2,4,5,7,9,10},{0,1,3,5,7,8,10},{0,2,4,6,7,9,11},{0,1,3,5,6,8,10}
};
static uint32_t gg_rng(uint32_t *s){
    uint32_t x=*s; if(!x)x=0x6d2b79f5u;
    x^=x<<13; x^=x>>17; x^=x<<5; return *s=x;
}
static unsigned gg_rand(uint32_t *s,unsigned n){ return gg_rng(s)%n; }
static uint32_t gg_stream(uint32_t seed,unsigned tag){
    uint32_t x=seed^(0x9e3779b9u*(tag+1u));
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
    return x?x:1u;
}
static int gg_global_ok(const gg_global *g){
    if(!g||g->root>11||g->scale>=GG_SCALE_N||!g->bars||g->bars>GG_BARS||
       !g->beats||g->beats>12||(g->unit!=4&&g->unit!=8)||g->harmony>100||g->changes>100)return 0;
    return (uint32_t)g->bars*g->beats*GG_PPQN*4u/g->unit<=65535u;
}
static int gg_part_ok(const gg_part *p){
    return p&&p->role<GG_ROLE_N&&p->low<=p->high&&p->high<128&&p->density<=100&&
        p->playfulness<=100&&p->gate>=1&&p->gate<=100&&p->velocity>=1&&p->velocity<=127&&p->dynamics<=100;
}
static int gg_harmonize(const gg_global *g,gg_harmony *h){
    static const uint8_t next[7][6]={{3,4,5,1,0,4},{4,4,0,6,3,5},{5,3,4,0,1,5},
        {4,0,1,5,4,0},{0,0,5,0,3,5},{3,1,4,0,2,4},{0,0,5,4,0,2}};
    uint32_t rng; unsigned b; uint8_t d=0;
    if(!gg_global_ok(g)||!h)return GG_INVALID;
    rng=gg_stream(g->seed,0);
    h->bar_ticks=(uint16_t)(g->beats*GG_PPQN*4u/g->unit);
    h->length=(uint16_t)((uint32_t)h->bar_ticks*g->bars);
    for(b=0;b<GG_BARS;b++){
        if(b>=g->bars){h->degree[b]=0;h->tones[b]=0;continue;}
        if(b&&gg_rand(&rng,100)<g->changes)d=next[d][gg_rand(&rng,6)];
        h->degree[b]=d;
        h->tones[b]=(uint8_t)(gg_rand(&rng,100)<g->harmony?4u:3u);
    }
    return GG_OK;
}
static int gg_harmony_ok(const gg_global *g,const gg_harmony *h){
    unsigned b; if(!gg_global_ok(g)||!h||h->bar_ticks!=g->beats*GG_PPQN*4u/g->unit||
        h->length!=(uint32_t)h->bar_ticks*g->bars)return 0;
    for(b=0;b<g->bars;b++)if(h->degree[b]>6||(h->tones[b]!=3&&h->tones[b]!=4))return 0;
    return 1;
}
static int gg_pitch(const gg_global *g,const gg_part *p,unsigned degree,int target){
    unsigned pc=(g->root+gg_scales[g->scale][degree%7u])%12u;
    int k,best=-1,dist=1000;
    for(k=p->low;k<=p->high;k++)if((unsigned)k%12u==pc){
        int d=k-target;if(d<0)d=-d;
        if(d<dist){best=k;dist=d;}
    }
    return best;
}
static unsigned gg_vel(const gg_part *p,uint32_t *rng,int accent){
    int spread=p->dynamics*32/100;
    int v=p->velocity+accent+(int)gg_rand(rng,(unsigned)(2*spread+1))-spread;
    return (unsigned)(v<1?1:v>127?127:v);
}
/* Emit once for counting, once for writing; no partial output on GG_FULL. */
typedef struct { gg_note *out; size_t n; } gg_writer;
static void gg_emit(gg_writer *w,unsigned at,unsigned dur,int pitch,unsigned vel,unsigned end){
    if(pitch<0||pitch>127||at>=end||!dur)return;
    if(dur>end-at)dur=end-at;
    if(w->out)w->out[w->n]=(gg_note){(uint16_t)at,(uint16_t)dur,(uint8_t)pitch,(uint8_t)vel};
    w->n++;
}
static void gg_drum(gg_writer *w,const gg_part *p,uint32_t *rng,unsigned at,unsigned step,unsigned beat_steps,unsigned len){
    unsigned d=p->density,play=p->playfulness,beat=step/beat_steps,pos=step%beat_steps;
    unsigned dur=60; /* fixed one-shot trigger length, clipped by pattern boundary */
    if(!pos){
        if((beat%2u==0&&gg_rand(rng,100)<d)||(beat%2u&&gg_rand(rng,100)<d*play/100u))
            gg_emit(w,at,dur,36,gg_vel(p,rng,10),len);
        if(beat%2u&&gg_rand(rng,100)<d)gg_emit(w,at,dur,38,gg_vel(p,rng,6),len);
    }else if(gg_rand(rng,100)<d*play/200u)gg_emit(w,at,dur,36,gg_vel(p,rng,-9),len);
    if(gg_rand(rng,100)<d*(pos%2u?play:100u)/100u){
        int hat=gg_rand(rng,100)<play/5u?46:42;
        gg_emit(w,at,dur,hat,gg_vel(p,rng,pos?-9:0),len);
    }
}
static size_t gg_run(const gg_global *g,const gg_harmony *h,const gg_part *p,unsigned track,gg_note *out){
    gg_writer w={out,0}; uint32_t rng=gg_stream(g->seed,track+1u);
    unsigned b,s,step_ticks=120,steps=h->bar_ticks/step_ticks,beat_steps=(GG_PPQN*4u/g->unit)/step_ticks;
    int center=((int)p->low+p->high)/2,prev=center;
    if(p->role==GG_OFF||!p->density)return 0;
    for(b=0;b<g->bars;b++){
        unsigned chord=h->degree[b],base=b*h->bar_ticks;
        unsigned tones=h->tones[b];
        for(s=0;s<steps;s++){
            unsigned at=base+s*step_ticks,span=step_ticks,degree=chord,prob=p->density,voice_count=1,j;
            int target=prev;
            if(p->role==GG_DRUMS){gg_drum(&w,p,&rng,at,s,beat_steps,h->length);continue;}
            switch(p->role){
            case GG_BASS:
                if(s%beat_steps)prob=prob*p->playfulness/100u;
                if(s%beat_steps&&gg_rand(&rng,100)<p->playfulness)degree+=gg_rand(&rng,7);
                else if(s&&gg_rand(&rng,100)<p->playfulness)degree+=4;
                target=center;break;
            case GG_PAD:
                if(s)continue;
                span=h->bar_ticks;voice_count=tones;target=center-7;break;
            case GG_CHORD:
                if(s%beat_steps)prob=prob*p->playfulness/100u;
                voice_count=tones;target=center-7;break;
            case GG_ARP:
                degree+=2u*(s%tones);target=center;break;
            case GG_LEAD:case GG_COUNTER:case GG_TEXTURE:
                if(p->role==GG_COUNTER&&s%beat_steps==0)prob/=3u;
                if(p->role==GG_TEXTURE){prob/=4u;target=center;}
                if(gg_rand(&rng,100)<p->playfulness){degree=gg_rand(&rng,7);target+= (int)gg_rand(&rng,15)-7;}
                else degree+=2u*gg_rand(&rng,tones);
                break;
            default:continue;
            }
            if(gg_rand(&rng,100)>=prob)continue;
            for(j=0;j<voice_count;j++){
                int pitch=gg_pitch(g,p,degree+2u*j,target+(int)j*4);
                unsigned dur=span*p->gate/100u;
                if(pitch<0)continue;
                gg_emit(&w,at,dur?dur:1u,pitch,gg_vel(p,&rng,s%beat_steps?0:5),h->length);
                if(voice_count==1)prev=pitch;
            }
        }
    }
    return w.n;
}
/* Independent per-track random streams allow regeneration of selected tracks.
 * Caller owns the harmony and destination; selected tracks can be left intact.
 * Different track index is a different stream. Sound presets are not inputs.
 */
static int gg_generate_track(const gg_global *g,const gg_harmony *h,const gg_part *p,unsigned track,gg_buffer *buf){
    size_t n;
    if(!gg_harmony_ok(g,h)||!gg_part_ok(p)||track>=GG_TRACKS||!buf||(!buf->notes&&buf->capacity))return GG_INVALID;
    n=gg_run(g,h,p,track,NULL);
    if(n>buf->capacity)return GG_FULL;
    buf->count=gg_run(g,h,p,track,buf->notes);
    return GG_OK;
}
#endif
