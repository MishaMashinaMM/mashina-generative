/* SONG: flash-reading producer in main, timestamped audio consumer.
 * One CPU core owns both domains (ISR preempts main). Publication is
 * producer-only W/covered and consumer-only R/tick. No flash from ISR.
 * Timestamps are modular uint32, compared only within a bounded horizon. */
#ifndef STUDIO_SONG_CLOCK_H
#define STUDIO_SONG_CLOCK_H
#include "play.h"
#ifndef SQ_PUBLISH
#define SQ_PUBLISH() ((void)0)
#endif
#define SQ_CAP 1024u
#define SQ_RESERVE (2u*SP_ACTIVE)
#define SQ_BURST 96u
#define SQ_DEN (22050u*60u)
enum {SQ_IDLE,SQ_RUN,SQ_DONE,SQ_ERROR};
typedef struct {uint32_t at;uint8_t t,ch,p,v;} sq_event;
typedef struct {
    #ifdef SQ_EXTERNAL_EVENTS
    sq_event *q;
    #else
    sq_event q[SQ_CAP];
    #endif
    sp_player *p;
    uint32_t origin,span,base,rate,frac,phase,lookahead,delay;
    volatile uint32_t tick,covered,display,pass;
    volatile uint16_t w,r;
    uint16_t first,last;
    uint8_t remaining,infinite,started,accept,fault;
    volatile uint8_t state,end_queued;
} sq_clock;
typedef void (*sq_sink)(void *,unsigned,unsigned,unsigned,unsigned);
static int sq_after(uint32_t a,uint32_t b){return (int32_t)(a-b)>0;}
static unsigned sq_used(const sq_clock *q){return (uint16_t)(q->w-q->r);}
static void sq_put(sq_clock *q,uint32_t at,unsigned t,unsigned ch,unsigned p,unsigned v){
    uint16_t w=q->w;
    if(!q->accept||q->fault)return;
    if((uint16_t)(w-q->r)>=SQ_CAP){q->fault=1;return;}
    q->q[w%SQ_CAP]=(sq_event){at,(uint8_t)t,(uint8_t)ch,(uint8_t)p,(uint8_t)v};
    SQ_PUBLISH();q->w=(uint16_t)(w+1u);
}
static void sq_events(void *ctx,uint32_t tick,uint8_t t,uint8_t ch,uint8_t p,uint8_t v,uint16_t tok){
    sq_clock *q=ctx;(void)tok;
    sq_put(q,q->base+tick-q->origin,t,ch,p,v);
}
/* Main only. Publish coverage AFTER all events through that point.
 * Reserve two active tables worth of room for an off/on timestamp,
 * including a loop boundary. Bound the number of event times per call. */
