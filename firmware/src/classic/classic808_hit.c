/* SPDX-License-Identifier: GPL-3.0-only
 * X0X voice kernels by Charles Vestal, 8W8 and sc808; see upstream notices.
 * Include pinned upstream TU to reuse private kernels without altering it.
 */
#include <stddef.h>
/* Target libc already provides these; no SDK C-library headers required. */
void *memset(void *, int, size_t);
static int classic_cmp(const char *a,const char *b){while(*a&&*a==*b){a++;b++;}return (unsigned char)*a-(unsigned char)*b;}
#define strcmp classic_cmp
#include "classic_hit.h"
#include "classic_api.h"
#include "drum808.c"
#include "classic_edit.h"
static const uint8_t c8_track[C8_COUNT]={D8_BD,D8_SD,D8_LT,D8_MT,D8_HT,D8_LT,D8_MT,D8_HT,D8_RS,D8_RS,D8_CP,D8_CP,D8_CB,D8_CH,D8_OH,D8_CY};
static const uint8_t c8_lane[C8_COUNT]={L_BD,L_SD,L_T0,L_T1,L_T2,L_T0,L_T1,L_T2,L_RS,L_CL,L_MA,L_CP,L_CB,L_CH,L_OH,L_CY};
/* Selected-voice initialization from X0X drum808_init. */
#ifndef CLASSIC_FULL_SETUP
static void classic8_setup_one(drum808_t *d,unsigned kind,unsigned track,unsigned alt){
    memset(d,0,sizeof *d);
    d->sw[track]=alt;unsigned s=track_sound(d,track);
    for(int k=0;k<D8P_NUM;++k)set_pot(d,s,k,k_spec[s][k].def);
    d->kpot[0]=100;d->kpot[1]=127;kit_apply(d);
    switch(kind){
    case C8_KICK:bd_reset(&d->bd);break;
    case C8_SNARE:rng_seed(&d->sd.rng,0x808D51Eu);sd_reset(&d->sd);break;
    case C8_LT:case C8_MT:case C8_HT:case C8_LC:case C8_MC:case C8_HC:
        rng_seed(&d->tom[track-D8_LT].rng,0x808704Du);tom_reset(&d->tom[track-D8_LT]);break;
    case C8_RIM:rng_seed(&d->rs.rng,0x8081DDAu);sc_peak_set(&d->rs.peak,464.0f,0.44f,1.584893192f);break;
    case C8_CLAP:rng_seed(&d->cp.rng,0x808C1A7u);bp_set(&d->cp.bp,CP_F,CP_Q);sc_hpf_set(&d->cp.hp,720.0f);break;
    case C8_MARACAS:rng_seed(&d->ma.rng,0x808AAAC5u);ma_tune(&d->ma,1.0f);break;
    case C8_COWBELL:case C8_CH:case C8_OH:case C8_CYM:
        for(int k=0;k<6;++k)d->bank.ph[k]=(uint32_t)(k&3)<<30;
        d->bank.pend_wrap=(1u<<4)|(1u<<5);
        rng_seed(&d->bank.rng,0x808D51F7u);bank_ratio(&d->bank,1.0f);
        if(kind==C8_COWBELL)cb_init(&d->cb);
        else if(kind==C8_CYM)cy_init(&d->cy);
        else if(kind==C8_CH)hat_init(&d->ch,0);
        else hat_init(&d->oh,1);
        break;
    default:break;
    }
}
#endif
static void classic8_start_impl(classic8_hit_t *h,classic_setup_t *scratch,unsigned kind,unsigned vel,uint32_t seed,const int8_t *pots,unsigned n,const uint8_t *edit,int32_t pitch16)
{
    memset(h,0,sizeof *h);if(kind>=C8_COUNT||!vel)return;
    drum808_t *d=&scratch->eight;
    unsigned t=c8_track[kind],l=c8_lane[kind];
    unsigned alt=(kind>=C8_LC&&kind<=C8_HC)||kind==C8_CLAVE||kind==C8_MARACAS;
#ifdef CLASSIC_FULL_SETUP
    drum808_init(d);
#else
    classic8_setup_one(d,kind,t,alt);
#endif
    for(int i=0;i<drum808_nparams(t);++i){
        const x0x_param_t *p=drum808_param(t,i);
        if(!strcmp(p->name,"Sound"))drum808_set(d,t,i,alt);
    }
    for(unsigned i=0;pots&&i<n&&i<(unsigned)drum808_nparams(t);++i){
        const x0x_param_t *p=drum808_param(t,i);
        if(pots[i]>=0&&strcmp(p->name,"Sound")&&strcmp(p->name,"Pan")&&strcmp(p->name,"Rev")&&strcmp(p->name,"Dly"))
            drum808_set(d,t,i,pots[i]);
    }
    if(edit){
        unsigned snd=track_sound(d,t);
        // Tune in semitones for pitched circuits, ratio for metallic oscillators.
        if(edit[CE_TUNE]!=64||pitch16){
            float tune=d->potv[snd][D8P_TUNE];
            if(snd==D8S_CB||snd==D8S_CH||snd==D8S_OH||snd==D8S_CY)
                tune=ce_limit(tune*fm_exp2f(ce_limit(ce_bip(edit[CE_TUNE])+(float)pitch16/192.0f,-4.0f,4.0f)),0.125f,8.0f);
            else tune=ce_limit(tune+12.0f*ce_bip(edit[CE_TUNE])+(float)pitch16/16.0f,-36.0f,36.0f);
            d->potv[snd][D8P_TUNE]=tune;
        }
        // Some circuits consume raw pot positions (kick, snare, clave).
        // Span their actual pot range relative to the original default.
        if(edit[CE_DECAY]!=64){
            int def=d->pot[snd][D8P_DECAY];float q=ce_bip(edit[CE_DECAY]);
            int v=(int)(def+(q<0?q*def:q*(127-def))+0.5f);
            set_pot(d,snd,D8P_DECAY,v);
        }
        // SNAP additionally changes genuine circuit controls where available.
        if(edit[CE_SNAP]!=64&&(snd==D8S_BD||snd==D8S_SD||snd==D8S_MA)){
            unsigned p=snd==D8S_BD?D8P_X2:D8P_X1;
            int def=d->pot[snd][p];float q=ce_bip(edit[CE_SNAP]);
            set_pot(d,snd,p,(int)(def+(q<0?q*def:q*(127-def))+0.5f));
        }
        ce_init(&h->edit,edit);
    }
    rng_seed(&d->sd.rng,seed^0x808D51Eu);rng_seed(&d->rs.rng,seed^0x8081DDAu);
    rng_seed(&d->ma.rng,seed^0x808AAAC5u);rng_seed(&d->cp.rng,seed^0x808C1A7u);
    for(int j=0;j<3;++j)rng_seed(&d->tom[j].rng,seed^0x808704Du);
    rng_seed(&d->bank.rng,seed^0x808D51F7u);
    drum808_trigger(d,t,(float)(vel>127?127:vel)/127.0f);
    h->kind=kind;h->active=1;unsigned s=d->lane[l].snd;
    h->trim=k_trim[s];h->gain=d->potv[s][D8P_LEVEL]*d->lane[l].hit*d->vol;h->shape=d->shp[s];h->dist=d->pot[s][D8P_DIST];
    switch(kind){
    case C8_KICK:h->v.bd=d->bd;break;case C8_SNARE:h->v.sd=d->sd;break;
    case C8_LT:case C8_MT:case C8_HT:case C8_LC:case C8_MC:case C8_HC:h->v.tom=d->tom[t-D8_LT];break;
    case C8_RIM:h->v.rim=d->rs;break;case C8_CLAVE:h->v.clave=d->cl;break;case C8_MARACAS:h->v.ma=d->ma;break;
    case C8_CLAP:h->v.clap=d->cp;break;case C8_COWBELL:h->v.cb.cb=d->cb;h->v.cb.bank=d->bank;break;
    case C8_CH:case C8_OH:h->v.hat.hat=kind==C8_CH?d->ch:d->oh;h->v.hat.bank=d->bank;break;
    default:h->v.cym.cym=d->cy;h->v.cym.bank=d->bank;break;
    }
}
void classic8_start(classic8_hit_t *h,classic_setup_t *s,unsigned k,unsigned v,uint32_t seed,const int8_t *p,unsigned n){classic8_start_impl(h,s,k,v,seed,p,n,0,0);}
void classic8_start_edit(classic8_hit_t *h,classic_setup_t *s,unsigned k,unsigned v,uint32_t seed,const uint8_t *p){classic8_start_impl(h,s,k,v,seed,0,0,p,0);}
int classic8_render(classic8_hit_t *h,float *out,unsigned n)
{
    if(n>CLASSIC_BLOCK)n=CLASSIC_BLOCK;
    for(unsigned i=0;i<n;i++)out[i]=0;
    if(!h->active)return 0;
    float bus[CLASSIC_BLOCK],pair[CLASSIC_BLOCK];
    if(h->kind==C8_COWBELL)bank_block(&h->v.cb.bank,bus,pair,n);
    else if(h->kind==C8_CH||h->kind==C8_OH)bank_block(&h->v.hat.bank,bus,pair,n);
    else if(h->kind==C8_CYM)bank_block(&h->v.cym.bank,bus,pair,n);
#define RUN(field,expr) do{for(unsigned i=0;i<n&&h->v.field.active;i++)out[i]=(expr);h->active=h->v.field.active;}while(0)
    switch(h->kind){
    case C8_KICK:RUN(bd,bd_tick(&h->v.bd));break;case C8_SNARE:RUN(sd,sd_tick(&h->v.sd));break;
    case C8_LT:case C8_MT:case C8_HT:case C8_LC:case C8_MC:case C8_HC:RUN(tom,tom_tick(&h->v.tom));break;
    case C8_RIM:RUN(rim,rs_tick(&h->v.rim));break;case C8_CLAVE:RUN(clave,cl_tick(&h->v.clave));break;
    case C8_MARACAS:RUN(ma,ma_tick(&h->v.ma));break;case C8_CLAP:RUN(clap,cp_tick(&h->v.clap));break;
    case C8_COWBELL:RUN(cb.cb,cb_tick(&h->v.cb.cb,pair[i]));break;
    case C8_CH:case C8_OH:RUN(hat.hat,hat_tick(&h->v.hat.hat,bus[i]));break;
    default:RUN(cym.cym,cy_tick(&h->v.cym.cym,bus[i]));break;
    }
#undef RUN
    for(unsigned i=0;i<n;++i){
        float a=fm_fabsf(out[i]);if(a>h->peak)h->peak=a;
        if(a>h->peak*1e-3f)h->quiet=0;else h->quiet++;
        if(h->shape.drive>=1e-3f)out[i]=shape(out[i]*h->trim,&h->shape,h->dist,h->crush)*h->gain;
        else out[i]*=h->trim*h->gain;
    }
    ce_process(&h->edit,out,n);
    if(h->quiet>882&&h->peak>1e-2f)h->active=0;
    return h->active;
}

_Static_assert(sizeof(classic8_hit_t)<=sizeof(ud_classic_state_t),"classic state capacity");
_Static_assert(_Alignof(classic8_hit_t)<=_Alignof(ud_classic_state_t),"classic state alignment");
extern classic_setup_t ud_classic_scratch;
void ud_classic_start8(void *state,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t *patch,int32_t pitch16){
    classic8_start_impl((classic8_hit_t*)state,&ud_classic_scratch,kind,velocity,seed,0,0,patch,pitch16);
}
int ud_classic_render8(void *state,int32_t *out,unsigned n){
    float buf[CLASSIC_BLOCK];if(n>CLASSIC_BLOCK)n=CLASSIC_BLOCK;
    int live=classic8_render((classic8_hit_t*)state,buf,n);
    for(unsigned i=0;i<n;++i)out[i]=(int32_t)(ce_limit(buf[i],-4.0f,4.0f)*16000.0f);
    return live;
}
