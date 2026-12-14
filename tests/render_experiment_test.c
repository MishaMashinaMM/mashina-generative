/* SPDX-License-Identifier: GPL-3.0-only
 * Experimental exact cache and half-rate render smoke/guard tests.
 * Host tests validate behavior, not target cycle savings. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include <stdio.h>
static int failures;
#define CHECK(x) do {if(!(x)){printf("FAIL line %d: %s\n",__LINE__,#x);failures++;}}while(0)
static void caches(void)
{
    for(uint32_t core=0;core<2;core++){
        mc_host_cpu=(uint8_t)core;
        for(uint32_t pass=0;pass<3;pass++){
            for(uint32_t w=0;w<8;w++)for(uint32_t d=0;d<=56000;d+=7000){
                pd_t a={0},b={0};
                pd_setup(&a,w,d);pd_setup_cached(&b,w,d);
                for(uint32_t ph=0;ph<65536;ph+=127)
                    CHECK(pd_wave(&a,ph)==pd_wave(&b,ph));
                pd_setup_cached(&b,w,d);
                CHECK(pd_wave(&a,12345)==pd_wave(&b,12345));
            }
            for(int32_t cut=-128;cut<=33000;cut+=191)for(int32_t res=0;res<=127;res+=31){
                tsvf_t a,b;
                tsvf_coef(&a,cut,res);tsvf_coef_cached(&b,cut,res);
                CHECK(a.a1==b.a1&&a.a2==b.a2&&a.a3==b.a3);
                tsvf_coef_cached(&b,cut,res);
                CHECK(a.a1==b.a1&&a.a2==b.a2&&a.a3==b.a3);
            }
        }
    }
    mc_host_cpu=0;
}
static void half_test(uint32_t eng,uint32_t patch)
{
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    memset(render_half_request,0,sizeof render_half_request);
    host_tracks_init();host_preset(&trk[0],eng,patch);
    track_t *t=&trk[0];
    t->p[P_VOICE]=V_POLY;t->p[P_ATK]=0;t->p[P_SUS]=127;
    t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
    t->p[P_E4]=90;t->p[P_E5]=32;t->p[P_FTYPE]=FT_LP;
    sys_load=LOAD_FULL;gov_cap=24;gov_lite=load_tight=0;mc_off=0;mc_host_v12=1;
    CHECK(render_half_set(0,1));CHECK(render_half(t));
    for(uint32_t i=0;i<4;i++)trk_note_on(t,48+5*i,100);
    CHECK(!render_half_set(0,0));
    int64_t energy=0;
    for(uint32_t block=0;block<100;block++){
        int32_t out[CTL];track_render(t,out,CTL);
        if(block==40){t->p[P_E4]=62;t->p[P_E5]=80;}
        for(uint32_t i=0;i<CTL;i++){CHECK(out[i]>=-1000000&&out[i]<=1000000);energy+=(int64_t)out[i]*out[i];}
    }
    CHECK(energy>0);CHECK(voices_busy()==4);
    for(uint32_t i=0;i<4;i++)trk_note_off(t,48+5*i);
    for(uint32_t i=0;i<NVOICE;i++)t->v[i].active=0;
    CHECK(render_half_set(0,0));CHECK(!render_half(t));
    for(uint32_t i=0;i<NVOICE;i++)CHECK(!t->v[i].s[7]);
}
static void phase_test(uint32_t eng)
{
    track_t *t=&trk[0];
    memset(trk,0,sizeof trk);host_tracks_init();host_preset(t,eng,0);
    for(uint32_t wave=0;wave<(eng==ENGI_ANALOG?8u:4u);wave++){
        t->p[P_E0]=wave;t->p[P_E1]=0;t->p[P_E2]=64;t->p[P_E7]=0;
        t->p[P_E4]=70;t->p[P_E5]=20;t->p[P_FTYPE]=0;t->mo_cur=t->mo_prev=0;
        vmod_t m={0};m.inc=pitch_inc(60*16);m.pitch16=60*16;
        m.amp0=1000;m.amp1=20000;m.shape=64<<8;
        voice_t a={0},b={0};a.note=60;a.pitch16=60*16;
        render_half_request[0]=0;ENGINES[eng]->note_on(t,&a);b=a;
        int32_t x[CTL]={0},y[CTL]={0};
        ENGINES[eng]->render(t,&a,x,CTL,&m);
        render_half_request[0]=1;ENGINES[eng]->render(t,&b,y,CTL,&m);
        CHECK(a.ph[0]==b.ph[0]);CHECK(b.ph[0]==m.inc*CTL);
        if(eng==ENGI_ATMOS)CHECK(a.ph[2]==b.ph[2]);
        CHECK(b.s[7]==y[CTL-1u]);CHECK(b.vjit==1);
        for(uint32_t i=2;i<CTL;i+=2)CHECK(y[i]==((y[i-1]+y[i+1])>>1));
        /* Very high effective fundamental takes the original full path,
         * retaining pitch rather than wrapping a doubled increment. */
        a=(voice_t){0};a.pitch16=127*16;a.note=127;
        m.pitch16=127*16;m.inc=pitch_inc(m.pitch16);
        render_half_request[0]=0;ENGINES[eng]->note_on(t,&a);b=a;
        memset(x,0,sizeof x);memset(y,0,sizeof y);
        ENGINES[eng]->render(t,&a,x,CTL,&m);
        render_half_request[0]=1;ENGINES[eng]->render(t,&b,y,CTL,&m);
        CHECK(!memcmp(x,y,sizeof x));CHECK(a.ph[0]==b.ph[0]);CHECK(b.vjit==0);
    }
    render_half_request[0]=0;
}
/* Direct renderer test across every new factory sound, on T5/T6 too.
 * FULL remains covered by the existing bit-exact baseline gate. */
