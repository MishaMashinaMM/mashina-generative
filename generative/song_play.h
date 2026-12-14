/* SPDX-License-Identifier: GPL-3.0-only
 * Foreground-prefetched song transport, over static pattern references.
 * Caller owns two event images, one reusable decode workspace, and immutable
 * song rows. No flash calls or composition decisions in the audio consumer.
 * Native concurrent publication protocol and RAM overlay still pending.
 */
#ifndef GENERATIVE_SONG_PLAY_H
#define GENERATIVE_SONG_PLAY_H
#include "database.h"
#include "transport.h"
enum { GS_UNDERRUN=-20, GS_CHANGED=-21 };
typedef struct {
    ss_store *store;
    const gb_song *song;
    gt_route routes[GG_TRACKS];
    uint8_t drum_mask,midi_strict;
    uint32_t generation;
    gt_image image[2];
    uint16_t row,repeat,pass,next_row;
    uint8_t slot,next_ready,running,prepared;
    int error;
    gt_clock clock;
} gs_player;
/* The row override takes precedence over song BPM. Pattern BPM belongs to
 * standalone playback. Drum tracks keep their exact GM pitches. */
static int gs_load(gs_player *p,unsigned row,unsigned slot,gp_pattern *scratch,uint8_t *wire,size_t cap){
    gt_route route[GG_TRACKS];int rc;
    if(!gb_ready(p->store)||p->store->cur.gen!=p->generation)return GS_CHANGED;
    if(row>=p->song->count)return SS_BAD;
    gb_row r=p->song->rows[row];
    rc=gb_load_pattern(p->store,r.pattern,scratch,wire,cap);if(rc)return rc;
    scratch->bpm=r.bpm?r.bpm:p->song->bpm;
    for(unsigned t=0;t<GG_TRACKS;t++){
        route[t]=p->routes[t];
        if(p->drum_mask&(1u<<t))route[t].transpose=0;
        else{
            int x=route[t].transpose+r.transpose;
            /* The effective transpose must fit the existing transport API.
             * Refuse instead of silently clamping musical pitch. */
            if(x< -36||x>36)return SS_BAD;
            route[t].transpose=(int8_t)x;
        }
    }
    rc=gt_prepare(&p->image[slot],scratch,route);
    if(!rc&&p->midi_strict&&!gt_midi_compatible(&p->image[slot],route))return SS_BAD;
    return rc==GG_OK?SS_OK:rc==GG_FULL?SS_FULL:SS_BAD;
}
static int gs_has_next(const gs_player *p){
    return p->row+1u<p->song->count||p->song->loop||p->pass+1u<p->song->passes;
}
static unsigned gs_follow(const gs_player *p){return p->row+1u<p->song->count?p->row+1u:0u;}
/* Foreground only. Caller must not modify song/store during play; mutation
 * is rejected on service, not polled via flash in the audio callback.
 * For a one-row song the current image can be reused without prefetch. */
