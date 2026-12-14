/* STUDIO recording transport. Portable C, no flash writes while running.
 * Raw live input enters sr_input only; monitor/audio/MIDI routing is external.
 * Two caller-owned note buffers (6 B/note each). REPLACE rotates them;
 * additive modes snapshot completed material for next-pass audition.
 * All sinks use session ticks, tokens 1..256 backing, 257..512 preview.
 */
#ifndef STUDIO_RECORD_H
#define STUDIO_RECORD_H
#include "play.h"
#define SR_HELD 64u
enum { SR_SINGLE, SR_OVERDUB, SR_REPLACE };
enum { SR_IDLE, SR_COUNTIN, SR_RECORD, SR_REVIEW };
enum { SR_CURRENT, SR_LAST };
typedef struct {
    uint16_t motif,bpm,grid,back_song,back_first,back_last; /* last exclusive */
    uint8_t bars,countin,mode,track,channel,external_backing;
    int8_t transpose;
} sr_config;
typedef struct {
    uint32_t order;
    uint16_t source,index,raw;
    uint8_t ch,pitch,state; /* 1 recorded, 2 held past a boundary */
} sr_held;
typedef struct {uint32_t end;uint8_t pitch,used;} sr_preview_voice;
typedef struct {
    ss_store *s;sr_config cfg;sp_player backing;sm_song back_song;
    sp_sink sink;void *ctx;
    sm_note *work,*last;
    uint16_t cap,n,last_n,preview_i;
    sr_held held[SR_HELD];
    sr_preview_voice pv[SP_ACTIVE];
    uint32_t tick,origin,back_origin,back_span,frac,gen,order,passes;
    uint16_t length;
    uint8_t state,has_last,error,preview_pending;
} sr_rec;
static int sr_grid_ok(uint16_t q){
    return q==0||q==480||q==240||q==120||q==60||q==320||q==160||q==80||q==40;
}
static int sr_less(sm_note a,sm_note b){
    if(a.start!=b.start)return a.start<b.start;
    if(a.pitch!=b.pitch)return a.pitch<b.pitch;
    if(a.dur!=b.dur)return a.dur<b.dur;
    return a.vel<b.vel;
}
static void sr_sift(sm_note *a,unsigned root,unsigned n){
    for(;;){unsigned c=root*2u+1u;sm_note x;
        if(c>=n)return;
        if(c+1<n&&sr_less(a[c],a[c+1]))c++;
        if(!sr_less(a[root],a[c]))return;
        x=a[root];a[root]=a[c];a[c]=x;root=c;
    }
}
static void sr_sort(sm_note *a,unsigned n){
    unsigned i;sm_note x;
    for(i=n/2;i;i--)sr_sift(a,i-1,n);
    for(i=n;i>1;i--){x=a[0];a[0]=a[i-1];a[i-1]=x;sr_sift(a,0,i-1);}
}
static void sr_finish_held(sr_rec *r,sr_held *h,uint16_t at){
    if(h->state==1){
        sm_note *n=&r->work[h->index];
        uint16_t d=at>h->raw?at-h->raw:1,limit=r->length-n->start;
        n->dur=d<limit?d:limit;h->state=2;
    }
}
static void sr_close(sr_rec *r,uint16_t at){
    unsigned i;for(i=0;i<SR_HELD;i++)sr_finish_held(r,&r->held[i],at);
}
static void sr_preview_off(sr_rec *r,unsigned i){
    r->sink(r->ctx,r->tick,r->cfg.track,r->cfg.channel,r->pv[i].pitch,0,(uint16_t)(SP_ACTIVE+i+1));
    r->pv[i].used=0;
}
static void sr_preview_stop(sr_rec *r){
    unsigned i;for(i=0;i<SP_ACTIVE;i++)if(r->pv[i].used)sr_preview_off(r,i);
}
static void sr_back_sink(void *v,uint32_t tick,uint8_t t,uint8_t ch,uint8_t p,uint8_t vel,uint16_t tok){
    sr_rec *r=v;
    r->sink(r->ctx,r->back_origin+tick-(uint32_t)r->cfg.back_first*SM_BAR,t,ch,p,vel,tok);
}
static int sr_back_start(sr_rec *r){
    uint16_t last=r->cfg.back_last;
    if(!r->cfg.back_song||r->cfg.external_backing)return SS_OK;
    /* SINGLE must not trigger new backing notes exactly at the take end. */
    if(r->cfg.mode==SR_SINGLE){
        uint32_t remain=r->origin+r->length-r->back_origin;
        if(remain<r->back_span)last=(uint16_t)(r->cfg.back_first+remain/SM_BAR);
    }
    return sp_start_prepared(&r->backing,r->s,&r->back_song,r->cfg.back_first,
                             last,r->cfg.track,sr_back_sink,r);
}
static void sr_stop(sr_rec *r){
    if(r->state==SR_IDLE||r->state==SR_REVIEW)return;
    if(r->state==SR_COUNTIN){r->state=SR_IDLE;return;}
    if(r->state==SR_RECORD){
        uint32_t at=r->tick-r->origin;
        if(at>r->length)at=r->length;
        sr_close(r,(uint16_t)at);
        sr_sort(r->work,r->n);
    }
    sr_preview_stop(r);sp_stop(&r->backing);
    r->state=SR_REVIEW;
}
static int sr_fail(sr_rec *r,int rc){r->error=(uint8_t)(-rc);sr_stop(r);return rc;}
static uint32_t sr_preview_next(const sr_rec *r){
    unsigned i;uint32_t at=SP_INF;
    if(r->cfg.mode==SR_REPLACE)return at;
    if(r->preview_i<r->last_n)at=r->origin+r->last[r->preview_i].start;
    for(i=0;i<SP_ACTIVE;i++)if(r->pv[i].used&&r->pv[i].end<at)at=r->pv[i].end;
    return at;
}
static int sr_preview_at(sr_rec *r){
    unsigned i;
    if(r->cfg.mode==SR_REPLACE)return SS_OK;
    for(i=0;i<SP_ACTIVE;i++)if(r->pv[i].used&&r->pv[i].end<=r->tick)sr_preview_off(r,i);
    while(r->preview_i<r->last_n&&r->origin+r->last[r->preview_i].start<=r->tick){
        sm_note n=r->last[r->preview_i++];int p=(int)n.pitch+r->cfg.transpose;
        if(p<0||p>127)continue;
        for(i=0;i<SP_ACTIVE&&r->pv[i].used;i++);
        if(i==SP_ACTIVE)return SS_FULL;
        r->pv[i]=(sr_preview_voice){r->origin+n.start+n.dur,(uint8_t)p,1};
        r->sink(r->ctx,r->tick,r->cfg.track,r->cfg.channel,(uint8_t)p,n.vel,(uint16_t)(SP_ACTIVE+i+1));
    }return SS_OK;
}
static int sr_begin_capture(sr_rec *r){
    int rc;
    r->state=SR_RECORD;r->origin=r->back_origin=r->tick;
    r->preview_i=0;
    if((rc=sr_back_start(r)))return sr_fail(r,rc);
    if(r->cfg.external_backing&&!r->tick)r->preview_pending=1;
    else if((rc=sr_preview_at(r)))return sr_fail(r,rc);
    return SS_OK;
}
/* r must be zero-initialized before first use. No implicit save or reset.
 * Existing motif remains on flash even during REPLACE. In additive modes
 * shortening clips old material to the new end; save still checks overlap. */
