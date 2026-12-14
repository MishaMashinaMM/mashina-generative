/* SPDX-License-Identifier: GPL-3.0-only
 * GN1 object transfer: USB MIDI SysEx, 7D 47 4E prefix, nibble pairs
 * low then high, decoded version/command/sequence/body/CRC32 LE.
 * No raw flash commands. The caller owns the upload scratch exclusively
 * until timeout, abort or commit. Reads are generation-checked.
 */
#ifndef GENERATIVE_PROTOCOL_H
#define GENERATIVE_PROTOCOL_H
#include "db_runtime.h"
#define GW_CHUNK 96u
#define GW_MAX (GB_SONG_HEAD+GB_ROW_BYTES*GB_ROWS)
#define GW_RAW 128u
#define GW_FRAME (2u*GW_RAW+5u)
enum { GW_INFO=1,GW_NEXT,GW_READ,GW_BEGIN,GW_DATA,GW_COMMIT,GW_ABORT };
typedef struct {
    uint32_t token,crc,generation,last_token,last_crc;
    uint16_t size,received,last_id;
    uint8_t type,active,last_type;
} gw_session;
typedef int (*gw_put_fn)(void *,uint8_t,uint16_t,const uint8_t *,uint16_t);
static unsigned gw_decode(const uint8_t *wire,unsigned n,uint8_t *raw){
    if(n<19||n>GW_FRAME-2u||wire[0]!=0x7d||wire[1]!=0x47||wire[2]!=0x4e||((n-3u)&1u))return 0;
    unsigned bytes=(n-3u)/2u;
    for(unsigned i=0;i<bytes;i++){
        uint8_t lo=wire[3+2*i],hi=wire[4+2*i];if(lo>15||hi>15)return 0;
        raw[i]=(uint8_t)(lo|(hi<<4));
    }
    if(bytes<8||raw[0]!=1||ss_u32(raw+bytes-4)!=ss_crc(raw,bytes-4))return 0;
    return bytes-4;
}
static unsigned gw_encode(const uint8_t *raw,unsigned n,uint8_t *wire){
    if(n<4||n>GW_RAW-4u)return 0;
    uint32_t crc=ss_crc(raw,n);
    wire[0]=0xf0;wire[1]=0x7d;wire[2]=0x47;wire[3]=0x4e;
    for(unsigned i=0;i<n+4u;i++){
        uint8_t v=i<n?raw[i]:(uint8_t)(crc>>(8u*(i-n)));
        wire[4+2*i]=v&15u;wire[5+2*i]=v>>4;
    }
    wire[4+2*(n+4u)]=0xf7;return 5+2*(n+4u);
}
static unsigned gw_type_max(unsigned type){
    static const uint16_t max[6]={0,GB_PATTERN_MAX,GW_MAX,GF_BYTES,512,2048};
    return type<=5?max[type]:0;
}
/* Reply body is status (signed int8) and command-specific payload.
 * Requests use exact lengths. BEGIN never modifies flash. DATA permits
 * an identical retransmitted chunk; COMMIT retry returns the last ID
 * within the same connected session, avoiding duplicate creation. */
static int gw_handle(gw_session *q,ss_store *s,uint8_t *stage,unsigned cap,
                     const uint8_t *r,unsigned n,uint8_t *out,unsigned *len,
                     gw_put_fn put,void *ctx){
    *len=0;
    if(!n)return SS_BAD;
    unsigned cmd=r[0];r++;n--;
    if(cmd==GW_ABORT){if(n!=4||!q->active||ss_u32(r)!=q->token)return SS_BAD;q->active=0;return SS_OK;}
    if(!gb_ready(s))return SS_MISSING;
    if(cmd==GW_INFO){
        if(n)return SS_BAD;
        gb_stats v;int rc=gb_measure(s,&v);if(rc)return rc;
        ss_p32(out,s->cur.gen);ss_p32(out+4,v.free);ss_p16(out+8,v.patterns);ss_p16(out+10,v.songs);
        ss_p16(out+12,v.profiles);ss_p16(out+14,v.sounds);ss_p16(out+16,v.projects);*len=18;return SS_OK;
    }
    if(cmd==GW_NEXT){
        if(n!=7||!gw_type_max(r[0])||ss_u32(r+3)!=s->cur.gen)return SS_BAD;
        uint16_t after=ss_u16(r+1),id=0;uint32_t size=0,off=0;so_rec v;int rc;
        while(off<SS_BYTES){
            if((rc=so_next(s,off,&v)))return rc;
            if(v.type==r[0]&&v.id>after&&(!id||v.id<id)){id=v.id;size=v.len;}
            off+=v.span;
        }
        ss_p16(out,id);ss_p16(out+2,(uint16_t)size);*len=4;return SS_OK;
    }
    if(cmd==GW_READ){
        if(n!=10||!gw_type_max(r[0])||ss_u32(r+6)!=s->cur.gen)return SS_BAD;
        unsigned at=ss_u16(r+3),count=r[5];so_rec v;int rc;
        if(!count||count>GW_CHUNK)return SS_BAD;
        if((rc=so_find(s,r[0],ss_u16(r+1),&v)))return rc;
        if(at>v.len||count>v.len-at)return SS_BAD;
        if((rc=ss_read(s,v.off+SO_HEAD+at,out,count)))return rc;
        *len=count;return SS_OK;
    }
    if(cmd==GW_BEGIN){
        if(n!=11||!put)return SS_BAD;
        unsigned type=r[0],size=ss_u16(r+1);uint32_t token=ss_u32(r+3),crc=ss_u32(r+7);
        if(!token||!size||size>gw_type_max(type)||size>cap)return SS_BAD;
        if(q->active){
            if(q->token!=token||q->type!=type||q->size!=size||q->crc!=crc)return SS_BUSY;
            ss_p16(out,q->received);*len=2;return SS_OK;
        }
        if(q->last_token==token)return SS_BAD;
        q->type=(uint8_t)type;q->size=(uint16_t)size;q->token=token;q->crc=crc;q->received=0;q->generation=s->cur.gen;q->active=1;
        ss_p16(out,0);*len=2;return SS_OK;
    }
    if(cmd==GW_COMMIT&&n==4&&!q->active&&q->last_token&&ss_u32(r)==q->last_token){
        ss_p16(out,q->last_id);*len=2;return SS_OK;
    }
    if(!q->active||n<4||ss_u32(r)!=q->token||s->cur.gen!=q->generation)return SS_BAD;
    if(cmd==GW_DATA){
        if(n<7||n>6+GW_CHUNK)return SS_BAD;
        unsigned at=ss_u16(r+4),count=n-6;
        if(at>q->received||at>q->size||count>q->size-at)return SS_BAD;
        if(at<q->received){if(count>q->received-at||memcmp(stage+at,r+6,count))return SS_BAD;}
        else{memcpy(stage+at,r+6,count);q->received=(uint16_t)(at+count);}
        ss_p16(out,q->received);*len=2;return SS_OK;
    }
    if(cmd==GW_COMMIT){
        if(n!=4||!put||q->received!=q->size||ss_crc(stage,q->size)!=q->crc)return SS_BAD;
        uint16_t id;int rc=gbr_next_id(s,q->type,&id);if(rc)return rc;
        rc=put(ctx,q->type,id,stage,q->size);
        q->active=0;
        if(rc)return rc;
        q->last_token=q->token;q->last_crc=q->crc;q->last_type=q->type;q->last_id=id;
        ss_p16(out,id);*len=2;return SS_OK;
    }
    return SS_BAD;
}
#endif
