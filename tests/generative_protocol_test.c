/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/protocol.h"
static uint8_t flash[SS_PHYS*SS_PAGE],stage[GW_MAX],raw[GW_RAW],frame[GW_FRAME],out[GW_RAW];
static ss_store store;static gw_session session;static unsigned writes;
static int rd(void *c,uint32_t o,void *d,uint32_t n){(void)c;if(o>sizeof flash||n>sizeof flash-o)return -1;memcpy(d,flash+o,n);return 0;}
static int er(void *c,uint8_t p){(void)c;memset(flash+p*SS_PAGE,255,SS_PAGE);return 0;}
static int pr(void *c,uint32_t o,const void *d,uint32_t n){(void)c;const uint8_t *p=d;for(unsigned i=0;i<n;i++){assert((flash[o+i]&p[i])==p[i]);flash[o+i]&=p[i];}return 0;}
static int put(void *c,uint8_t type,uint16_t id,const uint8_t *b,uint16_t n){
    (void)c;gf_profile p;if(type!=GB_PROFILE||gf_decode(&p,b,n))return SS_BAD;
    writes++;return so_put(&store,type,id,b,n);
}
static unsigned len;
static int run(const uint8_t *r,unsigned n){return gw_handle(&session,&store,stage,sizeof stage,r,n,out,&len,put,0);}
int main(void){
    memset(flash,255,sizeof flash);ss_io io={0,rd,er,pr};assert(!gb_init_blank(&store,io));
    const uint8_t info[]={GW_INFO};assert(!run(info,sizeof info)&&len==18);
    uint8_t msg[]={1,GW_INFO,42,0};unsigned n=gw_encode(msg,sizeof msg,frame);
    assert(gw_decode(frame+1,n-2,raw)==sizeof msg&&!memcmp(raw,msg,sizeof msg));
    frame[8]^=1;assert(!gw_decode(frame+1,n-2,raw));
    gf_profile p=gr_defaults();uint8_t bytes[GF_BYTES];assert(!gf_encode(&p,bytes,sizeof bytes));
    uint8_t begin[12]={GW_BEGIN,GB_PROFILE};ss_p16(begin+2,sizeof bytes);ss_p32(begin+4,1);ss_p32(begin+8,ss_crc(bytes,sizeof bytes));
    assert(!run(begin,sizeof begin)&&session.active&&!writes);
    uint8_t data[7+GW_CHUNK]={GW_DATA};ss_p32(data+1,1);
    ss_p16(data+5,1);memcpy(data+7,bytes,GW_CHUNK);assert(run(data,sizeof data)==SS_BAD);
    ss_p16(data+5,0);assert(!run(data,sizeof data)&&ss_u16(out)==GW_CHUNK);
    assert(!run(data,sizeof data)&&ss_u16(out)==GW_CHUNK);
    const uint8_t commit[]={GW_COMMIT,1,0,0,0};assert(run(commit,sizeof commit)==SS_BAD&&!writes);
    ss_p16(data+5,GW_CHUNK);memcpy(data+7,bytes+GW_CHUNK,sizeof bytes-GW_CHUNK);
    assert(!run(data,7+sizeof bytes-GW_CHUNK));
    assert(!run(commit,sizeof commit)&&ss_u16(out)==1&&writes==1);
    assert(!run(commit,sizeof commit)&&ss_u16(out)==1&&writes==1);
    uint8_t next[8]={GW_NEXT,GB_PROFILE};ss_p32(next+4,store.cur.gen);
    assert(!run(next,sizeof next)&&ss_u16(out)==1&&ss_u16(out+2)==GF_BYTES);
    uint8_t get[11]={GW_READ,GB_PROFILE,1,0,0,0,96};ss_p32(get+7,store.cur.gen);
    assert(!run(get,sizeof get)&&len==96&&!memcmp(out,bytes,96));
    get[7]^=1;assert(run(get,sizeof get)==SS_BAD);
    puts("GN1 framing CRC, chunk validation, transactional commit/retry and generation checked reads passed");
    return 0;
}
