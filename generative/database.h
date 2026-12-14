/* SPDX-License-Identifier: GPL-3.0-only
 * GENERATIVE object store over pinned STUDIO sector COW machinery.
 * Unique root magic: never open/format another firmware's store implicitly.
 * No FM1 flash access in this layer. All I/O is supplied by caller, stopped.
 */
#ifndef GENERATIVE_DATABASE_H
#define GENERATIVE_DATABASE_H
#define SS_ROOT 0x31424447u /* GDB1 */
#define SO_TYPE_MAX 5u
#include "../studio/objects.h"
#include "profile.h"
#define GB_PATTERN SO_MOTIF
#define GB_SONG SO_SONG
#define GB_PROFILE 3u
#define GB_SOUND 4u
#define GB_PROJECT 5u
#define GB_SONG_HEAD 28u
#define GB_ROW_BYTES 8u
#define GB_ROWS 1024u
#define GB_PATTERN_MAX (36u+4u*256u*6u)
typedef struct {uint16_t pattern,repeat,bpm;int8_t transpose;} gb_row;
typedef struct {char name[17];uint16_t bpm,passes;uint8_t loop;uint16_t count;gb_row *rows;} gb_song;
typedef struct {uint32_t used,free,largest;uint16_t patterns,songs,profiles,sounds,projects;} gb_stats;
static int gb_open(ss_store *s,ss_io io){
    int rc=ss_open(s,io);
    if(!rc&&s->cur.pending){s->ready=0;return SS_BAD;}
    return rc;
}
static int gb_ready(ss_store *s){return s&&s->ready&&!s->cur.pending;}
enum { GB_NOT_BLANK=-30 };
/* Explicit blank-media initialization. Inspect ALL 73 physical sectors,
 * not just the two roots: old firmware may have data outside root sectors.
 * Never erase anything here. A torn first initialization can be retried
 * only after external recovery/erase; an existing database is opened,
 * never reset, by the caller. No implicit formatting on open failure. */
static int gb_init_blank(ss_store *s,ss_io io){
    uint8_t b[SS_ROOT_BYTES],mark[4],verify[SS_ROOT_BYTES];
    ss_root r;
    if(!s||!io.read||!io.erase||!io.prog)return SS_BAD;
    s->ready=0;s->index_valid=0;s->index_complete=0;s->index_count=0;s->index=0;s->io=io;
    for(unsigned sector=0;sector<SS_PHYS;sector++){
        if(io.read(io.ctx,sector*SS_PAGE,s->scratch,SS_PAGE))return SS_IO;
        for(unsigned j=0;j<SS_PAGE;j++)if(s->scratch[j]!=255u)return GB_NOT_BLANK;
    }
    memset(&r,0,sizeof r);
    for(unsigned i=0;i<SS_LOG;i++)r.map[i]=SS_NONE;
    ss_p32(b,SS_ROOT);ss_p32(b+4,0);ss_p16(b+8,0);
    for(unsigned i=0;i<SS_LOG;i++){b[10+5*i]=SS_NONE;ss_p32(b+11+5*i,0);}
    ss_p32(b+sizeof b-4,ss_crc(b,sizeof b-4));ss_p32(mark,SS_MARK);
    /* Root marker last. Both roots were verified erased, so a first commit
     * requires programming only; there is no destructive callback. */
    if(ss_program(s,0,b,sizeof b)||
       io.read(io.ctx,0,verify,sizeof verify)||memcmp(b,verify,sizeof b)||
       ss_program(s,SS_PAGE-4u,mark,4))return SS_IO;
    return gb_open(s,io);
}
/* Explicit incompatible-media initialization. Never reset a valid GDB1
 * store (even one with a pending transaction), and never interpret an I/O
 * failure as authorization to erase. Confirmed first-install only.
 * Inspect all media before touching it; erase/verify each physical sector.
 * No GDB1 root is published until the entire region is erased. A failure
 * leaves the operation incomplete; retry requires fresh confirmation. */
