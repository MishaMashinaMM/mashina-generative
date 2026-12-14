/* Native-format note/song objects. Prototype format, not released.
 * Names 16 bytes (NUL padded), motif header 20 bytes, song header 68 bytes.
 * All integers LE, track refs contiguous. Song sound payload is provisional.
 */
#ifndef STUDIO_MUSIC_H
#define STUDIO_MUSIC_H
#include "objects.h"
#include "patch.h"
#define SM_BAR 1920u
#define SM_MHEAD 20u
#define SM_SHEAD 68u
#define SM_TRACKS 6u
typedef struct {uint16_t start,dur;uint8_t pitch,vel;} sm_note;
typedef struct {so_rec rec;uint16_t count;uint8_t bars,mode;} sm_motif;
#define SM_READ_AHEAD 128u
typedef struct {sm_motif m;uint32_t pos;uint16_t prev,index;
    uint8_t cache[SM_READ_AHEAD],at,avail;
} sm_iter;
typedef struct {uint16_t bar,id;} sm_ref;
typedef struct {uint16_t count;uint8_t channel,mute,preset,volume,pan;int8_t transpose;} sm_track;
typedef struct {so_rec rec;uint16_t bpm;uint8_t play_count;sm_track t[SM_TRACKS];uint32_t off[SM_TRACKS];st_patch patch[SM_TRACKS];} sm_song;
#define SM_PATCH_TAG 1u
/* Header byte 19 was reserved and zero in all existing writers.
 * 0 = ONCE, 1 = LOOP, 2..127 = total passes. No extra storage bytes. */
