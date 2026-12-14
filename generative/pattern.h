/* SPDX-License-Identifier: GPL-3.0-only
 * Versioned static four-track pattern payload. The store owns object IDs,
 * CRC, atomic writes and deletion; this codec only handles portable data.
 * Header 36 bytes: magic/version/meter/bars, BPM, 16-byte name, four track
 * counts, per-track encoding bitmap. Each track is independently encoded.
 */
#ifndef GENERATIVE_PATTERN_H
#define GENERATIVE_PATTERN_H
#include "compose.h"
#if !defined(MASHINA_GENERATIVE_TARGET) || !MASHINA_GENERATIVE_TARGET
#include <string.h>
#endif
static size_t gp_strlen(const char *s){size_t n=0;while(s[n])n++;return n;}
#define GP_HEADER 36u
#define GP_NAME 16u
typedef struct {
    char name[GP_NAME+1];
    uint16_t bpm;
    uint8_t bars,beats,unit;
    gg_buffer tracks[GG_TRACKS];
} gp_pattern;
static void gp_w16(uint8_t *b,unsigned v){b[0]=(uint8_t)v;b[1]=(uint8_t)(v>>8);}
static unsigned gp_r16(const uint8_t *b){return (unsigned)b[0]|((unsigned)b[1]<<8);}
static unsigned gp_vsize(unsigned v){return v<128?1u:v<16384?2u:3u;}
static unsigned gp_vput(uint8_t *b,unsigned v){
    unsigned n=0;while(v>=128){b[n++]=(uint8_t)((v&127u)|128u);v>>=7;}
    b[n++]=(uint8_t)v;return n;
}
static int gp_vget(const uint8_t *in,size_t end,size_t *at,unsigned *v){
    unsigned i,x=0;
    for(i=0;i<3;i++){
        unsigned b;if(*at>=end)return GG_INVALID;b=in[(*at)++];
        x|=(b&127u)<<(7u*i);
        if(!(b&128u)){if(x>65535u||(i&&!b))return GG_INVALID;*v=x;return GG_OK;}
    }
    return GG_INVALID;
}
static unsigned gp_length(unsigned bars,unsigned beats,unsigned unit){
    uint32_t n;
    if(!bars||bars>GG_BARS||!beats||beats>12||(unit!=4&&unit!=8))return 0;
    n=(uint32_t)bars*beats*GG_PPQN*4u/unit;
    return n<=65535u?(unsigned)n:0;
}
static int gp_note_ok(gg_note n,unsigned length,unsigned prev){
    return n.start>=prev&&n.start<length&&n.dur&&n.dur<=length-n.start&&n.pitch<128&&n.vel&&n.vel<128;
}
static int gp_name_ok(const char *s){
    unsigned i;for(i=0;i<GP_NAME&&s[i];i++)if((uint8_t)s[i]<32||(uint8_t)s[i]>126)return 0;
    return i>0&&!s[i];
}
static int gp_plan(const gp_pattern *p,size_t *total,unsigned *modes){
    unsigned t,length;
    if(!p||!total||!modes||!gp_name_ok(p->name)||p->bpm<20||p->bpm>300||
        !(length=gp_length(p->bars,p->beats,p->unit)))return GG_INVALID;
    *total=GP_HEADER;*modes=0;
    for(t=0;t<GG_TRACKS;t++){
        const gg_buffer *b=&p->tracks[t];size_t i,delta=0,fixed;unsigned prev=0;
        if(b->count>65535u||b->count>b->capacity||(!b->notes&&b->count))return GG_INVALID;
        fixed=6u*b->count;
        for(i=0;i<b->count;i++){
            gg_note n=b->notes[i];if(!gp_note_ok(n,length,prev))return GG_INVALID;
            delta+=gp_vsize(n.start-prev)+gp_vsize(n.dur)+2u;prev=n.start;
        }
        if(delta<fixed){*modes|=1u<<t;*total+=delta;}else *total+=fixed;
    }
    return GG_OK;
}
/* No writes on invalid input or insufficient capacity. */
static int gp_encode(const gp_pattern *p,uint8_t *out,size_t cap,size_t *len){
    size_t n,at;unsigned modes,t;int rc=gp_plan(p,&n,&modes);
    if(rc)return rc;
    if(!out||!len)return GG_INVALID;
    if(cap<n)return GG_FULL;
    memset(out,0,GP_HEADER);
    out[0]='G';out[1]='P';out[2]=1;out[3]=p->bars;out[4]=p->beats;out[5]=p->unit;
    gp_w16(out+6,p->bpm);memcpy(out+8,p->name,gp_strlen(p->name));out[32]=(uint8_t)modes;
    at=GP_HEADER;
    for(t=0;t<GG_TRACKS;t++){
        const gg_buffer *b=&p->tracks[t];size_t i;unsigned prev=0;
        gp_w16(out+24+2u*t,(unsigned)b->count);
        for(i=0;i<b->count;i++){
            gg_note v=b->notes[i];
            if(modes&(1u<<t)){at+=gp_vput(out+at,v.start-prev);at+=gp_vput(out+at,v.dur);}
            else{gp_w16(out+at,v.start);gp_w16(out+at+2,v.dur);at+=4;}
            out[at++]=v.pitch;out[at++]=v.vel;prev=v.start;
        }
    }
    *len=n;return GG_OK;
}
static int gp_scan(const uint8_t *in,size_t len,gp_pattern *p,int write){
    size_t at=GP_HEADER;unsigned t,length=gp_length(in[3],in[4],in[5]);
    for(t=0;t<GG_TRACKS;t++){
        unsigned i,prev=0,count=gp_r16(in+24+2u*t);
        for(i=0;i<count;i++){
            unsigned start,dur;gg_note n;
            if(in[32]&(1u<<t)){
                unsigned gap;
                if(gp_vget(in,len,&at,&gap)||gp_vget(in,len,&at,&dur)||prev+gap>65535u)return GG_INVALID;
                start=prev+gap;
            }else{
                if(len-at<4)return GG_INVALID;
                start=gp_r16(in+at);dur=gp_r16(in+at+2);at+=4;
            }
            if(len-at<2)return GG_INVALID;
            n=(gg_note){(uint16_t)start,(uint16_t)dur,in[at],in[at+1]};at+=2;
            if(!gp_note_ok(n,length,prev))return GG_INVALID;
            if(write)p->tracks[t].notes[i]=n;
            prev=start;
        }
    }
    return at==len?GG_OK:GG_INVALID;
}
/* Caller supplies distinct note buffers, not aliases of the encoded bytes.
 * Validate the complete record and all capacities before updating anything. */
