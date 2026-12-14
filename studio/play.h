/* Six-track event scheduler, independent of audio voice allocation.
 * Main-loop/read-ahead domain only; never call from audio ISR.
 * Sink must consume events synchronously, using token for note identity.
 * Bounded active-note table independent of synth voices. On overflow
 * fail visibly and release all outstanding sequencer-owned notes.
 */
#ifndef STUDIO_PLAY_H
#define STUDIO_PLAY_H
#include "music.h"
#define SP_ACTIVE 256u
#define SP_INF 0xffffffffu
typedef void (*sp_sink)(void *,uint32_t,uint8_t,uint8_t,uint8_t,uint8_t,uint16_t);
typedef struct {
    sm_iter iter;sm_ref ref;sm_note next;
    uint16_t index;uint8_t have,loaded;
} sp_track;
typedef struct {uint32_t end;uint8_t track,pitch,channel,used;} sp_active;
typedef int (*sp_ref_source)(void *,unsigned,uint16_t,sm_ref *);
typedef struct {
    ss_store *s;sm_song song;sp_ref_source refs;void *ref_ctx;
    const sm_note *ram_notes;uint16_t ram_count;uint8_t ram_mode,ram_track;sp_track t[SM_TRACKS];sp_active a[SP_ACTIVE];
    sp_sink sink;void *ctx;uint32_t tick,end,gen,frac;
    uint8_t running;
} sp_player;
static void sp_release(sp_player *p,unsigned i){
    sp_active *a=&p->a[i];
    p->sink(p->ctx,p->tick,a->track,a->channel,a->pitch,0,(uint16_t)(i+1));
    a->used=0;
}
static void sp_stop(sp_player *p){
    unsigned i;
    if(p->sink)for(i=0;i<SP_ACTIVE;i++)if(p->a[i].used)sp_release(p,i);
    p->running=0;
}
static int sp_on(sp_player *p,unsigned t,sm_note n,uint32_t end){
    int pitch=(int)n.pitch+p->song.t[t].transpose;unsigned i;
    if(p->song.t[t].mute||pitch<0||pitch>127)return SS_OK;
    for(i=0;i<SP_ACTIVE;i++)if(!p->a[i].used){
        p->a[i]=(sp_active){end,(uint8_t)t,(uint8_t)pitch,p->song.t[t].channel,1};
        p->sink(p->ctx,p->tick,(uint8_t)t,p->song.t[t].channel,(uint8_t)pitch,n.vel,(uint16_t)(i+1));
        return SS_OK;
    }return SS_FULL;
}
/* Advance note iterator or open next occurrence; no repeated scan of
 * note history in steady playback. Skip refs hidden by deletion barrier. */
static int sp_load(sp_player *p,unsigned t,uint32_t seek,int chase){
    sp_track *q=&p->t[t];int rc;sm_motif m;
    q->have=0;
    if(p->song.t[t].mute)return SS_OK;
    if(p->ram_mode){
        if(t!=p->ram_track)return SS_OK;
        while(q->index<p->ram_count){
            sm_note n=p->ram_notes[q->index++];uint32_t end=(uint32_t)n.start+n.dur;
            if(n.start<seek){if(chase&&end>seek&&(rc=sp_on(p,t,n,end>p->end?p->end:end)))return rc;continue;}
            if(n.start>=p->end)return SS_OK;
            q->ref.bar=0;q->next=n;q->have=1;return SS_OK;
        }return SS_OK;
    }
    for(;;){
        if(!q->loaded){
            if(q->index==p->song.t[t].count)return SS_OK;
            if(p->refs)rc=p->refs(p->ref_ctx,t,q->index++,&q->ref);
            else rc=sm_ref_at(p->s,&p->song,t,q->index++,&q->ref);
            if(rc)return rc;
            if(sm_hidden(p->s,q->ref))continue;
            if((rc=sm_mopen(p->s,q->ref.id,&m)))return rc;
            if(((uint32_t)q->ref.bar+m.bars)*SM_BAR<=seek)continue;
            sm_iter_init(&q->iter,&m);q->loaded=1;
        }
        rc=sm_next(p->s,&q->iter,&q->next);
        if(rc==SS_MISSING){q->loaded=0;continue;}
        if(rc)return rc;
        {
            uint32_t start=(uint32_t)q->ref.bar*SM_BAR+q->next.start,end=start+q->next.dur;
            if(start>=p->end)return SS_OK;
            if(start<seek){
                if(chase&&end>seek&&(rc=sp_on(p,t,q->next,end>p->end?p->end:end)))return rc;
                continue;
            }
        }
        q->have=1;return SS_OK;
    }
}
static uint32_t sp_next_tick(const sp_player *p){
    unsigned i,t;uint32_t next=SP_INF;
    if(!p->running)return next;
    for(i=0;i<SP_ACTIVE;i++)if(p->a[i].used&&p->a[i].end<next)next=p->a[i].end;
    for(t=0;t<SM_TRACKS;t++)if(p->t[t].have){
        uint32_t at=(uint32_t)p->t[t].ref.bar*SM_BAR+p->t[t].next.start;
        if(at<next)next=at;
    }
    return next<p->end?next:p->end;
}
/* Inclusive target; range end is exclusive for note-ons. */
static int sp_advance(sp_player *p,uint32_t target){
    unsigned i,t;int rc;
    if(!p->running)return SS_OK;
    if(!p->s->ready||p->gen!=p->s->cur.gen){sp_stop(p);return SS_BUSY;}
    if(target<p->tick)return SS_BAD;
    if(target>p->end)target=p->end;
    for(;;){
        uint32_t next=sp_next_tick(p);
        if(next>target)break;
        p->tick=next;
        for(i=0;i<SP_ACTIVE;i++)if(p->a[i].used&&p->a[i].end==next)sp_release(p,i);
        if(next==p->end){sp_stop(p);return SS_OK;}
        for(t=0;t<SM_TRACKS;t++){
            sp_track *q=&p->t[t];
            while(q->have&&(uint32_t)q->ref.bar*SM_BAR+q->next.start==next){
                if((rc=sp_on(p,t,q->next,next+q->next.dur>p->end?p->end:next+q->next.dur))||
                   (rc=sp_load(p,t,next,0))){sp_stop(p);return rc;}
            }
        }
    }
    p->tick=target;if(target==p->end)sp_stop(p);
    return SS_OK;
}
/* Caller initializes player to zero once, owns one player per transport.
 * Bar is zero-based. A seek chases sustained notes, with fresh attacks
 * and remaining duration, not reconstruction of envelope phase. */