#define SM_PLAY_ONCE 0u
#define SM_PLAY_LOOP 1u
#define SM_PLAY_MAX 127u
#define SM_PATCH_BYTES (SM_TRACKS*ST_PATCH_N)
static unsigned sm_var(uint8_t *p,uint16_t v){
    unsigned n=0;while(v>=128){p[n++]=(uint8_t)(v|128);v>>=7;}p[n++]=(uint8_t)v;return n;
}
static int sm_note_ok(sm_note n,uint32_t end,uint16_t prev){
    return n.start>=prev&&n.start<end&&n.dur&&n.dur<=end-n.start&&n.pitch<128&&n.vel&&n.vel<128;
}
static int sm_encode(uint8_t *out,uint32_t cap,const char *name,uint8_t bars,const sm_note *n,uint16_t count,uint32_t *len){
    uint32_t delta=0,fixed=6u*count,pos;uint16_t i,prev=0;uint8_t b[8],mode;
    if(!out||!len||!bars||bars>32||(!n&&count))return SS_BAD;
    for(i=0;i<count;i++){
        if(!sm_note_ok(n[i],bars*SM_BAR,prev))return SS_BAD;
        delta+=sm_var(b,n[i].start-prev)+sm_var(b,n[i].dur)+2u;prev=n[i].start;
    }
    mode=delta<fixed;*len=SM_MHEAD+(mode?delta:fixed);
    if(*len>cap)return SS_FULL;
    memset(out,0,SM_MHEAD);
    if(name)for(i=0;i<16&&name[i];i++)out[i]=(uint8_t)name[i];
    out[16]=bars;out[17]=mode;ss_p16(out+18,count);
    prev=0;pos=SM_MHEAD;
    for(i=0;i<count;i++){
        if(mode){pos+=sm_var(out+pos,n[i].start-prev);pos+=sm_var(out+pos,n[i].dur);}
        else{ss_p16(out+pos,n[i].start);ss_p16(out+pos+2,n[i].dur);pos+=4;}
        out[pos++]=n[i].pitch;out[pos++]=n[i].vel;prev=n[i].start;
    }return SS_OK;
}
static int sm_mopen(ss_store *s,uint16_t id,sm_motif *m){
    uint8_t h[SM_MHEAD];int rc;
    if((rc=so_find(s,SO_MOTIF,id,&m->rec)))return rc;
    if(m->rec.len<SM_MHEAD)return SS_BAD;
    if((rc=ss_read(s,m->rec.off+SO_HEAD,h,sizeof h)))return rc;
    m->bars=h[16];m->mode=h[17];m->count=ss_u16(h+18);
    if(!m->bars||m->bars>32||m->mode>1||
       m->count>(m->rec.len-SM_MHEAD)/4u||
       (!m->mode&&m->rec.len!=SM_MHEAD+6u*m->count))return SS_BAD;
    return SS_OK;
}
static int sm_take(ss_store *s,sm_iter *it,uint8_t *p,unsigned n){
    int rc;if(it->pos>it->m.rec.len||n>it->m.rec.len-it->pos)return SS_BAD;
    while(n){
        unsigned k;
        if(it->at==it->avail){
            k=it->m.rec.len-it->pos;
            if(k>SM_READ_AHEAD)k=SM_READ_AHEAD;
            if((rc=ss_read(s,it->m.rec.off+SO_HEAD+it->pos,it->cache,k)))return rc;
            it->at=0;it->avail=(uint8_t)k;
        }
        k=it->avail-it->at;if(k>n)k=n;
        memcpy(p,it->cache+it->at,k);it->at+=k;it->pos+=k;p+=k;n-=k;
    }return SS_OK;
}
static int sm_readvar(ss_store *s,sm_iter *it,uint16_t *v){
    uint32_t x=0;unsigned i;uint8_t b;int rc;
    for(i=0;i<3;i++){
        if((rc=sm_take(s,it,&b,1)))return rc;
        x|=(uint32_t)(b&127u)<<(7*i);
        if(!(b&128u)){if(x>65535u||(i&&!b))return SS_BAD;*v=(uint16_t)x;return SS_OK;}
    }return SS_BAD;
}
static void sm_iter_init(sm_iter *it,const sm_motif *m){it->m=*m;it->pos=SM_MHEAD;it->prev=it->index=0;it->at=it->avail=0;}
static int sm_next(ss_store *s,sm_iter *it,sm_note *n){
    uint8_t b[6];int rc;
    if(it->index==it->m.count)return it->pos==it->m.rec.len?SS_MISSING:SS_BAD;
    if(it->m.mode){
        uint16_t gap;
        if((rc=sm_readvar(s,it,&gap))||(rc=sm_readvar(s,it,&n->dur))||
           (rc=sm_take(s,it,b,2)))return rc;
        if((uint32_t)it->prev+gap>65535u)return SS_BAD;
        n->start=it->prev+gap;n->pitch=b[0];n->vel=b[1];
    }else{
        if((rc=sm_take(s,it,b,6)))return rc;
        n->start=ss_u16(b);n->dur=ss_u16(b+2);n->pitch=b[4];n->vel=b[5];
    }
    if(!sm_note_ok(*n,it->m.bars*SM_BAR,it->prev))return SS_BAD;
    it->prev=n->start;it->index++;
    if(it->index==it->m.count&&it->pos!=it->m.rec.len)return SS_BAD;
    return SS_OK;
}
static int sm_sopen(ss_store *s,uint16_t id,sm_song *song){
    uint8_t b[SM_SHEAD];unsigned i;uint32_t off=SM_SHEAD;int rc;
    if((rc=so_find(s,SO_SONG,id,&song->rec)))return rc;
    if(song->rec.len<SM_SHEAD)return SS_BAD;
    if((rc=ss_read(s,song->rec.off+SO_HEAD,b,sizeof b)))return rc;
    song->bpm=ss_u16(b+16);song->play_count=b[19];
    if(song->bpm<20||song->bpm>300||song->play_count>SM_PLAY_MAX)return SS_BAD;
    for(i=0;i<SM_TRACKS;i++){
        const uint8_t *p=b+20+8*i;sm_track *t=&song->t[i];
        t->count=ss_u16(p);t->channel=p[2];t->transpose=(int8_t)p[3];t->mute=p[4];
        t->preset=p[5];t->volume=p[6];t->pan=p[7];song->off[i]=off;
        if(!t->channel||t->channel>16||t->transpose< -36||t->transpose>36||
           (i==5&&t->transpose)||t->mute>1||t->preset>127||t->volume>127||t->pan>127)return SS_BAD;
        off+=4u*t->count;
        st_default(&song->patch[i],i,t->preset);
    }
    if(b[18]==SM_PATCH_TAG){
        if(off>song->rec.len||song->rec.len-off!=SM_PATCH_BYTES)return SS_BAD;
        if((rc=ss_read(s,song->rec.off+SO_HEAD+off,song->patch,SM_PATCH_BYTES)))return rc;
        for(i=0;i<SM_TRACKS;i++)if(!st_valid(&song->patch[i],i))return SS_BAD;
        off+=SM_PATCH_BYTES;
    }else if(b[18])return SS_BAD;
    return off==song->rec.len?SS_OK:SS_BAD;
}
static int sm_ref_at(ss_store *s,const sm_song *song,unsigned track,uint16_t idx,sm_ref *r){
    uint8_t b[4];int rc;
    if(track>=SM_TRACKS||idx>=song->t[track].count)return SS_MISSING;
    if((rc=ss_read(s,song->rec.off+SO_HEAD+song->off[track]+4u*idx,b,4)))return rc;
    r->bar=ss_u16(b);r->id=ss_u16(b+2);return SS_OK;
}
/* Zero ID is a deleted reference tombstone, never an occurrence.
 * Pending deletion is invisible even before physical cleanup completes. */
