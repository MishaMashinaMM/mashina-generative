/* SPDX-License-Identifier: GPL-3.0-only */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
static uint64_t energy;
static void step(void){
    int32_t o[2*CTL];mix_block(o,CTL);
    for(unsigned i=0;i<2*CTL;i++)energy+=(uint64_t)(o[i]<0?-(int64_t)o[i]:o[i]);
}
int main(void){
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);host_tracks_init();
    trk_live=4;gov_cap=VOICE_BASELINE;mc_host=1;
    for(unsigned t=0;t<4;t++){
        host_preset(&trk[t],TRK_DEF[t][0],TRK_DEF[t][1]);
        trk[t].p[P_MUTE]=0;trk[t].p[P_VOICE]=V_POLY;trk[t].p[P_AMODE]=0;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
    }
    gr_init_edit();assert(gr_work.valid&&!gr_error);
    unsigned count=gr_work.image.count;assert(count>0);
    gr_toggle();step();assert(gr_running);
    for(unsigned i=0;i<2u*FS/CTL;i++)step();
    assert(gr_running&&energy>0&&gr_work.clock.pos>0);
    assert(gr_edit_generate()==GG_INVALID);
    gr_toggle();step();assert(!gr_running&&!gr_work.clock.running);
    gr_edit.global.seed++;assert(!gr_edit_generate());
    gr_toggle();step();assert(gr_running);
    panic_all_req=1;step();assert(!gr_running&&!gr_work.clock.running);
    gr_edit.global.bars=32;gr_edit.global.beats=4;gr_edit.part[2].role=GG_CHORD;gr_edit.part[2].density=100;gr_edit.part[2].playfulness=100;
    unsigned before=gr_work.image.count;assert(gr_edit_generate()==GG_FULL);
    assert(gr_work.valid&&gr_work.image.count==before);
    printf("Native-path runtime: generate, ISR loop, stop, panic, capacity preservation passed. Workspace %zu bytes\n",sizeof gr_work);
    return 0;
}