/* Prepared range is half-open [first,last), zero-based bars.
 * Song metadata and generation must belong to current snapshot. */
static int sp_start_source(sp_player *p,ss_store *s,const sm_song *song,
                             uint16_t first,uint16_t last,uint8_t exclude,
                             sp_sink sink,void *ctx,sp_ref_source refs,void *ref_ctx){
    unsigned t;int rc;
    sp_stop(p);memset(p,0,sizeof *p);
    if(!sink||!s->ready||first>=last)return SS_BAD;
    p->s=s;p->sink=sink;p->ctx=ctx;p->song=*song;p->refs=refs;p->ref_ctx=ref_ctx;
    if(exclude<SM_TRACKS)p->song.t[exclude].mute=1;
    p->gen=s->cur.gen;p->tick=(uint32_t)first*SM_BAR;
    p->end=(uint32_t)last*SM_BAR;p->running=1;
    for(t=0;t<SM_TRACKS;t++)if((rc=sp_load(p,t,p->tick,1))){sp_stop(p);return rc;}
    return sp_advance(p,p->tick);
}
static int sp_start_prepared(sp_player *p,ss_store *s,const sm_song *song,
                             uint16_t first,uint16_t last,uint8_t exclude,
                             sp_sink sink,void *ctx){
    return sp_start_source(p,s,song,first,last,exclude,sink,ctx,0,0);
}
/* Preview unsaved motif without flash writes. Caller pins sorted notes
 * and metadata until transport stops. */
static int sp_start_ram(sp_player *p,ss_store *s,const sm_note *notes,uint16_t count,
                        uint8_t bars,uint8_t track,sm_track cfg,uint16_t bpm,
                        sp_sink sink,void *ctx){
    int rc;unsigned i;uint16_t prev=0;
    sp_stop(p);memset(p,0,sizeof *p);
    if(!s||!s->ready||!sink||!bars||bars>32||track>=6||(!notes&&count)||bpm<20||bpm>300)return SS_BAD;
    for(i=0;i<count;i++){if(!sm_note_ok(notes[i],bars*SM_BAR,prev))return SS_BAD;prev=notes[i].start;}
    p->s=s;p->sink=sink;p->ctx=ctx;p->song.bpm=bpm;p->song.t[track]=cfg;
    p->ram_mode=1;p->ram_track=track;p->ram_notes=notes;p->ram_count=count;
    p->gen=s->cur.gen;p->end=bars*SM_BAR;p->running=1;
    if((rc=sp_load(p,track,0,0))){sp_stop(p);return rc;}
    return sp_advance(p,0);
}
static int sp_start(sp_player *p,ss_store *s,uint16_t songid,uint16_t bar,sp_sink sink,void *ctx){
    sm_song song;uint16_t bars;int rc;
    sp_stop(p);
    if((rc=sm_sopen(s,songid,&song))||(rc=sm_validate_song(s,&song,&bars)))return rc;
    return sp_start_prepared(p,s,&song,bar,bars,SM_TRACKS,sink,ctx);
}
/* Rational clock: no rounding drift over small updates. Limit individual
 * calls to 1 second; caller splits larger elapsed intervals. */
static int sp_elapsed(sp_player *p,uint32_t us){
    uint32_t ticks=0,rate;
    if(us>1000000u)return SS_BAD;
    if(!p->running)return SS_OK;
    rate=(uint32_t)p->song.bpm*480u;
    /* Bounded products avoid a 64-bit divide helper on the FM1. */
    while(us){
        uint32_t k=us>10000u?10000u:us,n=k*rate+p->frac;
        ticks+=n/60000000u;p->frac=n%60000000u;us-=k;
    }
    return sp_advance(p,p->tick+ticks);
}
#endif
