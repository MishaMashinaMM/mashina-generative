/* SPDX-License-Identifier: GPL-3.0-only
 * Generation profile v1. Explicit little-endian portable serialization.
 * A profile is editable rules, not playback data. No runtime evolution.
 * The generator rules version is stored independently of the wire version.
 */
#ifndef GENERATIVE_PROFILE_H
#define GENERATIVE_PROFILE_H
#include "pattern.h"
#define GF_BYTES 116u
typedef struct {
    char name[GP_NAME+1];
    gg_global global;
    gg_part part[GG_TRACKS];
    uint32_t variant[GG_TRACKS];
    uint16_t bpm;
    uint8_t locks;
} gf_profile;
static void gf_w32(uint8_t *b,uint32_t v){unsigned i;for(i=0;i<4;i++)b[i]=(uint8_t)(v>>(8u*i));}
static uint32_t gf_r32(const uint8_t *b){unsigned i;uint32_t v=0;for(i=0;i<4;i++)v|=(uint32_t)b[i]<<(8u*i);return v;}
static int gf_valid(const gf_profile *p){
    unsigned t;
    if(!p||!gp_name_ok(p->name)||!gg_global_ok(&p->global)||p->bpm<20||p->bpm>300||(p->locks&240u))return 0;
    for(t=0;t<GG_TRACKS;t++)if(!gg_part_ok(&p->part[t]))return 0;
    return 1;
}
static int gf_encode(const gf_profile *p,uint8_t *out,size_t cap){
    unsigned t;const gg_global *g;
    if(!out||!gf_valid(p))return GG_INVALID;
    if(cap<GF_BYTES)return GG_FULL;
    g=&p->global;memset(out,0,GF_BYTES);
    out[0]='G';out[1]='F';out[2]=1;out[3]=GG_VERSION;
    memcpy(out+4,p->name,gp_strlen(p->name));gf_w32(out+20,g->seed);
    out[24]=g->root;out[25]=g->scale;out[26]=g->bars;out[27]=g->beats;out[28]=g->unit;
    out[29]=g->harmony;out[30]=g->changes;out[31]=g->tension;out[32]=g->experiment;out[33]=g->swing;
    gp_w16(out+34,p->bpm);out[36]=p->locks;
    for(t=0;t<GG_TRACKS;t++){
        const gg_part *v=&p->part[t];uint8_t *b=out+40+19u*t;
        b[0]=v->role;b[1]=v->low;b[2]=v->high;b[3]=v->density;b[4]=v->playfulness;b[5]=v->gate;
        b[6]=v->velocity;b[7]=v->dynamics;b[8]=v->repetition;b[9]=v->complexity;b[10]=v->movement;
        b[11]=v->humanize;b[12]=v->interaction;gf_w32(b+13,p->variant[t]);
    }
    return GG_OK;
}
static int gf_decode(gf_profile *out,const uint8_t *in,size_t len){
    gf_profile p={0};unsigned t,ended=0;
    if(!out||!in||len!=GF_BYTES||in[0]!='G'||in[1]!='F'||in[2]!=1||in[3]!=GG_VERSION||
        in[37]||in[38]||in[39])return GG_INVALID;
    for(t=0;t<GP_NAME;t++){
        unsigned c=in[4+t];if(!c)ended=1;else if(ended||c<32||c>126)return GG_INVALID;
        p.name[t]=(char)c;
    }
    p.global=(gg_global){gf_r32(in+20),in[24],in[25],in[26],in[27],in[28],in[29],in[30],in[31],in[32],in[33]};
    p.bpm=(uint16_t)gp_r16(in+34);p.locks=in[36];
    for(t=0;t<GG_TRACKS;t++){
        const uint8_t *b=in+40+19u*t;if(b[17]||b[18])return GG_INVALID;
        p.part[t]=(gg_part){b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],b[8],b[9],b[10],b[11],b[12]};
        p.variant[t]=gf_r32(b+13);
    }
    if(!gf_valid(&p))return GG_INVALID;
    *out=p;return GG_OK;
}
/* Regenerate unlocked selected parts against the provided common harmony.
 * Never alter the locked/unselected notes or profile. Caller explicitly
 * changes variant/seed before invoking. All capacities preflighted before
 * any write. Buffers are caller-owned and must not alias.
 * This is not harmonic inference from manually edited or imported tracks. */
static int gf_generate(const gf_profile *p,const gg_harmony *h,unsigned select,gg_buffer tracks[GG_TRACKS]){
    unsigned t,mask;
    if(!gf_valid(p)||!tracks||(select&~15u)||!gg_harmony_ok(&p->global,h))return GG_INVALID;
    mask=select&~p->locks;
    for(t=0;t<GG_TRACKS;t++)if(mask&(1u<<t)){
        gg_buffer *b=&tracks[t];size_t n;
        if(!b->notes&&b->capacity)return GG_INVALID;
        n=gg_run(&p->global,h,&p->part[t],t,p->variant[t],NULL);
        if(n>b->capacity)return GG_FULL;
    }
    for(t=0;t<GG_TRACKS;t++)if(mask&(1u<<t)){
        int rc=gg_generate_track_variant(&p->global,h,&p->part[t],t,p->variant[t],&tracks[t]);
        if(rc)return rc; /* preflight guarantees success for stable inputs */
    }
    return GG_OK;
}
#endif