static int gb_clean_initialize(ss_store *s,ss_io io,int confirmed){
    if(!confirmed||!s||!io.read||!io.erase||!io.prog)return SS_BAD;
    int rc=ss_open(s,io);
    if(!rc)return SS_BUSY;
    if(rc!=SS_BAD)return rc;
    for(unsigned p=0;p<SS_PHYS;p++)
        if(io.read(io.ctx,p*SS_PAGE,s->scratch,SS_PAGE))return SS_IO;
    for(unsigned p=0;p<SS_PHYS;p++){
        if(io.read(io.ctx,p*SS_PAGE,s->scratch,SS_PAGE))return SS_IO;
        unsigned i=0;while(i<SS_PAGE&&s->scratch[i]==255u)i++;
        if(i==SS_PAGE)continue;
        if(io.erase(io.ctx,(uint8_t)p)||io.read(io.ctx,p*SS_PAGE,s->scratch,SS_PAGE))return SS_IO;
        for(i=0;i<SS_PAGE;i++)if(s->scratch[i]!=255u)return SS_IO;
    }
    return gb_init_blank(s,io);
}
static int gb_save_pattern(ss_store *s,uint16_t id,const gp_pattern *p,uint8_t *buf,size_t cap){
    size_t n;int rc;
    if(!gb_ready(s)||!id)return SS_BAD;
    rc=gp_encode(p,buf,cap,&n);
    if(rc)return rc==GG_FULL?SS_FULL:SS_BAD;
    if(n>GB_PATTERN_MAX)return SS_FULL;
    for(unsigned t=0;t<GG_TRACKS;t++)if(p->tracks[t].count>256u)return SS_FULL;
    return so_put(s,GB_PATTERN,id,buf,(uint32_t)n);
}
static int gb_load_pattern(ss_store *s,uint16_t id,gp_pattern *p,uint8_t *buf,size_t cap){
    so_rec r;int rc;
    if(!gb_ready(s)||!buf)return SS_BAD;
    if((rc=so_find(s,GB_PATTERN,id,&r)))return rc;
    if(r.len>GB_PATTERN_MAX)return SS_BAD;
    if(r.len>cap)return SS_FULL;
    if((rc=ss_read(s,r.off+SO_HEAD,buf,r.len)))return rc;
    rc=gp_decode(p,buf,r.len);
    return rc==GG_OK?SS_OK:rc==GG_FULL?SS_FULL:SS_BAD;
}
static int gb_save_profile(ss_store *s,uint16_t id,const gf_profile *p){
    uint8_t b[GF_BYTES];if(!gb_ready(s)||gf_encode(p,b,sizeof b))return SS_BAD;
    return so_put(s,GB_PROFILE,id,b,sizeof b);
}
static int gb_load_profile(ss_store *s,uint16_t id,gf_profile *p){
    so_rec r;uint8_t b[GF_BYTES];int rc;
    if(!gb_ready(s))return SS_BAD;
    if((rc=so_find(s,GB_PROFILE,id,&r)))return rc;
    if(r.len!=sizeof b)return SS_BAD;
    if((rc=ss_read(s,r.off+SO_HEAD,b,sizeof b)))return rc;
    return gf_decode(p,b,sizeof b)?SS_BAD:SS_OK;
}
/* Arrangement draft edit helpers. All row moves remain in the caller's
 * fixed-capacity buffer. The on-disk object is unchanged until saved. */
static int gb_song_insert(gb_song *s,unsigned at,gb_row row,unsigned cap){
    if(!s||!s->rows||at>s->count||s->count>cap||cap>GB_ROWS||
       !row.pattern||!row.repeat||row.repeat>127||(row.bpm&&(row.bpm<20||row.bpm>300))||
       row.transpose< -36||row.transpose>36)return SS_BAD;
    if(s->count==cap)return SS_FULL;
    for(unsigned j=s->count;j>at;j--)s->rows[j]=s->rows[j-1];
    s->rows[at]=row;s->count++;return SS_OK;
}
static int gb_song_remove(gb_song *s,unsigned at){
    if(!s||!s->rows||at>=s->count)return SS_BAD;
    for(unsigned j=at;j+1u<s->count;j++)s->rows[j]=s->rows[j+1];
    s->count--;return SS_OK;
}
static int gb_row_ok(gb_row r){
    return r.pattern&&r.repeat&&r.repeat<=127&&(!r.bpm||(r.bpm>=20&&r.bpm<=300))&&r.transpose>=-36&&r.transpose<=36;
}
static int gb_song_encode(const gb_song *s,uint8_t *b,size_t cap,size_t *len){
    size_t n;
    if(!s||!b||!len||!gp_name_ok(s->name)||s->bpm<20||s->bpm>300||s->loop>1||
       !s->passes||s->passes>127||s->count>GB_ROWS||(s->count&&!s->rows))return SS_BAD;
    n=GB_SONG_HEAD+GB_ROW_BYTES*(size_t)s->count;
    if(n>cap)return SS_FULL;
    for(unsigned i=0;i<s->count;i++)if(!gb_row_ok(s->rows[i]))return SS_BAD;
    memset(b,0,n);b[0]='G';b[1]='S';b[2]=1;b[3]=s->loop;memcpy(b+4,s->name,gp_strlen(s->name));
    ss_p16(b+20,s->bpm);ss_p16(b+22,s->passes);ss_p16(b+24,s->count);
    for(unsigned i=0;i<s->count;i++){
        uint8_t *p=b+GB_SONG_HEAD+i*GB_ROW_BYTES;gb_row r=s->rows[i];
        ss_p16(p,r.pattern);ss_p16(p+2,r.repeat);ss_p16(p+4,r.bpm);p[6]=(uint8_t)r.transpose;
    }
    *len=n;return SS_OK;
}
static int gb_song_head(const uint8_t *b,size_t n,gb_song *s){
    unsigned ended=0;
    if(n<GB_SONG_HEAD||b[0]!='G'||b[1]!='S'||b[2]!=1||b[3]>1||b[26]||b[27])return SS_BAD;
    for(unsigned i=0;i<16;i++){unsigned c=b[4+i];if(!c)ended=1;else if(ended||c<32||c>126)return SS_BAD;s->name[i]=(char)c;}
    s->name[16]=0;s->bpm=ss_u16(b+20);s->passes=ss_u16(b+22);s->count=ss_u16(b+24);s->loop=b[3];
    if(!s->name[0]||s->bpm<20||s->bpm>300||!s->passes||s->passes>127||s->count>GB_ROWS||
       n!=GB_SONG_HEAD+GB_ROW_BYTES*(size_t)s->count)return SS_BAD;
    return SS_OK;
}
static int gb_row_read(const uint8_t *b,gb_row *r){
    *r=(gb_row){ss_u16(b),ss_u16(b+2),ss_u16(b+4),(int8_t)b[6]};
    return b[7]||!gb_row_ok(*r)?SS_BAD:SS_OK;
}
static int gb_save_song(ss_store *s,uint16_t id,const gb_song *song,uint8_t *buf,size_t cap){
    size_t n;int rc;so_rec r;
    if(!gb_ready(s)||!id)return SS_BAD;
    if((rc=gb_song_encode(song,buf,cap,&n)))return rc;
    for(unsigned i=0;i<song->count;i++)if((rc=so_find(s,GB_PATTERN,song->rows[i].pattern,&r)))return rc;
    return so_put(s,GB_SONG,id,buf,(uint32_t)n);
}
static int gb_load_song(ss_store *s,uint16_t id,gb_song *song,gb_row *rows,unsigned cap,uint8_t *buf,size_t bytes){
    so_rec r;gb_song temp={0};int rc;gb_row row;
    if(!gb_ready(s)||!song||!buf)return SS_BAD;
    if((rc=so_find(s,GB_SONG,id,&r)))return rc;
    if(r.len>bytes)return SS_FULL;
    if((rc=ss_read(s,r.off+SO_HEAD,buf,r.len)))return rc;
    if((rc=gb_song_head(buf,r.len,&temp)))return rc;
    if(temp.count>cap||(!rows&&temp.count))return SS_FULL;
    for(unsigned i=0;i<temp.count;i++)if((rc=gb_row_read(buf+GB_SONG_HEAD+i*GB_ROW_BYTES,&row)))return rc;
    for(unsigned i=0;i<temp.count;i++)gb_row_read(buf+GB_SONG_HEAD+i*GB_ROW_BYTES,&rows[i]);
    temp.rows=rows;*song=temp;return SS_OK;
}
/* First conservative referential policy: referenced patterns cannot be
 * deleted until song references are removed. No silent dangling IDs.
 * Scan only while stopped, no automatic multi-object rewrite. */
