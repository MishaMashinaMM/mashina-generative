/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/song_play.h"
static uint8_t nor[SS_PHYS*SS_PAGE],wire[7000];
static unsigned reads,notes_on,notes_off,track_on[4],pitch_on[128],active[4][128];
static ss_store store;
static gg_note notes[4][256],decoded[4][256];
static gt_event events[2][2048];
static gs_player player;
static int rd(void *c,uint32_t o,void *d,uint32_t n){(void)c;reads++;if(o>sizeof nor||n>sizeof nor-o)return -1;memcpy(d,nor+o,n);return 0;}
static int er(void *c,uint8_t p){(void)c;assert(p<SS_PHYS);memset(nor+p*SS_PAGE,255,SS_PAGE);return 0;}
static int pr(void *c,uint32_t o,const void *d,uint32_t n){(void)c;const uint8_t *p=d;assert(n&&n<=256&&(o&255)+n<=256&&o+n<=sizeof nor);for(unsigned i=0;i<n;i++){assert((nor[o+i]&p[i])==p[i]);nor[o+i]&=p[i];}return 0;}
static void sink(void *c,unsigned t,unsigned p,unsigned v){(void)c;assert(t<4&&p<128);if(v){assert(!active[t][p]);active[t][p]=1;notes_on++;track_on[t]++;pitch_on[p]++;}else{assert(active[t][p]);active[t][p]=0;notes_off++;}}
static void zero(void){notes_on=notes_off=0;memset(track_on,0,sizeof track_on);memset(pitch_on,0,sizeof pitch_on);memset(active,0,sizeof active);}
int main(void){
    ss_io io={0,rd,er,pr};memset(nor,255,sizeof nor);assert(!ss_format(&store,io));
    gp_pattern pat={.name="Song test",.bpm=80,.bars=1,.beats=1,.unit=4},scratch={0};
    for(unsigned t=0;t<4;t++){
        notes[t][0]=(gg_note){0,480,(uint8_t)(t==3?36:60+t),100};
        pat.tracks[t]=(gg_buffer){notes[t],256,1};scratch.tracks[t]=(gg_buffer){decoded[t],256,0};
    }
    assert(!gb_save_pattern(&store,1,&pat,wire,sizeof wire));
    notes[0][0].pitch=65;assert(!gb_save_pattern(&store,2,&pat,wire,sizeof wire));
    gb_row rows[]={{1,2,0,0},{2,1,60,12}};
    gb_song song={.name="Song",.bpm=120,.passes=2,.count=2,.rows=rows};
    gt_route routes[4]={{1,0,0},{2,0,0},{3,1,0},{10,0,0}};
    player.image[0]=(gt_image){events[0],2048,0,0,0};player.image[1]=(gt_image){events[1],2048,0,0,0};
    assert(!gs_prepare(&player,&store,&song,routes,8,&scratch,wire,sizeof wire));
    assert(player.prepared&&!player.running&&!notes_on);
    unsigned before_start=reads;
    assert(!gs_begin(&player,48000,sink,0)&&reads==before_start);
    unsigned frames=0;
    while(player.running){
        assert(!gs_prefetch(&player,&scratch,wire,sizeof wire));
        unsigned before=reads;
        assert(!gs_advance(&player,100,sink,0)&&reads==before);
        frames+=100;assert(frames<=192000);
    }
    assert(frames==192000&&notes_on==18&&notes_off==18);
    assert(track_on[3]==6&&track_on[2]==0&&pitch_on[36]==6&&pitch_on[77]==2);
    zero();song.loop=1;assert(!gs_start(&player,&store,&song,routes,8,48000,&scratch,wire,sizeof wire,sink,0));
    /* Without foreground service, first prefetched row plays, then stop
     * cleanly at the following boundary rather than reading flash in ISR. */
    unsigned before=reads;int rc=0;
    for(unsigned i=0;i<1000&&player.running;i++)rc=gs_advance(&player,100,sink,0);
    assert(rc==GS_UNDERRUN&&reads==before&&!player.running&&notes_on==notes_off);
    zero();song.count=1;song.loop=0;song.passes=3;
    assert(!gs_start(&player,&store,&song,routes,8,44100,&scratch,wire,sizeof wire,sink,0));
    frames=0;while(player.running){assert(!gs_advance(&player,100,sink,0));frames+=100;assert(frames<=132300);}
    assert(frames==132300&&notes_on==18&&notes_off==18);
    zero();song.count=2;song.loop=1;
    assert(!gs_start(&player,&store,&song,routes,8,48000,&scratch,wire,sizeof wire,sink,0));
    store.cur.gen++;assert(gs_prefetch(&player,&scratch,wire,sizeof wire)==GS_CHANGED);
    gs_stop(&player,sink,0);assert(notes_on==notes_off);
    printf("Song transport: repeats, BPM changes, transpose, drums, mute, underrun and no audio flash reads passed; player state %zu bytes\n",sizeof player);
    return 0;
}
