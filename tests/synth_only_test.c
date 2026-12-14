/* Production synth-only dispatch and preset inventory. */
#define main hostsim_main
#include "hostsim.c"
#undef main
#include "../firmware/src/mashina_synth_factory_records.h"
int main(void)
{
    uint8_t record[304];
    const uint32_t retired[]={1,10,15,19,20};
    for(uint32_t i=0;i<5;i++){
        uint32_t e=retired[i];
        if(eng_ok(e)||eng_live(e)!=ENGI_ANALOG||ENGINES[e]!=&ENG_GONE)return 1;
    }
    for(uint32_t i=0;i<NENG_SHOWN;i++)if(!eng_ok(eng_vis(i))||eng_retired_drum(eng_vis(i)))return 2;
    for(uint32_t i=0;i<NPART;i++)if(eng_retired_drum(TRK_DEF[i][0]))return 3;
    for(uint32_t i=0;i<96;i++)if(mashina_factory_decode(i,record)||!eng_ok(record[2]))return 4;
    puts("PASS: synth-only dispatch, startup and 96 factory records");return 0;
}
