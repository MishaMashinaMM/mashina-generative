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
/* Stop just the edited track, including held-key/MIDI ownership and
 * one-shot tails. Called with the audio owner excluded. Invalidate
 * voice and classic-slot ownership immediately rather than waiting for
 * a quiet envelope or a muted track to render its release. */
static void gns_cut(unsigned ti){
    track_t *t=&trk[ti];
    mo_flush_of(1u<<ti);
    midi_silence_track(ti);
    for(unsigned k=0;k<27u;k++)if(kb_trk[k]==ti){
        kb_note[k]=KB_SILENT;kb_on[k]=kb_sn[k]=0;
    }
    for(unsigned i=0;i<NVOICE;i++)gh_end(&t->v[i]);
    for(unsigned i=0;i<GH_SLOTS;i++)if(gh_pool[i].used&&gh_pool[i].track==ti)
        gh_pool[i].used=gh_pool[i].live=0;
    t->xf_on=t->xf=t->xf_dip=t->xin=t->xp_n=0;
    if(xf_snap_t==ti)xf_snap_t=0xffu;
    t->nmono=t->mono_note=0;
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

/* Factory selection without rooting the retired engines' preset loaders.
 * Preserve the track mixer/routing; use the actual imported sound bank
 * and independent FM6 voice. Validate the replacement, then cut the old track. */
static unsigned gns_factory_count(unsigned engine){
    return engine==GJ_DRUM?3u:engine<=GJ_DRUM?ENGINES[gns_engines[engine]]->npresets:0u;
}
static const char *gns_factory_name(unsigned engine,unsigned index){
    static const char *const kits[]={"ACOUSTIC","909 KIT","808 KIT"};
    if(index>=gns_factory_count(engine))return "CUSTOM";
    return engine==GJ_DRUM?kits[index]:ENGINES[gns_engines[engine]]->presets[index].name;
}
static int gns_factory(unsigned ti,unsigned engine,unsigned index){
    if(ti>=4||index>=gns_factory_count(engine))return SS_BAD;
    gj_sound s={0};
    unsigned e=gns_engines[engine];const engine_t *eng=ENGINES[e];
    const preset_t *p=&eng->presets[engine==GJ_DRUM?0:index];
    static const uint8_t fx[4]={0,24,28,36};
    s.engine=(uint8_t)engine;s.count=P_COUNT;
    const char *name=gns_factory_name(engine,index);
    for(unsigned i=0;i<16&&name[i];i++)s.name[i]=name[i];
    for(unsigned i=0;i<P_COUNT;i++)s.param[i]=param_desc_of(e,i)->def;
    for(unsigned i=0;i<8;i++)s.param[P_E0+i]=p->e[i];
    s.param[P_ATK]=p->env[0];s.param[P_DEC]=p->env[1];s.param[P_SUS]=p->env[2];s.param[P_REL]=p->env[3];
    s.param[P_ED_FLT]=p->fenv;s.param[P_VOICE]=PR_MONO(p)?V_LEGATO:V_POLY;
    for(unsigned i=0;i<4;i++)s.param[P_DIST+i]=p->fx[i]?p->fx[i]-1:fx[i];
    const int8_t *common=engine==GJ_ANALOG?ANALOG_IMPORT_COMMON[index]:engine==GJ_FM6?FM6_IMPORT_COMMON[index]:engine==GJ_LOFI?LOFI_IMPORT_COMMON[index]:0;
    if(common)for(unsigned i=0;i<P_E0;i++)s.param[i]=common[i];
    /* Legacy sequencer/arp transforms must not change generated notes. */
    s.param[P_AMODE]=s.param[P_AHOLD]=s.param[P_CHRD]=s.param[P_QUANT]=s.param[P_TRANS]=0;
    s.param[P_MSND]=s.param[P_MPAT]=0;
    s.param[P_LEVEL]=trk[ti].p[P_LEVEL];s.param[P_PAN]=trk[ti].p[P_PAN];s.param[P_MUTE]=trk[ti].p[P_MUTE];
    for(unsigned i=0;i<P_COUNT;i++)s.param[i]=(int16_t)param_fit(param_desc_of(e,i),s.param[i]);
    if(engine==GJ_FM6){uint8_t patch[FP_SIZE+1u];fm6_unpack(FM6_IMPORT_PATCH[index],patch);fm6_sanitize(patch);memcpy(s.fm,patch,FP_SIZE);s.param[P_E7]=FM6_OWN;}
    if(engine==GJ_DRUM){if(!index)gd_acoustic(&s.kit);else gd_default(&s.kit,index==2);}
    if(!gns_valid(&s))return SS_BAD;
    gns_cut(ti);gns_apply(ti,&s);trk[ti].preset=(uint8_t)index;return SS_OK;
}
static int gns_pad_model(unsigned ti,unsigned pad,unsigned model){
    if(ti>=4||pad>=GD_PADS||trk[ti].eng_req!=ENGI_DRUMAC)return SS_BAD;
    gd_kit kit;
    if(gh_ready[ti])kit=gh_kit[ti];else gd_acoustic(&kit);
    gd_pad *p=&kit.pad[pad];
    if(model==GD_AC){int kind=gd_ac_kind(pad);if(kind<0)return SS_BAD;p->kind=(uint8_t)kind;}
    else if(model==GD_808)p->kind=gd_808_kind[pad];
    else if(model==GD_909&&pad<GD_COWBELL)p->kind=gd_909_kind[pad];
    else return SS_BAD;
    p->model=(uint8_t)model;
    if(!gd_valid(&kit))return SS_BAD;
    gns_cut(ti);engine_block(&trk[ti]);
    return gh_set_kit(&trk[ti],&kit)?SS_OK:SS_BAD;
}
static int gns_pad_edit(unsigned ti,unsigned pad,unsigned field,unsigned value){
    if(ti>=4||pad>=GD_PADS||field>9||value>127||trk[ti].eng_req!=ENGI_DRUMAC)return SS_BAD;
    gd_kit kit;
    if(gh_ready[ti])kit=gh_kit[ti];else gd_acoustic(&kit);
    gd_pad *p=&kit.pad[pad];
    if(field==8)p->level=(uint8_t)value;
    else if(field==9)p->pan=(uint8_t)value;
    else if(p->model==GD_AC&&(field==2||field==6||field==7))return SS_BAD;
    else p->edit[field]=(uint8_t)value;
    if(!gd_valid(&kit))return SS_BAD;
    gns_cut(ti);engine_block(&trk[ti]);
    return gh_set_kit(&trk[ti],&kit)?SS_OK:SS_BAD;
}

/* Stable GJ2 project global order, shared by GLO pages 4..7. */
static const uint8_t gns_global_ids[GJ_GLOBALS]={
    G_TUNE,G_DJF,G_CLIP,G_WIDTH,
    G_DTIME,G_DFDBK,G_DCOLOR,G_DMIX,
    G_RSIZE,G_RDAMP,G_RTYPE,G_RWIDE,
    G_CRATE,G_CDEPTH,G_CSTER,G_DPING
};
static int gns_global_valid(const gj_project *p){
    if(!gj_global_valid(p))return 0;
    if(p->has_globals)for(unsigned i=0;i<GJ_GLOBALS;i++){
        const param_desc_t *d=&GP[gns_global_ids[i]];
        if(p->global[i]<d->min||p->global[i]>d->max)return 0;
    }
    return 1;
}
static void gns_global_capture(gj_project *p){
    p->has_globals=1;p->output=gr_output;
    for(unsigned i=0;i<GJ_GLOBALS;i++)p->global[i]=song.g[gns_global_ids[i]];
}
static void gns_global_apply(const gj_project *p){
    gr_output=p->has_globals?p->output:GR_OUT_INTERNAL;
    for(unsigned i=0;i<GJ_GLOBALS;i++){
        unsigned id=gns_global_ids[i];song.g[id]=p->has_globals?p->global[i]:GP[id].def;
    }
}
