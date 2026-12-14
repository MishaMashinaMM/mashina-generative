/* SPDX-License-Identifier: GPL-3.0-only
 * Stopped read-only database browsing and transactional active-pattern load.
 * No physical address assumptions. Store must already be opened by caller.
 */
#ifndef GENERATIVE_DB_RUNTIME_H
#define GENERATIVE_DB_RUNTIME_H
#include "database.h"
#include "runtime.h"
/* Stable numeric ID navigation, wraps at ends. Zero means no patterns.
 * Scan packed extents, not imaginary empty slots. */
static int gbr_browse_type(ss_store *s,uint8_t type,uint16_t current,int direction,uint16_t *out){
    uint32_t off=0;uint16_t first=0,last=0,next=0;so_rec r;int rc;
    if(!gb_ready(s)||!out||!direction||!type||type>SO_TYPE_MAX)return SS_BAD;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==type){
            if(!first||r.id<first)first=r.id;
            if(r.id>last)last=r.id;
            if(direction>0&&r.id>current&&(!next||r.id<next))next=r.id;
            if(direction<0&&(!current||r.id<current)&&r.id>next)next=r.id;
        }
        off+=r.span;
    }
    *out=next?next:direction>0?first:last;return SS_OK;
}
static int gbr_browse(ss_store *s,uint16_t current,int direction,uint16_t *out){
    return gbr_browse_type(s,GB_PATTERN,current,direction,out);
}
/* Use the existing inactive note bank, so loading costs no third note bank.
 * Prepare validates the entire event image before writing it. Failed loads
 * preserve the previously committed pattern, generation profile and image. */
static int gbr_load(ss_store *s,uint16_t id,gr_workspace *w,uint8_t *wire,size_t cap){
    gp_pattern p={0};gt_image im;int rc;unsigned bank;
    const gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    if(!w||w->clock.running)return SS_BUSY;
    bank=w->bank^1u;
    for(unsigned t=0;t<4;t++)p.tracks[t]=(gg_buffer){w->banks[bank][t],GR_NOTES,0};
    if((rc=gb_load_pattern(s,id,&p,wire,cap)))return rc;
    im=(gt_image){w->events,GR_EVENTS,0,0,0};
    rc=gt_prepare(&im,&p,route);
    if(rc)return rc==GG_FULL?SS_FULL:SS_BAD;
    w->pattern=p;w->image=im;w->bank=(uint8_t)bank;w->valid=1;w->has_profile=0;
    return SS_OK;
}
/* Save as a fresh object. Never overwrite a referenced or existing pattern
 * from an ambiguous panel gesture. No auto-format or ID reuse on failure. */
static int gbr_next_id(ss_store *s,uint8_t type,uint16_t *out){
    uint32_t off=0;uint16_t highest=0,id;so_rec r;int rc;
    if(!gb_ready(s)||!type||type>SO_TYPE_MAX||!out)return SS_BAD;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==type&&r.id>highest)highest=r.id;
        off+=r.span;
    }
    if(highest<65535u)id=highest+1u;
    else{
        for(id=1;id;id++){
            rc=so_find(s,type,id,&r);
            if(rc==SS_MISSING)break;
            if(rc)return rc;
        }
        if(!id)return SS_FULL;
    }
    *out=id;return SS_OK;
}
static int gbr_save_new(ss_store *s,const gr_workspace *w,uint8_t *wire,size_t cap,uint16_t *out){
    uint16_t id;int rc;
    if(!w||!w->valid||!out)return SS_BAD;
    if(w->clock.running)return SS_BUSY;
    if((rc=gbr_next_id(s,GB_PATTERN,&id)))return rc;
    rc=gb_save_pattern(s,id,&w->pattern,wire,cap);
    if(!rc)*out=id;
    return rc;
}
#endif