static int sm_hidden(ss_store *s,sm_ref r){return !r.id||r.id==s->cur.pending;}
static int sm_validate_song(ss_store *s,const sm_song *song,uint16_t *bars){
    unsigned t;uint16_t i;uint32_t end=0;int rc;sm_ref r;sm_motif m;
    for(t=0;t<SM_TRACKS;t++){
        uint32_t prev=0;
        for(i=0;i<song->t[t].count;i++){
            if((rc=sm_ref_at(s,song,t,i,&r)))return rc;
            if(sm_hidden(s,r))continue;
            if((rc=sm_mopen(s,r.id,&m)))return rc;
            if(r.bar<prev||(uint32_t)r.bar+m.bars>65535u)return SS_BAD;
            prev=(uint32_t)r.bar+m.bars;if(prev>end)end=prev;
        }
    }*bars=(uint16_t)end;return SS_OK;
}
/* Validate proposed song before storing: input is canonical packed payload. */
static int sm_save_song(ss_store *s,uint16_t id,const uint8_t *b,uint32_t len){
    unsigned t,i;uint32_t off=SM_SHEAD,prev;sm_motif m;int rc;
    if(!b||len<SM_SHEAD||ss_u16(b+16)<20||ss_u16(b+16)>300||b[19]>SM_PLAY_MAX)return SS_BAD;
    if(s->cur.pending)return SS_BUSY;
    for(t=0;t<SM_TRACKS;t++){
        const uint8_t *p=b+20+8*t;uint16_t count=ss_u16(p);int8_t tr=(int8_t)p[3];
        if(!p[2]||p[2]>16||tr< -36||tr>36||(t==5&&tr)||p[4]>1||p[5]>127||p[6]>127||p[7]>127||
           off>len||4u*count>len-off)return SS_BAD;
        prev=0;
        for(i=0;i<count;i++,off+=4){
            uint16_t bar=ss_u16(b+off),mid=ss_u16(b+off+2);
            if(!mid)return SS_BAD;
            if((rc=sm_mopen(s,mid,&m)))return rc;
            if(bar<prev||(uint32_t)bar+m.bars>65535u)return SS_BAD;
            prev=(uint32_t)bar+m.bars;
        }
    }
    if(b[18]==SM_PATCH_TAG){
        if(off>len||len-off!=SM_PATCH_BYTES)return SS_BAD;
        for(t=0;t<SM_TRACKS;t++){st_patch p;memcpy(&p,b+off+t*ST_PATCH_N,ST_PATCH_N);if(!st_valid(&p,t))return SS_BAD;}
        off+=SM_PATCH_BYTES;
    }else if(b[18])return SS_BAD;
    return off==len?so_put(s,SO_SONG,id,b,len):SS_BAD;
}
/* Guard motif length changes against every saved occurrence. */
static int sm_resize_ok(ss_store *s,uint16_t mid,uint8_t bars){
    uint32_t off=0;so_rec r;sm_song song;sm_ref ref;sm_motif m;unsigned t,i;int rc;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==SO_SONG){
            if((rc=sm_sopen(s,r.id,&song)))return rc;
            for(t=0;t<SM_TRACKS;t++){
                uint32_t prev=0;
                for(i=0;i<song.t[t].count;i++){
                    if((rc=sm_ref_at(s,&song,t,i,&ref)))return rc;
                    if(sm_hidden(s,ref))continue;
                    if(ref.id==mid)m.bars=bars;
                    else if((rc=sm_mopen(s,ref.id,&m)))return rc;
                    if(ref.bar<prev||(uint32_t)ref.bar+m.bars>65535u)return SS_BAD;
                    prev=(uint32_t)ref.bar+m.bars;
                }
            }
        }off+=r.span;
    }return SS_OK;
}
static int sm_save_motif(ss_store *s,uint16_t id,const char *name,uint8_t bars,const sm_note *notes,uint16_t count,uint8_t *buf,uint32_t cap){
    uint32_t len;int rc;sm_motif old;
    if(s->cur.pending)return SS_BUSY;
    if((rc=sm_encode(buf,cap,name,bars,notes,count,&len)))return rc;
    rc=sm_mopen(s,id,&old);
    if(rc!=SS_OK&&rc!=SS_MISSING)return rc;
    if(rc==SS_OK&&bars>old.bars&&(rc=sm_resize_ok(s,id,bars)))return rc;
    return so_put(s,SO_MOTIF,id,buf,len);
}
/* Durable deletion barrier then incremental reference cleanup.
 * Prefer batches of up to 64 references in one logical sector.
 * Tombstones can be removed from a song via sm_compact_song. */
