/* STUDIO portable C sector store. No FM1 HAL bindings or automatic format.
 * All offsets relative to the dedicated 73-sector region. Caller serializes
 * transactions, stops playback for writes, and supplies read/erase/program.
 * A failed commit invalidates the handle; reopen before further access.
 */
#ifndef STUDIO_STORE_H
#define STUDIO_STORE_H
#include <stdint.h>
#include <stddef.h>
#ifdef STUDIO_FREESTANDING
/* Same signatures as firmware/src/libc.c. */
void *memset(void *,int,unsigned);
void *memcpy(void *,const void *,unsigned);
int memcmp(const void *,const void *,unsigned);
#else
#include <string.h>
#endif
#define SS_PAGE 4096u
#define SS_PHYS 73u
#define SS_LOG 64u
#define SS_BYTES (SS_LOG*SS_PAGE)
#define SS_NONE 255u
#ifndef SS_ROOT
#define SS_ROOT 0x31544353u
#endif
#define SS_MARK 0x21574f43u
#define SS_ROOT_BYTES (10u+5u*SS_LOG+4u)
enum { SS_OK=0, SS_IO=-1, SS_BAD=-2, SS_FULL=-3, SS_MISSING=-4, SS_BUSY=-5 };
typedef struct {
    void *ctx;
    int (*read)(void *,uint32_t,void *,uint32_t);
    int (*erase)(void *,uint8_t);
    int (*prog)(void *,uint32_t,const void *,uint32_t);
} ss_io;
typedef struct {
    uint32_t gen,crc[SS_LOG];
    uint16_t pending;
    uint8_t map[SS_LOG],root;
} ss_root;
typedef struct {uint16_t id,word;uint8_t type;} ss_index_entry;
typedef struct {
    ss_io io;
    ss_root cur;
    ss_index_entry *index;
    uint16_t index_count;
    uint8_t index_valid,index_complete,ready;
    uint8_t scratch[SS_PAGE];
} ss_store;
typedef struct {uint32_t off,len; const uint8_t *data;} ss_patch;
static uint16_t ss_u16(const uint8_t *p){return (uint16_t)(p[0]|((uint16_t)p[1]<<8));}
static uint32_t ss_u32(const uint8_t *p){return (uint32_t)ss_u16(p)|((uint32_t)ss_u16(p+2)<<16);}
static void ss_p16(uint8_t *p,uint16_t x){p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8);}
static void ss_p32(uint8_t *p,uint32_t x){ss_p16(p,(uint16_t)x);ss_p16(p+2,(uint16_t)(x>>16));}
static uint32_t ss_crc(const void *v,uint32_t n){
    const uint8_t *p=v;uint32_t c=~0u;unsigned j;
    while(n--){c^=*p++;for(j=0;j<8;j++)c=(c>>1)^((0u-(c&1u))&0xedb88320u);}
    return ~c;
}
static int ss_read_root(ss_store *s,uint8_t idx,ss_root *r){
    uint8_t b[SS_ROOT_BYTES],mark[4],used[SS_PHYS]={0};unsigned i;
    if(s->io.read(s->io.ctx,idx*SS_PAGE,b,sizeof b)||
       s->io.read(s->io.ctx,(idx+1u)*SS_PAGE-4u,mark,4))return SS_IO;
    if(ss_u32(mark)!=SS_MARK||ss_u32(b)!=SS_ROOT||
       ss_u32(b+sizeof b-4)!=ss_crc(b,sizeof b-4))return SS_BAD;
    r->root=idx;r->gen=ss_u32(b+4);r->pending=ss_u16(b+8);
    for(i=0;i<SS_LOG;i++){
        uint8_t p=b[10+5*i];uint32_t c=ss_u32(b+11+5*i);
        r->map[i]=p;r->crc[i]=c;
        if(p==SS_NONE){if(c)return SS_BAD;continue;}
        if(p<2||p>=SS_PHYS||used[p])return SS_BAD;
        used[p]=1;
        if(s->io.read(s->io.ctx,p*SS_PAGE,s->scratch,SS_PAGE))return SS_IO;
        if(ss_crc(s->scratch,SS_PAGE)!=c)return SS_BAD;
    }
    return SS_OK;
}
static int ss_open(ss_store *s,ss_io io){
    ss_root a,b;int x,y;uint32_t d;
    s->ready=0;s->index=0;s->index_count=0;s->index_valid=0;s->index_complete=0;s->io=io;
    if(!io.read||!io.erase||!io.prog)return SS_BAD;
    x=ss_read_root(s,0,&a);y=ss_read_root(s,1,&b);
    /* Do not mistake a transport failure for invalid media. */
    if(x==SS_IO||y==SS_IO)return SS_IO;
    if(x&&y)return SS_BAD;
    if(!x&&!y){d=b.gen-a.gen;s->cur=(d&&d<0x80000000u)?b:a;}
    else s->cur=x?b:a;
    s->ready=1;return SS_OK;
}
static int ss_program(ss_store *s,uint32_t off,const uint8_t *p,uint32_t n){
    while(n){uint32_t k=256u-(off&255u);if(k>n)k=n;
        if(s->io.prog(s->io.ctx,off,p,k))return SS_IO;
        off+=k;p+=k;n-=k;
    }return SS_OK;
}
static int ss_commit_root(ss_store *s,const ss_root *r){
    uint8_t b[SS_ROOT_BYTES],check[SS_ROOT_BYTES],mark[4],m[4];unsigned i;
    ss_p32(b,SS_ROOT);ss_p32(b+4,r->gen);ss_p16(b+8,r->pending);
    for(i=0;i<SS_LOG;i++){b[10+5*i]=r->map[i];ss_p32(b+11+5*i,r->crc[i]);}
    ss_p32(b+sizeof b-4,ss_crc(b,sizeof b-4));ss_p32(mark,SS_MARK);
    if(s->io.erase(s->io.ctx,r->root)||
       ss_program(s,r->root*SS_PAGE,b,sizeof b)||
       s->io.read(s->io.ctx,r->root*SS_PAGE,check,sizeof check)||
       memcmp(b,check,sizeof b)||
       ss_program(s,(r->root+1u)*SS_PAGE-4u,mark,4)||
       s->io.read(s->io.ctx,(r->root+1u)*SS_PAGE-4u,m,4)||
       memcmp(mark,m,4))return SS_IO;
    return SS_OK;
}
/* Explicit destructive format, only for blank/test media or confirmed reset.
 * Erase both roots before publishing fresh map; not a transactional reset.
 * Never called by open. Existing data sectors are reused on demand. */