static void expanded_half_test(void)
{
    const uint32_t engines[]={ENGI_INDUSTRIAL,ENGI_BRASS,ENGI_WHEEL};
    for(uint32_t k=0;k<3;k++)for(uint32_t patch=0;patch<ENGINES[engines[k]]->npresets;patch++){
        memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
        memset(render_half_request,0,sizeof render_half_request);
        host_tracks_init();
        uint32_t ti=4u+(k&1u),eng=engines[k];
        track_t *t=&trk[ti];host_preset(t,eng,patch);
        t->p[P_VOICE]=V_POLY;t->p[P_ATK]=0;t->p[P_SUS]=127;
        t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
        sys_load=LOAD_FULL;gov_cap=24;gov_lite=load_tight=0;mc_off=0;mc_host_v12=1;
        CHECK(render_half_set(ti,1));CHECK(render_half(t));
        trk_note_on(t,48,100);CHECK(!render_half_set(ti,0));
        int64_t energy=0;
        for(uint32_t block=0;block<120;block++){
            int32_t out[CTL];track_render(t,out,CTL);
            for(uint32_t i=0;i<CTL;i++){CHECK(out[i]>=-1000000&&out[i]<=1000000);energy+=(int64_t)out[i]*out[i];}
        }
        CHECK(energy>0);CHECK(t->v[0].vjit==1);
        vmod_t mod={0};mod.pitch16=127*16;mod.inc=pitch_inc(mod.pitch16);
        mod.amp0=mod.amp1=16000;mod.shape=64<<8;
        int32_t out[CTL]={0};
        ENGINES[eng]->render(t,&t->v[0],out,CTL,&mod);
        CHECK(t->v[0].vjit==0);
        for(uint32_t i=0;i<NVOICE;i++)t->v[i].active=0;
        CHECK(render_half_set(ti,0));CHECK(!render_half(t));CHECK(!t->v[0].s[7]);
    }
    memset(render_half_request,0,sizeof render_half_request);
}
static void phase_voice_modes(void)
{
    const uint32_t engines[]={ENGI_PHASE,ENGI_VOICE};
    for(uint32_t k=0;k<2;k++)for(uint32_t patch=0;patch<ENGINES[engines[k]]->npresets;patch++){
        memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
        memset(render_half_request,0,sizeof render_half_request);
        memset(fmt_half_flags,0,sizeof fmt_half_flags);memset(fmt_half_last,0,sizeof fmt_half_last);
        host_tracks_init();track_t *t=&trk[5];uint32_t eng=engines[k];host_preset(t,eng,patch);
        t->p[P_VLANG]=0;t->p[P_VOICE]=V_POLY;t->p[P_ATK]=0;t->p[P_SUS]=127;
        t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
        t->p[P_TRANS]=t->p[P_GLIDE]=t->p[P_LD_PIT]=t->p[P_ED_PIT]=0;
        sys_load=LOAD_FULL;gov_cap=24;gov_lite=load_tight=0;mc_off=0;mc_host_v12=1;
        CHECK(render_half_set(5,1));trk_note_on(t,48,100);CHECK(!render_half_set(5,0));
        voice_t *v=&t->v[0];int64_t energy=0;uint32_t half_blocks=0;
        for(uint32_t block=0;block<120;block++){
            int32_t out[CTL];track_render(t,out,CTL);
            for(uint32_t i=0;i<CTL;i++){CHECK(out[i]>=-1000000&&out[i]<=1000000);energy+=(int64_t)out[i]*out[i];}
            half_blocks+=render_half_actual(t,v);
        }
        CHECK(energy>0);
        CHECK(half_blocks>0);
        /* Controlled direct block at middle C. Phase increments and TALK
         * must retain full-rate real-time behavior. */
        vmod_t mod={0};mod.pitch16=60*16;mod.inc=pitch_inc(mod.pitch16);
        mod.amp0=mod.amp1=16000;mod.shape=64<<8;
        v->pitch16=v->pitch_cur=mod.pitch16;
        if(eng==ENGI_PHASE){t->p[P_E7]=127;v->s[4]=127<<8;t->p[P_E2]=127;t->p[P_E3]=127;t->mo_cur=t->mo_prev=127<<8;}
        int32_t out[CTL]={0};uint32_t ph=v->ph[0];int8_t jitter=v->vjit;
        ENGINES[eng]->render(t,v,out,CTL,&mod);
        CHECK(render_half_actual(t,v));CHECK(v->ph[0]==ph+mod.inc*CTL);
        for(uint32_t i=2;i<CTL;i+=2)CHECK(out[i]==((out[i-1]+out[i+1])>>1));
        if(eng==ENGI_VOICE)CHECK(v->vjit==jitter);
        CHECK(voice_actual_weight(t,v)==voice_discount_weight(voice_weight(t)));
        mod.pitch16=127*16;mod.inc=pitch_inc(mod.pitch16);v->pitch16=v->pitch_cur=mod.pitch16;
        memset(out,0,sizeof out);ENGINES[eng]->render(t,v,out,CTL,&mod);
        if(eng==ENGI_PHASE){
            CHECK(render_half_actual(t,v));CHECK(voice_actual_weight(t,v)==voice_discount_weight(voice_weight(t)));
        }else{
            CHECK(!render_half_actual(t,v));CHECK(voice_actual_weight(t,v)==voice_weight(t));
        }
        /* Return to low notes and exercise WORDS from a half-rate state. */
        mod.pitch16=48*16;mod.inc=pitch_inc(mod.pitch16);v->pitch16=v->pitch_cur=mod.pitch16;
        memset(out,0,sizeof out);ENGINES[eng]->render(t,v,out,CTL,&mod);
        CHECK(render_half_actual(t,v));
        if(eng==ENGI_VOICE){
            for(uint32_t lang=1;lang<LG_N;lang++){
                t->p[P_VLANG]=lang;CHECK(render_half(t));CHECK(render_half_set(5,1));
                sing_note(t);formant_block(t);
                memset(out,0,sizeof out);ENGINES[eng]->render(t,v,out,CTL,&mod);
                CHECK(render_half_actual(t,v));CHECK(*fmt_half_flag(t,v)&FMT_HALF_RATE);
                CHECK(voice_actual_weight(t,v)==voice_discount_weight(voice_weight(t)));
                for(uint32_t i=2;i<CTL;i+=2)CHECK(out[i]==((out[i-1]+out[i+1])>>1));
                int64_t word_energy=0;
                for(uint32_t block=0;block<800;block++){
                    if(block==600)trk_note_off(t,48);
                    track_render(t,out,CTL);
                    for(uint32_t i=0;i<CTL;i++){
                        CHECK(out[i]>=-1000000&&out[i]<=1000000);
                        word_energy+=(int64_t)out[i]*out[i];
                    }
                }
                CHECK(word_energy>0);
                /* Re-trigger for the next language. */
                trk_note_on(t,48,100);
            }
            t->p[P_VLANG]=0;
        }
        for(uint32_t i=0;i<NVOICE;i++)t->v[i].active=0;
        CHECK(render_half_set(5,0));CHECK(!render_half(t));
    }
    memset(render_half_request,0,sizeof render_half_request);
    /* Q29 coefficient stability including broad WORDS frication bands. */
    for(uint32_t f=60;f<=7600;f+=113)for(uint32_t bw=20;bw<=5000;bw+=79){
        fres_t r;fres_coef_half_q29(&r,f*16,bw*16);
        CHECK(r.c<0 && r.c>-(1<<29));CHECK(r.a>0);
        CHECK((int64_t)(1<<29)+r.b-r.c>0);
        CHECK((int64_t)r.a+r.b+r.c==(1<<29));
    }
}
/* All three remaining engines, every preset and explicitly all source
 * modes / FM algorithms. Half-rate interpolation and phase timing are
 * checked in addition to the historical FULL equivalence fixture. */
