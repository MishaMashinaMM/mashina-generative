/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/sound.h"
#include "../generative/runtime.h"
static uint8_t nor[SS_PHYS*SS_PAGE],wire[9000],encoded[GJ_MAX],check[GJ_MAX];
static ss_store store;static gr_workspace w;static gj_project project,loaded;
static int rd(void *c,uint32_t o,void *d,uint32_t n){(void)c;if(o>sizeof nor||n>sizeof nor-o)return -1;memcpy(d,nor+o,n);return 0;}
static int er(void *c,uint8_t p){(void)c;memset(nor+p*SS_PAGE,255,SS_PAGE);return 0;}
static int pr(void *c,uint32_t o,const void *d,uint32_t n){(void)c;const uint8_t *p=d;for(unsigned i=0;i<n;i++){assert((nor[o+i]&p[i])==p[i]);nor[o+i]&=p[i];}return 0;}
int main(void){
    memset(nor,255,sizeof nor);ss_io io={0,rd,er,pr};assert(!gb_init_blank(&store,io));
    gf_profile prof=gr_defaults();assert(!gr_generate(&w,&prof,15));
    assert(!gb_save_pattern(&store,7,&w.pattern,wire,sizeof wire));
    assert(!gb_save_profile(&store,9,&prof));
    gb_row row={7,2,0,0};gb_song song={.name="Song",.bpm=120,.passes=1,.count=1,.rows=&row};
    assert(!gb_save_song(&store,11,&song,wire,sizeof wire));
    memcpy(project.name,"Complete band",14);project.pattern=7;project.song=11;project.profile=9;
    for(unsigned t=0;t<4;t++){
        gj_track *v=&project.track[t];v->channel=t==3?10:t+1;v->level=100;v->pan=64;v->transpose=t==2?-12:0;
        v->sound.engine=t;v->sound.count=120;memcpy(v->sound.name,"Sound",6);
        for(unsigned i=0;i<v->sound.count;i++)v->sound.param[i]=(int16_t)(i%128)-64;
        if(t==GJ_FM6)for(unsigned i=0;i<GJ_FM_BYTES;i++)v->sound.fm[i]=(uint8_t)(i%128);
        if(t==GJ_DRUM){gd_acoustic(&v->sound.kit);v->sound.kit.pad[GD_RIDE].edit[1]=95;}
    }
    project.has_globals=1;project.output=2;project.global[0]=-12;project.global[1]=63;
    size_t n,m;assert(!gj_encode(&project,encoded,sizeof encoded,&n));
    assert(!gj_decode(&loaded,encoded,n));assert(!gj_encode(&loaded,check,sizeof check,&m)&&n==m&&!memcmp(encoded,check,n));
    for(size_t i=0;i<n;i++)assert(gj_decode(&loaded,encoded,i)==SS_BAD);
    assert(!gj_save(&store,1,&project,wire,sizeof wire));
    project.profile=99;assert(gj_save(&store,2,&project,wire,sizeof wire)==SS_MISSING);project.profile=9;
    assert(!gj_save_sound(&store,2,&project.track[3].sound,wire,sizeof wire));
    assert(!gb_open(&store,io));assert(!gj_load(&store,1,&loaded,wire,sizeof wire));
    assert(loaded.has_globals&&loaded.output==2&&loaded.global[0]==-12&&loaded.global[1]==63);
    assert(loaded.track[3].sound.kit.pad[GD_RIDE].edit[1]==95&&loaded.track[1].sound.fm[100]==100&&loaded.track[2].transpose==-12);
    gb_stats stats;assert(!gb_measure(&store,&stats)&&stats.patterns==1&&stats.songs==1&&stats.profiles==1&&stats.sounds==1&&stats.projects==1);
    assert(gb_delete(&store,GB_PROFILE,9)==SS_BUSY&&gb_delete(&store,GB_SONG,11)==SS_BUSY&&gb_delete(&store,GB_PATTERN,7)==SS_BUSY);
    assert(!gb_delete(&store,GB_SOUND,2));assert(!gj_load(&store,1,&loaded,wire,sizeof wire));
    assert(!gb_delete(&store,GB_PROJECT,1)&&!gb_delete(&store,GB_SONG,11)&&!gb_delete(&store,GB_PATTERN,7)&&!gb_delete(&store,GB_PROFILE,9));
    printf("Four-sound project snapshot %zu bytes: roundtrip, refs and independent sounds passed\n",n);return 0;
}
