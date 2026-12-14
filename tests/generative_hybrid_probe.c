/* SPDX-License-Identifier: GPL-3.0-only
 * Mixed host bridge: actual ANALOG/FM6/LOFI and acoustic drum bodies from
 * MASHINA plus classic sample cymbals from MASHINA DRUMS. This is NOT the
 * target integrated audio path: classic bus bypasses inherited FX/master
 * and the two allocators are still separate.
 */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#include "../generative/profile.h"
#include "../generative/transport.h"
#include "../generative/drum.h"
#define CAP 512
static gg_note notes[4][CAP];
static gt_event events[8*CAP];
static gd_engine drum;
static gd_kit kits[4];
static unsigned is_drum[4],starts[4],stops[4],ac_hits,classic_hits;
static uint64_t synth_energy,classic_energy;
static void send_event(void *ctx,unsigned track,unsigned pitch,unsigned velocity){
    (void)ctx;assert(track<4);
    if(velocity)starts[track]++;else stops[track]++;
    if(!is_drum[track]){
        if(velocity)trk_note_on(&trk[track],pitch,velocity);
        else trk_note_off(&trk[track],pitch);
        return;
    }
    unsigned pad=gd_index(pitch);assert(pad<GD_PADS);
    gd_pad *p=&kits[track].pad[pad];
    if(p->model==GD_AC){
        unsigned note=AC_NOTES[p->kind];
        if(velocity){
            unsigned scaled=velocity*p->level/127;
            if(scaled){trk_note_on_raw(&trk[track],note,scaled);ac_hits++;}
        }else trk_note_off_raw(&trk[track],note);
    }else if(velocity){
        assert(gd_trigger_on(&drum,&kits[track],track,pitch,velocity));classic_hits++;
    }
}
/* Map shared knobs onto the inherited native body patch; the complete
 * eight-knob parity (especially ATTACK/DRIVE/GRAIN) is still pending. */
static void ac_setup(unsigned t){
    for(unsigned i=0;i<GD_PADS;i++){
        gd_pad *p=&kits[t].pad[i];if(p->model!=GD_AC)continue;
        unsigned k=p->kind;
        ac_patch_set(&trk[t],k,0,p->edit[0]);
        ac_patch_set(&trk[t],k,1,127-p->edit[1]);
        ac_patch_set(&trk[t],k,2,p->edit[4]);
        ac_patch_set(&trk[t],k,3,p->edit[5]);
        ac_patch_set(&trk[t],k,5,p->edit[3]);
    }
}
int main(void){
    gf_profile p={.name="Hybrid band",.global={1729,2,GG_DORIAN,4,4,4,60,80,20,0,30},.bpm=140};
    gg_harmony harmony;gp_pattern pat={.name="Hybrid band",.bpm=140,.bars=4,.beats=4,.unit=4};
    gt_route route[4]={{1,0,0},{10,0,0},{3,0,0},{4,0,0}};
    gt_image image={events,8*CAP,0,0,0};gt_clock clock={0};
    const unsigned eng[4]={ENGI_ANALOG,ENGI_DRUMAC,ENGI_FM6,ENGI_LOFI};
    const unsigned roles[4]={GG_BASS,GG_DRUMS,GG_LEAD,GG_PAD};
    const unsigned low[4]={36,0,60,48},high[4]={48,127,84,72};
    assert(FS==44100&&CTL==32);
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);host_tracks_init();
    trk_live=4;gov_cap=VOICE_BASELINE;mc_host=1;
    gd_init(&drum,123);
    for(unsigned t=0;t<4;t++){
        is_drum[t]=roles[t]==GG_DRUMS;
        gd_acoustic(&kits[t]);assert(gd_valid(&kits[t]));
        host_preset(&trk[t],eng[t],0);
        trk[t].p[P_VOICE]=V_POLY;trk[t].p[P_MUTE]=0;
        trk[t].p[P_AMODE]=0;trk[t].p[P_HVEL]=0;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
        if(is_drum[t])ac_setup(t);
        p.part[t]=(gg_part){roles[t],low[t],high[t],100,50,75,95,10,30,70,30,20,30};
        pat.tracks[t]=(gg_buffer){notes[t],CAP,0};
    }
    for(unsigned t=4;t<NTRK;t++)trk[t].p[P_MUTE]=1;
    assert(!gg_harmonize(&p.global,&harmony)&&!gf_generate(&p,&harmony,15,pat.tracks));
    assert(!gt_prepare(&image,&pat,route)&&!gt_start(&clock,&image,FS,1,send_event,NULL));
    for(unsigned block=0;clock.running&&block<10u*FS/CTL;block++){
        int32_t a[2*CTL],b[2*CTL];mix_block(a,CTL);gd_render(&drum,b,CTL);
        for(unsigned i=0;i<2*CTL;i++){
            synth_energy+=(uint64_t)(a[i]<0?-(int64_t)a[i]:a[i]);
            classic_energy+=(uint64_t)(b[i]<0?-(int64_t)b[i]:b[i]);
        }
        assert(!gt_advance(&clock,CTL,send_event,NULL));
    }
    assert(!clock.running&&synth_energy&&classic_energy&&ac_hits&&classic_hits);
    for(unsigned t=0;t<4;t++)assert(starts[t]&&starts[t]==stops[t]);
    printf("Mixed band: acoustic body hits %u, classic hits %u, synth and classic buses audible; shared classic state %zu bytes\n",ac_hits,classic_hits,sizeof drum);
    return 0;
}
