/* SPDX-License-Identifier: GPL-3.0-only
 * Compare full PCM and voice state with and without same-track splitting.
 * The host simulates core-1 execution, not timing or target concurrency. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <assert.h>
#include <inttypes.h>
static uint64_t digest=1469598103934665603ull;
static void add(uint32_t x) { digest=(digest^x)*1099511628211ull; }
int main(int argc,char **argv)
{
    const uint32_t engines[]={ENGI_ANALOG,ENGI_PHASE,ENGI_INDUSTRIAL,ENGI_BRASS,ENGI_ATMOS};
    int split=argc>1 && !strcmp(argv[1],"split");
#if MASHINA_RENDER_EXPERIMENT
    int half=argc>2 && !strcmp(argv[2],"half");
#endif
    mc_off=0;mc_host_v12=1;mc_host=split;
    for (uint32_t e=0;e<sizeof engines/sizeof engines[0];e++) {
        const uint32_t engine=engines[e];
        for (uint32_t p=0;p<ENGINES[engine]->npresets;p++) {
            memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
            host_tracks_init();host_preset(&trk[0],engine,p);
            track_t *t=&trk[0];
#if MASHINA_RENDER_EXPERIMENT
            memset(render_half_request,0,sizeof render_half_request);
            if(half && render_half_supported(engine))
                assert(render_half_set(0,1));
#endif
            t->p[P_VOICE]=V_POLY;t->p[P_SUS]=127;t->p[P_ATK]=0;
            t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
            t->p[P_DIST]=t->p[P_CHOR]=t->p[P_DLY]=t->p[P_REV]=0;
            t->p[P_LD_PIT]=15;t->p[P_LD_FLT]=25;t->p[P_LD_SHP]=31;
            t->p[P_ED_PIT]=5;t->p[P_ED_FLT]=17;t->p[P_ED_SHP]=19;
            sys_load=LOAD_FULL;gov_lite=0;gov_cap=24;load_tight=0;
            /* The real FX gate starts open and requires >1.5 seconds of
             * silence before it can close. Drive the actual FX path until
             * the idle predicate is satisfied; 96 audio blocks are too
             * short to reach it on a cold boot. Do not fake rest_ph. */
            memset(fxq_c,0,sizeof fxq_c);
            memset(fxq_d,0,sizeof fxq_d);
            memset(fxq_r,0,sizeof fxq_r);
            for(uint32_t warm=0;prf.rest_ph<6u && warm<FXG_QUIET3+128u;warm++)
                fx_run0(CTL);
            assert(prf.rest_ph>=6u);
            /* Respect the actual engine/mode capacity. */
            uint32_t count=trk_nvoice(t);
            assert(count>=4 && count<=NVOICE);
            for(uint32_t i=0;i<count;i++)trk_note_on(t,48+i*2,100);
            assert(voices_busy()==count);
            if(split) assert(voice_split_pick()==1u);
            uint32_t jobs=voice_split_jobs;
            for(uint32_t b=0;b<96;b++) {
                int32_t out[2*CTL];
                if(b==48) for(uint32_t i=0;i<count;i+=2)trk_note_off(t,48+i*2);
                mix_block(out,CTL);
                for(uint32_t i=0;i<2*CTL;i++)add(out[i]);
                for(uint32_t i=0;i<NVOICE;i++) {
                    voice_t *v=&t->v[i];
                    add(v->active);add(v->gate);add(v->stage);add(v->env);add(v->env_out);
                    for(uint32_t k=0;k<3;k++)add(v->ph[k]);
                    for(uint32_t k=0;k<8;k++)add(v->s[k]);
                }
            }
            if(split && voice_split_jobs==jobs) {
                fprintf(stderr,"no split: engine %u preset %u FX rest %u active %u\\n",
                        engine,p,prf.rest_ph,voices_busy());
                assert(voice_split_jobs>jobs);
            }
            if(!split) assert(voice_split_jobs==jobs);
        }
    }
    /* Dominant 12-voice track plus two light voices, with live sends.
     * The split must actually run with an active FX gate, and serial
     * and parallel PCM, voice state and previous-block buses must match. */
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    host_tracks_init();
#if MASHINA_RENDER_EXPERIMENT
    memset(render_half_request,0,sizeof render_half_request);
#endif
    for (uint32_t p=0;p<2;p++) {
        track_t *t=&trk[p];
        host_preset(t,p ? ENGI_LOFI : ENGI_ANALOG,0);
#if MASHINA_RENDER_EXPERIMENT
        if(half && !p)assert(render_half_set(0,1));
#endif
        t->p[P_VOICE]=V_POLY;t->p[P_SUS]=127;t->p[P_ATK]=0;
        t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
        t->p[P_CHOR]=64;t->p[P_DLY]=70;t->p[P_REV]=81;
        t->p[P_DIST]=0;
        for(uint32_t i=0;i<(p ? 2u : NVOICE);i++)trk_note_on(t,48+i*2,100);
    }
    assert(voices_busy()==NVOICE+2u);
    uint32_t wetjobs=voice_split_fx_jobs;
    for(uint32_t b=0;b<320;b++) {
        int32_t out[2*CTL];
        if(b==160) {
            song.g[G_RTYPE]=1;
            song.g[G_DPING]=1;
        }
        mix_block(out,CTL);
        for(uint32_t i=0;i<2*CTL;i++)add(out[i]);
        for(uint32_t i=0;i<CTL;i++){
            add(fxq_c[i]);add(fxq_d[i]);add(fxq_r[i]);
            add(fx_wet[i]);add(fx_sl[i]);add(fx_sr[i]);
        }
        for(uint32_t p=0;p<2;p++)for(uint32_t i=0;i<NVOICE;i++){
            voice_t *v=&trk[p].v[i];
            add(v->active);add(v->gate);add(v->stage);add(v->env);add(v->env_out);
            for(uint32_t k=0;k<3;k++)add(v->ph[k]);
            for(uint32_t k=0;k<8;k++)add(v->s[k]);
        }
    }
    assert(prf.rest_ph<6u);
    if(split)assert(voice_split_fx_jobs>wetjobs);
    else assert(voice_split_fx_jobs==wetjobs);
    /* Equal-cost layers must stay on the ordinary whole-track path. */
    memset(trk,0,sizeof trk);host_tracks_init();
    for(uint32_t p=0;p<2;p++){
        host_preset(&trk[p],ENGI_ANALOG,0);
        trk[p].p[P_VOICE]=V_POLY;trk[p].p[P_AMODE]=0;
        for(uint32_t i=0;i<6u;i++)trk_note_on(&trk[p],48+i,100);
    }
    assert(voice_split_pick()==0u);
    fprintf(stderr,"active FX split jobs: %u\n",voice_split_fx_jobs);
    printf("%016" PRIx64 "\n",digest);
    fprintf(stderr,"split jobs: %u\n",voice_split_jobs);
    return 0;
}
