/* Audio-clock motif loop. Prepare immutable events in main, consume only
 * in the audio ISR. No flash, UI, allocation or scan of note history. */
#ifndef STUDIO_RAM_CLOCK_H
#define STUDIO_RAM_CLOCK_H
#include "music.h"
#define SC_CAP 1024u
#define SC_DEN (22050u*60u)
#define SC_BURST 48u
typedef struct {uint16_t tick;uint8_t pitch,vel;} sc_event;
typedef struct {
    #ifdef SC_EXTERNAL_EVENTS
    sc_event *ev;
    #else
    sc_event ev[SC_CAP*2u];
    #endif
    uint16_t n,pos,length,tick;
    uint32_t rate,frac;
    uint8_t track,started;
} sc_clock;
typedef void (*sc_sink)(void *,unsigned,unsigned);
static int sc_less(sc_event a,sc_event b){
    return a.tick<b.tick||(a.tick==b.tick&&!a.vel&&b.vel);
}
/* All note starts/ends retain exact original ticks. Stable off-before-on
 * sorting is done outside the interrupt. */
static int sc_prepare(sc_clock *c,const sm_note *notes,unsigned count,
                      unsigned bars,unsigned track,sm_track cfg,unsigned bpm){
    unsigned i,j;uint16_t prev=0;
    c->n=c->pos=c->tick=c->started=0;c->frac=0;
    if(count>SC_CAP||!bars||bars>32||track>=6||bpm<20||bpm>300||(!notes&&count))return SS_BAD;
    c->length=(uint16_t)(bars*SM_BAR);c->rate=bpm*480u;c->track=(uint8_t)track;
    for(i=0;i<count;i++){
        sm_note n=notes[i];int p=(int)n.pitch+cfg.transpose;
        if(!sm_note_ok(n,c->length,prev))return SS_BAD;
        prev=n.start;if(cfg.mute||p<0||p>127)continue;
        c->ev[c->n++]=(sc_event){n.start,(uint8_t)p,n.vel};
        c->ev[c->n++]=(sc_event){(uint16_t)(n.start+n.dur),(uint8_t)p,0};
    }
    for(i=1;i<c->n;i++){
        sc_event e=c->ev[i];j=i;
        while(j&&sc_less(e,c->ev[j-1])){c->ev[j]=c->ev[j-1];j--;}
        c->ev[j]=e;
    }
    return SS_OK;
}
static int sc_emit(sc_clock *c,unsigned through,unsigned *budget,sc_sink sink,void *ctx){
    while(c->pos<c->n&&c->ev[c->pos].tick<=through){
        sc_event e;
        if(!*budget)return SS_FULL;
        --*budget;e=c->ev[c->pos++];sink(ctx,e.pitch,e.vel);
    }return SS_OK;
}
/* Each invocation is the beginning of a rendered 22.05 kHz block.
 * The first block emits tick zero; every subsequent block advances exactly
 * n samples. Keep the fractional phase across loop boundaries. */
static int sc_step_swap(sc_clock **active,sc_clock *pending,unsigned frames,sc_sink sink,void *ctx){
    sc_clock *c=*active;
    unsigned target=c->tick,budget=SC_BURST;int rc;
    if(!frames||frames>64||!c->length||!sink)return SS_BAD;
    if(c->started){uint32_t f=c->frac+frames*c->rate;
        target+=f/SC_DEN;c->frac=f%SC_DEN;
    }else c->started=1;
    if(target>=c->length){
        if((rc=sc_emit(c,c->length,&budget,sink,ctx)))return rc;
        target-=c->length;
        /* All old offs have now fired. Adopt the prepared image only at
         * the natural boundary; preserve sample phase and overshoot. */
        if(pending&&pending!=c&&pending->length==c->length&&pending->rate==c->rate&&pending->track==c->track){
            pending->frac=c->frac;pending->started=1;c=pending;*active=c;
        }
        c->pos=0;
    }
    c->tick=(uint16_t)target;
    return sc_emit(c,target,&budget,sink,ctx);
}
static int sc_step(sc_clock *c,unsigned frames,sc_sink sink,void *ctx){return sc_step_swap(&c,0,frames,sink,ctx);}
#endif
