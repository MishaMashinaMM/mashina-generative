/* SPDX-License-Identifier: GPL-3.0-only
 * Native sound snapshots. Called only by stopped foreground with the
 * audio owner excluded (or host regression). Validate before apply.
 * FM6 OWN always carries its real 155-byte voice, never a bank pointer.
 */
#include "../../generative/sound.h"
_Static_assert(P_COUNT<=GJ_PARAM_MAX,"sound parameter schema capacity");
_Static_assert(FP_SIZE==GJ_FM_BYTES,"FM6 voice size");
static const uint8_t gns_engines[4]={ENGI_ANALOG,ENGI_FM6,ENGI_LOFI,ENGI_DRUMAC};
static int gns_valid(const gj_sound *s){
    if(!gj_sound_valid(s)||s->count!=P_COUNT)return 0;
    unsigned e=gns_engines[s->engine];
    for(unsigned i=0;i<P_COUNT;i++){
        const param_desc_t *d=param_desc_of(e,i);
        if(s->param[i]<d->min||s->param[i]>d->max)return 0;
    }
    if(s->engine==GJ_FM6){
        uint8_t clean[FP_SIZE+1u];
        memcpy(clean,s->fm,FP_SIZE);fm6_sanitize(clean);
        if(memcmp(clean,s->fm,FP_SIZE))return 0;
    }
    return 1;
}
static int gns_capture(unsigned t,gj_sound *s){
    if(t>=4||!s)return SS_BAD;
    unsigned e=0;while(e<4&&gns_engines[e]!=trk[t].eng_req)e++;
    if(e==4)return SS_BAD;
    memset(s,0,sizeof *s);memcpy(s->name,"Sound",6);s->engine=(uint8_t)e;s->count=P_COUNT;
    memcpy(s->param,trk[t].p,sizeof trk[t].p);
    if(e==GJ_FM6){memcpy(s->fm,fm6_patch[t],FP_SIZE);s->param[P_E7]=FM6_OWN;}
    if(e==GJ_DRUM){
        if(gh_ready[t])s->kit=gh_kit[t];else gd_acoustic(&s->kit);
    }
    return gns_valid(s)?SS_OK:SS_BAD;
}
static int gns_quiet(unsigned t){
    if(t>=4||trk[t].xf_on||trk[t].eng_req!=trk[t].engine)return 0;
    for(unsigned i=0;i<NVOICE;i++)if(trk[t].v[i].active)return 0;
    return 1;
}
/* Already validated, silent. All field publication is serialized by the
 * native caller; engine_block sees a fully consistent new sound. */
static void gns_apply(unsigned ti,const gj_sound *s){
    track_t *t=&trk[ti];
    t->eng_req=gns_engines[s->engine];t->preset=0;t->user=0;
    memcpy(t->p,s->param,sizeof t->p);
    t->xf_on=t->xf=t->xf_dip=t->xin=t->xp_n=0;
    if(s->engine==GJ_FM6){
        fm6_set_patch(ti,s->fm);t->p[P_E7]=FM6_OWN;
        fm6_own_ok&=(uint8_t)~(1u<<ti);fm6_slot[ti]=FM6_OWN;
    }
    if(s->engine==GJ_DRUM){ac_patch_reset(t);(void)gh_set_kit(t,&s->kit);}
    engine_block(t);
}
static int gns_capture_track(unsigned t,gj_track *v){
    int rc=gns_capture(t,&v->sound);if(rc)return rc;
    v->channel=(uint8_t)midi_rx_channel(t);v->level=(uint8_t)trk[t].p[P_LEVEL];
    v->pan=(uint8_t)(trk[t].p[P_PAN]+64);v->mute=(uint8_t)trk[t].p[P_MUTE];
    v->transpose=midi_transpose[t];
    return gj_track_valid(v)?SS_OK:SS_BAD;
}
static void gns_apply_track(unsigned t,const gj_track *v){
    gns_apply(t,&v->sound);
    trk[t].p[P_LEVEL]=v->level;trk[t].p[P_PAN]=(int16_t)v->pan-64;trk[t].p[P_MUTE]=v->mute;
    midi_rx[t]=v->channel;midi_transpose[t]=v->transpose;
}
