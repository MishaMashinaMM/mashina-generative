/* SPDX-License-Identifier: GPL-3.0-only
 * Bounded active composition workspace. Foreground generation and preparation;
 * transport owns the immutable event image only while playing. Caller must
 * serialize publication/start/stop with its audio owner. No heap or flash.
 */
#ifndef GENERATIVE_RUNTIME_H
#define GENERATIVE_RUNTIME_H
#include "profile.h"
#include "transport.h"
#define GR_NOTES 256u
#define GR_EVENTS (2u*GG_TRACKS*GR_NOTES)
typedef struct {
    gg_note banks[2][GG_TRACKS][GR_NOTES];
    gt_event events[GR_EVENTS];
    gp_pattern pattern;
    gf_profile profile;
    gg_harmony harmony;
    gt_image image;
    gt_clock clock;
    uint8_t bank,valid,has_profile;
} gr_workspace;
static gf_profile gr_defaults(void){
    gf_profile p={.name="First pattern",.global={1,0,GG_MINOR,4,4,4,40,80,20,0,20},.bpm=120};
    const uint8_t roles[4]={GG_BASS,GG_LEAD,GG_PAD,GG_DRUMS};
    const uint8_t low[4]={36,60,48,0},high[4]={48,84,72,127};
    for(unsigned t=0;t<4;t++)
        p.part[t]=(gg_part){roles[t],low[t],high[t],80,35,75,95,15,50,35,40,15,35};
    return p;
}
/* Keep the last committed pattern on capacity/validation failure. Locked
 * and unselected tracks are copied into the staging bank. Changing the
 * meter or harmony while retaining parts is not supported in this stage:
 * regenerate everything or keep the original shared harmonic plan. */
