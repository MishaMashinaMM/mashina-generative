/* SPDX-License-Identifier: GPL-3.0-only
 * X0X/9W9/ER-99 voice kernels; see upstream notices. Five original variant
 * voicings added here, not claims of additional original TR-909 instruments.
 */
#include <stddef.h>
/* Target libc already provides these; no SDK C-library headers required. */
void *memset(void *, int, size_t);
static int classic_cmp(const char *a,const char *b){while(*a&&*a==*b){a++;b++;}return (unsigned char)*a-(unsigned char)*b;}
#define strcmp classic_cmp
#define X0X_DRUM_TABLES_DEFINE
#include "classic_hit.h"
#include "classic_api.h"
#include "drum909.c"
#include "classic_edit.h"
static const uint8_t c9_base[C9_COUNT]={DR_BD,DR_SD,DR_LT,DR_MT,DR_HT,DR_RS,DR_CP,DR_CH,DR_OH,DR_CR,DR_RD,DR_BD,DR_SD,DR_CH,DR_RD,DR_CR};
/* Adapted from the pinned X0X drum909_init; initialize only selected voice. */
#ifndef CLASSIC_FULL_SETUP
static void classic9_setup_one(drum909_t *d,unsigned voice)
{
    uint8_t *p = (uint8_t *)d;
    for (unsigned i = 0; i < sizeof(*d); ++i)
        p[i] = 0;
    /* The independent hit has no upstream pan or sends. */
    d->noise = 0xC0FFEEu;
    d->nz_pos = DR_NZ_HIST;

    for (int i = 0; i < 5; ++i) {
        if((unsigned)i!=voice)continue;
        d9_bt_t *b = &d->bt[i];
        b->drive = 2.0f; b->level = 0.8f; b->click_tone = 3000.0f;
        switch (i) {
        case 0:
            b->tune = 13.0f; b->sweep_depth = 0.0f; b->pitch_mod = 1.0f;
            b->decay = 1380.0f; b->amp_hold = 40.0f;
            b->attack = 0.10f; b->click_tone = 2500.0f;
            b->drive = 0.2f; b->level = 1.0f;
            break;
        case 1:
            b->tune = 205.0f; b->tune2 = 325.0f; b->osc2_mix = 0.40f;
            b->sweep_depth = 1.045f; b->sweep_time = 30.0f;
            b->decay = 340.0f; b->attack = 0.15f;
            b->snappy = 0.5f; b->noise_decay = 1200.0f; b->noise_hp = 1000.0f;
            b->drive = 1.8f; b->level = 0.62f;
            break;
        case 2:
            b->tune = 68.0f; b->sweep_depth = 1.12f; b->sweep_time = 200.0f;
            b->decay = 1700.0f; b->attack = 0.18f; b->level = 0.55f;
            break;
        case 3:
            b->tune = 102.0f; b->sweep_depth = 1.12f; b->sweep_time = 180.0f;
            b->decay = 1050.0f; b->attack = 0.18f; b->level = 0.55f;
            break;
        default:
            b->tune = 132.0f; b->sweep_depth = 1.12f; b->sweep_time = 160.0f;
            b->decay = 1100.0f; b->attack = 0.18f; b->level = 0.55f;
            break;
        }
        d9_bt_init(b);
    }
    for (int i = 0; i < 3; ++i) {
        if((unsigned)(i+DR_LT)!=voice)continue;
        d9_tom_t *t = &d->tom[i];
        for (int j = 0; j < 3; ++j)
            d9_env_set(&t->env[j], 0.0f);
        d9_env_set(&t->pitch, 100.0f);
        d9_env_set(&t->noise_env, 0.0f);
        d9_biquad_set(&t->noise_bp, D9_BP, 1200.0f, 1.2f);
        d9_biquad_set(&t->dc_block, D9_HP, 20.0f, 0.7071f);
    }

    if(voice==DR_RS){
    d9_rim_t *r = &d->rim;
    r->tune = 210.0f; r->tune2 = 480.0f; r->res = 10.0f;
    r->decay = 200.0f; r->noise_mix = 0.35f;
    r->drive = 1.4f; r->dist_type = 0; r->level = 1.1f;
    d9_biquad_set(&r->bp1, D9_BP, r->tune, r->res);
    d9_biquad_set(&r->bp2, D9_BP, r->tune2, r->res * 1.1f);
    d9_biquad_set(&r->hp, D9_HP, 120.0f, 0.7071f);
    d9_env_set(&r->amp, 0.0f);
    r->accent = 1.0f;
    d9_shape_prep(&r->shape, r->drive, r->dist_type);

    }
    if(voice==DR_CP){
    d9_clap_t *c = &d->clap;
    c->tune = 950.0f; c->res = 2.0f;
    c->spread = 12.0f; c->burst_decay = 50.0f;
    c->tail_decay = 345.0f; c->tail_level = 0.58f;
    c->drive = 1.6f; c->dist_type = 0; c->level = 1.3f;
    d9_biquad_set(&c->bp, D9_BP, c->tune, c->res);
    d9_biquad_set(&c->hp, D9_HP, 400.0f, 0.7071f);
    d9_env_set(&c->burst, 0.0f);
    d9_env_set(&c->tail, 0.0f);
    c->pulse_index = 4;
    c->accent = 1.0f;
    d9_shape_prep(&c->shape, c->drive, c->dist_type);

    }
    /* CH OH CR RD (9W9 orders them ohh rc cr chh) */
    static const float vols[4] = { 0.95f, 0.85f, 0.5f, 0.45f };
    static const float decs[4] = { 110.0f, 450.0f, 1800.0f, 1800.0f };
    for (int i = 0; i < 4; ++i) {
        if((unsigned)(i+DR_CH)!=voice)continue;
        d9_smp_t *s = &d->smp[i];
        s->volume = vols[i];
        s->decay = decs[i];
        s->drive = 0.2f;
        s->dist_type = 0;
        s->pitch = 1.0f;
        d9_smp_rate(s);
        d9_env_set(&s->out, 0.0f);
        d9_shape_prep(&s->shape, s->drive, s->dist_type);
        if (i == 2) { s->buf = x0x_smp_crash; s->len = X0X_SMP_CRASH_LEN; }
        else if (i == 3) { s->buf = x0x_smp_ride; s->len = X0X_SMP_RIDE_LEN; }
        else { s->buf = x0x_smp_hh; s->len = X0X_SMP_HH_LEN; }
    }

    d->accent = 2.0f;
    d->vel_depth = 1.0f;

    for (int v = 0; v <= DR_KIT; ++v)
        if((unsigned)v==voice||v==DR_KIT)for (int i = 0; i < d9_nspec[v]; ++i)
            d->pots[v][i] = d9_specs[v][i].ui.def;
}
#endif
static void c9_pot(drum909_t *d,int voice,const char *name,int value)
{
    for(int i=0;i<drum909_nparams(voice);++i)if(!strcmp(drum909_param(voice,i)->name,name))drum909_set(d,voice,i,value);
}
/* Keep the original transient; extend the naturally decaying cymbal using a
 * crossfaded region of its own tail. No additional sample flash or RAM.
 * The loop's modest gain compensation follows the measured source decay.
 * The independent envelope controls duration even when pitch is changed. */
