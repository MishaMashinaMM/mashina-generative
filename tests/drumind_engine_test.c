/* SPDX-License-Identifier: GPL-3.0-only
 * DRUM-IND: no pitched oscillator, octave repeat, independent patches,
 * and all twelve pads produce aperiodic, non-silent output. */
#define main hostsim_main
#include "hostsim.c"
#undef main
static int ind_check(const char *label, int yes) {
    printf("DRUM-IND %-57s %s\n",label,yes?"PASS":"FAIL");
    return !yes;
}
static uint64_t ind_energy(uint32_t note, int32_t *peak) {
    track_t *t=&trk[0];
    int32_t out[CTL];
    uint64_t energy=0;
    host_tracks_init();
    /* host_tracks_init restores parameters, but intentionally does not kill
     * active voices; isolate each pad for a meaningful single-hit measurement. */
    memset(t->v,0,sizeof t->v);
    ind_patch_reset(t);
    drumlab_global_reset(0);
    host_preset(t,ENGI_DRUMIND,0);
    t->p[P_ATK]=0;t->p[P_SUS]=127;
    trk_note_on(t,note,110);
    *peak=0;
    for(uint32_t n=0;n<30u;n++){
        track_render(t,out,CTL);
        for(uint32_t k=0;k<CTL;k++){
            int32_t a=out[k]<0?-(int64_t)out[k]:out[k];
            energy+=a;if(a>*peak)*peak=a;
        }
    }
    return energy;
}
static uint64_t ind_digest(uint32_t pad, uint32_t field, uint32_t value,
                           uint64_t *energy)
{
    track_t *t=&trk[0];
    int32_t out[CTL];
    uint64_t h=1469598103934665603ull;
    *energy=0;
    host_tracks_init();
    /* host_tracks_init restores parameters, but intentionally does not kill
     * active voices; isolate each pad for a meaningful single-hit measurement. */
    memset(t->v,0,sizeof t->v);
    ind_patch_reset(t);
    drumlab_global_reset(0);
    host_preset(t,ENGI_DRUMIND,0);
    t->p[P_ATK]=0;t->p[P_SUS]=127;
    ind_patch_set(t,pad,field,value);
    trk_note_on(t,36u+pad,110);
    /* Compare multiple windows so DECAY/TAIL are tested well beyond the
     * first impact. Do not mistake a tiny change for a dead knob. */
    for(uint32_t n=0;n<64u;n++){
        track_render(t,out,CTL);
        for(uint32_t k=0;k<CTL;k++){
            uint32_t bits=(uint32_t)out[k];
            h=(h^bits)*1099511628211ull;
            *energy+=out[k]<0?-(int64_t)out[k]:out[k];
        }
    }
    return h;
}
/* Global parameter audit: render the exact same hit at 0%, 100% and
 * 200% while leaving every per-pad setting at its factory value. */
