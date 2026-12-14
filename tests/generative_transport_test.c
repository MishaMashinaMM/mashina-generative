/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/transport.h"
static gt_event events[64];
typedef struct { unsigned on,off,by_track[4],active[4][128]; } counter;
static void receive(void *ctx,unsigned t,unsigned p,unsigned v){
    counter *c=ctx;assert(t<4&&p<128);
    if(v){assert(!c->active[t][p]);c->active[t][p]=1;c->on++;c->by_track[t]++;}
    else {assert(c->active[t][p]);c->active[t][p]=0;c->off++;}
}
int main(void){
    gt_event share_events[4]={gt_pack(0,0,60,100),gt_pack(1,1,60,90),gt_pack(2,0,60,0),gt_pack(3,1,60,0)};
    gt_image share={share_events,4,4,4,120};
    gt_route share_routes[4]={{1,0,0},{1,0,0},{3,0,0},{10,0,0}};
    assert(!gt_midi_compatible(&share,share_routes));
    share_routes[1].channel=2;assert(gt_midi_compatible(&share,share_routes));
    share_routes[1].channel=1;
    share_events[1]=gt_pack(1,0,60,0);share_events[2]=gt_pack(1,1,60,90);
    assert(gt_midi_compatible(&share,share_routes));

    assert(sizeof(gt_event)==4);
    for(unsigned t=0;t<4;t++)for(unsigned p=0;p<128;p++)for(unsigned v=0;v<128;v++){
        gt_event e=gt_pack(65535,t,p,v);assert(e.tick==65535&&gt_track(e)==t&&gt_pitch(e)==p&&gt_vel(e)==v);
    }
    gg_note a[]={{0,120,60,100},{120,120,60,90},{360,120,67,80}},b[]={{0,480,48,110}};
    gp_pattern p={.name="Clock",.bpm=120,.bars=1,.beats=1,.unit=4,
        .tracks={{a,3,3},{b,1,1},{0,0,0},{0,0,0}}};
    gt_route route[4]={{1,0,0},{2,0,12},{3,0,0},{10,0,0}};
    gt_image im={events,64,0,0,0};gt_clock c={0};counter count={0};
    assert(!gt_prepare(&im,&p,route)&&im.count==8&&im.length==480);
    assert(events[0].tick==0&&gt_track(events[0])==0&&gt_pitch(events[1])==60);
    assert(events[2].tick==120&&!gt_vel(events[2])&&gt_vel(events[3]));
    assert(!gt_start(&c,&im,48000,3,receive,&count)&&count.on==2);
    for(unsigned i=0;i<3*24000u/100u;i++)assert(!gt_advance(&c,100,receive,&count));
    assert(!c.running&&count.on==12&&count.off==12&&count.by_track[1]==3);
    assert(!gt_start(&c,&im,44100,0,receive,&count));
    for(unsigned i=0;i<44100u;i+=100u)assert(!gt_advance(&c,100,receive,&count));
    assert(c.running&&c.tick==0&&c.phase==0);
    gt_stop(&c,receive,&count);assert(count.on==count.off);
    route[1].mute=1;assert(!gt_prepare(&im,&p,route)&&im.count==6);
    im.capacity=1;assert(gt_prepare(&im,&p,route)==GG_FULL&&im.count==6);
    im.capacity=64;a[1].start=119;assert(gt_prepare(&im,&p,route)==GG_INVALID);
    puts("Four-track transport: ordering, transpose, mute, exact phase, repeat and stop passed");
    return 0;
}