static int gr_generate(gr_workspace *w,const gf_profile *p,unsigned select){
    gp_pattern next={0};gg_harmony h;gt_image im;
    gt_route routes[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    unsigned bank,t,mask;int rc;
    if(!w||!gf_valid(p)||(select&~15u)||w->clock.running)return GG_INVALID;
    mask=select&~p->locks;
    if(!mask)return GG_INVALID;
    if(mask!=15u){
        const gg_global *a=&w->profile.global,*g=&p->global;
        if(!w->valid||!w->has_profile||a->seed!=g->seed||a->root!=g->root||a->scale!=g->scale||
            a->bars!=g->bars||a->beats!=g->beats||a->unit!=g->unit||
            a->harmony!=g->harmony||a->changes!=g->changes||a->tension!=g->tension)return GG_INVALID;
        h=w->harmony;
    }else if((rc=gg_harmonize(&p->global,&h)))return rc;
    bank=w->bank^1u;
    memcpy(next.name,p->name,sizeof next.name);
    next.bpm=p->bpm;next.bars=p->global.bars;next.beats=p->global.beats;next.unit=p->global.unit;
    for(t=0;t<4;t++){
        next.tracks[t]=(gg_buffer){w->banks[bank][t],GR_NOTES,0};
        if(!(mask&(1u<<t))){
            next.tracks[t].count=w->pattern.tracks[t].count;
            memcpy(next.tracks[t].notes,w->pattern.tracks[t].notes,next.tracks[t].count*sizeof(gg_note));
        }
    }
    rc=gf_generate(p,&h,select,next.tracks);if(rc)return rc;
    im=(gt_image){w->events,GR_EVENTS,0,0,0};
    rc=gt_prepare(&im,&next,routes);if(rc)return rc;
    w->pattern=next;w->profile=*p;w->harmony=h;w->image=im;w->bank=(uint8_t)bank;w->valid=w->has_profile=1;
    return GG_OK;
}
/* Musical variation uses the original harmonic plan and only the committed
 * generation rules, not uncommitted panel edits. OFF and locked tracks
 * remain untouched. Changing a variant does not change the global seed. */
static unsigned gr_edit_mask(const gr_workspace *w,unsigned select){
    unsigned mask=select&~w->profile.locks;
    for(unsigned t=0;t<GG_TRACKS;t++)if(w->profile.part[t].role==GG_OFF)mask&=~(1u<<t);
    return mask;
}
static int gr_mutate(gr_workspace *w,unsigned select,unsigned amount);
static int gr_variation(gr_workspace *w,unsigned select){return gr_mutate(w,select,100);}
/* Replace a deterministic subset of whole bars with material generated
 * from the same chord plan. Percent means fraction of bars, rounded to
 * nearest (at least one for nonzero amount), not fraction of individual
 * notes. Whole bars preserve harmonic/rhythmic coherence and note bounds.
 * All writes use the inactive bank. No heap, playback RNG or extra global
 * note buffer; one 1.5 KiB per-track candidate on the foreground stack. */
static int gr_mutate(gr_workspace *w,unsigned select,unsigned amount){
    if(!w||!w->valid||!w->has_profile||w->clock.running||(select&~15u)||amount>100)return GG_INVALID;
    unsigned mask=gr_edit_mask(w,select);
    if(!mask||!amount)return GG_OK;
    gf_profile p=w->profile;
    gp_pattern next=w->pattern;unsigned bank=w->bank^1u;
    const gt_route routes[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    gg_note candidate[GR_NOTES];
    for(unsigned t=0;t<4;t++){
        const gg_buffer *old=&w->pattern.tracks[t];
        gg_buffer *dst=&next.tracks[t];*dst=(gg_buffer){w->banks[bank][t],GR_NOTES,0};
        if(!(mask&(1u<<t))){
            memcpy(dst->notes,old->notes,old->count*sizeof(gg_note));dst->count=old->count;continue;
        }
        p.variant[t]++;
        gg_buffer alt={candidate,GR_NOTES,0};
        int rc=gg_generate_track_variant(&p.global,&w->harmony,&p.part[t],t,p.variant[t],&alt);
        if(rc)return rc;
        uint8_t order[GG_BARS];unsigned bars=p.global.bars;
        for(unsigned i=0;i<bars;i++)order[i]=(uint8_t)i;
        uint32_t rng=gg_stream(p.global.seed^p.variant[t],32u+t),chosen=0;
        unsigned count=(bars*amount+50u)/100u;if(!count)count=1;
        for(unsigned i=0;i<count;i++){
            unsigned j=i+gg_rand(&rng,bars-i);uint8_t x=order[i];order[i]=order[j];order[j]=x;
            chosen|=1u<<order[i];
        }
        size_t a=0,b=0;
        for(unsigned bar=0;bar<bars;bar++){
            unsigned end=(bar+1u)*w->harmony.bar_ticks;
            size_t x=a,y=b;
            while(a<old->count&&old->notes[a].start<end)a++;
            while(b<alt.count&&alt.notes[b].start<end)b++;
            const gg_note *src=(chosen&(1u<<bar))?alt.notes+y:old->notes+x;
            size_t n=(chosen&(1u<<bar))?b-y:a-x;
            if(n>dst->capacity-dst->count)return GG_FULL;
            memcpy(dst->notes+dst->count,src,n*sizeof(gg_note));dst->count+=n;
        }
    }
    gt_image im={w->events,GR_EVENTS,0,0,0};int rc=gt_prepare(&im,&next,routes);if(rc)return rc;
    w->pattern=next;w->profile=p;w->image=im;w->bank=(uint8_t)bank;return GG_OK;
}
/* Continue by appending bars while retaining every existing note and the
 * exact harmonic prefix. Locked/OFF tracks retain their notes, with rest
 * in the extension. The result remains a single static pattern. */
static int gr_continue(gr_workspace *w,unsigned extra){
    if(!w||!w->valid||!w->has_profile||w->clock.running||!extra||
       extra>GG_BARS-w->profile.global.bars)return GG_INVALID;
    gf_profile p=w->profile;unsigned bars=p.global.bars;
    p.global.bars=(uint8_t)(bars+extra);
    gg_harmony h;int rc=gg_harmonize(&p.global,&h);if(rc)return rc;
    /* Preserve the chord at the previous boundary even if the longer
     * phrase's automatic cadence would have chosen a different one. */
    for(unsigned b=0;b<bars;b++){h.degree[b]=w->harmony.degree[b];h.tones[b]=w->harmony.tones[b];}
    gp_pattern next=w->pattern;next.bars=p.global.bars;unsigned bank=w->bank^1u;
    gg_note candidate[GR_NOTES];
    unsigned mask=gr_edit_mask(w,15);
    const gt_route routes[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    for(unsigned t=0;t<4;t++){
        const gg_buffer *old=&w->pattern.tracks[t];gg_buffer *dst=&next.tracks[t];
        *dst=(gg_buffer){w->banks[bank][t],GR_NOTES,old->count};
        memcpy(dst->notes,old->notes,old->count*sizeof(gg_note));
        if(!(mask&(1u<<t)))continue;
        gg_buffer alt={candidate,GR_NOTES,0};
        rc=gg_generate_track_variant(&p.global,&h,&p.part[t],t,p.variant[t],&alt);if(rc)return rc;
        size_t i=0;while(i<alt.count&&alt.notes[i].start<w->harmony.length)i++;
        size_t n=alt.count-i;if(n>dst->capacity-dst->count)return GG_FULL;
        memcpy(dst->notes+dst->count,alt.notes+i,n*sizeof(gg_note));dst->count+=n;
    }
    gt_image im={w->events,GR_EVENTS,0,0,0};rc=gt_prepare(&im,&next,routes);if(rc)return rc;
    w->pattern=next;w->profile=p;w->harmony=h;w->image=im;w->bank=(uint8_t)bank;return GG_OK;
}
/* Manual note operations, using the same transactional staging bank and
 * event validation as generation. Start-time changes reinsert the note in
 * timestamp order. An overlap or capacity failure preserves all notes.
 * Retain a known harmonic context for later explicit variation. */
enum { GR_NOTE_INSERT,GR_NOTE_REPLACE,GR_NOTE_DELETE };
static int gr_note_edit(gr_workspace *w,unsigned t,unsigned index,unsigned op,gg_note note,unsigned *selected){
    if(!w||!w->valid||w->clock.running||t>=4||op>GR_NOTE_DELETE)return GG_INVALID;
    const gg_buffer *old=&w->pattern.tracks[t];
    if(op!=GR_NOTE_INSERT&&index>=old->count)return GG_INVALID;
    if(op==GR_NOTE_INSERT&&old->count>=GR_NOTES)return GG_FULL;
    unsigned bank=w->bank^1u,at=0;
    gp_pattern p=w->pattern;
    for(unsigned i=0;i<4;i++){
        gg_buffer *dst=&p.tracks[i];const gg_buffer *src=&w->pattern.tracks[i];
        *dst=(gg_buffer){w->banks[bank][i],GR_NOTES,0};
        if(i!=t){memcpy(dst->notes,src->notes,src->count*sizeof(gg_note));dst->count=src->count;continue;}
        for(unsigned j=0;j<src->count;j++){
            if(op!=GR_NOTE_INSERT&&j==index)continue;
            dst->notes[dst->count++]=src->notes[j];
        }
        if(op!=GR_NOTE_DELETE){
            while(at<dst->count&&dst->notes[at].start<=note.start)at++;
            for(unsigned j=(unsigned)dst->count;j>at;j--)dst->notes[j]=dst->notes[j-1];
            dst->notes[at]=note;dst->count++;
        }else at=index<dst->count?index:dst->count?(unsigned)dst->count-1u:0;
    }
    const gt_route routes[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    gt_image im={w->events,GR_EVENTS,0,0,0};
    int rc=gt_prepare(&im,&p,routes);if(rc)return rc;
    w->pattern=p;w->image=im;w->bank=(uint8_t)bank;
    if(selected)*selected=at;
    return GG_OK;
}
#endif