static int gp_decode(gp_pattern *p,const uint8_t *in,size_t len){
    unsigned t,bpm,ended=0;int rc;
    if(!p||!in||len<GP_HEADER||in[0]!='G'||in[1]!='P'||in[2]!=1||
        !gp_length(in[3],in[4],in[5])||(in[32]&240u)||in[33]||in[34]||in[35])return GG_INVALID;
    bpm=gp_r16(in+6);if(bpm<20||bpm>300||!in[8])return GG_INVALID;
    for(t=0;t<GP_NAME;t++){
        unsigned c=in[8+t];
        if(!c)ended=1;else if(ended||c<32||c>126)return GG_INVALID;
    }
    for(t=0;t<GG_TRACKS;t++){
        unsigned count=gp_r16(in+24+2u*t);
        if(count>p->tracks[t].capacity||(!p->tracks[t].notes&&count))return GG_FULL;
    }
    rc=gp_scan(in,len,p,0);if(rc)return rc;
    rc=gp_scan(in,len,p,1);if(rc)return rc;
    memcpy(p->name,in+8,GP_NAME);p->name[GP_NAME]=0;
    p->bpm=(uint16_t)bpm;p->bars=in[3];p->beats=in[4];p->unit=in[5];
    for(t=0;t<GG_TRACKS;t++)p->tracks[t].count=gp_r16(in+24+2u*t);
    return GG_OK;
}
#endif