static int gb_delete(ss_store *s,uint8_t type,uint16_t id){
    so_rec r;int rc;
    if(!gb_ready(s)||!type||type>SO_TYPE_MAX||!id)return SS_BAD;
    if(type==GB_PATTERN){
        uint32_t off=0;so_rec q;
        while(off<SS_BYTES){
            if((rc=so_next(s,off,&q)))return rc;
            if(q.type==GB_SONG){
                uint8_t h[GB_SONG_HEAD],b[GB_ROW_BYTES];gb_song song={0};gb_row row;
                if(q.len<sizeof h)return SS_BAD;
                if((rc=ss_read(s,q.off+SO_HEAD,h,sizeof h)))return rc;
                if((rc=gb_song_head(h,q.len,&song)))return rc;
                for(unsigned i=0;i<song.count;i++){
                    if((rc=ss_read(s,q.off+SO_HEAD+GB_SONG_HEAD+i*GB_ROW_BYTES,b,sizeof b)))return rc;
                    if((rc=gb_row_read(b,&row)))return rc;
                    if(row.pattern==id)return SS_BUSY;
                }
            }
            off+=q.span;
        }
    }
    if(type==GB_PATTERN||type==GB_SONG||type==GB_PROFILE){
        uint32_t off=0;so_rec q;
        while(off<SS_BYTES){
            if((rc=so_next(s,off,&q)))return rc;
            if(q.type==GB_PROJECT){
                uint8_t head[28];
                if(q.len<sizeof head)return SS_BAD;
                if((rc=ss_read(s,q.off+SO_HEAD,head,sizeof head)))return rc;
                if(head[0]!='G'||head[1]!='J'||(head[2]!=1&&head[2]!=2)||head[3])return SS_BAD;
                if(ss_u16(head+(type==GB_PATTERN?20u:type==GB_SONG?22u:24u))==id)return SS_BUSY;
            }
            off+=q.span;
        }
    }
    if((rc=so_find(s,type,id,&r)))return rc;
    return so_free_rec(s,&r);
}
static int gb_measure(ss_store *s,gb_stats *v){
    uint32_t off=0,run=0;so_rec r;int rc;
    if(!gb_ready(s)||!v)return SS_BAD;
    memset(v,0,sizeof *v);
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(!r.type){v->free+=r.span;run+=r.span;if(run>v->largest)v->largest=run;}
        else{run=0;v->used+=r.span;
            if(r.type==GB_PATTERN)v->patterns++;else if(r.type==GB_SONG)v->songs++;else if(r.type==GB_PROFILE)v->profiles++;else if(r.type==GB_SOUND)v->sounds++;else v->projects++;
        }
        off+=r.span;
    }
    return SS_OK;
}
#endif
