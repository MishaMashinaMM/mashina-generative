/* SPDX-License-Identifier: GPL-3.0-only
 * Compile this identical deterministic fixture against baseline and candidate.
 * stdout contains per-case PCM and oscillator-state digests; timing on stderr.
 * Native-host timing is indicative only, never a target performance claim.
 */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <inttypes.h>
static uint64_t digest;
static void add(uint32_t x){digest=(digest^x)*1099511628211ull;}
static void reset_case(uint32_t e,uint32_t p)
{
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    host_tracks_init();host_preset(&trk[0],e,p);
    sys_load=LOAD_FULL;gov_cap=VOICE_BASELINE;gov_lite=0;load_tight=0;
    mc_off=0;mc_host_v12=1;
    for(uint32_t k=1;k<NTRK;k++)trk[k].p[P_MUTE]=1;
    trk[0].p[P_MUTE]=0;trk[0].p[P_AMODE]=0;trk[0].p[P_VOICE]=V_POLY;
    trk[0].p[P_DIST]=trk[0].p[P_CHOR]=trk[0].p[P_DLY]=trk[0].p[P_REV]=0;
    trk[0].p[P_HVEL]=0;
    if(e==ENGI_ATMOS)for(uint32_t k=0;k<4;k++)trk[0].p[P_LN8+k]=ATMOS_EXTRA_PRESETS[p][k];
    digest=1469598103934665603ull;
}
static void sample_block(void)
{
    int32_t out[2*CTL];mix_block(out,CTL);
    for(uint32_t j=0;j<2*CTL;j++)add((uint32_t)out[j]);
    for(uint32_t j=0;j<NVOICE;j++){
        const voice_t *v=&trk[0].v[j];
        add(v->active);add(v->gate);add(v->stage);add(v->env);add(v->env_out);
        for(uint32_t k=0;k<3;k++)add(v->ph[k]);
        for(uint32_t k=0;k<8;k++)add((uint32_t)v->s[k]);
    }
}
static void edited(uint32_t e,uint32_t step)
{
    track_t *t=&trk[0];int32_t x=(step&1)?127:0;
    switch(e){
    case ENGI_INDUSTRIAL:
        t->p[P_E0]=step%6;t->p[IND_WAVE2]=(step+2)%6;
        t->p[IND_MIX]=x;t->p[IND_SUB]=x;
        t->p[P_E3]=(step&2)?127:0;t->p[P_E5]=x;t->p[P_E4]=(step&2)?127:0;break;
    case ENGI_PHASE:
        t->p[P_E0]=step%8;t->p[P_E1]=(step+1)%9;
        t->p[P_E4]=(step&1)?20:0;t->p[P_E5]=step&1;
        t->p[P_E7]=x;t->p[P_E6]=(step&2)?127:0;break;
    case ENGI_ANALOG:
        t->p[P_E0]=step%8;t->p[P_E2]=x;t->p[P_FTYPE]=step%4;
        t->p[P_E1]=(step&1)?20:0;break;
    case ENGI_ATMOS:
        t->p[P_E0]=step%4;t->p[P_E1]=x;t->p[P_E2]=x;
        t->p[AT_BREATH]=(step&2)?127:0;t->p[AT_FLOW]=x;break;
    case ENGI_BRASS:
        t->p[P_E2]=x;t->p[BR_FAT]=x;t->p[BR_METAL]=(step&2)?127:0;break;
    case ENGI_VOICE:t->p[P_E2]=x;t->p[P_E1]=step*11%128;break;
    default:
        if(ENGINES[e]->oneshot){
            drumlab_global_ensure(0);
            for(uint32_t k=0;k<8;k++)drumlab_global[0][k]=(step&1)?100:(uint8_t)(40+k*17);
            for(uint32_t k=0;k<12;k++)drum_pad_pitch[0][k]=(step&1)?24:-24;
        }
        break;
    }
}
static void run_case(uint32_t e,uint32_t p,int edge)
{
    reset_case(e,p);
    track_t *t=&trk[0];
    int drum=ENGINES[e]->oneshot;
    if(edge){t->p[P_ATK]=0;t->p[P_DEC]=100;t->p[P_SUS]=127;}
    if(!drum)for(uint32_t n=0;n<3;n++)trk_note_on(t,48+n*7,100);
    for(uint32_t b=0;b<192;b++){
        if(edge&&!(b%16))edited(e,b/16);
        if(drum&&!(b%12)){
            uint32_t k=(b/12)%12;
            trk_note_on(t,DLAB_AC_NOTES[k],(uint32_t)(90+k*3));
            trk_note_off(t,DLAB_AC_NOTES[k]);
        }
        if(!drum&&b==128)for(uint32_t n=0;n<3;n++)trk_note_off(t,48+n*7);
        sample_block();
    }
    printf("%u %u %d %016" PRIx64 "\n",e,p,edge,digest);
}
/* Exercise all hold periods with two oscillators, ring, sub, drive,
 * and alternating feedback. The existing historical comparison checks
 * PCM and every generic voice state, including the final pre-hold sample. */
static void run_industrial_crush(void)
{
    reset_case(ENGI_INDUSTRIAL,0);
    track_t *t=&trk[0];
    t->p[P_ATK]=0;t->p[P_SUS]=127;
    t->p[IND_MIX]=64;t->p[IND_SUB]=93;t->p[P_E3]=91;t->p[P_E2]=110;
    t->p[P_E0]=2;t->p[IND_WAVE2]=5;
    for(uint32_t k=0;k<3;k++)trk_note_on(t,48+k*7,100);
    for(uint32_t b=0;b<256;b++){
        uint32_t step=b/16;
        t->p[P_E4]=(step%8)*18;
        t->p[P_E5]=(b%16==15 || b%16==0)?127:0;
        sample_block();
    }
    printf("industrial-crush %016" PRIx64 "\n",digest);
}
int main(void)
{
    for(uint32_t e=0;e<NENGINES;e++){
        const engine_t *eng=ENGINES[e];
        if(!eng->npresets||!eng_ok(e))continue;
        uint64_t start=now_ns();
        for(uint32_t p=0;p<eng->npresets;p++)run_case(e,p,0);
        run_case(e,0,1);
        fprintf(stderr,"%s: %u presets + live edits, host %.2f ms\n",eng->name,(unsigned)eng->npresets,(double)(now_ns()-start)/1e6);
    }
    run_industrial_crush();
    return 0;
}
