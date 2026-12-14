/* Reuse NOR simulator and fixture builders; tests run separately. */
#define main studio_core_old_main
#include "studio_core_probe.c"
#undef main
#include "../studio/record.h"
static sr_rec rec;
static sm_note a[2048],b[2048];
static unsigned rn;
static ev re[8192];
static uint8_t live[2*SP_ACTIVE+1];
static unsigned on[6],off[6],preview_on;
static void rsink(void *ctx,uint32_t tick,uint8_t t,uint8_t ch,uint8_t p,uint8_t v,uint16_t tok){
    (void)ctx;
    assert(rn<sizeof re/sizeof *re&&t<6&&ch>=1&&ch<=16&&p<128&&tok&&tok<=2*SP_ACTIVE);
    assert(!rn||re[rn-1].tick<=tick);
    if(v){assert(!live[tok]);live[tok]=1;on[t]++;if(tok>SP_ACTIVE)preview_on++;}
    else{assert(live[tok]);live[tok]=0;off[t]++;}
    re[rn++]=(ev){tick,tok,t,ch,p,v};
}
static void clear_rec(void){
    unsigned i;for(i=1;i<=2*SP_ACTIVE;i++)assert(!live[i]);
    memset(&rec,0,sizeof rec);rn=preview_on=0;
    memset(on,0,sizeof on);memset(off,0,sizeof off);
}
static void balanced(void){unsigned i;for(i=1;i<=2*SP_ACTIVE;i++)assert(!live[i]);}
static sr_config config(uint8_t mode){
    sr_config c={0};c.motif=1;c.bpm=120;c.bars=1;c.mode=mode;c.channel=1;return c;
}
static void input(uint32_t tick,uint16_t src,uint8_t pitch,uint8_t vel){
    assert(sr_input(&rec,tick,src,1,pitch,vel)==0);
}
static void expect(sm_note n,uint16_t start,uint16_t dur,uint8_t p,uint8_t v){
    assert(n.start==start&&n.dur==dur&&n.pitch==p&&n.vel==v);
}
static void original(void){
    sm_motif m;sm_iter it;sm_note n;
    assert(sm_mopen(&store,1,&m)==0&&m.count==1);
    sm_iter_init(&it,&m);assert(sm_next(&store,&it,&n)==0);expect(n,0,100,48,90);
}
static void single(void){
    sm_note initial={0,100,48,90};sr_config c=config(SR_SINGLE);
    const sm_note *notes;uint16_t count;
    fresh();motif(1,1,&initial,1);clear_rec();
    c.countin=1;c.grid=120;c.transpose=12;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    input(100,1,72,100);input(200,1,72,0);assert(rec.n==1&&rn==0);
    assert(sr_advance(&rec,1920)==0&&rec.state==SR_RECORD&&rn==1&&re[0].p==60);
    input(1985,1,60,105);input(2000,2,60,80);
    input(2050,2,60,0);input(2065,1,60,0);
    assert(sr_advance(&rec,3840)==0&&rec.state==SR_REVIEW&&rec.passes==1);
    balanced();assert(sr_take(&rec,SR_CURRENT,&notes,&count)==0&&count==3);
    expect(notes[0],0,100,48,90);expect(notes[1],120,50,60,80);expect(notes[2],120,80,60,105);
    assert(sr_take(&rec,SR_LAST,&notes,&count)==SS_MISSING);
    original();sr_cancel(&rec);original();
    clear_rec();assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    sr_stop(&rec);assert(rec.state==SR_IDLE&&sr_save(&rec,SR_CURRENT,"X",data,sizeof data)==SS_BAD);
    original();
    printf("SINGLE, count-in cancellation, start-only quantize, source isolation and raw pitches passed\n");
}
static void overdub(void){
    sm_note initial={0,100,48,90};sr_config c=config(SR_OVERDUB);
    const sm_note *notes;uint16_t count;sm_motif m;
    fresh();motif(1,1,&initial,1);clear_rec();
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    input(20,1,60,90);input(30,1,60,91);input(50,1,60,0);input(70,1,60,0);
    input(1900,2,72,99);
    assert(sr_advance(&rec,1920)==0&&rec.passes==1&&rec.last_n==4);
    input(1930,2,72,0); /* no phantom note after boundary */
    input(1940,3,61,100);input(1980,3,61,0);
    assert(sr_advance(&rec,3840)==0&&rec.passes==2&&rec.last_n==5);
    assert(preview_on>=6);sr_stop(&rec);balanced();
    assert(sr_take(&rec,SR_CURRENT,&notes,&count)==0&&count==5);
    expect(notes[0],0,100,48,90);expect(notes[1],20,30,60,90);
    expect(notes[2],20,40,61,100);expect(notes[3],30,40,60,91);expect(notes[4],1900,20,72,99);
    original();assert(sr_save(&rec,SR_CURRENT,"LAYER",data,sizeof data)==0);
    assert(sm_mopen(&store,1,&m)==0&&m.count==5);
    printf("OVERDUB accumulation, playback, repeated same-key FIFO and held-note loop boundary passed\n");
}
static void replace(void){
    sm_note initial={0,100,48,90};sr_config c=config(SR_REPLACE);
    const sm_note *notes;uint16_t count;sm_motif m;sm_iter it;sm_note n;
    fresh();motif(1,1,&initial,1);clear_rec();
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0&&rec.n==0);
    input(50,1,60,100);input(100,1,60,0);
    assert(sr_advance(&rec,1920)==0&&rec.has_last&&rec.last_n==1&&rec.n==0);
    input(1930,1,65,111);input(1960,1,65,0);
    assert(sr_advance(&rec,3840)==0&&rec.last_n==1&&rec.passes==2);
    input(3845,1,70,90);
    assert(sr_advance(&rec,3850)==0);
    sr_stop(&rec);balanced();assert(rn==0);original();
    assert(sr_take(&rec,SR_CURRENT,&notes,&count)==0&&count==1);expect(notes[0],5,5,70,90);
    assert(sr_take(&rec,SR_LAST,&notes,&count)==0&&count==1);expect(notes[0],10,30,65,111);
    assert(sr_save(&rec,SR_LAST,"BEST",data,sizeof data)==0);
    assert(sm_mopen(&store,1,&m)==0&&m.count==1);sm_iter_init(&it,&m);
    assert(sm_next(&store,&it,&n)==0);expect(n,10,30,65,111);
    clear_rec();assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    assert(sr_advance(&rec,1920)==0);sr_stop(&rec);
    assert(sr_take(&rec,SR_LAST,&notes,&count)==0&&count==0);
    sr_cancel(&rec);assert(sm_mopen(&store,1,&m)==0&&m.count==1);
    printf("REPLACE looping, no prior-take playback, completed/current choice, empty take and cancel passed\n");
}
static void backing(void){
    sm_note initial={0,100,48,90};
    sm_note phrase[]={{0,2000,48,80},{1920,80,52,100},{3840,3000,55,110},{5760,80,57,100}};
    sr_config c=config(SR_REPLACE);uint32_t len;unsigned i;
    fresh();motif(1,1,&initial,1);motif(4,4,phrase,4);
    len=song_payload(big,1,4);assert(sm_save_song(&store,1,big,len)==0);
    clear_rec();c.back_song=1;c.back_first=1;c.back_last=3;c.track=2;c.bpm=90;c.countin=1;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0&&rec.cfg.bpm==120&&rec.cfg.channel==3);
    assert(sr_advance(&rec,1920)==0);
    assert(on[2]==0&&preview_on==0);
    input(1940,2,60,100);input(1980,2,60,0);
    assert(sr_advance(&rec,1920+3*1920)==0&&rec.passes==3);
    assert(rec.back_origin==1920+3840&&rec.origin==1920+3*1920);
    assert(rec.backing.running&&rec.backing.tick==3840);
    for(i=0;i<rn;i++){assert(re[i].t!=2&&re[i].tok<=SP_ACTIVE);assert(re[i].p!=(re[i].t==1?69:57));}
    sr_stop(&rec);balanced();assert(on[2]==0);
    for(i=0;i<6;i++)if(i!=2)assert(on[i]&&on[i]==off[i]);
    original();sr_cancel(&rec);
    clear_rec();c.mode=SR_SINGLE;c.countin=0;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    assert(sr_advance(&rec,1920)==0&&rec.state==SR_REVIEW);balanced();
    for(i=0;i<rn;i++)assert(!(re[i].tick==1920&&re[i].v));
    sr_cancel(&rec);
    printf("BACKING independent 2-bar loop vs 1-bar takes, track exclusion, chase, exclusive end and common tempo passed\n");
}
static void limits(void){
    sm_note initial={0,100,48,90};sr_config c=config(SR_REPLACE);const sm_note *notes;uint16_t n;
    fresh();motif(1,1,&initial,1);clear_rec();
    assert(sr_start(&rec,&store,&c,a,b,1,rsink,0)==0);
    input(10,1,60,100);assert(sr_input(&rec,20,2,1,61,100)==SS_FULL);
    assert(rec.state==SR_REVIEW&&rec.error==3);
    assert(sr_take(&rec,SR_CURRENT,&notes,&n)==0&&n==1);expect(notes[0],10,10,60,100);
    original();sr_cancel(&rec);clear_rec();
    c.grid=120;assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    input(1919,1,60,100);assert(sr_advance(&rec,1920)==0);sr_stop(&rec);
    assert(sr_take(&rec,SR_LAST,&notes,&n)==0&&n==1);expect(notes[0],1800,1,60,100);
    sr_cancel(&rec);clear_rec();c.grid=0;c.bpm=137;c.bars=32;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    for(unsigned i=0;i<1000;i++)assert(sr_elapsed(&rec,1000)==0);
    assert(rec.tick==1096&&rec.frac==0);
    sr_cancel(&rec);balanced();clear_rec();c.bars=1;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==0);
    input(10,1,60,100);input(20,2,60,90);
    assert(sr_release_source(&rec,30,1)==0);
    input(70,2,60,0);sr_stop(&rec);
    assert(sr_take(&rec,SR_CURRENT,&notes,&n)==0&&n==2);
    expect(notes[0],10,20,60,100);expect(notes[1],20,50,60,90);
    sr_cancel(&rec);balanced();
    printf("Explicit capacity failure, quantization at final grid, fractional clock passed\n");
}
int main(void){
    single();overdub();replace();backing();limits();
    printf("Recording state %zu B (includes backing player); two 2048-note take buffers %zu B\n",sizeof rec,sizeof a+sizeof b);
    return 0;
}