static int sr_start(sr_rec *r,ss_store *s,const sr_config *cfg,sm_note *a,sm_note *b,
                    uint16_t cap,sp_sink sink,void *ctx){
    sm_motif m;sm_iter it;sm_note n;int rc;
    if(!r||!s||!s->ready||!cfg||!a||!b||a==b||!cap||!sink||
       !cfg->motif||!cfg->bars||cfg->bars>32||cfg->mode>SR_REPLACE||
       cfg->countin>4||!sr_grid_ok(cfg->grid)||cfg->track>=SM_TRACKS||
       !cfg->channel||cfg->channel>16||cfg->transpose< -36||cfg->transpose>36||
       (cfg->track==5&&cfg->transpose)||cfg->bpm<20||cfg->bpm>300)return SS_BAD;
    if(r->state==SR_RECORD||r->state==SR_COUNTIN)return SS_BUSY;
    if(s->cur.pending)return SS_BUSY;
    memset(r,0,sizeof *r);r->s=s;r->cfg=*cfg;r->work=a;r->last=b;r->cap=cap;
    r->sink=sink;r->ctx=ctx;r->length=(uint16_t)(cfg->bars*SM_BAR);r->gen=s->cur.gen;
    if(cfg->back_song){
        uint16_t bars;
        if((rc=sm_sopen(s,cfg->back_song,&r->back_song))||
           (rc=sm_validate_song(s,&r->back_song,&bars)))return rc;
        if(cfg->back_first>=cfg->back_last||cfg->back_last>bars)return SS_BAD;
        r->cfg.bpm=r->back_song.bpm;
        r->cfg.channel=r->back_song.t[cfg->track].channel;
        r->cfg.transpose=r->back_song.t[cfg->track].transpose;
        r->back_span=(uint32_t)(cfg->back_last-cfg->back_first)*SM_BAR;
    }
    if(cfg->mode!=SR_REPLACE){
        rc=sm_mopen(s,cfg->motif,&m);
        if(rc!=SS_OK&&rc!=SS_MISSING)return rc;
        if(!rc){
            sm_iter_init(&it,&m);
            while((rc=sm_next(s,&it,&n))==SS_OK){
                if(n.start>=r->length)continue;
                if(n.dur>r->length-n.start)n.dur=r->length-n.start;
                if(r->n==cap)return SS_FULL;
                a[r->n++]=n;
            }
            if(rc!=SS_MISSING)return rc;
        }
        memcpy(b,a,r->n*sizeof *a);r->last_n=r->n;
    }
    r->state=cfg->countin?SR_COUNTIN:SR_RECORD;
    return cfg->countin?SS_OK:sr_begin_capture(r);
}
/* Advance both transports against a single session tick domain. No
 * per-tick scanning: jump to next note, loop boundary or target. */
