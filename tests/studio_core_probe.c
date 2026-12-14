#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include "../studio/play.h"

typedef struct {uint8_t b[SS_PHYS*SS_PAGE];int cut,ops;} nor;
static nor flash,baseline;
static unsigned reads;
static ss_store store;
static sp_player player;
static uint8_t data[32000],big[32000];
static int rd(void *ctx,uint32_t off,void *dst,uint32_t n){
    nor *f=ctx;reads++;if(off>sizeof f->b||n>sizeof f->b-off)return -1;
    memcpy(dst,f->b+off,n);return 0;
}
static int er(void *ctx,uint8_t p){
    nor *f=ctx;assert(p<SS_PHYS);f->ops++;
    if(f->cut==f->ops){memset(f->b+p*SS_PAGE,255,SS_PAGE/2);return -1;}
    memset(f->b+p*SS_PAGE,255,SS_PAGE);return 0;
}
static int pr(void *ctx,uint32_t off,const void *src,uint32_t n){
    nor *f=ctx;const uint8_t *p=src;unsigned i;int fail=++f->ops==f->cut;
    assert(n&&n<=256&&(off&255)+n<=256&&off+n<=sizeof f->b);
    if(fail)n/=2;
    for(i=0;i<n;i++){assert((f->b[off+i]&p[i])==p[i]);f->b[off+i]&=p[i];}
    return fail?-1:0;
}
static ss_io io(nor *f){ss_io x={f,rd,er,pr};return x;}
static void fresh(void){
    memset(&flash,255,sizeof flash);flash.ops=0;flash.cut=-1;
    assert(ss_open(&store,io(&flash))==SS_BAD);
    assert(flash.ops==0);
    assert(ss_format(&store,io(&flash))==0);
}
static void motif(uint16_t id,uint8_t bars,sm_note *n,uint16_t count){
    assert(sm_save_motif(&store,id,"TEST",bars,n,count,data,sizeof data)==0);
}
static uint32_t song_payload(uint8_t *b,unsigned count,uint16_t id){
    unsigned t,i;uint32_t off=SM_SHEAD;
    memset(b,0,SM_SHEAD);memcpy(b,"SIX TRACKS",10);ss_p16(b+16,120);
    for(t=0;t<6;t++){
        uint8_t *p=b+20+t*8;
        ss_p16(p,(uint16_t)count);p[2]=t==5?10:(uint8_t)(t+1);
        p[3]=t==1?12:0;p[5]=t;p[6]=100;p[7]=64;
        for(i=0;i<count;i++){ss_p16(b+off,(uint16_t)(i*4));ss_p16(b+off+2,id);off+=4;}
    }return off;
}
typedef struct {uint32_t tick;uint16_t tok;uint8_t t,ch,p,v;} ev;
static ev events[4096];static unsigned ne;static uint8_t owned[SP_ACTIVE+1];
static void sink(void *ctx,uint32_t tick,uint8_t t,uint8_t ch,uint8_t p,uint8_t v,uint16_t tok){
    (void)ctx;assert(ne<sizeof events/sizeof *events&&tok&&tok<=SP_ACTIVE);
    assert(!ne||events[ne-1].tick<=tick);
    assert(t<6&&ch==(t==5?10:t+1));
    if(v){assert(!owned[tok]);owned[tok]=1;}
    else{assert(owned[tok]);owned[tok]=0;}
    events[ne++]=(ev){tick,tok,t,ch,p,v};
}
static void reset_events(void){memset(owned,0,sizeof owned);ne=0;}
static void no_owned(void){unsigned i;for(i=1;i<=SP_ACTIVE;i++)assert(!owned[i]);}
static void playback(void){
    sm_note notes[]={{0,2000,48,99},{120,120,50,101},{1920,120,60,100},{2040,120,60,80}};
    uint32_t len;sm_motif m;sm_iter it;sm_note n;sm_song song;uint16_t bars;unsigned i;
    fresh();motif(1,4,notes,4);motif(2,1,notes,0);
    assert(sm_mopen(&store,1,&m)==0);sm_iter_init(&it,&m);
    for(i=0;i<4;i++){assert(sm_next(&store,&it,&n)==0);assert(n.start==notes[i].start&&n.dur==notes[i].dur&&n.pitch==notes[i].pitch&&n.vel==notes[i].vel);}
    assert(sm_next(&store,&it,&n)==SS_MISSING);
    len=song_payload(big,2,1);assert(sm_save_song(&store,1,big,len)==0);
    assert(sm_sopen(&store,1,&song)==0&&sm_validate_song(&store,&song,&bars)==0&&bars==8);
    assert(sm_save_motif(&store,1,"TOO LONG",5,notes,4,data,sizeof data)==SS_BAD);
    ss_p16(big+SM_SHEAD+4,3);assert(sm_save_song(&store,2,big,len)==SS_BAD);
    len=song_payload(big,2,1);ss_p16(big+SM_SHEAD+2,99);assert(sm_save_song(&store,2,big,len)==SS_MISSING);
    reset_events();assert(sp_start(&player,&store,1,0,sink,0)==0&&ne==6);
    for(i=0;i<6;i++)assert(events[i].tick==0&&events[i].v==99&&events[i].p==(i==1?60:48));
    assert(sp_advance(&player,2040)==0);
    /* At tick 2040, all six note offs precede six same-pitch retriggers. */
    for(i=0;i<ne&&events[i].tick<2040;i++);
    assert(i+12==ne);
    for(unsigned j=0;j<6;j++)assert(!events[i+j].v&&events[i+6+j].v==80);
    assert(sp_advance(&player,15360)==0&&!player.running&&ne==96);no_owned();
    reset_events();assert(sp_start(&player,&store,1,1,sink,0)==0&&ne==12);
    for(i=0;i<6;i++)assert(events[i].tick==1920&&events[i].v==99);
    assert(sp_advance(&player,2000)==0&&ne==18);
    for(i=12;i<18;i++)assert(events[i].tick==2000&&!events[i].v);
    sp_stop(&player);no_owned();
    reset_events();assert(sp_start(&player,&store,1,0,sink,0)==0);
    for(i=0;i<1000;i++)assert(sp_elapsed(&player,1000)==0);
    assert(player.tick==960&&player.frac==0);sp_stop(&player);no_owned();
    reset_events();assert(sp_start(&player,&store,1,0,sink,0)==0);
    assert(sm_delete_begin(&store,1)==0);
    assert(sp_advance(&player,1)==SS_BUSY);no_owned();
    assert(sm_sopen(&store,1,&song)==0&&sm_validate_song(&store,&song,&bars)==0&&bars==0);
    assert(sm_mopen(&store,1,&m)==SS_MISSING);
    i=0;while(store.cur.pending){
        assert(sm_delete_step(&store)==0);assert(++i<20);
        assert(ss_open(&store,io(&flash))==0);
        assert(sm_sopen(&store,1,&song)==0&&sm_validate_song(&store,&song,&bars)==0&&bars==0);
    }
    motif(1,4,notes,4);
    assert(sm_sopen(&store,1,&song)==0&&sm_validate_song(&store,&song,&bars)==0&&bars==0);
    assert(so_delete_song(&store,1)==0);assert(so_reclaim(&store)==0);
    printf("six-track playback, seek, note-off order, tempo, cascade restart and ID reuse passed; player %zu B\n",sizeof player);
}
static void faults(void){
    sm_note a[]={{0,120,60,100}},b[]={{240,120,65,110}};
    sm_motif m;sm_iter it;sm_note n;int max,i;uint32_t len;
    fresh();motif(1,1,a,1);baseline=flash;
    assert(sm_encode(data,sizeof data,"NEW",1,b,1,&len)==0);
    flash.ops=0;assert(so_put(&store,SO_MOTIF,1,data,len)==0);max=flash.ops;
    for(i=1;i<=max;i++){
        flash=baseline;flash.ops=0;flash.cut=i;
        assert(ss_open(&store,io(&flash))==0);
        assert(so_put(&store,SO_MOTIF,1,data,len)==SS_IO);
        flash.cut=-1;assert(ss_open(&store,io(&flash))==0);
        assert(sm_mopen(&store,1,&m)==0);sm_iter_init(&it,&m);assert(sm_next(&store,&it,&n)==0);
        assert((n.pitch==60&&n.start==0)||(n.pitch==65&&n.start==240));
        assert(so_put(&store,SO_MOTIF,1,data,len)==0);
        assert(sm_mopen(&store,1,&m)==0);sm_iter_init(&it,&m);assert(sm_next(&store,&it,&n)==0&&n.pitch==65);
    }
    printf("%d native C interrupted erase/program positions recovered and retried\n",max);
}
static void capacity(void){
    /* Actual packed storage, not the previous planning estimate. */
    sm_note n[32];unsigned i,j;uint32_t len;so_rec r;unsigned used=0;
    fresh();
    for(i=0;i<32;i++)n[i]=(sm_note){(uint16_t)(120*i),100,(uint8_t)(36+i%12),100};
    for(i=1;i<=1000;i++)motif((uint16_t)i,2,n,32);
    for(i=1;i<=16;i++){
        len=song_payload(big,64,(uint16_t)i);
        assert(sm_save_song(&store,(uint16_t)i,big,len)==0);
    }
    for(i=0;i<SS_LOG;i++)if(store.cur.map[i]!=SS_NONE)used++;
    for(i=1;i<=1000;i+=97){assert(so_find(&store,SO_MOTIF,(uint16_t)i,&r)==0&&r.len==148);}
    for(i=1;i<=16;i++)assert(so_find(&store,SO_SONG,(uint16_t)i,&r)==0);
    /* Small allocations reuse deleted song's free extent; no fixed slots. */
    assert(so_delete_song(&store,5)==0);
    for(j=1001;j<=1008;j++)motif((uint16_t)j,2,n,32);
    assert(ss_open(&store,io(&flash))==0);
    assert(so_find(&store,SO_SONG,5,&r)==SS_MISSING);
    printf("1000 motifs / 32000 notes / 16 songs / 6144 refs packed into %u mapped sectors (%u KiB); store state %zu B\n",used,used*4,sizeof store);
}
static ss_index_entry index_buf[1100];
static void optimizations(void){
    sm_note n[200],v;sm_motif m;sm_iter it;so_rec r;so_stats before,after;
    uint32_t a,b,len;unsigned i;int rc,steps=0;
    fresh();
    for(i=0;i<200;i++)n[i]=(sm_note){(uint16_t)(i*30),29,(uint8_t)(36+i%12),100};
    for(i=1;i<=40;i++)motif((uint16_t)i,4,n,200);
    reads=0;assert(so_find(&store,SO_MOTIF,40,&r)==0);a=reads;
    assert(so_index_build(&store,index_buf,1100)==0);
    reads=0;assert(so_find(&store,SO_MOTIF,40,&r)==0);b=reads;assert(b<a&&b<=2);
    printf("late motif lookup flash reads: %u -> %u; index %zu B/entry\n",a,b,sizeof index_buf[0]);
    assert(so_index_build(&store,index_buf,3)==0&&!store.index_complete);
    assert(so_find(&store,SO_MOTIF,40,&r)==0);
    assert(sm_mopen(&store,40,&m)==0);sm_iter_init(&it,&m);
    reads=0;
    for(i=0;i<200;i++){assert(sm_next(&store,&it,&v)==0);assert(v.start==n[i].start&&v.dur==n[i].dur&&v.pitch==n[i].pitch&&v.vel==n[i].vel);}
    assert(sm_next(&store,&it,&v)==SS_MISSING);assert(reads<=15);
    printf("200-note iterator: %u physical reads using %u-byte read-ahead\n",reads,SM_READ_AHEAD);
    len=song_payload(big,64,1);assert(sm_save_song(&store,1,big,len)==0);
    assert(!store.index_valid);
    len=song_payload(big,64,2);assert(sm_save_song(&store,2,big,len)==0);
    assert(sm_delete_begin(&store,1)==0);
    while(store.cur.pending){assert(sm_delete_step(&store)==0);assert(++steps<20);assert(ss_open(&store,io(&flash))==0);}
    assert(sm_compact_song(&store,1,big,sizeof big)==0);
    assert(so_find(&store,SO_SONG,1,&r)==0&&r.len==SM_SHEAD);
    assert(so_delete_song(&store,1)==0);
    assert(so_measure(&store,&before)==0);
    assert(so_index_build(&store,index_buf,1100)==0);
    /* First move interrupted at every NOR mutation, then recover and retry. */
    baseline=flash;flash.ops=0;assert(so_compact_step(&store,data,sizeof data)==0);
    a=(uint32_t)flash.ops;
    for(i=1;i<=a;i++){
        flash=baseline;flash.ops=0;flash.cut=(int)i;
        assert(ss_open(&store,io(&flash))==0);
        assert(so_compact_step(&store,data,sizeof data)==SS_IO);
        flash.cut=-1;assert(ss_open(&store,io(&flash))==0);
        assert(so_find(&store,SO_MOTIF,2,&r)==0);
        assert(so_find(&store,SO_MOTIF,1,&r)==SS_MISSING);
        assert(so_compact_step(&store,data,sizeof data)==0);
    }
    steps=1;while((rc=so_compact_step(&store,data,sizeof data))==0)assert(++steps<100);
    assert(rc==SS_MISSING);
    assert(so_measure(&store,&after)==0);
    assert(after.used==before.used&&after.free==before.free&&after.largest==after.free);
    assert(so_reclaim(&store)==0);
    assert(so_index_build(&store,index_buf,1100)==0&&store.index_complete);
    for(i=2;i<=40;i++){
        assert(sm_mopen(&store,(uint16_t)i,&m)==0);sm_iter_init(&it,&m);
        for(unsigned j=0;j<200;j++){assert(sm_next(&store,&it,&v)==0&&v.start==n[j].start&&v.pitch==n[j].pitch&&v.dur==n[j].dur&&v.vel==n[j].vel);}
    }
    {sm_song song;uint16_t bars;assert(sm_sopen(&store,2,&song)==0&&sm_validate_song(&store,&song,&bars)==0&&bars==256);}
    printf("compaction: %u fault positions recovered; largest free extent %u -> %u B; %d moves\n",a,before.largest,after.largest,steps);
}
int main(void){playback();faults();capacity();optimizations();return 0;}
