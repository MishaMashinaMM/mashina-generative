/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/db_runtime.h"
static uint8_t flash[SS_PHYS*SS_PAGE],wire[GB_PATTERN_MAX];
static ss_store store;
static gr_workspace w;
static unsigned denied,erases,programs;
static int cut=-1,read_fail,erase_fail=-1;
static int rd(void *c,uint32_t o,void *d,uint32_t n){(void)c;if(read_fail||o>sizeof flash||n>sizeof flash-o)return -1;memcpy(d,flash+o,n);return 0;}
static int er(void *c,uint8_t p){(void)c;erases++;if((int)p==erase_fail){memset(flash+p*SS_PAGE,255,SS_PAGE/2);return -1;}memset(flash+p*SS_PAGE,255,SS_PAGE);return 0;}
static int pr(void *c,uint32_t o,const void *d,uint32_t n){(void)c;const uint8_t *p=d;int fail=(int)++programs==cut;if(fail)n/=2;for(unsigned i=0;i<n;i++){assert((flash[o+i]&p[i])==p[i]);flash[o+i]&=p[i];}return fail?-1:0;}
static int noer(void *c,uint8_t p){(void)c;(void)p;denied++;return -1;}
static int nopr(void *c,uint32_t o,const void *d,uint32_t n){(void)c;(void)o;(void)d;(void)n;denied++;return -1;}
int main(void){
    ss_io rw={0,rd,er,pr},ro={0,rd,noer,nopr};
    memset(flash,255,sizeof flash);assert(gb_open(&store,ro)==SS_BAD&&!denied);
    /* Blank roots are not enough: refuse even one legacy byte at the
     * last physical sector, without a single erase/program operation. */
    flash[sizeof flash-1]=0;assert(gb_init_blank(&store,rw)==GB_NOT_BLANK);
    assert(!erases&&!programs);flash[sizeof flash-1]=255;
    read_fail=1;assert(gb_init_blank(&store,rw)==SS_IO&&!programs);read_fail=0;
    /* Torn first-root programming must fail closed. No auto-erase/retry. */
    for(int i=1;i<=3;i++){
        memset(flash,255,sizeof flash);programs=0;cut=i;
        assert(gb_init_blank(&store,rw)==SS_IO&&!erases);
        cut=-1;assert(gb_open(&store,ro)==SS_BAD);
        unsigned before=programs;
        assert(gb_init_blank(&store,rw)==GB_NOT_BLANK&&programs==before&&!erases);
    }
    memset(flash,255,sizeof flash);programs=0;cut=-1;
    assert(!gb_init_blank(&store,rw)&&!erases&&programs==3);
    assert(!gb_open(&store,rw));
    unsigned before=programs;
    assert(gb_init_blank(&store,rw)==GB_NOT_BLANK&&programs==before&&!erases);
    assert(!gb_open(&store,rw));gf_profile p=gr_defaults();
    assert(!gr_generate(&w,&p,15));
    assert(!gb_save_pattern(&store,12,&w.pattern,wire,sizeof wire));
    p.global.seed++;p.bpm=140;assert(!gr_generate(&w,&p,15));
    assert(!gb_save_pattern(&store,2,&w.pattern,wire,sizeof wire));
    assert(!gb_save_pattern(&store,30,&w.pattern,wire,sizeof wire));
    assert(!gb_open(&store,ro));
    uint16_t id;
    assert(!gbr_browse(&store,0,1,&id)&&id==2);
    assert(!gbr_browse(&store,id,1,&id)&&id==12);
    assert(!gbr_browse(&store,id,1,&id)&&id==30);
    assert(!gbr_browse(&store,id,1,&id)&&id==2);
    assert(!gbr_browse(&store,id,-1,&id)&&id==30);
    gbr_list list;
    assert(!gbr_pattern_list(&store,12,&list)&&list.count==3&&list.rank==2&&list.shown==3);
    assert(list.rows[0].id==2&&list.rows[1].id==12&&list.rows[1].bpm==120&&list.rows[2].id==30);
    assert(!gbr_pattern_list(&store,0,&list)&&list.selected==2&&list.rank==1);
    assert(!gbr_pattern_list(&store,99,&list)&&list.selected==30&&list.rank==3);
    static gt_event preview_events[GR_EVENTS];gbr_preview preview={0};
    gp_pattern draft=w.pattern;gt_image original=w.image;unsigned bank=w.bank;
    assert(!gbr_preview_begin(&store,12,&w,&preview,preview_events,GR_EVENTS,wire,sizeof wire));
    assert(w.pattern.bpm==120&&!w.has_profile&&w.image.events==preview_events);
    gbr_preview_end(&w,&preview);
    assert(w.bank==bank&&w.pattern.bpm==draft.bpm&&w.pattern.tracks[0].notes==draft.tracks[0].notes&&w.image.events==original.events&&w.has_profile);
    assert(gbr_preview_begin(&store,99,&w,&preview,preview_events,GR_EVENTS,wire,sizeof wire)==SS_MISSING&&!preview.active&&w.pattern.bpm==draft.bpm);
    gv_time v=gv_window(&draft,1,1921);unsigned x,ww;
    assert(v.first==1920&&v.length==1920);
    assert(gv_rect(v,(gg_note){1910,20,60,100},192,&x,&ww)&&x==0&&ww==1);
    assert(!gv_rect(v,(gg_note){0,120,60,100},192,&x,&ww));
    assert(gv_pitch_low(0)==0&&gv_pitch_low(127)==116);
    assert(!gbr_load(&store,12,&w,wire,sizeof wire)&&w.pattern.bpm==120&&!w.has_profile);
    size_t n=w.image.count;assert(n);
    assert(gbr_load(&store,99,&w,wire,sizeof wire)==SS_MISSING&&w.pattern.bpm==120&&w.image.count==n);
    assert(gr_generate(&w,&p,1)==GG_INVALID);
    assert(!gr_generate(&w,&p,15)&&w.has_profile);
    assert(!denied);
    /* Fresh ID save preserves existing objects. Missing/invalid stores do
     * not format, and failed read-only saves cannot publish an ID. */
    uint16_t fresh=999;
    assert(gbr_save_new(&store,&w,wire,sizeof wire,&fresh)==SS_IO&&fresh==999&&denied);
    assert(!gb_open(&store,rw));
    assert(!gbr_save_new(&store,&w,wire,sizeof wire,&fresh)&&fresh==31);
    assert(!gbr_load(&store,12,&w,wire,sizeof wire)&&w.pattern.bpm==120);
    assert(!gbr_load(&store,31,&w,wire,sizeof wire)&&w.pattern.bpm==140);
    /* Confirmed migration cannot erase an existing valid database. */
    unsigned e0=erases,p0=programs;
    assert(gb_clean_initialize(&store,rw,1)==SS_BUSY&&erases==e0&&programs==p0);
    assert(!gbr_load(&store,31,&w,wire,sizeof wire));
    memset(flash,0x35,sizeof flash);e0=erases;p0=programs;
    assert(gb_clean_initialize(&store,rw,0)==SS_BAD&&erases==e0&&programs==p0);
    read_fail=1;assert(gb_clean_initialize(&store,rw,1)==SS_IO&&erases==e0&&programs==p0);read_fail=0;
    erase_fail=40;
    assert(gb_clean_initialize(&store,rw,1)==SS_IO&&programs==p0);
    assert(gb_open(&store,ro)==SS_BAD);
    erase_fail=-1;
    assert(!gb_clean_initialize(&store,rw,1));
    gb_stats stats;assert(!gb_measure(&store,&stats)&&stats.free==SS_BYTES&&!stats.patterns);
    for(unsigned i=SS_PAGE;i<sizeof flash;i++)assert(flash[i]==255);
    e0=erases;p0=programs;
    assert(gb_clean_initialize(&store,rw,1)==SS_BUSY&&erases==e0&&programs==p0);
    puts("Read-only browse, atomic load, and explicitly confirmed incompatible-media initialization passed");
    return 0;
}
