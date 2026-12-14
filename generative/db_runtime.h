/* SPDX-License-Identifier: GPL-3.0-only
 * Stopped read-only database browsing and transactional active-pattern load.
 * No physical address assumptions. Store must already be opened by caller.
 */
#ifndef GENERATIVE_DB_RUNTIME_H
#define GENERATIVE_DB_RUNTIME_H
#include "database.h"
#include "runtime.h"
#include "pattern_view.h"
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
/* A small sorted window rather than a fixed-size database-wide index.
 * Each scan collects the closest six records on each side. Payload headers
 * are read only for visible rows; full validation still occurs on load.
 */
#define GBR_ROWS 7u
typedef struct {uint16_t id,bpm;uint8_t bars,beats,unit;char name[GP_NAME+1];} gbr_row;
typedef struct {gbr_row rows[GBR_ROWS];uint16_t count,rank,selected;uint8_t shown;} gbr_list;
static void gbr_keep(so_rec *a,unsigned *n,so_rec r,int descending){
    unsigned i=0;
    while(i<*n&&(descending?a[i].id>r.id:a[i].id<r.id))i++;
    if(i>=GBR_ROWS)return;
    if(*n<GBR_ROWS)(*n)++;
    for(unsigned j=*n-1u;j>i;j--)a[j]=a[j-1u];
    a[i]=r;
}
static int gbr_pattern_list(ss_store *s,uint16_t selected,gbr_list *out){
    so_rec before[GBR_ROWS],after[GBR_ROWS],r,center={0};
    unsigned nb=0,na=0,rank=0,total=0;uint32_t off=0;int rc;
    memset(out,0,sizeof *out);
    if(!gb_ready(s))return SS_BAD;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==GB_PATTERN){
            total++;
            if(r.id<selected){rank++;gbr_keep(before,&nb,r,1);}
            else if(r.id==selected)center=r;
            else gbr_keep(after,&na,r,0);
        }
        off+=r.span;
    }
    if(!total)return SS_OK;
    if(!center.id){
        if(na){center=after[0];for(unsigned i=1;i<na;i++)after[i-1]=after[i];na--;}
        else {center=before[0];for(unsigned i=1;i<nb;i++)before[i-1]=before[i];nb--;rank--;}
    }
    unsigned left=nb<3u?nb:3u,right=na<GBR_ROWS-1u-left?na:GBR_ROWS-1u-left;
    if(left+right<GBR_ROWS-1u){left=GBR_ROWS-1u-right;if(left>nb)left=nb;}
    out->count=(uint16_t)total;out->rank=(uint16_t)(rank+1u);out->selected=center.id;
    for(unsigned i=0;i<left+right+1u;i++){
        r=i<left?before[left-1u-i]:i==left?center:after[i-left-1u];
        uint8_t h[GP_HEADER];gbr_row *v=&out->rows[i];
        if(r.len<GP_HEADER)return SS_BAD;
        if((rc=ss_read(s,r.off+SO_HEAD,h,sizeof h)))return rc;
        if(h[0]!='G'||h[1]!='P'||h[2]!=1||!gp_length(h[3],h[4],h[5])||
           gp_r16(h+6)<20||gp_r16(h+6)>300)return SS_BAD;
        v->id=r.id;v->bars=h[3];v->beats=h[4];v->unit=h[5];v->bpm=(uint16_t)gp_r16(h+6);
        memcpy(v->name,h+8,GP_NAME);v->name[GP_NAME]=0;
        if(!gp_name_ok(v->name))return SS_BAD;
        out->shown++;
    }
    return SS_OK;
}
/* Preview borrows the inactive note bank and a caller-owned event image.
 * The active draft, profile, harmony, saved ID and original image bytes
 * are never changed. The caller must stop transport before restoring. */
typedef struct {gp_pattern pattern;gt_image image;uint8_t bank,valid,has_profile,active;} gbr_preview;
static int gbr_preview_begin(ss_store *s,uint16_t id,gr_workspace *w,gbr_preview *p,
                             gt_event *events,size_t capacity,uint8_t *wire,size_t cap){
    if(!w||!p||p->active||w->clock.running||!events||events==w->events)return SS_BUSY;
    gp_pattern next={0};unsigned bank=w->bank^1u;
    for(unsigned t=0;t<4;t++)next.tracks[t]=(gg_buffer){w->banks[bank][t],GR_NOTES,0};
    int rc=gb_load_pattern(s,id,&next,wire,cap);
    if(rc)return rc;
    const gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    gt_image im={events,capacity,0,0,0};
    if(gt_prepare(&im,&next,route))return SS_BAD;
    *p=(gbr_preview){w->pattern,w->image,w->bank,w->valid,w->has_profile,1};
    w->pattern=next;w->image=im;w->bank=(uint8_t)bank;w->valid=1;w->has_profile=0;
    return SS_OK;
}
static void gbr_preview_end(gr_workspace *w,gbr_preview *p){
    if(!p->active||w->clock.running)return;
    w->pattern=p->pattern;w->image=p->image;w->bank=p->bank;w->valid=p->valid;w->has_profile=p->has_profile;p->active=0;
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
