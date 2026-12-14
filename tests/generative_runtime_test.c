/* SPDX-License-Identifier: GPL-3.0-only */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#include "../firmware/src/generative_sound_native.h"
static uint64_t energy;
static void step(void){
    int32_t o[2*CTL];mix_block(o,CTL);
    for(unsigned i=0;i<2*CTL;i++)energy+=(uint64_t)(o[i]<0?-(int64_t)o[i]:o[i]);
}
int main(void){
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);host_tracks_init();fm6_init();
    trk_live=4;gov_cap=VOICE_BASELINE;mc_host=1;
    for(unsigned t=0;t<4;t++){
        host_preset(&trk[t],TRK_DEF[t][0],TRK_DEF[t][1]);
        trk[t].p[P_MUTE]=0;trk[t].p[P_VOICE]=V_POLY;trk[t].p[P_AMODE]=0;
        trk[t].p[P_DIST]=trk[t].p[P_CHOR]=trk[t].p[P_DLY]=trk[t].p[P_REV]=0;
    }
    /* Exercise all factory snapshots using the same native loader.
     * Each load must retain a valid complete sound, including FM6 data. */
    static gj_sound factory;
    for(unsigned e=0;e<4;e++)for(unsigned i=0;i<gns_factory_count(e);i++){
        assert(!gns_factory(e,e,i));
        assert(!gns_capture(e,&factory)&&gns_valid(&factory));
    }
    for(unsigned e=0;e<4;e++)assert(!gns_factory(e,e,0));
    assert(!gns_pad_model(3,GD_KICK,GD_808));
    assert(!gns_pad_model(3,GD_KICK,GD_AC));
    assert(gns_pad_model(3,GD_RIDE,GD_AC)==SS_BAD);
    assert(!gns_pad_edit(3,GD_KICK,9,100)&&gh_kit[3].pad[GD_KICK].pan==100);
    assert(gns_pad_edit(3,GD_KICK,6,100)==SS_BAD);
    assert(kb_map(&trk[3],0)==36&&kb_map(&trk[3],15)==75&&kb_map(&trk[3],16)==KB_SILENT);
    /* Switching while a tail/held note is active must not wait for quiet.
     * Only the edited track is stopped. */
    assert(!gns_factory(0,GJ_ANALOG,0));
    assert(!gns_factory(3,GJ_DRUM,0));
    trk_note_on_raw(&trk[0],60,110);
    trk_note_on_raw(&trk[3],36,110);
    step();
    assert(!gns_quiet(0)&&!gns_quiet(3));
    assert(!gns_factory(3,GJ_DRUM,1)&&trk[3].preset==1&&gns_quiet(3));
    assert(!gns_quiet(0));
    trk_note_on_raw(&trk[3],49,110);step();
    assert(!gns_factory(3,GJ_DRUM,2)&&trk[3].preset==2&&gns_quiet(3));
    trk_note_on_raw(&trk[3],36,110);step();
    assert(!gns_pad_model(3,GD_KICK,GD_909)&&gh_kit[3].pad[GD_KICK].model==GD_909);
    trk_note_on_raw(&trk[3],36,110);step();
    assert(!gns_factory(3,GJ_LOFI,0)&&trk[3].engine==ENGI_LOFI&&gns_quiet(3));
    assert(!gns_factory(0,GJ_ANALOG,1)&&gns_quiet(0));
    assert(!gns_factory(0,GJ_ANALOG,0));
    assert(!gns_factory(3,GJ_DRUM,0));
    static gj_track snapshots[4];
    for(unsigned t=0;t<4;t++){
        int rc=gns_capture_track(t,&snapshots[t]);
        if(rc){
            fprintf(stderr,"snapshot failure T%u engine %u, sound %u\n",t,trk[t].eng_req,snapshots[t].sound.engine);
            for(unsigned i=0;i<P_COUNT;i++){
                const param_desc_t *d=param_desc_of(trk[t].eng_req,i);
                if(trk[t].p[i]<d->min||trk[t].p[i]>d->max)
                    fprintf(stderr,"param %u %s: %d outside [%d,%d]\n",i,d->label,trk[t].p[i],d->min,d->max);
            }
        }
        assert(!rc);
    }
    snapshots[1].channel=9;snapshots[1].pan=80;snapshots[1].transpose=12;
    for(unsigned t=0;t<4;t++){
        assert(gns_quiet(t)&&gns_valid(&snapshots[t].sound));
        gns_apply_track(t,&snapshots[t]);
    }
    assert(midi_rx[1]==9&&trk[1].p[P_PAN]==16&&midi_transpose[1]==12);
    assert(!memcmp(snapshots[1].sound.fm,fm6_patch[1],FP_SIZE));
    assert(gh_ready[3]&&gd_valid(&gh_kit[3]));
    snapshots[0].sound.param[P_ATK]=255;assert(!gns_valid(&snapshots[0].sound));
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
    /* Real USB queue ownership: exact routed pitches/channels; stop drains
     * Note Offs even if the ring is congested. MIDI-only skips internal DSP. */
    usb.config=1;mo_r=mo_w;gr_output=GR_OUT_USB;
    assert(gr_midi_begin());
    gr_midi_emit(1,72,99);
    assert(mo_w-mo_r==1);
    uint32_t pkt=midi_out_q[mo_r%MQ];
    assert(((pkt>>8)&255u)==0x98u&&((pkt>>16)&127u)==72&&((pkt>>24)&127u)==99);
    mo_r=mo_w;assert(gr_midi_pending());
    mo_w=mo_r+MQ;gr_midi_emit(1,72,0);
    assert(gr_midi_fault&&gr_midi_pending());
    gr_midi_end();assert(gr_midi_pending());
    mo_r=mo_w;gr_midi_drain();assert(!gr_midi_pending()&&mo_w-mo_r==1);
    pkt=midi_out_q[mo_r%MQ];assert(((pkt>>8)&255u)==0x88u&&((pkt>>16)&127u)==72);
    mo_r=mo_w;gr_output=GR_OUT_INTERNAL;gr_midi_fault=0;usb.config=0;
    gr_edit.global.bars=32;gr_edit.global.beats=4;gr_edit.part[2].role=GG_CHORD;gr_edit.part[2].density=100;gr_edit.part[2].playfulness=100;
    unsigned before=gr_work.image.count;assert(gr_edit_generate()==GG_FULL);
    assert(gr_work.valid&&gr_work.image.count==before);
    printf("Native-path runtime: generate, ISR loop, stop, panic, capacity preservation passed. Workspace %zu bytes\n",sizeof gr_work);
    return 0;
}
