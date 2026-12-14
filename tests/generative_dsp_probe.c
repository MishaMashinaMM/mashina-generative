/* SPDX-License-Identifier: GPL-3.0-only
 * First actual inherited DSP bridge probe, not a target device build.
 * DRUM-AC is a temporary acoustic renderer; final hybrid is not implemented.
 */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#include "../generative/profile.h"
#include "../generative/transport.h"
#define CAP 512
static gg_note notes[4][CAP];
static gt_event ev[8*CAP];
static unsigned starts[4],stops[4];
static unsigned drum_key(unsigned p){
    switch(p){case 49:return 37;case 51:return 40;case 45:return 43;case 47:return 45;case 50:return 47;default:return p;}
}
static void deliver(void *ctx,unsigned t,unsigned p,unsigned v){
    (void)ctx;assert(t<4);
    if(t==3)p=drum_key(p);
    if(v){starts[t]++;trk_note_on(&trk[t],p,v);}
    else {stops[t]++;trk_note_off(&trk[t],p);}
}
int main(void){
    gf_profile p={.name="DSP bridge",.global={1234,2,GG_DORIAN,2,4,4,30,80,20,0,30},.bpm=120};
    gg_harmony h;gp_pattern pat={.name="DSP bridge",.bpm=120,.bars=2,.beats=4,.unit=4};
    gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    gt_image image={ev,8*CAP,0,0,0};gt_clock c={0};
    const unsigned engines[4]={ENGI_ANALOG,ENGI_FM6,ENGI_LOFI,ENGI_DRUMAC};
    const unsigned roles[4]={GG_BASS,GG_LEAD,GG_PAD,GG_DRUMS};
    const unsigned low[4]={36,60,48,0},high[4]={48,84,72,127};
    unsigned t,block;uint64_t energy=0;
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);host_tracks_init();
    trk_live=4;gov_cap=VOICE_BASELINE;mc_host=1;
    for(t=0;t<4;t++){
        host_preset(&trk[t],engines[t],0);
        trk[t].p[P_VOICE]=V_POLY;trk[t].p[P_MUTE]=0;
        trk[t].p[P_AMODE]=0;trk[t].p[P_HVEL]=0;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
        p.part[t]=(gg_part){roles[t],low[t],high[t],85,30,75,95,10,30,20,30,20,30};
        pat.tracks[t]=(gg_buffer){notes[t],CAP,0};
    }
    for(t=4;t<NTRK;t++)trk[t].p[P_MUTE]=1;
    assert(!gg_harmonize(&p.global,&h)&&!gf_generate(&p,&h,15,pat.tracks));
    assert(!gt_prepare(&image,&pat,route)&&!gt_start(&c,&image,FS,1,deliver,NULL));
    for(block=0;c.running&&block<6u*FS/CTL;block++){
        int32_t o[2*CTL];mix_block(o,CTL);
        for(unsigned i=0;i<2*CTL;i++)energy+=(uint64_t)(o[i]<0?-(int64_t)o[i]:o[i]);
        assert(!gt_advance(&c,CTL,deliver,NULL));
    }
    assert(!c.running&&energy>0);
    for(t=0;t<4;t++){assert(starts[t]&&starts[t]==stops[t]);printf("T%u engine %u: %u note pairs\n",t+1,engines[t],starts[t]);}
    printf("Inherited mixed DSP bridge passed, %u blocks, energy %llu\n",block,(unsigned long long)energy);
    return 0;
}