static int sq_fill(sq_clock *q){
    uint32_t now=q->tick,target=now+q->lookahead;unsigned budget=64;
    if(!q->accept||q->end_queued)return SS_OK;
    if(q->fault||q->state==SQ_ERROR)return SS_FULL;
    if(!sq_after(target,q->covered)||sq_after(q->covered,now+q->lookahead/2u))return SS_OK;
    while(budget--){
        sp_player *p=q->p;uint32_t next=sp_next_tick(p),at;
        int rc;
        if(!p->running||next==SP_INF)return SS_BAD;
        at=q->base+next-q->origin;
        if(sq_after(at,target)){SQ_PUBLISH();q->covered=target;return SS_OK;}
        if(SQ_CAP-sq_used(q)<SQ_RESERVE){
            /* The next event is known, so silence up to it is covered. */
            if(sq_after(at-1u,q->covered)){SQ_PUBLISH();q->covered=at-1u;}
            return SS_OK;
        }
        if((rc=sp_advance(p,next)))return rc;
        if(!p->running){
            if(!q->infinite&&q->remaining<=1){
                sq_put(q,at,6,0,0,0); /* terminal marker after all note-offs */
                if(q->fault)return SS_FULL;
                SQ_PUBLISH();q->covered=at;q->end_queued=1;return SS_OK;
            }
            {sm_song m=p->song;ss_store *s=p->s;sp_ref_source refs=p->refs;void *ctx=p->ref_ctx;
             q->base+=q->span;if(!q->infinite)q->remaining--;
             if((rc=sp_start_source(p,s,&m,q->first,q->last,6,sq_events,q,refs,ctx)))return rc;}
        }
        if(q->fault)return SS_FULL;
        SQ_PUBLISH();q->covered=at;
    }
    return SS_OK;
}
/* Caller has stopped the old consumer before preparing another song. */
static int sq_start_delayed(sq_clock *q,sp_player *p,ss_store *s,const sm_song *m,
                    uint16_t first,uint16_t last,sp_ref_source refs,void *ctx,uint32_t delay,int defer){
    int rc;
    if(first>=last||m->bpm<20||m->bpm>300||m->play_count>SM_PLAY_MAX)return SS_BAD;
    #ifdef SQ_EXTERNAL_EVENTS
    sq_event *events=q->q;if(!events)return SS_BAD;
    #endif
    memset(q,0,sizeof *q);
    #ifdef SQ_EXTERNAL_EVENTS
    q->q=events;
    #endif
    q->p=p;q->first=first;q->last=last;q->base=q->delay=delay;
    q->origin=(uint32_t)first*SM_BAR;q->span=(uint32_t)(last-first)*SM_BAR;
    q->display=q->origin;q->pass=1;q->rate=(uint32_t)m->bpm*480u;
    q->lookahead=4u*m->bpm; /* 500 ms at every supported tempo */
    q->remaining=m->play_count>=2?m->play_count:1;q->infinite=m->play_count==SM_PLAY_LOOP;
    q->accept=1;
    rc=sp_start_source(p,s,m,first,last,6,sq_events,q,refs,ctx);
    if(!rc&&!q->fault){q->covered=delay;rc=sq_fill(q);}
    if(rc||q->fault){q->accept=0;sp_stop(p);return rc?rc:SS_FULL;}
    SQ_PUBLISH();if(!defer)q->state=SQ_RUN;return SS_OK;
}
static int sq_start(sq_clock *q,sp_player *p,ss_store *s,const sm_song *m,
                    uint16_t first,uint16_t last,sp_ref_source refs,void *ctx){
    return sq_start_delayed(q,p,s,m,first,last,refs,ctx,0,0);
}
/* Audio only. At most SQ_BURST due events per control block.
 * On a producer starvation or an unsupported burst, STOP instead of
 * silently bunching delayed notes. Adapter releases only song-owned gates. */
static int sq_step(sq_clock *q,unsigned frames,sq_sink sink,void *ctx){
    uint32_t dt=0,target;unsigned budget=SQ_BURST;
    if(q->state!=SQ_RUN)return SS_OK;
    if(!frames||frames>64||!sink){q->state=SQ_ERROR;return SS_BAD;}
    if(q->started){uint32_t n=q->frac+frames*q->rate;dt=n/SQ_DEN;q->frac=n%SQ_DEN;}
    else q->started=1;
    target=q->tick+dt;
    if(!q->end_queued&&sq_after(target,q->covered)){q->state=SQ_ERROR;return SS_BUSY;}
    while(q->r!=q->w){
        sq_event e=q->q[q->r%SQ_CAP];
        if(sq_after(e.at,target))break;
        if(!budget--){q->state=SQ_ERROR;return SS_FULL;}
        if(e.t==6){q->r++;q->tick=e.at;q->display=q->origin+q->span;q->state=SQ_DONE;return SS_OK;}
        if(e.t>=6||!e.ch||e.ch>16||e.p>=128){q->state=SQ_ERROR;return SS_BAD;}
        sink(ctx,e.t,e.ch,e.p,e.v);q->r++;
    }
    if(q->tick<q->delay){dt=target>q->delay?target-q->delay:0;}
    q->phase+=dt;
    if(q->phase>=q->span){q->phase-=q->span;q->pass++;}
    q->display=q->origin+q->phase;q->tick=target;return SS_OK;
}
#endif
