/* REC sample clock: same fractional PPQN arithmetic as the SONG consumer.
 * Only audio advances it; the main loop owns capture buffers and flash.
 * A SINGLE take ends before dispatching any event at the exclusive end. */
#ifndef STUDIO_REC_CLOCK_H
#define STUDIO_REC_CLOCK_H
#include "music.h"
#define RC_DEN (22050u*60u)
typedef struct {
    uint32_t rate,frac,limit,next_beat;
    volatile uint32_t tick;
    volatile uint8_t started,done;
} rc_clock;
static void rc_init(rc_clock *c,unsigned bpm,unsigned countin,unsigned bars,int single){
    memset(c,0,sizeof *c);c->rate=bpm*480u;
    c->limit=single?(uint32_t)(countin+bars)*SM_BAR:0xf0000000u;
}
static unsigned rc_step(rc_clock *c,unsigned frames){
    uint32_t target=c->tick;unsigned click=0;
    if(c->done)return 0;
    if(c->started){uint32_t f=c->frac+frames*c->rate;target+=f/RC_DEN;c->frac=f%RC_DEN;}
    else c->started=1;
    if(target>=c->limit){c->tick=c->limit;c->done=1;return 0;}
    if(target>=c->next_beat){
        click=c->next_beat%SM_BAR?1u:2u;c->next_beat+=480u;
    }
    c->tick=target;return click;
}
#endif
