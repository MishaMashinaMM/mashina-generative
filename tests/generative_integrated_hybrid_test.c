/* SPDX-License-Identifier: GPL-3.0-only
 * Actual inherited allocator and mixer path, opt-in host-only.
 * All sound engines share the same weighted voice accounting.
 */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#include "../generative/profile.h"
#include "../generative/transport.h"
#define CAP 512u
static gg_note notes[4][CAP];
static gt_event events[8*CAP];
static unsigned starts[4],stops[4];
static void deliver(void *ctx,unsigned t,unsigned p,unsigned v){
    (void)ctx;assert(t<4);
    if(v){starts[t]++;trk_note_on(&trk[t],p,v);}else{stops[t]++;trk_note_off(&trk[t],p);}
}
static uint64_t energy;
static void render(void){
    int32_t out[2*CTL];mix_block(out,CTL);
    for(unsigned i=0;i<2*CTL;i++)energy+=(uint64_t)(out[i]<0?-(int64_t)out[i]:out[i]);
    voice_work_t w=voice_work(0);
    assert(w.count<=voice_cap()&&w.live<=voice_work_limit()&&w.work<=voice_work_limit()+VOICE_FADE_RESERVE);
}
static void reset(void){
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    memset(gh_ready,0,sizeof gh_ready);memset(gh_pool,0,sizeof gh_pool);
    host_tracks_init();trk_live=4;gov_cap=VOICE_BASELINE;mc_host=1;mc_host_v12=1;load_tight=0;gov_lite=0;
    for(unsigned t=0;t<4;t++){
        host_preset(&trk[t],ENGI_DRUMAC,0);
        trk[t].p[P_MUTE]=0;trk[t].p[P_LEVEL]=100;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
    }
    for(unsigned t=4;t<NTRK;t++)trk[t].p[P_MUTE]=1;
}
int main(void){
    gd_kit kit;gd_acoustic(&kit);reset();
#if MASHINA_GENERATIVE_PLATFORM
    assert(NPART==4&&NENG_SHOWN==4);
    for(unsigned e=0;e<NENGINES;e++){
        int ok=e==ENGI_ANALOG||e==ENGI_FM6||e==ENGI_LOFI||e==ENGI_DRUMAC;
        assert(!!eng_ok(e)==ok);
        assert(ok?ENGINES[e]!=&ENG_GONE:ENGINES[e]==&ENG_GONE);
        assert(ok?eng_idx(e)==e:eng_idx(e)==ENGI_ANALOG);
    }
    for(unsigned t=0;t<NPART;t++)assert(eng_ok(TRK_DEF[t][0]));
    assert(MIDI_TRACK_MASK==15u);
    song.g[G_ROUTE]=2;
    for(unsigned t=0;t<NPART;t++){
        midi_rx[t]=(uint8_t)(t+1u);
        assert(midi_route_mask(t)==(1u<<t));
        assert(midi_zone_accept(t,0,1)&&midi_zone_accept(t,127,127));
    }
    assert(!midi_route_mask(4)&&!midi_route_mask(5));
#endif
    assert(gh_set_kit(&trk[0],&kit)&&gh_set_kit(&trk[1],&kit));
    /* Test exact GM, independent hat choking, per-hit ownership. */
    trk_note_on(&trk[0],46,100);trk_note_on(&trk[1],46,100);render();
    trk_note_on(&trk[0],42,100);
    unsigned own=0,other=0;
    for(unsigned i=0;i<NVOICE;i++){
        voice_t *a=&trk[0].v[i],*b=&trk[1].v[i];
        if(a->active&&a->note==46){assert(a->stage==4u);own++;}
        if(b->active&&b->note==46){assert(b->stage!=4u);other++;}
    }
    assert(own&&other);
    for(unsigned i=0;i<10;i++)render();
    for(unsigned i=0;i<NVOICE;i++)assert(!trk[0].v[i].active||trk[0].v[i].note!=46);
    for(unsigned p=0;p<GD_PADS;p++){
        reset();assert(gh_set_kit(&trk[2],&kit));energy=0;
        trk_note_on(&trk[2],gd_note[p],110);
        for(unsigned i=0;i<100;i++)render();
        assert(energy>0);
    }
    reset();
    gf_profile profile={.name="Hybrid band",.global={1729,2,GG_DORIAN,4,4,4,60,80,20,0,30},.bpm=140};
    gg_harmony harmony;gp_pattern pat={.name="Hybrid band",.bpm=140,.bars=4,.beats=4,.unit=4};
    gt_route route[4]={{1,0,0},{10,0,0},{3,0,0},{4,0,0}};
    gt_image image={events,8*CAP,0,0,0};gt_clock clock={0};
    const unsigned eng[4]={ENGI_ANALOG,ENGI_DRUMAC,ENGI_FM6,ENGI_LOFI};
    const unsigned roles[4]={GG_BASS,GG_DRUMS,GG_LEAD,GG_PAD};
    const unsigned low[4]={36,0,60,48},high[4]={48,127,84,72};
    for(unsigned t=0;t<4;t++){
        host_preset(&trk[t],eng[t],0);
        trk[t].p[P_VOICE]=V_POLY;trk[t].p[P_MUTE]=0;
        trk[t].p[P_AMODE]=0;trk[t].p[P_HVEL]=0;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
        profile.part[t]=(gg_part){roles[t],low[t],high[t],100,50,75,95,10,30,70,30,20,30};
        pat.tracks[t]=(gg_buffer){notes[t],CAP,0};
    }
    assert(gh_set_kit(&trk[1],&kit));
    assert(!gg_harmonize(&profile.global,&harmony)&&!gf_generate(&profile,&harmony,15,pat.tracks));
    assert(!gt_prepare(&image,&pat,route)&&!gt_start(&clock,&image,FS,1,deliver,NULL));
    energy=0;
    for(unsigned block=0;clock.running&&block<10u*FS/CTL;block++){
        render();assert(!gt_advance(&clock,CTL,deliver,NULL));
    }
    assert(!clock.running&&energy>0);
    for(unsigned t=0;t<4;t++)assert(starts[t]&&starts[t]==stops[t]);
    printf("Integrated hybrid host DSP: all pads audible; shared weighted voice budget; classic pool %zu bytes, denied %u\n",sizeof gh_pool,gh_denied);
    return 0;
}
