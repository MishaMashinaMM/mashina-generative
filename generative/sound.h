/* SPDX-License-Identifier: GPL-3.0-only
 * Portable independent sound snapshots and four-track projects.
 * Protocol engine IDs differ from inherited DSP IDs. Parameter schema 1
 * follows pinned MASHINA parameter order; exact native range validation
 * is required before applying. No native state is mutated here.
 */
#ifndef GENERATIVE_SOUND_H
#define GENERATIVE_SOUND_H
#include "database.h"
#include "drum.h"
enum { GJ_ANALOG,GJ_FM6,GJ_LOFI,GJ_DRUM };
#define GJ_PARAM_MAX 128u
#define GJ_FM_BYTES 155u
#define GJ_KIT_BYTES (GD_PADS*(4u+UD_CLASSIC_COUNT))
#define GJ_SOUND_HEAD 24u
#define GJ_SOUND_MAX (GJ_SOUND_HEAD+2u*GJ_PARAM_MAX+GJ_KIT_BYTES)
#define GJ_HEAD 28u
#define GJ_TRACK_HEAD 8u
#define GJ_GLOBALS 16u
#define GJ_GLOBAL_BYTES (2u*GJ_GLOBALS+2u)
#define GJ_MAX (GJ_HEAD+4u*(GJ_TRACK_HEAD+GJ_SOUND_MAX)+GJ_GLOBAL_BYTES)
typedef struct {
    char name[17];uint8_t engine,count;
    int16_t param[GJ_PARAM_MAX];
    uint8_t fm[GJ_FM_BYTES];gd_kit kit;
} gj_sound;
typedef struct {uint8_t channel,level,pan,mute;int8_t transpose;gj_sound sound;} gj_track;
typedef struct {char name[17];uint16_t pattern,song,profile;gj_track track[4];uint8_t has_globals,output;int16_t global[GJ_GLOBALS];} gj_project;
static int gj_name(char out[17],const uint8_t *b){
    unsigned end=0;for(unsigned i=0;i<16;i++){unsigned c=b[i];if(!c)end=1;else if(end||c<32||c>126)return SS_BAD;out[i]=(char)c;}
    out[16]=0;return out[0]?SS_OK:SS_BAD;
}
static unsigned gj_aux(unsigned e){return e==GJ_FM6?GJ_FM_BYTES:e==GJ_DRUM?GJ_KIT_BYTES:0u;}
static size_t gj_size(const gj_sound *s){return GJ_SOUND_HEAD+2u*s->count+gj_aux(s->engine);}
static int gj_sound_valid(const gj_sound *s){
    if(!s||!gp_name_ok(s->name)||s->engine>GJ_DRUM||!s->count||s->count>GJ_PARAM_MAX)return 0;
    for(unsigned i=0;i<s->count;i++)if(s->param[i]<-128||s->param[i]>255)return 0;
    if(s->engine==GJ_DRUM&&!gd_valid(&s->kit))return 0;
    if(s->engine==GJ_FM6)for(unsigned i=0;i<GJ_FM_BYTES;i++)if(s->fm[i]>127)return 0;
    return 1;
}
static int gj_sound_encode(const gj_sound *s,uint8_t *b,size_t cap,size_t *len){
    if(!b||!len||!gj_sound_valid(s))return SS_BAD;
    size_t n=gj_size(s);if(n>cap)return SS_FULL;
    memset(b,0,n);b[0]='G';b[1]='T';b[2]=1;b[3]=s->engine;
    memcpy(b+4,s->name,gp_strlen(s->name));b[20]=s->count;b[21]=1;ss_p16(b+22,(uint16_t)gj_aux(s->engine));
    for(unsigned i=0;i<s->count;i++)ss_p16(b+24+2u*i,(uint16_t)s->param[i]);
    uint8_t *a=b+24+2u*s->count;
    if(s->engine==GJ_FM6)memcpy(a,s->fm,GJ_FM_BYTES);
    if(s->engine==GJ_DRUM)for(unsigned i=0;i<GD_PADS;i++){
        const gd_pad *p=&s->kit.pad[i];*a++=p->model;*a++=p->kind;*a++=p->level;*a++=p->pan;memcpy(a,p->edit,UD_CLASSIC_COUNT);a+=UD_CLASSIC_COUNT;
    }
    *len=n;return SS_OK;
}
static int gj_sound_decode(gj_sound *out,const uint8_t *b,size_t n){
    gj_sound s={0};
    if(!out||!b||n<24||b[0]!='G'||b[1]!='T'||b[2]!=1||b[3]>GJ_DRUM||b[21]!=1)return SS_BAD;
    s.engine=b[3];s.count=b[20];
    if(!s.count||s.count>GJ_PARAM_MAX||ss_u16(b+22)!=gj_aux(s.engine)||n!=gj_size(&s)||gj_name(s.name,b+4))return SS_BAD;
    for(unsigned i=0;i<s.count;i++)s.param[i]=(int16_t)ss_u16(b+24+2u*i);
    const uint8_t *a=b+24+2u*s.count;
    if(s.engine==GJ_FM6)memcpy(s.fm,a,GJ_FM_BYTES);
    if(s.engine==GJ_DRUM)for(unsigned i=0;i<GD_PADS;i++){
        gd_pad *p=&s.kit.pad[i];p->model=*a++;p->kind=*a++;p->level=*a++;p->pan=*a++;memcpy(p->edit,a,UD_CLASSIC_COUNT);a+=UD_CLASSIC_COUNT;
    }
    if(!gj_sound_valid(&s))return SS_BAD;
    *out=s;return SS_OK;
}
static int gj_track_valid(const gj_track *v){
    return v->channel>=1&&v->channel<=16&&v->level<=127&&v->pan<=127&&v->mute<=1&&v->transpose>=-36&&v->transpose<=36&&gj_sound_valid(&v->sound);
}
static int gj_global_valid(const gj_project *p){
    if(p->has_globals>1||p->output>2)return 0;
    if(p->has_globals)for(unsigned i=0;i<GJ_GLOBALS;i++)if(p->global[i]<-128||p->global[i]>255)return 0;
    return 1;
}
static int gj_encode(const gj_project *p,uint8_t *b,size_t cap,size_t *len){
    if(!p||!b||!len||!gp_name_ok(p->name)||!gj_global_valid(p))return SS_BAD;
    size_t n=GJ_HEAD+(p->has_globals?GJ_GLOBAL_BYTES:0u);
    for(unsigned t=0;t<4;t++){if(!gj_track_valid(&p->track[t]))return SS_BAD;n+=8+gj_size(&p->track[t].sound);}
    if(n>cap)return SS_FULL;
    memset(b,0,n);b[0]='G';b[1]='J';b[2]=p->has_globals?2:1;memcpy(b+4,p->name,gp_strlen(p->name));
    ss_p16(b+20,p->pattern);ss_p16(b+22,p->song);ss_p16(b+24,p->profile);
    size_t at=GJ_HEAD;
    for(unsigned t=0;t<4;t++){
        const gj_track *v=&p->track[t];size_t bytes;
        b[at]=v->channel;b[at+1]=v->level;b[at+2]=v->pan;b[at+3]=v->mute;b[at+4]=(uint8_t)v->transpose;
        int rc=gj_sound_encode(&v->sound,b+at+8,cap-at-8,&bytes);if(rc)return rc;
        ss_p16(b+at+6,(uint16_t)bytes);at+=8+bytes;
    }
    if(p->has_globals){
        b[at]=p->output;b[at+1]=0;
        for(unsigned i=0;i<GJ_GLOBALS;i++)ss_p16(b+at+2u+2u*i,(uint16_t)p->global[i]);
    }
    *len=n;return SS_OK;
}
static int gj_decode(gj_project *out,const uint8_t *b,size_t n){
    char name[17];gj_track tmp;
    if(!out||!b||n<GJ_HEAD||n>GJ_MAX||b[0]!='G'||b[1]!='J'||(b[2]!=1&&b[2]!=2)||b[3]||b[26]||b[27]||gj_name(name,b+4))return SS_BAD;
    /* First pass validates without touching the destination; the second
     * decodes the already checked stable bytes. Keep stack below 1.5 KiB. */
    unsigned globals=b[2]==2;int16_t values[GJ_GLOBALS]={0};uint8_t output=0;
    for(unsigned pass=0;pass<2;pass++){
        size_t at=GJ_HEAD;
        for(unsigned t=0;t<4;t++){
            if(n-at<8||b[at+5])return SS_BAD;
            gj_track *v=pass?&out->track[t]:&tmp;
            size_t bytes=ss_u16(b+at+6);if(bytes>n-at-8)return SS_BAD;
            v->channel=b[at];v->level=b[at+1];v->pan=b[at+2];v->mute=b[at+3];v->transpose=(int8_t)b[at+4];
            if(gj_sound_decode(&v->sound,b+at+8,bytes)||!gj_track_valid(v))return SS_BAD;
            at+=8+bytes;
        }
        if(globals){
            if(n-at!=GJ_GLOBAL_BYTES||b[at]>2||b[at+1])return SS_BAD;
            output=b[at];
            for(unsigned i=0;i<GJ_GLOBALS;i++){
                int16_t v=(int16_t)ss_u16(b+at+2u+2u*i);if(v< -128||v>255)return SS_BAD;values[i]=v;
            }
            at+=GJ_GLOBAL_BYTES;
        }
        if(at!=n)return SS_BAD;
    }
    memcpy(out->name,name,sizeof name);
    out->pattern=ss_u16(b+20);out->song=ss_u16(b+22);out->profile=ss_u16(b+24);
    out->has_globals=(uint8_t)globals;out->output=output;memcpy(out->global,values,sizeof values);
    return SS_OK;
}
static int gj_refs(ss_store *s,const gj_project *p){
    so_rec r;int rc;
    if(p->pattern&&(rc=so_find(s,GB_PATTERN,p->pattern,&r)))return rc;
    if(p->song&&(rc=so_find(s,GB_SONG,p->song,&r)))return rc;
    if(p->profile&&(rc=so_find(s,GB_PROFILE,p->profile,&r)))return rc;
    return SS_OK;
}
static int gj_save(ss_store *s,uint16_t id,const gj_project *p,uint8_t *buf,size_t cap){
    size_t n;int rc;if(!gb_ready(s)||!id)return SS_BAD;
    if((rc=gj_encode(p,buf,cap,&n))||(rc=gj_refs(s,p)))return rc;
    return so_put(s,GB_PROJECT,id,buf,(uint32_t)n);
}
static int gj_load(ss_store *s,uint16_t id,gj_project *p,uint8_t *buf,size_t cap){
    so_rec r;int rc;
    if(!gb_ready(s)||!p||!buf)return SS_BAD;
    if((rc=so_find(s,GB_PROJECT,id,&r)))return rc;
    if(r.len>cap||r.len>GJ_MAX)return SS_FULL;
    if((rc=ss_read(s,r.off+SO_HEAD,buf,r.len)))return rc;
    if(r.len<GJ_HEAD||buf[0]!='G'||buf[1]!='J'||(buf[2]!=1&&buf[2]!=2))return SS_BAD;
    const uint8_t types[3]={GB_PATTERN,GB_SONG,GB_PROFILE};
    for(unsigned i=0;i<3;i++){uint16_t ref=ss_u16(buf+20+2u*i);so_rec q;
        if(ref&&(rc=so_find(s,types[i],ref,&q)))return rc;
    }
    return gj_decode(p,buf,r.len);
}
static int gj_save_sound(ss_store *s,uint16_t id,const gj_sound *sound,uint8_t *buf,size_t cap){
    size_t n;int rc;if(!gb_ready(s)||!id)return SS_BAD;
    if((rc=gj_sound_encode(sound,buf,cap,&n)))return rc;
    return so_put(s,GB_SOUND,id,buf,(uint32_t)n);
}
static int gj_load_sound(ss_store *s,uint16_t id,gj_sound *sound,uint8_t *buf,size_t cap){
    so_rec r;int rc;if(!gb_ready(s)||!sound||!buf)return SS_BAD;
    if((rc=so_find(s,GB_SOUND,id,&r)))return rc;
    if(r.len>cap||r.len>GJ_SOUND_MAX)return SS_FULL;
    if((rc=ss_read(s,r.off+SO_HEAD,buf,r.len)))return rc;
    return gj_sound_decode(sound,buf,r.len);
}
#endif