static int sr_advance(sr_rec *r,uint32_t target){
    int rc;
    if(r->state!=SR_COUNTIN&&r->state!=SR_RECORD)return SS_OK;
    if(target<r->tick)return SS_BAD;
    if(target>0xf0000000u)return sr_fail(r,SS_FULL);
    if(!r->s->ready||r->gen!=r->s->cur.gen)return sr_fail(r,SS_BUSY);
    if(r->preview_pending){r->preview_pending=0;if((rc=sr_preview_at(r)))return sr_fail(r,rc);}
    if(r->state==SR_COUNTIN){
        uint32_t end=(uint32_t)r->cfg.countin*SM_BAR;
        if(target<end){r->tick=target;return SS_OK;}
        r->tick=end;if((rc=sr_begin_capture(r)))return rc;
    }
    while(r->state==SR_RECORD&&r->tick<target){
        uint32_t next=target,pass_end=r->origin+r->length,pr=sr_preview_next(r);
        uint32_t back_end=r->back_origin+r->back_span;
        if(pass_end<next)next=pass_end;
        if(pr<next)next=pr;
        if(r->back_span&&!r->cfg.external_backing){
            uint32_t bt=sp_next_tick(&r->backing);
            if(bt!=SP_INF){bt=r->back_origin+bt-(uint32_t)r->cfg.back_first*SM_BAR;if(bt<next)next=bt;}
            if(back_end<next)next=back_end;
        }
        r->tick=next;
        if(r->back_span&&!r->cfg.external_backing&&(rc=sp_advance(&r->backing,(uint32_t)r->cfg.back_first*SM_BAR+next-r->back_origin)))return sr_fail(r,rc);
        if(next==pass_end){
            sr_close(r,r->length);sr_sort(r->work,r->n);sr_preview_stop(r);r->passes++;
            if(r->cfg.mode==SR_SINGLE){r->state=SR_REVIEW;sp_stop(&r->backing);return SS_OK;}
            if(r->cfg.mode==SR_REPLACE){
                sm_note *tmp=r->last;r->last=r->work;r->work=tmp;
                r->last_n=r->n;r->n=0;r->has_last=1;
            }else{
                memcpy(r->last,r->work,r->n*sizeof *r->work);r->last_n=r->n;
            }
            r->origin=next;r->preview_i=0;
        }
        if(r->back_span&&!r->cfg.external_backing&&next==back_end){
            r->back_origin=next;if((rc=sr_back_start(r)))return sr_fail(r,rc);
        }
        if((rc=sr_preview_at(r)))return sr_fail(r,rc);
    }
    return SS_OK;
}
/* Caller stamps live events using the common session clock. Source is a
 * stable endpoint ID (built-in, TRS, USB, each BLE connection, etc.).
 * Repeated same-key note-ons use FIFO note-off matching. At loop end
 * held notes are clipped and remain tracked until their actual release;
 * do not synthesize a new attack or record phantom notes next pass. */
