#define main studio_core_fixture_main
#include "studio_core_probe.c"
#undef main
#include "../studio/song_clock.h"
static sq_clock clockq;
static unsigned pos,passes,expected_passes;
static uint64_t frame;
static uint32_t origin,span;
static uint8_t gate[6][128];
static unsigned peak_q;
static void audio_sink(void *ctx,unsigned t,unsigned ch,unsigned p,unsigned v){
    (void)ctx;
    ev e=events[pos];
    uint64_t at=(uint64_t)passes*span+e.tick-origin;
    uint64_t sample=(at*SQ_DEN+137u*480u-1u)/(137u*480u);
    assert(frame>=sample&&frame-sample<32u);
    assert(e.t==t&&e.ch==ch&&e.p==p&&e.v==v);
    if(v)gate[t][p]++;else{assert(gate[t][p]);gate[t][p]--;}
    if(++pos==ne){pos=0;passes++;}
}
static void run(unsigned count,unsigned stall){
    sm_note n[]={{0,2000,48,99},{120,120,50,101},{1920,120,60,100},{2040,120,60,80},{7550,130,50,90}};
    sm_song s;uint16_t bars;unsigned old_reads,rc;
    fresh();motif(1,4,n,5);
    assert(sm_save_song(&store,1,big,song_payload(big,2,1))==0);
    assert(sm_sopen(&store,1,&s)==0&&sm_validate_song(&store,&s,&bars)==0&&bars==8);
    s.bpm=137;s.play_count=(uint8_t)count;
    reset_events();assert(sp_start_prepared(&player,&store,&s,1,bars,6,sink,0)==SS_OK);
    assert(sp_advance(&player,bars*SM_BAR)==SS_OK);no_owned();
    origin=SM_BAR;span=(bars-1u)*SM_BAR;pos=passes=peak_q=0;memset(gate,0,sizeof gate);
    assert(sq_start(&clockq,&player,&store,&s,1,bars,0,0)==SS_OK);
    expected_passes=count>1?count:count==1?3:1;
    for(frame=0;clockq.state==SQ_RUN;frame+=32){
        /* UI may stall for 100 ms, but the audio thread never reads flash. */
        if(!stall&&frame%2208u==0)assert(sq_fill(&clockq)==SS_OK);
        old_reads=reads;rc=sq_step(&clockq,32,audio_sink,0);assert(reads==old_reads);
        if(stall){if(rc)break;}else assert(rc==SS_OK);
        if(sq_used(&clockq)>peak_q)peak_q=sq_used(&clockq);
        if(count==SM_PLAY_LOOP&&passes>=expected_passes)break; /* stop after three complete passes */
        assert(frame<22050ull*60u*5u);
    }
    if(stall){assert(clockq.state==SQ_ERROR&&rc==SS_BUSY);}
    else if(count!=SM_PLAY_LOOP){assert(clockq.state==SQ_DONE&&passes==expected_passes&&pos==0);
        for(unsigned t=0;t<6;t++)for(unsigned p=0;p<128;p++)assert(!gate[t][p]);}
    else assert(passes>=expected_passes);
    clockq.accept=0;clockq.state=SQ_IDLE;sp_stop(&player);
    printf("SONG clock mode %u: %s, peak queue %u, no ISR flash reads\n",count,stall?"underrun detected":"timing and note order passed",peak_q);
}
int main(void){
    assert(sq_after(5,0xfffffff0u)&&!sq_after(0xfffffff0u,5));
    run(0,0);run(3,0);run(1,0);run(0,1);
    return 0;
}