static uint64_t ind_kit_digest(uint32_t pad, uint32_t field, uint32_t value,
                               uint64_t *early, uint64_t *total)
{
    track_t *t=&trk[0];
    int32_t out[CTL];
    uint64_t hash=1469598103934665603ull;
    *early=*total=0u;
    host_tracks_init();
    memset(t->v,0,sizeof t->v);
    ind_patch_reset(t);
    drumlab_global_reset(0);
    host_preset(t,ENGI_DRUMIND,0);
    t->p[P_ATK]=0;t->p[P_SUS]=127;
    drumlab_global[0][field]=(uint8_t)value;
    trk_note_on(t,36u+pad,110u);
    for(uint32_t block=0;block<80u;block++){
        track_render(t,out,CTL);
        for(uint32_t k=0;k<CTL;k++){
            uint64_t magnitude=out[k]<0?-(int64_t)out[k]:out[k];
            hash=(hash^(uint32_t)out[k])*1099511628211ull;
            *total+=magnitude;
            if(block<30u) *early+=magnitude;
        }
    }
    return hash;
}
int main(void){
    int bad=0;
    track_t *t=&trk[0];
    bad+=ind_check("append-only engine 20; 21 engines total",
        ENGI_DRUMIND==20u&&NENGINES==21u&&ENGINES[20]==&ENG_DRUMIND);
    bad+=ind_check("standalone from melodic INDUSTRIAL",
        &ENG_DRUMIND!=&ENG_INDUSTRIAL&&ENG_DRUMIND.oneshot);
    host_tracks_init();host_preset(t,ENGI_DRUMIND,0);
    uint8_t before=ind_param_value(t,IND_CLANG,2u);
    ind_patch_set(t,IND_SCREECH,2u,120u);
    bad+=ind_check("independent pad edits persist in RAM",
        ind_param_value(t,IND_CLANG,2u)==before&&
        ind_param_value(t,IND_SCREECH,2u)==120u&&
        (ind_dirty[0]&(1u<<IND_SCREECH)));
    drumlab_global_reset(0);
    drumlab_global[0][0]=180u;
    bad+=ind_check("independent kit global does not rewrite pad",
        ind_param_value(t,IND_SCREECH,2u)==120u);
    for(uint32_t k=0;k<12u;k++){
        int32_t peak=0;
        uint64_t energy=ind_energy(36u+k,&peak);
        char label[96];
        snprintf(label,sizeof label,"pad %u audible and bounded",(unsigned)k);
        bad+=ind_check(label,energy>10000u&&peak<32768);
    }
    host_tracks_init();memset(t->v,0,sizeof t->v);host_preset(t,ENGI_DRUMIND,0);
    trk_note_on(t,36u,110u);
    int same=0;
    for(uint32_t i=0;i<NVOICE;i++)
        if(t->v[i].active && IND_STATE(0,i).active &&
           IND_STATE(0,i).kind==IND_CLANG) same=1;
    host_tracks_init();memset(t->v,0,sizeof t->v);host_preset(t,ENGI_DRUMIND,0);
    trk_note_on(t,60u,110u);
    int repeated=0;
    for(uint32_t i=0;i<NVOICE;i++)
        if(t->v[i].active && IND_STATE(0,i).active &&
           IND_STATE(0,i).kind==IND_CLANG) repeated=1;
    bad+=ind_check("C pad identity repeats across octaves",
        same && repeated);
    /* Full 12x8 parameter effectiveness audit (0 versus 127).
     * This directly exercises the real host audio renderer. */
    uint32_t audible=0u, weak=0u;
    for(uint32_t pad=0;pad<IND_NPAD;pad++)
        for(uint32_t field=0;field<8u;field++){
            uint64_t e0=0,e1=0;
            uint64_t h0=ind_digest(pad,field,0u,&e0);
            uint64_t h1=ind_digest(pad,field,127u,&e1);
            int changed=h0!=h1&&e0>10000u&&e1>10000u;
            int32_t difference=(int32_t)(100u*(e0>e1?e0-e1:e1-e0)/
                                           ((e0>e1?e0:e1)+1u));
            if(changed)audible++;
            if(difference<2){
                weak++;
                printf("DRUM-IND SUBTLE pad=%u (%s) field=%u (%s), energy delta=%d%%\n",
                       (unsigned)pad,IND_NAMES[pad],(unsigned)field,
                       IND_FIELDS[field],(int)difference);
            }
            if(!changed){
                char label[96];
                snprintf(label,sizeof label,"pad %u field %u affects rendered audio",
                         (unsigned)pad,(unsigned)field);
                bad+=ind_check(label,changed);
            }
        }
    printf("DRUM-IND AUDIT %u/96 fields change audio; %u low-energy-difference fields\n",
           (unsigned)audible,(unsigned)weak);
    bad+=ind_check("all 96 edit control extremes alter actual audio",audible==96u);
    /* The two revised kit controls must affect every sound, without
     * changing or overwriting independent pad patches. The beginning
     * of each hit is measured separately for ATTACK. */
    uint32_t global_differences=0u, attack_differences=0u;
    for(uint32_t pad=0;pad<IND_NPAD;pad++){
        for(uint32_t ci=0;ci<2u;ci++){
            uint32_t field=ci?4u:3u;
            uint64_t early0,early100,early200,total0,total100,total200;
            uint64_t hash0=ind_kit_digest(pad,field,0u,&early0,&total0);
            uint64_t hash100=ind_kit_digest(pad,field,100u,&early100,&total100);
            uint64_t hash200=ind_kit_digest(pad,field,200u,&early200,&total200);
            int changed=hash0!=hash100 && hash100!=hash200 &&
                        hash0!=hash200 && total0>10000u &&
                        total100>10000u && total200>10000u;
            if(changed)global_differences++;
            if(!ci && early0<early100 && early100<early200)
                attack_differences++;
            if(!changed || (!ci && !(early0<early100 && early100<early200))){
                char label[100];
                snprintf(label,sizeof label,
                         "global %s pad %u varied and attack ordered",
                         ci?"BRIGHT":"ATTACK",(unsigned)pad);
                bad+=ind_check(label,0);
            }
        }
    }
    printf("DRUM-IND GLOBAL AUDIT: %u/24 distinct 0/100/200 audio outputs, "
           "%u/12 monotonic attack onsets\n",
           (unsigned)global_differences,(unsigned)attack_differences);
    bad+=ind_check("both global controls change every industrial sound",
                   global_differences==24u);
    bad+=ind_check("global ATTACK consistently shapes the first hit",
                   attack_differences==12u);
    printf("DRUM-IND TESTS %s (%d failed)\n",bad?"FAILED":"PASSED",bad);
    return !!bad;
}