static int gs_prefetch(gs_player *p,gp_pattern *scratch,uint8_t *wire,size_t cap){
    int rc;unsigned next;
    if(!p||!p->running)return SS_BAD;
    if(!gb_ready(p->store)||p->store->cur.gen!=p->generation)return GS_CHANGED;
    if(!gs_has_next(p))return SS_OK;
    next=gs_follow(p);
    if(next==p->row||p->next_ready)return SS_OK;
    rc=gs_load(p,next,p->slot^1u,scratch,wire,cap);
    if(rc)return rc;
    p->next_row=(uint16_t)next;p->next_ready=1;
    return SS_OK;
}
static void gs_stop(gs_player *p,gt_sink sink,void *ctx){
    if(!p||!sink)return;
    gt_stop(&p->clock,sink,ctx);p->running=p->next_ready=p->prepared=0;
}
/* Separate foreground preparation and audio-owner start. */
static int gs_prepare(gs_player *p,ss_store *store,const gb_song *song,const gt_route routes[4],
                    unsigned drum_mask,gp_pattern *scratch,uint8_t *wire,size_t cap){
    int rc;
    if(!p||p->running||!gb_ready(store)||!song||!song->rows||!song->count||song->count>GB_ROWS||
       song->bpm<20||song->bpm>300||!song->passes||song->passes>127||song->loop>1||
       !routes||(drum_mask&~15u)||
       !scratch||!wire||!p->image[0].events||!p->image[1].events||
       p->image[0].events==p->image[1].events)return SS_BAD;
    for(unsigned i=0;i<song->count;i++)if(!gb_row_ok(song->rows[i]))return SS_BAD;
    p->store=store;p->song=song;p->drum_mask=(uint8_t)drum_mask;p->generation=store->cur.gen;
    memcpy(p->routes,routes,sizeof p->routes);p->slot=0;p->row=p->repeat=p->pass=0;
    p->prepared=p->next_ready=0;p->error=0;
    rc=gs_load(p,0,0,scratch,wire,cap);if(rc)return rc;
    /* Prepare the first transition before any audible events. */
    p->running=1;rc=gs_prefetch(p,scratch,wire,cap);
    p->running=0;
    if(rc){p->next_ready=0;return rc;}
    p->prepared=1;return SS_OK;
}
static int gs_begin(gs_player *p,unsigned sample_rate,gt_sink sink,void *ctx){
    int rc;
    if(!p||p->running||!p->prepared)return SS_BAD;
    memset(&p->clock,0,sizeof p->clock);
    rc=gt_start(&p->clock,&p->image[0],sample_rate,1,sink,ctx);
    p->prepared=0;
    if(rc){p->next_ready=0;return SS_BAD;}
    p->running=1;return SS_OK;
}
static int gs_start(gs_player *p,ss_store *store,const gb_song *song,const gt_route routes[4],
                    unsigned drum_mask,unsigned sample_rate,gp_pattern *scratch,uint8_t *wire,size_t cap,
                    gt_sink sink,void *ctx){
    int rc=gs_prepare(p,store,song,routes,drum_mask,scratch,wire,cap);
    return rc?rc:gs_begin(p,sample_rate,sink,ctx);
}
/* Consumer only. No store or row payload reads beyond immutable RAM rows.
 * Carry fractional phase across equal-tempo boundaries. At a tempo change,
 * convert residual tick phase to the new rate using rounded-down integer
 * arithmetic (error < one phase unit, far below one sample). Dispatch
 * remains quantized to audio block boundaries, as in pattern transport. */
static int gs_advance(gs_player *p,unsigned frames,gt_sink sink,void *ctx){
    if(!p||!sink||!frames||frames>128u)return SS_BAD;
    if(!p->running)return SS_OK;
    gt_clock *c=&p->clock;
    while(frames&&p->running){
        uint32_t f=c->phase+frames*c->rate,target=c->tick+f/c->den;
        if(target<c->image->length){
            c->phase=f%c->den;c->tick=(uint16_t)target;gt_emit(c,target,sink,ctx);break;
        }
        /* Reaching the end within this block implies the remaining ticks
         * times den is bounded by phase + frames*rate, so no 32-bit overflow. */
        uint32_t remaining=(uint32_t)c->image->length-c->tick;
        uint32_t need=remaining*c->den-c->phase;
        unsigned take=(need+c->rate-1u)/c->rate;
        if(!take||take>frames){p->error=SS_BAD;gs_stop(p,sink,ctx);return p->error;}
        c->phase=c->phase+take*c->rate-remaining*c->den;frames-=take;
        gt_emit(c,c->image->length,sink,ctx);
        if(++p->repeat>=p->song->rows[p->row].repeat){
            p->repeat=0;
            if(!gs_has_next(p)){gs_stop(p,sink,ctx);break;}
            unsigned next=gs_follow(p);
            if(next==0&&!p->song->loop)p->pass++;
            if(next!=p->row){
                if(!p->next_ready||p->next_row!=next){
                    p->error=GS_UNDERRUN;gs_stop(p,sink,ctx);return p->error;
                }
                p->slot^=1u;p->next_ready=0;p->row=(uint16_t)next;
                uint32_t old=c->rate,new_rate=(uint32_t)p->image[p->slot].bpm*GG_PPQN;
                if(old!=new_rate)c->phase=(uint32_t)((c->phase*(new_rate/GG_PPQN))/(old/GG_PPQN));
                c->rate=new_rate;c->image=&p->image[p->slot];
            }
        }
        c->pos=0;c->tick=0;gt_emit(c,0,sink,ctx);
    }
    return SS_OK;
}
#endif
