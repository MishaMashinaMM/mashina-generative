/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include "../generative/drum.h"
#include "classic_hit.h"
static gd_engine a,b;
int main(void){
    gd_kit kit;int32_t x[64],y[64];
    assert(gd_909_kind[GD_RIDE]==C9_RIDE&&gd_909_kind[GD_CRASH]==C9_CRASH&&gd_909_kind[GD_SPLASH]==C9_SPLASH);
    assert(gd_808_kind[GD_COWBELL]==C8_COWBELL&&gd_808_kind[GD_SHAKER]==C8_MARACAS&&gd_808_kind[GD_CLAVE]==C8_CLAVE);
    for(unsigned bank=0;bank<3;bank++){
        if(bank==2)gd_natural(&kit);else gd_default(&kit,bank);
        assert(gd_valid(&kit));
        for(unsigned p=0;p<GD_PADS;p++){
            uint64_t energy=0;
            gd_init(&a,123);gd_init(&b,123);
            assert(gd_index(gd_note[p])==p);
            assert(gd_trigger(&a,&kit,gd_note[p],100)&&gd_trigger(&b,&kit,gd_note[p],100));
            for(unsigned n=0;n<1400;n++){
                gd_render(&a,x,32);gd_render(&b,y,32);
                assert(!memcmp(x,y,sizeof x));
                for(unsigned j=0;j<64;j++)energy+=(uint64_t)(x[j]<0?-(int64_t)x[j]:x[j]);
            }
            assert(energy>0);
        }
    }
    gd_init(&a,9);gd_default(&kit,0);
    assert(!gd_trigger(&a,&kit,0,100));
    assert(gd_trigger(&a,&kit,46,110));gd_render(&a,x,32);
    assert(gd_trigger(&a,&kit,42,110));gd_render(&a,x,32);
    for(unsigned i=0;i<GD_VOICES;i++)assert(!a.hit[i].active||a.hit[i].pad!=GD_OH);
    for(unsigned i=0;i<100;i++)assert(gd_trigger(&a,&kit,49,90));
    assert(gd_render(&a,x,32)<=GD_VOICES);
    gd_init(&a,11);gd_default(&kit,0);
    assert(gd_trigger_on(&a,&kit,0,46,100)&&gd_trigger_on(&a,&kit,2,46,100));
    assert(gd_trigger_on(&a,&kit,0,42,100));gd_render(&a,x,32);
    unsigned other=0;
    for(unsigned i=0;i<GD_VOICES;i++)if(a.hit[i].active&&a.hit[i].pad==GD_OH){
        assert(a.hit[i].track==2);other++;
    }
    assert(other==1);
    gd_acoustic(&kit);assert(gd_valid(&kit)&&kit.pad[GD_SNARE].model==GD_AC);
    assert(!gd_trigger_on(&a,&kit,1,38,100));
    assert(gd_trigger_on(&a,&kit,1,51,100));
    gd_default(&kit,0);kit.pad[0].pan=0;gd_init(&a,1);assert(gd_trigger(&a,&kit,36,110));
    gd_render(&a,x,32);for(unsigned i=0;i<32;i++)assert(x[2*i+1]==0);
    printf("Unified 16-pad classic prototype: all 48 kit sounds, isolated state, GM map and choke passed; hit=%zu, pool=%zu bytes\n",sizeof(gd_hit),sizeof(gd_engine));
    return 0;
}