static int sr_input(sr_rec *r,uint32_t tick,uint16_t source,uint8_t ch,uint8_t pitch,uint8_t vel){
    unsigned i,slot=SR_HELD;uint16_t raw,at;int rc;
    if(ch<1||ch>16||pitch>127||vel>127)return SS_BAD;
    if((rc=sr_advance(r,tick)))return rc;
    if(r->state!=SR_RECORD)return SS_OK;
    raw=(uint16_t)(r->tick-r->origin);
    if(!vel){
        uint32_t age=0;
        for(i=0;i<SR_HELD;i++)if(r->held[i].state&&r->held[i].source==source&&r->held[i].ch==ch&&r->held[i].pitch==pitch){
            uint32_t a=r->order-r->held[i].order;
            if(slot==SR_HELD||a>age){slot=i;age=a;}
        }
        if(slot<SR_HELD){sr_finish_held(r,&r->held[slot],raw);r->held[slot].state=0;}
        return SS_OK;
    }
    for(i=0;i<SR_HELD;i++)if(!r->held[i].state){slot=i;break;}
    if(slot==SR_HELD||r->n==r->cap)return sr_fail(r,SS_FULL);
    at=raw;
    if(r->cfg.grid){
        uint16_t q=r->cfg.grid;
        uint32_t rounded=((uint32_t)raw+q/2u)/q*q;
        if(rounded>=r->length)rounded=((uint32_t)r->length-1u)/q*q;
        at=(uint16_t)rounded;
    }
    r->held[slot]=(sr_held){++r->order,source,r->n,raw,ch,pitch,1};
    r->work[r->n++]=(sm_note){at,1,pitch,vel};
    return SS_OK;
}
/* Endpoint disconnect closes only its recorded notes, including stale
 * held markers. Live monitor panic remains the adapter's responsibility. */
static int sr_release_source(sr_rec *r,uint32_t tick,uint16_t source){
    unsigned i;int rc=sr_advance(r,tick);
    if(rc)return rc;
    for(i=0;i<SR_HELD;i++)if(r->held[i].state&&r->held[i].source==source){
        if(r->state==SR_RECORD)sr_finish_held(r,&r->held[i],(uint16_t)(r->tick-r->origin));
        r->held[i].state=0;
    }
    return SS_OK;
}
static int sr_elapsed(sr_rec *r,uint32_t us){
    uint32_t ticks=0,rate=(uint32_t)r->cfg.bpm*480u;
    if(us>1000000u)return SS_BAD;
    if(r->state!=SR_COUNTIN&&r->state!=SR_RECORD)return SS_OK;
    while(us){uint32_t k=us>10000u?10000u:us,n=k*rate+r->frac;
        ticks+=n/60000000u;r->frac=n%60000000u;us-=k;}
    return sr_advance(r,r->tick+ticks);
}
static void sr_cancel(sr_rec *r){sr_stop(r);r->state=SR_IDLE;}
static int sr_take(sr_rec *r,uint8_t which,const sm_note **notes,uint16_t *n){
    if(r->state!=SR_REVIEW||!notes||!n||which>SR_LAST)return SS_BAD;
    if(which==SR_LAST){
        if(r->cfg.mode!=SR_REPLACE||!r->has_last)return SS_MISSING;
        *notes=r->last;*n=r->last_n;
    }else{*notes=r->work;*n=r->n;}
    return SS_OK;
}
/* Accept to saved motif only after explicit user SAVE. Errors preserve
 * original and review buffers. Caller retains the original name. */
static int sr_save(sr_rec *r,uint8_t which,const char *name,uint8_t *buf,uint32_t cap){
    const sm_note *n;uint16_t count;int rc;
    if((rc=sr_take(r,which,&n,&count)))return rc;
    if(!r->s->ready||r->gen!=r->s->cur.gen)return SS_BUSY;
    rc=sm_save_motif(r->s,r->cfg.motif,name,r->cfg.bars,n,count,buf,cap);
    if(!rc)r->state=SR_IDLE;
    return rc;
}
#endif
