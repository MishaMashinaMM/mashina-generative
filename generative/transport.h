/* SPDX-License-Identifier: GPL-3.0-only
 * Four-track immutable pattern playback. Prepare in foreground; no flash,
 * RNG or allocation during playback. Sample clock keeps fractional phase.
 * Caller owns event memory, exclusive transport/note ownership and sink.
 */
#ifndef GENERATIVE_TRANSPORT_H
#define GENERATIVE_TRANSPORT_H
#include "pattern.h"
/* 16 tick bits + 2 track + 7 pitch + 7 velocity bits. Explicit packing,
 * independent of compiler bitfield layout; no loss of musical precision. */
typedef struct { uint16_t tick,payload; } gt_event;
_Static_assert(sizeof(gt_event)==4,"compact transport event");
static inline gt_event gt_pack(unsigned tick,unsigned track,unsigned pitch,unsigned vel){
    return (gt_event){(uint16_t)tick,(uint16_t)((track<<14)|(pitch<<7)|vel)};
}
static inline unsigned gt_track(gt_event e){return e.payload>>14;}
static inline unsigned gt_pitch(gt_event e){return (e.payload>>7)&127u;}
static inline unsigned gt_vel(gt_event e){return e.payload&127u;}
typedef struct { uint8_t channel,mute; int8_t transpose; } gt_route;
typedef struct { gt_event *events; size_t capacity,count; uint16_t length,bpm; } gt_image;
typedef void (*gt_sink)(void *,unsigned,unsigned,unsigned);
typedef struct {
    const gt_image *image;
    size_t pos;
    uint32_t rate,den,phase;
    uint16_t tick,remaining;
    uint8_t running,active[GG_TRACKS][16];
} gt_clock;
static int gt_less(gt_event a,gt_event b){
    if(a.tick!=b.tick)return a.tick<b.tick;
    if(!!gt_vel(a)!=!!gt_vel(b))return !gt_vel(a);
    return (a.payload>>7)<(b.payload>>7);
}
static void gt_sift(gt_event *a,size_t n,size_t root){
    while(root<n/2u){
        size_t k=2u*root+1u;gt_event v;
        if(k+1u<n&&gt_less(a[k],a[k+1u]))k++;
        if(!gt_less(a[root],a[k]))break;
        v=a[root];a[root]=a[k];a[k]=v;root=k;
    }
}
static void gt_sort(gt_event *a,size_t n){
    size_t i;for(i=n/2u;i;i--)gt_sift(a,n,i-1u);
    for(i=n;i>1u;i--){gt_event v=a[0];a[0]=a[i-1u];a[i-1u]=v;gt_sift(a,i-1u,0);}
}
/* Reject ambiguous overlapping pitches within a track, including imports.
 * Across tracks the synth receives independent track IDs. The MIDI exporter
 * additionally checks shared-channel ownership. Mutes/transpose are resolved
 * here; the same resolved events can be exported without regeneration. */
static int gt_prepare(gt_image *dst,const gp_pattern *p,const gt_route route[GG_TRACKS]){
    size_t bytes,need=0,i;unsigned modes,t;int rc;
    if(!dst||!route||(!dst->events&&dst->capacity))return GG_INVALID;
    rc=gp_plan(p,&bytes,&modes);if(rc)return rc;
    for(t=0;t<GG_TRACKS;t++){
        const gg_buffer *b=&p->tracks[t];uint16_t until[128]={0};
        if(!route[t].channel||route[t].channel>16||route[t].mute>1||
           route[t].transpose< -36||route[t].transpose>36)return GG_INVALID;
        if(route[t].mute)continue;
        for(i=0;i<b->count;i++){
            gg_note n=b->notes[i];int pitch=(int)n.pitch+route[t].transpose;
            if(pitch<0||pitch>127)continue;
            if(n.start<until[pitch])return GG_INVALID;
            until[pitch]=(uint16_t)(n.start+n.dur);need+=2;
        }
    }
    if(need>dst->capacity)return GG_FULL;
    need=0;
    for(t=0;t<GG_TRACKS;t++)if(!route[t].mute){
        const gg_buffer *b=&p->tracks[t];
        for(i=0;i<b->count;i++){
            gg_note n=b->notes[i];int pitch=(int)n.pitch+route[t].transpose;
            if(pitch<0||pitch>127)continue;
            dst->events[need++]=gt_pack(n.start,t,(unsigned)pitch,n.vel);
            dst->events[need++]=gt_pack(n.start+n.dur,t,(unsigned)pitch,0);
        }
    }
    gt_sort(dst->events,need);dst->count=need;
    dst->length=(uint16_t)gp_length(p->bars,p->beats,p->unit);dst->bpm=p->bpm;
    return GG_OK;
}
/* A MIDI channel has one owner for each pitch. Internal tracks can share
 * channels, but their simultaneous identical notes cannot be represented
 * unambiguously by a MIDI 1.0 stream (or our static MIDI exporter). */