static int ss_format(ss_store *s,ss_io io){
    ss_root r;unsigned i;
    s->ready=0;s->index=0;s->index_count=0;s->index_valid=0;s->index_complete=0;s->io=io;
    if(!io.read||!io.erase||!io.prog)return SS_BAD;
    memset(&r,0,sizeof r);for(i=0;i<SS_LOG;i++)r.map[i]=SS_NONE;
    if(io.erase(io.ctx,1)||ss_commit_root(s,&r))return SS_IO;
    s->cur=r;s->ready=1;return SS_OK;
}
static int ss_read(ss_store *s,uint32_t off,void *dst,uint32_t n){
    uint8_t *p=dst;
    if(!s->ready)return SS_IO;
    if(off>SS_BYTES||n>SS_BYTES-off||(!dst&&n))return SS_BAD;
    while(n){unsigned l=off/SS_PAGE;uint32_t in=off%SS_PAGE,k=SS_PAGE-in;
        if(k>n)k=n;
        if(s->cur.map[l]==SS_NONE)memset(p,255,k);
        else if(s->io.read(s->io.ctx,s->cur.map[l]*SS_PAGE+in,p,k))return SS_IO;
        off+=k;p+=k;n-=k;
    }return SS_OK;
}
/* Atomic ordered byte patches. Caller buffers must remain stable, never
 * alias scratch. A NULL data pointer fills with FF. Drop mask is for
 * whole logical pages only, and cannot overlap patches. */
static int ss_apply(ss_store *s,const ss_patch *p,unsigned count,uint64_t drop,uint16_t pending){
    ss_root r;uint8_t used[SS_PHYS]={0},dirty[SS_LOG]={0};
    unsigned i,j,l,need=0,free=0;
    if(!s->ready)return SS_IO;
    if(count&&!p)return SS_BAD;
    if(s->cur.pending&&pending&&pending!=s->cur.pending)return SS_BUSY;
    r=s->cur;
    for(i=0;i<SS_LOG;i++)if(r.map[i]!=SS_NONE)used[r.map[i]]=1;
    for(i=2;i<SS_PHYS;i++)if(!used[i])free++;
    for(i=0;i<count;i++){
        if(p[i].off>SS_BYTES||p[i].len>SS_BYTES-p[i].off)return SS_BAD;
        if(!p[i].len)continue;
        for(l=p[i].off/SS_PAGE;l<=(p[i].off+p[i].len-1)/SS_PAGE;l++){
            if((drop>>l)&1u)return SS_BAD;
            if(!dirty[l]){dirty[l]=1;need++;}
        }
    }
    if(need>free)return SS_FULL;
    for(l=0;l<SS_LOG;l++){
        unsigned phys=SS_NONE;
        if((drop>>l)&1u){r.map[l]=SS_NONE;r.crc[l]=0;continue;}
        if(!dirty[l])continue;
        for(j=0;j<SS_PHYS-2;j++){
            unsigned x=2+(s->cur.gen%(SS_PHYS-2)+j)%(SS_PHYS-2);
            if(!used[x]){phys=x;used[x]=1;break;}
        }
        if(phys==SS_NONE)goto fail;
        if(ss_read(s,l*SS_PAGE,s->scratch,SS_PAGE))goto fail;
        for(i=0;i<count;i++){
            uint32_t a=p[i].off,b=a+p[i].len,lo=l*SS_PAGE,hi=lo+SS_PAGE;
            if(a<lo)a=lo;
            if(b>hi)b=hi;
            if(a<b){if(p[i].data)memcpy(s->scratch+a-lo,p[i].data+a-p[i].off,b-a);
                    else memset(s->scratch+a-lo,255,b-a);}
        }
        r.crc[l]=ss_crc(s->scratch,SS_PAGE);
        if(s->io.erase(s->io.ctx,(uint8_t)phys)||
           ss_program(s,phys*SS_PAGE,s->scratch,SS_PAGE)||
           s->io.read(s->io.ctx,phys*SS_PAGE,s->scratch,SS_PAGE)||
           ss_crc(s->scratch,SS_PAGE)!=r.crc[l])goto fail;
        r.map[l]=(uint8_t)phys;
    }
    r.gen++;r.root^=1;r.pending=pending;
    if(ss_commit_root(s,&r))goto fail;
    s->cur=r;s->index_valid=0;return SS_OK;
fail:
    s->ready=0;s->index_valid=0;return SS_IO;
}
#endif
