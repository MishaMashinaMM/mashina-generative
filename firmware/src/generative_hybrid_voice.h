/* SPDX-License-Identifier: GPL-3.0-only
 * Experimental hybrid voice adapter included after the inherited AC DSP.
 * Compiled only for opt-in host probes. All hits use inherited voice slots,
 * weighted admission, release/choke, track mixer and FX. Classic state is
 * separately bounded and owned by the corresponding live voice+age.
 * No second audio bus. Only note-on (serialized with render) allocates.
 */
#include "../../generative/drum.h"
#define GH_SLOTS 12u
typedef struct {
    ud_classic_state_t state;
    uint32_t age;
    uint8_t track,slot,used,model,live,level,pan;
} gh_slot;
static gh_slot gh_pool[GH_SLOTS] __attribute__((section(".pool")));
static gd_kit gh_kit[NPART];
static uint8_t gh_ready[NPART];
static unsigned gh_denied;
static int32_t gh_ac_pan(const track_t *t,const voice_t *v){
    unsigned ti=(unsigned)(t-trk),pad=gd_index(v->note);
    return ti<NPART&&pad<GD_PADS&&gh_ready[ti]?(int32_t)gh_kit[ti].pad[pad].pan-64:0;
}
static int gh_owner(const gh_slot *s){
    if(!s->used||s->track>=NPART||s->slot>=NVOICE)return 0;
    const track_t *t=&trk[s->track];const voice_t *v=&t->v[s->slot];
    return t->engine==ENGI_DRUMAC&&v->active&&v->age==s->age;
}
static gh_slot *gh_find(track_t *t,voice_t *v){
    unsigned id=(unsigned)v->s[0];
    if(!id||id>GH_SLOTS)return 0;
    gh_slot *s=&gh_pool[id-1];
    return s->used&&s->track==(unsigned)(t-trk)&&s->slot==(unsigned)(v-t->v)&&s->age==v->age?s:0;
}
static void gh_configure_ac(track_t *t,const gd_kit *k){
    for(unsigned i=0;i<GD_PADS;i++){
        const gd_pad *p=&k->pad[i];if(p->model!=GD_AC)continue;
        unsigned a=p->kind;
        ac_patch_set(t,a,0,p->edit[0]);ac_patch_set(t,a,1,127-p->edit[1]);
        ac_patch_set(t,a,2,p->edit[4]);ac_patch_set(t,a,3,p->edit[5]);
        ac_patch_set(t,a,5,p->edit[3]);
    }
}
/* Kit changes are intentionally silent-only; wire format and UI pending. */
static int gh_set_kit(track_t *t,const gd_kit *k){
    unsigned ti=(unsigned)(t-trk);
    if(ti>=NPART||!gd_valid(k))return 0;
    for(unsigned i=0;i<NVOICE;i++)if(t->v[i].active)return 0;
    gh_kit[ti]=*k;gh_ready[ti]=1;gh_configure_ac(t,k);return 1;
}
static void gh_end(voice_t *v){
    v->active=v->gate=v->stage=0;v->env=v->env_out=0;
}
static void gh_note_on(track_t *t,voice_t *v){
    unsigned ti=(unsigned)(t-trk),vi=(unsigned)(v-t->v),pad=gd_index(v->note),i;
    v->s[0]=0;
    if(ti>=NPART||vi>=NVOICE||pad>=GD_PADS){gh_end(v);return;}
    if(!gh_ready[ti]){
        gd_acoustic(&gh_kit[ti]);gh_ready[ti]=1;gh_configure_ac(t,&gh_kit[ti]);
    }
    const gd_pad *p=&gh_kit[ti].pad[pad];
    if(p->model==GD_AC){
        uint8_t note=v->note;v->note=AC_NOTES[p->kind];ac_note_on(t,v);v->note=note;
        return;
    }
    /* Existing age has changed before this callback. Reuse its previous
     * classic slot first, otherwise any stale/free owner. Never overwrite
     * a different live voice, even when the classic pool is exhausted. */
    unsigned choice=GH_SLOTS;
    for(i=0;i<GH_SLOTS;i++){
        gh_slot *s=&gh_pool[i];
        if(s->used&&s->track==ti&&s->slot==vi){choice=i;break;}
        if(choice==GH_SLOTS&&!gh_owner(s))choice=i;
    }
    if(choice==GH_SLOTS){gh_denied++;gh_end(v);return;}
    gh_slot *s=&gh_pool[choice];memset(s,0,sizeof *s);
    s->track=(uint8_t)ti;s->slot=(uint8_t)vi;s->age=v->age;
    s->model=p->model;s->used=s->live=1;s->level=p->level;s->pan=p->pan;
    uint32_t seed=0x93ac712du^v->age^((uint32_t)v->note<<16);
    /* Velocity applied once by the inherited voice amplitude ramp. */
    if(s->model==GD_808)ud_classic_start8(&s->state,p->kind,127,seed,p->edit,0);
    else ud_classic_start9(&s->state,p->kind,127,seed,p->edit,0);
    v->s[0]=(int32_t)(choice+1u);
}
static int32_t gh_amp(track_t *t,voice_t *v,int32_t adsr){
    if(!v->active)return 0;
    if(!v->s[0])return ac_amp(t,v,adsr);
    gh_slot *s=gh_find(t,v);
    if(!s||!s->live){gh_end(v);return 0;}
    if(v->stage==4u)return adsr;
    v->env=1<<24;return 32767;
}
static void gh_render(track_t *t,voice_t *v,int32_t *out,uint32_t n,const vmod_t *m){
    if(!v->active)return;
    if(!v->s[0]){
        unsigned pad=gd_index(v->note),ti=(unsigned)(t-trk);
        if(pad>=GD_PADS||ti>=NPART)return;
        vmod_t a=*m;unsigned level=gh_kit[ti].pad[pad].level;
        a.amp0=a.amp0*(int32_t)level/127;a.amp1=a.amp1*(int32_t)level/127;
        ac_render(t,v,out,n,&a);return;
    }
    gh_slot *s=gh_find(t,v);
    if(!s||!s->live||!n||n>GD_BLOCK)return;
    int32_t mono[GD_BLOCK];
    s->live=(uint8_t)(s->model==GD_808?ud_classic_render8(&s->state,mono,n):ud_classic_render9(&s->state,mono,n));
    for(unsigned i=0;i<n;i++){
        int32_t raw=clamp(mono[i],-32768,32767)*(int32_t)s->level/127;
        int32_t x=voice_amp(raw,m,i);
        out[i]+=x;
        /* The existing side buffer belongs to the rendering core; initialize
         * it only on first demand when the inherited lane pans were zero. */
        if(s->pan!=64){
            if(!(dx_xon&1u)){
                for(unsigned j=0;j<n;j++)dx_sl[j]=dx_sr[j]=0;
                dx_xon|=1u;
            }
            int32_t pan=(int32_t)s->pan-64;
            if(pan>0)dx_sl[i]+=(x>>6)*pan;
            else dx_sr[i]+=(x>>6)*-pan;
        }
    }
}
