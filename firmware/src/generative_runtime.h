/* SPDX-License-Identifier: GPL-3.0-only
 * First native transport bridge, compiled only in non-installable audits.
 * Core 0 foreground owns stopped composition edits. Core 0 audio ISR owns
 * start/stop/tick and note dispatch. Publication is a single-byte mailbox.
 * No live MIDI/key ownership coexistence in this prototype: queued input is
 * discarded during generated playback; panic and sound changes stop it.
 */
#include "../../generative/runtime.h"
static gr_workspace gr_work;
static gf_profile gr_edit;
static volatile uint8_t gr_request,gr_running;
static uint8_t gr_initialized;
static int gr_error;
enum { GR_OUT_INTERNAL,GR_OUT_BOTH,GR_OUT_USB };
/* Global stopped-only output mode. Session channels are snapshotted before
 * first Note On; active bits survive a congested output queue until their
 * Note Off is successfully queued. No heap, and no wait in the audio ISR. */
static uint8_t gr_output,gr_play_output,gr_midi_session,gr_midi_fault;
static uint8_t gr_midi_ch[4],gr_midi_active[4][16];
static int gr_midi_pending(void){
    for(unsigned t=0;t<4;t++)for(unsigned i=0;i<16;i++)if(gr_midi_active[t][i])return 1;
    return 0;
}
static int gr_midi_send(unsigned t,unsigned p,unsigned v){
    unsigned st=(v?0x90u:0x80u)|gr_midi_ch[t];
    return midi_out_try((st>>4)|(st<<8)|(p<<16)|(v<<24));
}
static void gr_midi_emit(unsigned t,unsigned p,unsigned v){
    uint8_t *a=&gr_midi_active[t][p>>3],mask=(uint8_t)(1u<<(p&7u));
    if(!gr_midi_session)return;
    if(v){
        if(gr_midi_fault)return;
        if(gr_midi_send(t,p,v))*a|=mask;else gr_midi_fault=1;
    }else if(*a&mask){
        if(gr_midi_send(t,p,0))*a&=(uint8_t)~mask;else gr_midi_fault=1;
    }
}
static void gr_midi_drain(void){
    if(gr_midi_session)return;
    if(!usb.config){memset(gr_midi_active,0,sizeof gr_midi_active);return;}
    for(unsigned t=0;t<4;t++)for(unsigned p=0;p<128;p++){
        uint8_t *a=&gr_midi_active[t][p>>3],mask=(uint8_t)(1u<<(p&7u));
        if(*a&mask){
            if(!gr_midi_send(t,p,0))return;
            *a&=(uint8_t)~mask;
        }
    }
}
static int gr_midi_begin(void){
    gr_midi_drain();
    if(gr_midi_pending()||(gr_output!=GR_OUT_INTERNAL&&!usb.config)){
        gr_error=GG_INVALID;return 0;
    }
    gr_play_output=gr_output;gr_midi_fault=0;
    for(unsigned t=0;t<4;t++)gr_midi_ch[t]=(uint8_t)(midi_rx_channel(t)-1u);
    gr_midi_session=gr_output!=GR_OUT_INTERNAL;
    return 1;
}
static void gr_midi_end(void){
    gr_midi_session=0;gr_midi_drain();
    if(gr_midi_fault)gr_error=GG_INVALID;
}
static void gr_routes(gt_route route[4]){
    for(unsigned t=0;t<4;t++)route[t]=(gt_route){(uint8_t)midi_rx_channel(t),(uint8_t)!!trk[t].p[P_MUTE],trk[t].eng_req==ENGI_DRUMAC?0:midi_transpose[t]};
}
#if defined(MASHINA_GENERATIVE_TARGET) && MASHINA_GENERATIVE_TARGET && defined(MASHINA_GENERATIVE_LEAN_AUDIT) && MASHINA_GENERATIVE_LEAN_AUDIT && FELUCCA_FLASH
#define GR_NATIVE_SONG 1
#else
#define GR_NATIVE_SONG 0
#endif
#if GR_NATIVE_SONG
/* 0=pattern, 1=song prepared, 2=song playing, 3=restore pattern image. */
static volatile uint8_t gr_song_mode;
static volatile uint8_t grdb_write_busy;
static int gr_song_begin(void);
static int gr_song_advance(unsigned n);
static void gr_song_end(void);
#endif
static void gr_sink(void *unused,unsigned t,unsigned pitch,unsigned velocity){
    (void)unused;
    if(gr_play_output!=GR_OUT_USB){
        if(velocity)trk_note_on_raw(&trk[t],pitch,velocity);
        else trk_note_off_raw(&trk[t],pitch);
    }
    gr_midi_emit(t,pitch,velocity);
}
static void gr_discard_input(void){
    mi_r=mi_w; midi_in_overflow=0;
    kb_prev=fm1_in.notes;
    memset(kb_note,KB_SILENT,sizeof kb_note);
    memset(kb_on,0,sizeof kb_on);memset(kb_sn,0,sizeof kb_sn);
}
static void gr_silence(void){
    mo_flush_of((1u<<NTRK)-1u);
    for(unsigned t=0;t<NTRK;t++)midi_silence_track(t);
    gr_discard_input();
}
static void gr_abort(void){
#if GR_NATIVE_SONG
    if(gr_song_mode==1u||gr_song_mode==2u){
        gr_song_end();
        gr_song_mode=3u;
        if(gr_running)gr_silence();
    }else
#endif
    if(gr_running){gt_stop(&gr_work.clock,gr_sink,0);gr_silence();}
    gr_midi_end();gr_request=0;RING_PUBLISH();gr_running=0;
}
static int gr_audio_block(unsigned n,int abort){
    if(gr_midi_session&&(!usb.config||gr_midi_fault)){
        gr_midi_fault=1;gr_abort();return 1;
    }
    if(!gr_midi_session&&gr_midi_pending())gr_midi_drain();
#if GR_NATIVE_SONG
    /* Storage writes run only while stopped. Silence on every block while
     * the foreground owns flash; queued live input is discarded. */
    if(grdb_write_busy){gr_silence();return 1;}
#endif
    if(abort){gr_abort();return 0;}
    if(gr_request==2u){
        gr_abort();return 1;
    }
#if GR_NATIVE_SONG
    if(gr_request==3u){
        gr_request=0;
        if(gr_song_mode!=1u||gr_running)return 0;
        gr_silence();
        if(gr_midi_begin()&&gr_song_begin()==0){gr_song_mode=2u;gr_running=1;}
        else{gr_midi_end();gr_song_mode=3u;}
        return 1;
    }
    if(gr_song_mode==2u&&gr_running){
        gr_discard_input();
        if(gr_song_advance(n))gr_abort();
        return 1;
    }
#endif
    if(gr_request==1u){
        gr_request=0;
        if(!gr_work.valid||gr_running)return 0;
        gr_silence();
        if(gr_midi_begin()){
            if(gt_start(&gr_work.clock,&gr_work.image,FS,0,gr_sink,0)==GG_OK)gr_running=1;
            else gr_midi_end();
        }
        return 1; /* tick zero for this first rendered block */
    }
    if(!gr_running)return 0;
    gr_discard_input();
    if(gt_advance(&gr_work.clock,n,gr_sink,0)!=GG_OK||!gr_work.clock.running)gr_abort();
    return 1;
}
/* Stopped foreground path. An ISR never starts until the request is
 * published after gr_generate returns. The audit UI is the sole producer. */
static int gr_edit_generate(void){
    if(gr_running||gr_request)return GG_INVALID;
#if GR_NATIVE_SONG
    if(gr_song_mode)return GG_INVALID;
#endif
    gr_error=gr_generate(&gr_work,&gr_edit,15u);
    return gr_error;
}
static void gr_init_edit(void){
    if(!gr_initialized){gr_initialized=1;midi_rx[3]=10;gr_edit=gr_defaults();gr_edit_generate();}
}
static void gr_toggle(void){
    if(gr_request)return;
    RING_PUBLISH();
    #if GR_NATIVE_SONG
    if(gr_song_mode){gr_request=gr_running?2u:gr_song_mode==1u?3u:0u;return;}
    #endif
    if(!gr_running&&gr_work.valid){
        gt_route route[4];gr_routes(route);
        gr_error=gt_prepare(&gr_work.image,&gr_work.pattern,route);
        if(gr_error)return;
        if(gr_output!=GR_OUT_INTERNAL&&!gt_midi_compatible(&gr_work.image,route)){gr_error=GG_INVALID;return;}
    }
    RING_PUBLISH();gr_request=gr_running?2u:gr_work.valid?1u:0u;
}