static int gt_midi_compatible(const gt_image *im,const gt_route route[4]){
    uint8_t active[4][16]={{0}};
    if(!im||!route||im->count>im->capacity)return 0;
    for(unsigned t=0;t<4;t++)if(route[t].channel<1||route[t].channel>16)return 0;
    for(size_t i=0;i<im->count;i++){
        gt_event e=im->events[i];unsigned t=gt_track(e),p=gt_pitch(e),mask=1u<<(p&7u);
        if(gt_vel(e)){
            for(unsigned u=0;u<4;u++)
                if(route[t].channel==route[u].channel&&(active[u][p>>3]&mask))return 0;
            active[t][p>>3]|=(uint8_t)mask;
        }else active[t][p>>3]&=(uint8_t)~mask;
    }
    return 1;
}
static void gt_emit(gt_clock *c,unsigned tick,gt_sink sink,void *ctx){
    while(c->pos<c->image->count&&c->image->events[c->pos].tick<=tick){
        gt_event e=c->image->events[c->pos++];
        unsigned t=gt_track(e),p=gt_pitch(e),v=gt_vel(e);
        uint8_t *a=&c->active[t][p>>3],mask=(uint8_t)(1u<<(p&7u));
        if(v)*a|=mask;else *a&=(uint8_t)~mask;
        sink(ctx,t,p,v);
    }
}
static void gt_stop(gt_clock *c,gt_sink sink,void *ctx){
    unsigned t,p;if(!c||!sink)return;
    for(t=0;t<GG_TRACKS;t++)for(p=0;p<128;p++)if(c->active[t][p>>3]&(1u<<(p&7u)))sink(ctx,t,p,0);
    memset(c->active,0,sizeof c->active);c->running=0;
}
/* passes=0 loops forever; 1 once; >1 finite repeat count. Init emits tick 0.
 * Clock is zero-initialized before first use. Stop old playback before start.
 */
static int gt_start(gt_clock *c,const gt_image *im,unsigned sample_rate,unsigned passes,gt_sink sink,void *ctx){
    if(!c||c->running||!im||!im->length||im->bpm<20||im->bpm>300||
       im->count>im->capacity||(!im->events&&im->count)||
       sample_rate<8000||sample_rate>96000||passes>65535u||!sink)return GG_INVALID;
    memset(c,0,sizeof *c);c->image=im;c->rate=(uint32_t)im->bpm*GG_PPQN;
    c->den=sample_rate*60u;c->remaining=(uint16_t)passes;c->running=1;
    gt_emit(c,0,sink,ctx);return GG_OK;
}
/* Advance after rendering the preceding block. A bounded block (<=128 frames)
 * quantizes dispatch to block boundaries; the tick clock itself has no drift.
 * This portable path has not yet been admitted to the FM1 audio ISR: dense
 * event bursts and callback cost need target budget validation first.
 */
static int gt_advance(gt_clock *c,unsigned frames,gt_sink sink,void *ctx){
    uint32_t f,target;
    if(!c||!sink||!frames||frames>128u)return GG_INVALID;
    if(!c->running)return GG_OK;
    f=c->phase+frames*c->rate;target=c->tick+f/c->den;c->phase=f%c->den;
    while(target>=c->image->length){
        gt_emit(c,c->image->length,sink,ctx);
        if(c->remaining==1){gt_stop(c,sink,ctx);return GG_OK;}
        if(c->remaining)c->remaining--;
        target-=c->image->length;c->pos=0;
    }
    c->tick=(uint16_t)target;gt_emit(c,target,sink,ctx);return GG_OK;
}
#endif
