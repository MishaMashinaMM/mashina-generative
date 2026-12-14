#define main old_core_probe_main
#include "studio_core_probe.c"
#undef main
#include "../studio/record.h"
#include "../studio/song_clock.h"
#include "../studio/rec_clock.h"
static sr_rec rec;
static sm_note a[2048],b[2048];
static uint8_t live[2*SP_ACTIVE+1];
static void rsink(void *ctx,uint32_t tick,uint8_t t,uint8_t ch,uint8_t p,uint8_t v,uint16_t tok){
    (void)ctx;(void)tick;(void)t;(void)ch;(void)p;
    assert(tok>SP_ACTIVE&&tok<=2*SP_ACTIVE);
    if(v){assert(!live[tok]);live[tok]=1;}else{assert(live[tok]);live[tok]=0;}
}
static void balanced(void){for(unsigned i=1;i<=2*SP_ACTIVE;i++)assert(!live[i]);}
static void clear_rec(void){balanced();memset(&rec,0,sizeof rec);}
static sr_config config(uint8_t mode){sr_config c={0};c.motif=1;c.bpm=120;c.bars=1;c.mode=mode;c.channel=1;return c;}
static rc_clock audio;
static sq_clock q;
static uint64_t frame;
static unsigned clicks,onsets,releases;
static uint8_t gates[6][128];
static void emit(void *ctx,unsigned t,unsigned ch,unsigned p,unsigned v){
    (void)ctx;(void)ch;assert(t!=2);assert(audio.tick>=SM_BAR);
    if(v){gates[t][p]++;onsets++;}else{assert(gates[t][p]);gates[t][p]--;releases++;}
}
static void synchronized(unsigned mode){
    sm_note initial={0,100,48,90};sm_note phrase[]={{0,480,48,80},{480,480,52,100},{960,480,55,110},{1440,480,57,100}};
    sr_config c=config((uint8_t)mode);sm_song m;unsigned last_pass=0;
    fresh();motif(1,1,&initial,1);motif(4,1,phrase,4);
    assert(sm_save_song(&store,1,big,song_payload(big,1,4))==SS_OK);
    clear_rec();c.back_song=1;c.back_first=0;c.back_last=1;c.track=2;c.countin=1;c.external_backing=1;
    assert(sr_start(&rec,&store,&c,a,b,2048,rsink,0)==SS_OK);
    m=rec.back_song;m.play_count=SM_PLAY_LOOP;m.t[2].mute=1;
    assert(sq_start_delayed(&q,&rec.backing,&store,&m,0,1,0,0,SM_BAR,1)==SS_OK);
    assert(q.state==SQ_IDLE);
    rc_init(&audio,rec.cfg.bpm,1,1,mode==SR_SINGLE);q.state=SQ_RUN;
    clicks=onsets=releases=0;memset(gates,0,sizeof gates);
    for(frame=0;frame<22050ull*7u;frame+=32){
        unsigned click=rc_step(&audio,32);
        if(click){uint64_t expected=(uint64_t)clicks*11025u;assert(frame>=expected&&frame-expected<32u);clicks++;}
        if(audio.done)break;
        if(frame%2208u==0)assert(sq_fill(&q)==SS_OK);
        assert(sq_step(&q,32,emit,0)==SS_OK&&q.tick==audio.tick);
        if(audio.tick<SM_BAR)assert(!onsets);
        assert(sr_advance(&rec,audio.tick)==SS_OK);
        if(rec.state==SR_RECORD&&rec.passes!=last_pass){last_pass=rec.passes;}
        if(audio.tick==0||audio.tick<SM_BAR)continue;
        if(audio.tick>=SM_BAR+120u&&rec.order==0){
            assert(sr_input(&rec,rec.tick,1,1,64,100)==SS_OK);
            assert(sr_input(&rec,rec.tick,1,1,64,0)==SS_OK);
        }
    }
    assert(sr_advance(&rec,audio.tick)==SS_OK);
    if(mode==SR_SINGLE)assert(audio.done&&rec.state==SR_REVIEW&&clicks==8&&onsets==20);
    else{assert(!audio.done&&rec.passes>=2&&onsets>=40);sr_stop(&rec);}
    /* External backing owns its own gates, not the portable recorder.
     * Old-note previews (if any) still use the existing take path. */
    q.accept=0;q.state=SQ_IDLE;sp_stop(&rec.backing);balanced();
    sr_cancel(&rec);printf("REC mode %u: synchronized sample clock, count-in, backing exclusion and capture passed\n",mode);
}
int main(void){synchronized(SR_SINGLE);synchronized(SR_OVERDUB);synchronized(SR_REPLACE);return 0;}
