/* SPDX-License-Identifier: GPL-3.0-only */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>

static void reset_poly(uint32_t engine,int dual)
{
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    host_tracks_init();sys_load=LOAD_FULL;gov_lite=0;
    gov_cap=VOICE_BASELINE;load_tight=0;mc_off=0;mc_host_v12=dual;
    for(uint32_t i=0;i<NTRK;i++){
        host_preset(&trk[i],engine,0);
        trk[i].p[P_VOICE]=V_POLY;
        trk[i].p[P_MUTE]=0;trk[i].p[P_SUS]=127;
        trk[i].p[P_AMODE]=0;trk[i].p[P_HVEL]=0;
    }
}
static void populate(uint32_t n)
{
    for(uint32_t i=0;i<n;i++){
        trk_note_on(&trk[i%NTRK],48+i,100);
        voice_work_t w=voice_work(0);
        assert(w.count<=voice_cap());
        assert(w.live<=voice_work_limit());
        assert(w.work<=voice_work_limit()+VOICE_FADE_RESERVE);
    }
}
int main(void)
{
    reset_poly(ENGI_LOFI,1);
    populate(16);
    assert(voice_cap()==NPART*NVOICE && voice_ref_cap()==12 && voices_busy()==16);
    printf("16 inexpensive LOFI voices at 12 reference units\n");
    reset_poly(ENGI_ANALOG,1);populate(12);
    assert(voices_busy()==12 && voice_work(0).live==48);
    /* Cheap ANALOG path earns 16 notes at the same weighted budget.
     * Exercise explicit parameters, not assumptions about a factory preset. */
    reset_poly(ENGI_ANALOG,1);
    for(uint32_t k=0;k<NTRK;k++){
        track_t *t=&trk[k];
        t->p[P_E0]=3;t->p[P_E2]=t->p[P_E3]=t->p[P_E6]=0;
        t->p[P_FTYPE]=t->p[P_MORPH]=t->p[P_LD_SHP]=t->p[P_ED_SHP]=0;
        t->mo_cur=t->mo_prev=0;t->xf_on=0;
        for(uint32_t j=0;j<NMSLOT;j++)t->p[P_M1AMT+3u*j]=0;
        assert(voice_weight(t)==3);
    }
    populate(16);
    assert(voices_busy()==16 && voice_work(0).live==48);
    trk[0].p[P_E2]=64;assert(voice_weight(&trk[0])==4);
    trk[0].p[P_E2]=0;trk[0].p[P_M1SRC]=MS_LFO;
    trk[0].p[P_M1DST]=MD_E1;trk[0].p[P_M1AMT]=64;
    assert(voice_weight(&trk[0])==4);
    trk[0].p[P_M1AMT]=0;trk[0].mo_prev=1;
    assert(voice_weight(&trk[0])==4);
    trk[0].mo_prev=0;trk[0].xf_on=1;
    assert(voice_weight(&trk[0])==4);
    reset_poly(ENGI_INDUSTRIAL,1);
    for(uint32_t k=0;k<NTRK;k++){
        track_t *t=&trk[k];
        t->p[P_E4]=72;t->p[P_E5]=0;t->xf_on=0;
        for(uint32_t j=0;j<NMSLOT;j++)t->p[P_M1AMT+3u*j]=0;
        assert(voice_weight(t)==3);
    }
    populate(16);
    assert(voices_busy()==16 && voice_work(0).live==48);
    trk[0].p[P_E5]=1;assert(voice_weight(&trk[0])==4);
    trk[0].p[P_E5]=0;trk[0].p[P_E4]=53;assert(voice_weight(&trk[0])==4);
    puts("PASS: patch-aware admission and live-edit conservative fallback");
    reset_poly(ENGI_ANALOG,1);populate(12);
    gov_cap=16;populate(16);
    assert(voices_busy()==16);
    reset_poly(ENGI_ANALOG,1);
    gov_cap=24;populate(24);
    assert(voices_busy()==24 && voice_work(0).live==96);
    reset_poly(ENGI_LOFI,1);
    gov_cap=NPART*NVOICE;populate(NPART*NVOICE);
    assert(voices_busy()==NPART*NVOICE);
    reset_poly(ENGI_FM6,1);populate(16);
    assert(voice_work(0).live<=48 && voices_busy()<=8);
    reset_poly(ENGI_ANALOG,1);
    gov_cap=24;
    for(uint32_t i=0;i<NVOICE;i++)trk_note_on(&trk[0],48+i,100);
    assert(NVOICE>VOICE_LEGACY_SLOTS && voices_busy()==NVOICE);
    for(uint32_t i=0;i<NVOICE;i++)trk_note_off(&trk[0],48+i);
    for(uint32_t i=0;i<NVOICE;i++)assert(!trk[0].v[i].gate);
    reset_poly(ENGI_ANALOG,1);
    trk[0].p[P_VOICE]=V_UNISON;
    assert(trk_nvoice(&trk[0])==VOICE_LEGACY_SLOTS);
    trk_note_on(&trk[0],60,100);
    assert(voices_busy()==VOICE_LEGACY_SLOTS);
    for(uint32_t i=VOICE_LEGACY_SLOTS;i<NVOICE;i++)assert(!trk[0].v[i].active);
    /* Reduced UNISON must retain signed detune arithmetic and the same
     * outer spread as eight voices. FM6 uses four UNISON oscillators. */
    reset_poly(ENGI_FM6,1);
    trk[0].p[P_VOICE]=V_UNISON;
    trk[0].p[P_DETUNE]=127;
    assert(trk_nvoice(&trk[0])==4);
    trk_note_on(&trk[0],60,100);
    assert(voices_busy()==4);
    assert(trk[0].v[0].fine==-56 && trk[0].v[3].fine==56);
    assert(trk[0].v[1].fine==-16 && trk[0].v[2].fine==16);
    /* Heavy melodic engines have generic per-voice state. Keep four
     * UNISON oscillators and the conservative one-core/LITE cap. */
    for (uint32_t engine_index=0;engine_index<3;engine_index++){
        uint32_t engine=engine_index ? ENGI_VOICE : ENGI_BRASS;
        reset_poly(engine,1);
        track_t *t=&trk[0];
        t->p[P_VLANG]=engine_index==2 ? LG_EN : LG_OFF;
        t->p[P_ATK]=0;
        t->p[P_CHOR]=t->p[P_DLY]=t->p[P_REV]=0;
        gov_cap=24;
        assert(trk_nvoice(t)==NVOICE);
        for(uint32_t i=0;i<NVOICE;i++)trk_note_on(t,48+i,100);
        assert(voices_busy()==NVOICE);
        assert(voice_work(0).live==5u*NVOICE);
        uint32_t audible=0;
        for(uint32_t block=0;block<128;block++){
            int32_t out[2*CTL];mix_block(out,CTL);
            for(uint32_t i=0;i<2*CTL;i++)audible |= (uint32_t)out[i];
        }
        assert(audible && voices_busy()==NVOICE);
        for(uint32_t i=0;i<NVOICE;i++)trk_note_off(t,48+i);
        for(uint32_t i=0;i<NVOICE;i++)assert(!t->v[i].gate);
        t->p[P_VOICE]=V_UNISON;
        assert(trk_nvoice(t)==4u);
        t->p[P_VOICE]=V_POLY;
        gov_lite=LOAD_LITE;
        assert(trk_nvoice(t)==4u);
        gov_lite=0;mc_host_v12=0;
        assert(trk_nvoice(t)==4u);
        printf("PASS: expanded %s %s POLY, note-off and fallback\n",
               engine==ENGI_BRASS?"BRASS":"VOICE",engine_index==2?"WORDS":"");
    }
    puts("PASS: expanded single-track POLY and legacy UNISON");
    reset_poly(ENGI_FM6,1);
    gov_cap=24;
    for(uint32_t i=0;i<NVOICE;i++)trk_note_on(&trk[0],48+i,100);
    assert(voices_busy()==NVOICE);
    for(uint32_t i=0;i<NVOICE;i++)
        assert(fm6_note_of(&trk[0],&trk[0].v[i])!=0);
    /* FM6 state capacity is unchanged, but slots can move between tracks. */
    gov_cap=NPART*NVOICE;
    for(uint32_t k=NVOICE;k<FM6_POOL_SLOTS;k++)
        trk_note_on(&trk[k/NVOICE],60+k%NVOICE,100);
    assert(voices_busy()==FM6_POOL_SLOTS);
    trk_note_on(&trk[3],84,100);
    assert(voices_busy()==FM6_POOL_SLOTS);
    for(uint32_t i=0;i<NVOICE;i++)trk[0].v[i].active=0;
    trk_note_on(&trk[3],84,100);
    assert(voices_busy()==FM6_POOL_SLOTS-NVOICE+1);
    assert(fm6_note_of(&trk[3],&trk[3].v[1]) || fm6_note_of(&trk[3],&trk[3].v[0]));
    puts("PASS: expanded weighted ceiling and shared FM6 state");
    reset_poly(ENGI_DRUMAC,1);
    host_preset(&trk[1],ENGI_DRUMIND,0);
    host_preset(&trk[2],ENGI_DRUMLAB,0);
    trk_note_on(&trk[0],36,110);
    trk_note_on(&trk[1],36,110);
    trk_note_on(&trk[2],36,110);
    assert(trk[2].v[0].active && LAB_STATE(2,0).active);
    uint32_t lab_seed_before=LAB_STATE(2,0).seed;
    int32_t lab_body_before=LAB_STATE(2,0).body_env;
    assert(trk[0].v[0].active && trk[1].v[0].active);
    assert(AC_STATE(0,0).kind==AC_KICK);
    assert(IND_STATE(1,0).kind==IND_CLANG);
    for(uint32_t b=0;b<8;b++){
        int32_t out[2*CTL];mix_block(out,CTL);
    }
    assert(AC_STATE(0,0).kind==AC_KICK && IND_STATE(1,0).kind==IND_CLANG);
    /* KICK/SNARE use dlab_run, which advances phase/seed/envelopes;
     * age_samples is only maintained by dlab_run_extra. */
    assert(LAB_STATE(2,0).active && trk[2].v[0].active);
    assert(LAB_STATE(2,0).seed!=lab_seed_before);
    assert(LAB_STATE(2,0).body_env<lab_body_before);
    assert(LAB_STATE(2,0).phase!=0);
    /* Reuse retired LAB slot for AC; fresh state, no cross-track corruption. */
    trk[2].v[0].active=trk[2].v[0].gate=trk[2].v[0].stage=0;
    host_preset(&trk[2],ENGI_DRUMAC,0);
    trk[2].rr=0;
    trk_note_on(&trk[2],36,110);
    assert(trk[2].v[0].active && AC_STATE(2,0).active && AC_STATE(2,0).kind==AC_KICK);
    assert(AC_STATE(2,0).age==0 && AC_STATE(2,0).body==(1<<24));
    assert(IND_STATE(1,0).kind==IND_CLANG && AC_STATE(0,0).kind==AC_KICK);
    puts("PASS: simultaneous AC, IND and LAB and retired-slot reuse");
    reset_poly(ENGI_ANALOG,0);populate(16);
    assert(voice_cap()==8 && voices_busy()<=8);
    reset_poly(ENGI_LOFI,1);sys_load=LOAD_ECO;populate(16);
    assert(voice_cap()==6 && voices_busy()<=6);
    reset_poly(ENGI_ANALOG,1);populate(12);
    voice_t *v=&trk[0].v[0];assert(v->active);
    voice_kill(v);
    voice_work_t w=voice_work(0);
    assert(w.work==48 && w.live==44);
    gov_cap=8;voice_reduce_budget();
    w=voice_work(0);assert(w.live<=32 && w.work==48);
    for(uint32_t i=1;i<NTRK;i++)
        assert(trk[i].v[0].active && trk[i].v[0].gate);
    for(uint32_t i=0;i<32;i++){
        int32_t out[2*CTL];mix_block(out,CTL);
    }
    assert(voice_work(0).work<=32);
    puts("PASS: weighted limits, one core/ECO ceilings, accounted fades, protected notes");
    return 0;
}