static void final_half_test(void)
{
    const uint32_t engines[]={ENGI_FM6,ENGI_LOFI,ENGI_NOISE};
    for(uint32_t k=0;k<3u;k++)for(uint32_t patch=0;patch<ENGINES[engines[k]]->npresets;patch++){
        memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
        memset(render_half_request,0,sizeof render_half_request);
        host_tracks_init();track_t *t=&trk[0];uint32_t eng=engines[k];
        if(eng==ENGI_FM6){
            /* host_preset only loads the legacy SLOT field. The ten current
             * sounds need their imported operator patch, as apply_preset_to
             * does on the device. Start with a clean voice pool each case. */
            memset(fm6_note,0,sizeof fm6_note);
            memset(fm6_pool_owner,0,sizeof fm6_pool_owner);
            memset(fm6_pool_map,0,sizeof fm6_pool_map);
            memset(fm6_eff,0,sizeof fm6_eff);
            memset(fm6_lfo,0,sizeof fm6_lfo);
            fm6_init();
        }
        host_preset(t,eng,patch);
        if(eng==ENGI_FM6){
            uint8_t unpacked[FP_SIZE+1u];
            CHECK(patch<FM6_IMPORT_N);
            fm6_unpack(FM6_IMPORT_PATCH[patch],unpacked);
            fm6_set_patch(0,unpacked);fm6_adopt(0);
        }
        t->p[P_VOICE]=V_POLY;t->p[P_ATK]=0;t->p[P_SUS]=127;
        t->p[P_AMODE]=0;t->p[P_HVEL]=0;t->p[P_MUTE]=0;
        sys_load=LOAD_FULL;gov_cap=24;gov_lite=load_tight=0;mc_off=0;mc_host_v12=1;
        CHECK(render_half_set(0,1));trk_note_on(t,48,100);
        int64_t energy=0;uint32_t half_blocks=0;
        for(uint32_t block=0;block<240;block++){
            int32_t out[CTL];track_render(t,out,CTL);
            for(uint32_t i=0;i<CTL;i++){CHECK(out[i]>=-1000000&&out[i]<=1000000);energy+=(int64_t)out[i]*out[i];}
            half_blocks+=render_half_actual(t,&t->v[0]);
        }
        if(!energy||!half_blocks)printf("22K fixture %s/%s: energy=%lld, half blocks=%u\n",ENGINES[eng]->name,ENGINES[eng]->presets[patch].name,(long long)energy,(unsigned)half_blocks);
        CHECK(energy>0);CHECK(half_blocks>0);
        voice_t *v=&t->v[0];vmod_t mod={0};mod.pitch16=60*16;mod.inc=pitch_inc(mod.pitch16);
        mod.amp0=mod.amp1=16000;mod.shape=64<<8;
        if(eng!=ENGI_FM6){
            for(uint32_t mode=0;mode<(eng==ENGI_LOFI?7u:4u);mode++){
                if(eng==ENGI_LOFI)t->p[P_E1]=mode;else t->p[P_E0]=mode;
                ENGINES[eng]->note_on(t,v);
                for(uint32_t j=0;j<8;j++){
                    int32_t out[CTL]={0};ENGINES[eng]->render(t,v,out,CTL,&mod);
                    CHECK(render_half_actual(t,v));
                    for(uint32_t i=2;i<CTL;i+=2)CHECK(out[i]==((out[i-1]+out[i+1])>>1));
                }
            }
        }else{
            fm6_note_t *fn=fm6_note_of(t,v);
            CHECK(fn!=0);
            if(fn && fn->live){
                for(uint32_t alg=0;alg<32;alg++){
                    t->p[P_E0]=alg+1;fm6_block(t);
                    int32_t out[CTL]={0};uint32_t ph=(uint32_t)fn->op[0].phase;
                    ENGINES[eng]->render(t,v,out,CTL,&mod);
                    CHECK((uint32_t)fn->op[0].phase==ph+(uint32_t)fn->op[0].freq*CTL);
                    if(render_half_actual(t,v))
                        for(uint32_t i=2;i<CTL;i+=2)CHECK(out[i]==((out[i-1]+out[i+1])>>1));
                }
            }
        }
        for(uint32_t i=0;i<NVOICE;i++)t->v[i].active=0;
        CHECK(render_half_set(0,0));CHECK(!render_half(t));
    }
    memset(render_half_request,0,sizeof render_half_request);
}
static void half_coeff(void)
{
    tsvf_t a,b,c;
    tsvf_coef_cached(&a,60<<8,32);
    tsvf_coef_half(&b,60<<8,32);
    CHECK(b.a2>a.a2 && b.a3>a.a3);
    tsvf_coef_cached(&c,60<<8,32);
    CHECK(a.a1==c.a1 && a.a2==c.a2 && a.a3==c.a3);
    tsvf_coef_half(&b,127<<8,127);
    CHECK(b.a1>0 && b.a2>0 && b.a3>0 && b.a3<8192);
    tsvf_coef_half(&c,127<<8,127);CHECK(!memcmp(&b,&c,sizeof b));
}
static void half_weight_test(void)
{
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    memset(render_half_request,0,sizeof render_half_request);
    host_tracks_init();sys_load=LOAD_FULL;gov_lite=load_tight=0;
    gov_cap=14;mc_off=0;mc_host_v12=1;
    for(uint32_t i=0;i<4;i++){
        track_t *t=&trk[i];host_preset(t,i==3?ENGI_ATMOS:ENGI_ANALOG,0);
        t->p[P_VOICE]=V_POLY;t->p[P_MUTE]=0;t->p[P_ATK]=0;
        t->p[P_SUS]=127;t->p[P_AMODE]=0;t->p[P_HVEL]=0;
        t->p[P_E0]=0;t->p[P_E1]=0;t->p[P_E2]=64;
        t->p[P_E7]=0;t->p[P_FTYPE]=0;t->p[P_MORPH]=0;
        t->p[P_TRANS]=t->p[P_GLIDE]=t->p[P_LD_PIT]=t->p[P_ED_PIT]=0;
        t->mo_cur=t->mo_prev=0;
        CHECK(render_half_set(i,1));CHECK(voice_weight(t)==(i==3?5u:4u));
    }
    /* Four chord events, with render time between them. A fresh voice
     * pays FULL until the actual half-rate block proves eligibility. */
    for(uint32_t note=48;note<52;note++){
        for(uint32_t i=0;i<4;i++)trk_note_on(&trk[i],note,100);
        voice_work_t before=voice_work(0);
        CHECK(before.live==(note-48)*13u+17u);
        CHECK(before.live<=voice_work_limit());
        for(uint32_t i=0;i<4;i++){int32_t out[CTL];track_render(&trk[i],out,CTL);}
        voice_work_t after=voice_work(0);
        CHECK(after.count==(note-47)*4u && after.live==(note-47)*13u);
    }
    CHECK(voices_busy()==16 && voice_work(0).live==52u);
    /* Actual high-note fallback restores original weight, including
     * release/kill tails. No discount merely from the mode label. */
    track_t *t=&trk[0];voice_t *v=&t->v[0];
    CHECK(v->active && voice_actual_weight(t,v)==3u);
    vmod_t m={0};m.inc=pitch_inc(127*16);m.pitch16=127*16;
    m.amp0=m.amp1=20000;m.shape=64<<8;
    int32_t out[CTL]={0};ENGINES[t->engine]->render(t,v,out,CTL,&m);
    CHECK(v->vjit==0 && voice_actual_weight(t,v)==4u);
    CHECK(voice_work(0).live==53u);
    voice_kill(v);CHECK(voice_work(0).live==49u && voice_work(0).work==53u);
    memset(render_half_request,0,sizeof render_half_request);
}
static void admission_22k_test(void)
{
    const uint32_t engines[]={ENGI_LOFI,ENGI_NOISE,ENGI_PHASE};
    for(uint32_t k=0;k<3;k++){
        memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
        memset(render_half_request,0,sizeof render_half_request);
        host_tracks_init();sys_load=LOAD_FULL;gov_lite=load_tight=0;
        gov_cap=VOICE_BASELINE;mc_off=0;mc_host_v12=1;
        for(uint32_t i=0;i<4;i++){
            track_t *t=&trk[i];host_preset(t,engines[k],0);
            t->p[P_VOICE]=V_POLY;t->p[P_MUTE]=0;t->p[P_AMODE]=0;t->p[P_HVEL]=0;
            t->p[P_ATK]=0;t->p[P_SUS]=127;t->p[P_TRANS]=0;
            CHECK(render_half_set(i,1));CHECK(voice_admission_weight(t)==(k==2?3u:2u));
        }
        uint32_t notes=k==2?4u:6u;
        /* Entire chord burst before ANY renderer executes. */
        for(uint32_t note=48;note<48+notes;note++)
            for(uint32_t i=0;i<4;i++)trk_note_on(&trk[i],note,100);
        CHECK(voices_busy()==notes*4u);
        CHECK(voice_work(0).live==48u);
        for(uint32_t i=0;i<4;i++){
            track_t *t=&trk[i];
            for(uint32_t j=0;j<notes;j++){
                CHECK(t->v[j].vjit==2);CHECK(!render_half_actual(t,&t->v[j]));
            }
            int32_t out[CTL];track_render(t,out,CTL);
            CHECK(mc_cost(t)==1u+notes*(k==2?3u:2u));
        }
        CHECK(voice_work(0).live==48u);
        /* A partial render must replace the reservation with FULL cost. */
        track_t *t=&trk[0];voice_t *v=&t->v[0];vmod_t mod={0};mod.pitch16=48*16;mod.inc=pitch_inc(mod.pitch16);
        mod.amp0=mod.amp1=16000;mod.shape=64<<8;int32_t out[CTL]={0};
        ENGINES[t->engine]->render(t,v,out,CTL-2,&mod);
        CHECK(!render_half_actual(t,v));CHECK(voice_actual_weight(t,v)==voice_weight(t));
        CHECK(voice_work(0).live==49u);
        voice_reduce_budget();CHECK(voice_work(0).live<=48u);
        memset(render_half_request,0,sizeof render_half_request);
    }
    /* Explicit actual FM operator count: one carrier vs all six.
     * No count guessed from patch names, and no credit before rendering. */
    memset(trk,0,sizeof trk);memset(&song,0,sizeof song);
    memset(fm6_note,0,sizeof fm6_note);memset(fm6_pool_owner,0,sizeof fm6_pool_owner);
    memset(fm6_pool_map,0,sizeof fm6_pool_map);memset(fm6_eff,0,sizeof fm6_eff);
    host_tracks_init();fm6_init();track_t *t=&trk[0];host_preset(t,ENGI_FM6,0);
    fm6_init_voice(t);t->p[P_E0]=32;t->p[P_E1]=0;t->p[P_E2]=0;
    t->p[P_E3]=t->p[P_E4]=t->p[P_E5]=t->p[P_E6]=0;
    t->p[P_VOICE]=V_POLY;t->p[P_ATK]=t->p[P_DEC]=0;t->p[P_SUS]=127;
    t->p[P_AMODE]=t->p[P_HVEL]=t->p[P_MUTE]=0;
    gov_cap=24;CHECK(render_half_set(0,1));trk_note_on(t,60,100);
    voice_t *v=&t->v[0];CHECK(voice_actual_weight(t,v)==5u);
    for(uint32_t b=0;b<128;b++){int32_t out[CTL];track_render(t,out,CTL);}
    CHECK(render_half_actual(t,v));CHECK(*fmt_half_flag(t,v)>0 && *fmt_half_flag(t,v)<=4u);
    CHECK(voice_actual_weight(t,v)==4u);CHECK(voice_work(0).live==4u);CHECK(mc_cost(t)==5u);
    t->p[P_E0]=31;CHECK(voice_actual_weight(t,v)==5u);
    /* Direct core work counter test with all six gains above threshold. */
    fm6_op_t op[6]={0};int32_t bus[FM6_N/2]={0},fb[2]={0};uint8_t ops=0;
    for(uint32_t i=0;i<6;i++){op[i].level_in=16<<24;op[i].gain_out=FM6_THRESH;}
    CHECK(fm6_core_render_half(bus,op,31,fb,16,&ops));CHECK(ops==6u);
    memset(render_half_request,0,sizeof render_half_request);
}
static void fx_quality_test(void)
{
    int32_t in[CTL],out[CTL];
    memset(&fx,0,sizeof fx);memset(fx_clear_stage,0,sizeof fx_clear_stage);
    fx_quality_unpack(0);
    CHECK(fx_quality_pack()==0);
    for(uint32_t i=0;i<CTL;i++)in[i]=1000;
    for(uint32_t j=0;j<3u;j++){
        fx_quality_unpack((uint8_t)(1u<<j));
        CHECK(fx_quality_pack()==(1u<<j));
        for(uint32_t k=0;k<10u;k++){
            uint32_t cw=fx.cho_w,dw=fx.dly_w,rt=fx.rtype;
            fx_buses(in,in,in,out,CTL);
            if(j==FQ_CHO)CHECK(fx.cho_w==cw);
            if(j==FQ_DLY)CHECK(fx.dly_w==dw);
            if(j==FQ_REV)CHECK(fx.rtype==rt);
        }
        CHECK(fx_clear_stage[j]==9u);
        fx_quality_unpack(0);
        fx_buses(in,in,in,out,CTL);
        CHECK(!fx_clear_stage[j]);
    }
    fx_quality_unpack(7);
    for(uint32_t k=0;k<10;k++)fx_buses(in,in,in,out,CTL);
    for(uint32_t i=0;i<CTL;i++)CHECK(!out[i]);
    CHECK(!fxg_g);
    fx_quality_unpack(0);
}
static void dist_quality_test(void)
{
    track_t *t=&trk[0];
    int32_t full[CTL],lite[CTL];
    CHECK(FQ_DESC[FQ_DIST].max==FQ_DIST_FULL);
    fx_quality_unpack(0x85u);
    CHECK(fx_quality_pack()==0x85u && fx_quality[FQ_DIST]==FQ_DIST_LITE);
    fx_quality_unpack(8);
    CHECK(fx_quality_pack()==8 && !FX_ENABLED(FQ_DIST));
    for(uint32_t type=0;type<=DT_AMP;type++){
        int different=0, audible=0;
        for(uint32_t mode=0;mode<2;mode++){
            memset(t,0,sizeof *t);t->p[P_DTYPE]=type;t->p[P_DIST]=80;t->p[P_DTONE]=10;
            dist_w[0]=4096;
            fx_quality_unpack(mode?0x80u:0);
            for(uint32_t block=0;block<24;block++){
                int32_t *b=mode?lite:full;
                for(uint32_t i=0;i<CTL;i++)b[i]=osc_sine((i+block*CTL)*0x07123456u);
                track_dist(t,b,CTL);
                for(uint32_t i=0;i<CTL;i++){
                    CHECK(b[i]>=-131072 && b[i]<=131072);
                    if(mode && block==23){different|=b[i]!=full[i];audible|=b[i]!=0;}
                }
            }
        }
        CHECK(different && audible);
        CHECK(t->dist_lp1==t->dist_lp2 && t->dist_cab_b==0);
        fx_quality_unpack(0);
        for(uint32_t i=0;i<CTL;i++)lite[i]=osc_sine(i*0x07123456u);
        track_dist(t,lite,CTL);
        for(uint32_t i=0;i<CTL;i++)CHECK(lite[i]>=-131072 && lite[i]<=131072);
    }
    fx_quality_unpack(0);
}
int main(void)
{
    half_weight_test();
    caches();half_coeff();phase_test(ENGI_ANALOG);phase_test(ENGI_ATMOS);
    for(uint32_t p=0;p<ENG_ANALOG.npresets;p++)half_test(ENGI_ANALOG,p);
    for(uint32_t p=0;p<ENG_ATMOS.npresets;p++)half_test(ENGI_ATMOS,p);
    host_preset(&trk[0],ENGI_FM6,0);CHECK(render_half_set(0,1));CHECK(render_half_set(0,0));
    expanded_half_test();phase_voice_modes();final_half_test();admission_22k_test();fx_quality_test();dist_quality_test();
    printf("render experiment: %d failures\n",failures);
    return failures?1:0;
}
