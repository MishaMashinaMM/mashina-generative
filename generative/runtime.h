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
#endif
