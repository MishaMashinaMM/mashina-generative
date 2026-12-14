/* Packed variable-sized object heap on the sector store. No fixed slots.
 * Record header 12 B: extent bytes, payload bytes, ID, type, marker.
 * Free extents can be reused, adjacent free extents coalesce on allocation.
 * A virgin FF tail is free. All mutations use a single ss_apply commit.
 * Bounded atomic compaction; oversized transactions return FULL.
 */
#ifndef STUDIO_OBJECTS_H
#define STUDIO_OBJECTS_H
#include "store.h"
#define SO_HEAD 12u
#define SO_MOTIF 1u
#define SO_SONG 2u
#ifndef SO_TYPE_MAX
#define SO_TYPE_MAX SO_SONG
#endif
#define SO_FREE 0u
#define SO_TAG 0xA7u
typedef struct {uint32_t off,span,len;uint16_t id;uint8_t type;} so_rec;
static void so_header(uint8_t *b,uint32_t span,uint32_t len,uint16_t id,uint8_t type){
    ss_p32(b,span);ss_p32(b+4,len);ss_p16(b+8,id);b[10]=type;b[11]=SO_TAG;
}
static int so_next(ss_store *s,uint32_t off,so_rec *r){
    uint8_t b[SO_HEAD];int rc;
    if(off==SS_BYTES)return SS_MISSING;
    if(off>SS_BYTES-SO_HEAD)return SS_BAD;
    if((rc=ss_read(s,off,b,sizeof b)))return rc;
    r->off=off;r->span=ss_u32(b);r->len=ss_u32(b+4);r->id=ss_u16(b+8);r->type=b[10];
    if(r->span==0xffffffffu){
        unsigned i;for(i=0;i<sizeof b;i++)if(b[i]!=255)return SS_BAD;
        r->span=SS_BYTES-off;r->len=0;r->id=0;r->type=SO_FREE;return SS_OK;
    }
    if(b[11]!=SO_TAG||r->span<SO_HEAD||(r->span&3u)||r->span>SS_BYTES-off||
       r->len>r->span-SO_HEAD||r->type>SO_TYPE_MAX||
       (r->type?(!r->id):(r->id||r->len)))return SS_BAD;
    return SS_OK;
}
/* Caller-owned, optional sorted directory. Partial index is valid and
 * falls back to scan on a miss. Never limits number of stored objects.
 * 4-byte aligned offsets fit in a 16-bit word address. */
static uint32_t so_key(uint8_t type,uint16_t id){return ((uint32_t)type<<16)|id;}
static int so_index_build(ss_store *s,ss_index_entry *entries,uint16_t cap){
    uint32_t off=0;so_rec r;int rc;uint16_t n=0;uint8_t complete=1;
    s->index_valid=0;
    if(!entries&&cap)return SS_BAD;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type){
            if(n<cap){
                uint16_t j=n++;uint32_t key=so_key(r.type,r.id);
                while(j&&so_key(entries[j-1].type,entries[j-1].id)>key){
                    entries[j]=entries[j-1];j--;
                }
                if(j&&so_key(entries[j-1].type,entries[j-1].id)==key)return SS_BAD;
                entries[j]=(ss_index_entry){r.id,(uint16_t)(off/4u),r.type};
            }else complete=0;
        }
        off+=r.span;
    }
    s->index=entries;s->index_count=n;s->index_complete=complete;s->index_valid=1;
    return SS_OK;
}
static int so_find_raw(ss_store *s,uint8_t type,uint16_t id,so_rec *r){
    uint32_t off=0;int rc;
    if(s->ready&&s->index_valid){
        unsigned lo=0,hi=s->index_count;uint32_t key=so_key(type,id);
        while(lo<hi){unsigned m=lo+(hi-lo)/2u;
            if(so_key(s->index[m].type,s->index[m].id)<key)lo=m+1u;else hi=m;
        }
        if(lo<s->index_count&&so_key(s->index[lo].type,s->index[lo].id)==key){
            rc=so_next(s,(uint32_t)s->index[lo].word*4u,r);
            if(rc)return rc;
            return r->type==type&&r->id==id?SS_OK:SS_BAD;
        }
        if(s->index_complete)return SS_MISSING;
    }
    while(off<SS_BYTES){
        if((rc=so_next(s,off,r)))return rc;
        if(r->type==type&&r->id==id)return SS_OK;
        off+=r->span;
    }return SS_MISSING;
}
static int so_find(ss_store *s,uint8_t type,uint16_t id,so_rec *r){
    if(!type||type>SO_TYPE_MAX||!id)return SS_BAD;
    if(type==SO_MOTIF&&s->cur.pending==id)return SS_MISSING;
    return so_find_raw(s,type,id,r);
}
/* Find contiguous free span (including neighboring free headers). */
static int so_space(ss_store *s,uint32_t need,so_rec *r){
    uint32_t off=0,start=0,total=0;int rc;so_rec q;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&q)))return rc;
        if(q.type==SO_FREE){
            if(!total)start=off;
            total+=q.span;
            if(total>=need){r->off=start;r->span=total;return SS_OK;}
        }else total=0;
        off+=q.span;
    }return SS_FULL;
}
static int so_put_internal(ss_store *s,uint8_t type,uint16_t id,const void *data,uint32_t len,int cleanup){
    so_rec old,slot;int rc,has;uint32_t need,remain;uint8_t h[SO_HEAD],tail[SO_HEAD],gone[SO_HEAD];
    ss_patch p[4];unsigned n=0;
    if(!type||type>SO_TYPE_MAX||!id||len>SS_BYTES-SO_HEAD||(!data&&len))return SS_BAD;
    if(s->cur.pending&&(!cleanup||type!=SO_SONG))return SS_BUSY;
    need=(SO_HEAD+len+3u)&~3u;
    rc=so_find_raw(s,type,id,&old);has=rc==SS_OK;if(rc!=SS_OK&&rc!=SS_MISSING)return rc;
    if(has&&old.span>=need)slot=old;
    else if((rc=so_space(s,need,&slot)))return rc;
    remain=slot.span-need;if(remain<SO_HEAD){need=slot.span;remain=0;}
    so_header(h,need,len,id,type);p[n++]=(ss_patch){slot.off,SO_HEAD,h};
    if(len)p[n++]=(ss_patch){slot.off+SO_HEAD,len,data};
    if(remain){so_header(tail,remain,0,0,SO_FREE);p[n++]=(ss_patch){slot.off+need,SO_HEAD,tail};}
    if(has&&old.off!=slot.off){
        so_header(gone,old.span,0,0,SO_FREE);p[n++]=(ss_patch){old.off,SO_HEAD,gone};
    }
    return ss_apply(s,p,n,0,s->cur.pending);
}
static int so_put(ss_store *s,uint8_t type,uint16_t id,const void *data,uint32_t len){
    return so_put_internal(s,type,id,data,len,0);
}
static int so_free_rec(ss_store *s,const so_rec *r){
    uint8_t h[SO_HEAD];ss_patch p;
    so_header(h,r->span,0,0,SO_FREE);p=(ss_patch){r->off,SO_HEAD,h};
    return ss_apply(s,&p,1,0,s->cur.pending);
}
static int so_delete_song(ss_store *s,uint16_t id){
    so_rec r;int rc;if(s->cur.pending)return SS_BUSY;
    if((rc=so_find(s,SO_SONG,id,&r)))return rc;
    return so_free_rec(s,&r);
}
/* Reclaim complete logical pages contained in free extents. Header page
 * remains mapped; the scanner skips stale interior bytes. Bounded RAM. */