static int sm_delete_begin(ss_store *s,uint16_t id){
    so_rec r;int rc;if(s->cur.pending)return SS_BUSY;
    if((rc=so_find(s,SO_MOTIF,id,&r)))return rc;
    return ss_apply(s,0,0,0,id);
}
static int sm_delete_step(ss_store *s){
    uint16_t mid=s->cur.pending;uint32_t off=0;so_rec r;sm_song song;sm_ref ref;
    unsigned t,i,n=0;int rc;uint8_t zero[2]={0};ss_patch p[64];uint32_t page=0;
    if(!mid)return SS_MISSING;
    while(off<SS_BYTES){
        if((rc=so_next(s,off,&r)))return rc;
        if(r.type==SO_SONG){
            if((rc=sm_sopen(s,r.id,&song)))return rc;
            for(t=0;t<SM_TRACKS;t++)for(i=0;i<song.t[t].count;i++){
                if((rc=sm_ref_at(s,&song,t,i,&ref)))return rc;
                if(ref.id==mid){
                    uint32_t at=r.off+SO_HEAD+song.off[t]+4u*i+2u;
                    if(n&&at/SS_PAGE!=page)return ss_apply(s,p,n,0,mid);
                    page=at/SS_PAGE;p[n++]=(ss_patch){at,2,zero};
                    if(n==64)return ss_apply(s,p,n,0,mid);
                }
            }
        }off+=r.span;
    }
    if(n)return ss_apply(s,p,n,0,mid);
    rc=so_find_raw(s,SO_MOTIF,mid,&r);
    if(rc==SS_OK)return so_free_rec(s,&r);
    if(rc!=SS_MISSING)return rc;
    return ss_apply(s,0,0,0,0);
}
/* Remove tombstones, keeping absolute positions and track settings.
 * During pending deletion may also remove hidden refs; barrier remains
 * until sm_delete_step verifies every reference is gone. Caller buffer
 * must hold the canonical song, and be separate from store scratch. */
static int sm_compact_song(ss_store *s,uint16_t id,uint8_t *buf,uint32_t cap){
    sm_song song;sm_ref ref;uint32_t pos=SM_SHEAD;unsigned t,i;int rc;
    if(!buf||cap<SM_SHEAD)return SS_FULL;
    if((rc=sm_sopen(s,id,&song)))return rc;
    if((rc=ss_read(s,song.rec.off+SO_HEAD,buf,SM_SHEAD)))return rc;
    for(t=0;t<SM_TRACKS;t++){
        uint16_t count=0;
        for(i=0;i<song.t[t].count;i++){
            if((rc=sm_ref_at(s,&song,t,i,&ref)))return rc;
            if(sm_hidden(s,ref))continue;
            if(cap-pos<4)return SS_FULL;
            ss_p16(buf+pos,ref.bar);ss_p16(buf+pos+2,ref.id);pos+=4;count++;
        }
        ss_p16(buf+20+8*t,count);
    }
    if(buf[18]==SM_PATCH_TAG){
        if(cap-pos<SM_PATCH_BYTES)return SS_FULL;
        memcpy(buf+pos,song.patch,SM_PATCH_BYTES);pos+=SM_PATCH_BYTES;
    }
    return pos==song.rec.len?SS_MISSING:so_put_internal(s,SO_SONG,id,buf,pos,1);
}
#endif