#ifndef GENERATIVE_CYMBAL_DIV
#define GENERATIVE_CYMBAL_DIV 1u
#endif
_Static_assert(GENERATIVE_CYMBAL_DIV==1u||GENERATIVE_CYMBAL_DIV==2u,"sample rate divisor");
static void c9_source_rate(d9_smp_t *s){
#if GENERATIVE_CYMBAL_DIV==2u
    s->incf=(s->incf>>1)|((s->inc&1u)<<31);
    s->inc>>=1;
#else
    (void)s;
#endif
}
static int c9_long_cymbal(unsigned kind){return kind==C9_CRASH||kind==C9_RIDE||kind==C9_SPLASH;}
static void c9_cymbal_trigger(d9_smp_t *s,float decay){
    float initial=s->out.cur;
    d9_env_set(&s->out,initial);
    d9_env_exp(&s->out,initial*0.01584893f,decay*D9_MS); /* -36 dB */
    s->mute=d9_ceil(decay*D9_MS);
}
static inline float c9_sample(const d9_smp_t *s,uint32_t pos,float frac){
    if(pos>=s->len)return 0.0f;
    float a=(float)x0x_mulaw[s->buf[pos]]*(1.0f/32768.0f);
    float b=pos+1<s->len?(float)x0x_mulaw[s->buf[pos+1]]*(1.0f/32768.0f):0.0f;
    return a+(b-a)*frac;
}
static void c9_render_cymbal(d9_smp_t *s,const d9_bus_t *bus,int n){
    /* The pinned original samples are 43,300 and 46,999 frames.
     * Use 300..650 ms, with a 60 ms overlap; preserve the full initial
     * transient. The first and last samples of every crossfade agree. */
    const uint32_t start=13230u/GENERATIVE_CYMBAL_DIV,end=28665u/GENERATIVE_CYMBAL_DIV,
                   xf=2646u/GENERATIVE_CYMBAL_DIV,cycle=end-start-xf;
    const float inv=1.0f/(float)(end-start),invxf=1.0f/(float)xf;
    int m=n<s->mute?n:s->mute;
    d9_env_anchor(&s->out);
    for(int i=0;i<m;++i){
        float frac=(float)s->frac*(1.0f/4294967296.0f);
        uint32_t p=s->pos;
        float x=c9_sample(s,p,frac);
        if(p>=start)x*=1.0f+((float)(p-start)+frac)*inv*1.15f;
        if(p>=end-xf){
            float w=((float)(p-(end-xf))+frac)*invxf;
            uint32_t q=start+p-(end-xf);
            float y=c9_sample(s,q,frac)*(1.0f+((float)(q-start)+frac)*inv*1.15f);
            x+=(y-x)*w;
        }
        float g=d9_env_tick(&s->out);
        int remaining=s->mute-i;
        if(remaining<2205)g*=(float)remaining*(1.0f/2205.0f);
        x*=g;
        if(s->drive>0.25f)x=d9_shape(&s->shape,x*(1.0f+s->drive*0.5f),s->crush_st);
        d9_emit(bus,i,x);
        uint32_t f2=s->frac+s->incf;
        s->pos+=s->inc+(f2<s->frac);s->frac=f2;
        if(s->pos>=end)s->pos-=cycle;
    }
    s->mute-=m;
    if(!s->mute)s->playing=0;
}
static void classic9_start_impl(classic9_hit_t *h,classic_setup_t *scratch,unsigned kind,unsigned vel,uint32_t seed,const int8_t *pots,unsigned n,const uint8_t *edit,int32_t pitch16)
{
    memset(h,0,sizeof *h);if(kind>=C9_COUNT||!vel)return;
    drum909_t *d=&scratch->nine;unsigned v=c9_base[kind];
#ifdef CLASSIC_FULL_SETUP
    drum909_init(d);
#else
    classic9_setup_one(d,v);
#endif
    switch(kind){
    case C9_KICK2:c9_pot(d,v,"Decay",112);c9_pot(d,v,"Attack",4);c9_pot(d,v,"Pitch",32);break;
    case C9_SNARE2:c9_pot(d,v,"Tune",83);c9_pot(d,v,"Snappy",102);c9_pot(d,v,"Tone",102);c9_pot(d,v,"Decay",27);break;
    case C9_PEDAL:c9_pot(d,v,"Decay",28);c9_pot(d,v,"Tune",73);break;
    case C9_RIDE_BELL:c9_pot(d,v,"Tune",92);c9_pot(d,v,"Decay",44);break;
    case C9_SPLASH:c9_pot(d,v,"Tune",79);break;
    default:break;
    }
    for(unsigned i=0;pots&&i<n&&i<(unsigned)drum909_nparams(v);++i){
        const x0x_param_t *p=drum909_param(v,i);
        if(pots[i]>=0&&strcmp(p->name,"Pan")&&strcmp(p->name,"Rev")&&strcmp(p->name,"Dly"))drum909_set(d,v,i,pots[i]);
    }
    if(c9_long_cymbal(kind))d->smp[v-DR_CH].decay=kind==C9_CRASH?3000.0f:kind==C9_RIDE?3800.0f:1100.0f;
    float tune=1.0f,decay=1.0f;
    if(edit){
        tune=fm_exp2f(ce_limit(ce_bip(edit[CE_TUNE])+(float)pitch16/192.0f,-4.0f,4.0f));
        decay=ce_ratio(edit[CE_DECAY],2.0f);
        float snap=ce_bip(edit[CE_SNAP]);
        if(v<=DR_HT){
            d9_bt_t *b=&d->bt[v];
            if(v!=DR_BD&&(edit[CE_TUNE]!=64||pitch16))b->tune=ce_limit(b->tune*tune,10.0f,4000.0f);
            if(edit[CE_DECAY]!=64){b->decay=ce_limit(b->decay*decay,10.0f,6000.0f);if(v==DR_SD)b->noise_decay=ce_limit(b->noise_decay*decay,20.0f,6000.0f);}
            if(edit[CE_SNAP]!=64){
                if(v==DR_SD)b->snappy=ce_limit(b->snappy+snap*0.75f,0.0f,1.5f);
                else b->attack=ce_limit(b->attack+snap*0.7f,0.0f,1.0f);
            }
        }else if(v==DR_RS){
            if((edit[CE_TUNE]!=64||pitch16)){d->rim.tune=ce_limit(d->rim.tune*tune,20.0f,3500.0f);d->rim.tune2=d->rim.tune*2.286f;d9_rim_retune(&d->rim);}
        }else if(v==DR_CP){
            if((edit[CE_TUNE]!=64||pitch16)){d->clap.tune=ce_limit(d->clap.tune*tune,80.0f,8000.0f);d9_clap_retune(&d->clap);}
            if(edit[CE_DECAY]!=64)d->clap.tail_decay=ce_limit(d->clap.tail_decay*decay,20.0f,4000.0f);
            if(edit[CE_SNAP]!=64)d->clap.spread=12.0f+snap*8.0f;
        }else{
            d9_smp_t *s=&d->smp[v-DR_CH];
            if((edit[CE_TUNE]!=64||pitch16)){s->pitch=ce_limit(s->pitch*tune,0.125f,8.0f);d9_smp_rate(s);}
            if(edit[CE_DECAY]!=64)s->decay=ce_limit(s->decay*decay,5.0f,6000.0f);
        }
        ce_init(&h->edit,edit);
    }
    drum909_trigger(d,v,(float)(vel>127?127:vel)/127.0f);
    if(v>=DR_CH)c9_source_rate(&d->smp[v-DR_CH]);
    if(c9_long_cymbal(kind))c9_cymbal_trigger(&d->smp[v-DR_CH],d->smp[v-DR_CH].decay);
    if(edit&&v==DR_BD&&(edit[CE_TUNE]!=64||pitch16)){d->bt[v].bd_base*=tune;d->bt[v].bd_df*=tune;}
    if(edit&&v==DR_RS&&edit[CE_DECAY]!=64){
        d9_rim_t *r=&d->rim;r->decay=200.0f*decay;d9_env_set(&r->amp,1.0f);
        d9_env_exp(&r->amp,0.00001f,r->decay*D9_MS);r->mute=d9_ceil((r->decay+20.0f)*D9_MS);
    }
    h->kind=kind;h->base=v;h->active=1;h->noise=seed?seed:d->noise;
    switch(v){
    case DR_BD:case DR_SD:h->v.bt=d->bt[v];break;
    case DR_LT:case DR_MT:case DR_HT:h->v.tom.voice=d->tom[v-DR_LT];h->v.tom.shape=d->bt[v].shape;break;
    case DR_RS:h->v.rim=d->rim;break;case DR_CP:h->v.clap=d->clap;break;
    default:h->v.smp=d->smp[v-DR_CH];break;
    }
}
void classic9_start(classic9_hit_t *h,classic_setup_t *s,unsigned k,unsigned v,uint32_t seed,const int8_t *p,unsigned n){classic9_start_impl(h,s,k,v,seed,p,n,0,0);}
void classic9_start_edit(classic9_hit_t *h,classic_setup_t *s,unsigned k,unsigned v,uint32_t seed,const uint8_t *p){classic9_start_impl(h,s,k,v,seed,0,0,p,0);}
int classic9_render(classic9_hit_t *h,float *out,unsigned n)
{
    if(n>CLASSIC_BLOCK)n=CLASSIC_BLOCK;
    for(unsigned i=0;i<n;i++)out[i]=0;
    if(!h->active)return 0;
    d9_bus_t bus={0};bus.dry=out;
    if(h->base>=DR_CH){if(c9_long_cymbal(h->kind))c9_render_cymbal(&h->v.smp,&bus,n);else d9_render_smp(&h->v.smp,&bus,n);h->active=h->v.smp.mute>0&&h->v.smp.playing;ce_process(&h->edit,out,n);return h->active;}
    /* A fresh one-shot is never retriggered; upstream's filter warm-up is
     * only needed for retriggered reused lanes. End-of-hit warm-up reads
     * the prefix but its result is discarded when this voice ends. */
    float nz[DR_NZ_HIST+CLASSIC_BLOCK]={0};
    for(unsigned i=0;i<n;++i)nz[DR_NZ_HIST+i]=d9_noise(&h->noise);
    const float *p=nz+DR_NZ_HIST;
    switch(h->base){
    case DR_BD:d9_render_bd(&h->v.bt,p,&bus,n);h->active=h->v.bt.mute>0;break;
    case DR_SD:d9_render_sd(&h->v.bt,p,&bus,n);h->active=h->v.bt.mute>0;break;
    case DR_LT:case DR_MT:case DR_HT:{
        d9_bt_t panel={0};panel.shape=h->v.tom.shape;
        d9_render_tom(&h->v.tom.voice,&panel,p,&bus,n);h->active=h->v.tom.voice.mute>0;break;}
    case DR_RS:d9_render_rim(&h->v.rim,p,&bus,n);h->active=h->v.rim.mute>0;break;
    default:d9_render_clap(&h->v.clap,p,&bus,n);h->active=h->v.clap.mute>0;break;
    }
    ce_process(&h->edit,out,n);
    return h->active;
}

_Static_assert(sizeof(classic9_hit_t)<=sizeof(ud_classic_state_t),"classic state capacity");
_Static_assert(_Alignof(classic9_hit_t)<=_Alignof(ud_classic_state_t),"classic state alignment");
classic_setup_t ud_classic_scratch __attribute__((section(".pool")));
void ud_classic_start9(void *state,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t *patch,int32_t pitch16){
    classic9_start_impl((classic9_hit_t*)state,&ud_classic_scratch,kind,velocity,seed,0,0,patch,pitch16);
}
int ud_classic_render9(void *state,int32_t *out,unsigned n){
    float buf[CLASSIC_BLOCK];if(n>CLASSIC_BLOCK)n=CLASSIC_BLOCK;
    int live=classic9_render((classic9_hit_t*)state,buf,n);
    for(unsigned i=0;i<n;++i)out[i]=(int32_t)(ce_limit(buf[i],-4.0f,4.0f)*9000.0f);
    return live;
}