static int so_reclaim(ss_store *s){
    uint32_t off=0;uint64_t mask=0;so_rec r;int rc;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==SO_FREE){
            uint32_t l=(off+SO_HEAD+SS_PAGE-1)/SS_PAGE;
            for(;l<(off+r.span)/SS_PAGE;l++)if(s->cur.map[l]!=SS_NONE)mask|=(uint64_t)1<<l;
        }off+=r.span;
    }
    return mask?ss_apply(s,0,0,mask,s->cur.pending):SS_OK;
}
/* Compact one adjacent hole/object pair, atomically. Caller supplies
 * reusable scratch for record payload; not the store's sector buffer.
 * Move left even if extents overlap (payload copied before transaction).
 * Large moves may exceed scratch or rolling transaction reserve; fail
 * unchanged, with no automatic destructive fallback. */
static int so_compact_step(ss_store *s,uint8_t *buf,uint32_t cap){
    uint32_t off=0,start=0,gap=0;so_rec r;int rc;
    if(s->cur.pending)return SS_BUSY;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==SO_FREE){if(!gap)start=off;gap+=r.span;}
        else if(gap){
            uint8_t h[SO_HEAD],tail[SO_HEAD];ss_patch p[3];unsigned n=0;
            if(r.len>cap||(!buf&&r.len))return SS_FULL;
            if((rc=ss_read(s,r.off+SO_HEAD,buf,r.len)))return rc;
            so_header(h,r.span,r.len,r.id,r.type);
            so_header(tail,gap,0,0,SO_FREE);
            p[n++]=(ss_patch){start,SO_HEAD,h};
            if(r.len)p[n++]=(ss_patch){start+SO_HEAD,r.len,buf};
            p[n++]=(ss_patch){start+r.span,SO_HEAD,tail};
            return ss_apply(s,p,n,0,0);
        }
        off+=r.span;
    }
    return SS_MISSING;
}
typedef struct {uint32_t free,largest,used;uint16_t motifs,songs;} so_stats;
static int so_measure(ss_store *s,so_stats *v){
    uint32_t off=0,run=0;so_rec r;int rc;
    memset(v,0,sizeof *v);
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==SO_FREE){v->free+=r.span;run+=r.span;if(run>v->largest)v->largest=run;}
        else{run=0;v->used+=r.span;if(r.type==SO_MOTIF)v->motifs++;else v->songs++;}
        off+=r.span;
    }return SS_OK;
}
#endif
