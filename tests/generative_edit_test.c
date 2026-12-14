/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/runtime.h"
#include "../generative/database.h"
static gr_workspace a,b;
static gg_note old[4][GR_NOTES];
static size_t counts[4];
static void snapshot(const gr_workspace *w){
    for(unsigned t=0;t<4;t++){counts[t]=w->pattern.tracks[t].count;memcpy(old[t],w->pattern.tracks[t].notes,counts[t]*sizeof(gg_note));}
}
static int same_track(const gr_workspace *w,unsigned t){
    return w->pattern.tracks[t].count==counts[t]&&!memcmp(w->pattern.tracks[t].notes,old[t],counts[t]*sizeof(gg_note));
}
static void compare(const gr_workspace *x,const gr_workspace *y){
    assert(x->image.count==y->image.count&&!memcmp(x->events,y->events,x->image.count*sizeof(gt_event)));
    for(unsigned t=0;t<4;t++)assert(x->pattern.tracks[t].count==y->pattern.tracks[t].count&&!memcmp(x->pattern.tracks[t].notes,y->pattern.tracks[t].notes,x->pattern.tracks[t].count*sizeof(gg_note)));
}
int main(void){
    gf_profile p=gr_defaults();
    assert(!gr_generate(&a,&p,15)&&!gr_generate(&b,&p,15));snapshot(&a);
    a.profile.locks=b.profile.locks=4;
    assert(!gr_mutate(&a,15,0));for(unsigned t=0;t<4;t++)assert(same_track(&a,t));
    assert(!gr_mutate(&a,3,50)&&!gr_mutate(&b,3,50));compare(&a,&b);
    assert(same_track(&a,2)&&same_track(&a,3));assert(!same_track(&a,0)||!same_track(&a,1));
    /* Half the bars in each selected track are retained byte for byte. */
    for(unsigned t=0;t<2;t++){
        unsigned unchanged=0;
        for(unsigned bar=0;bar<4;bar++){
            unsigned lo=bar*a.harmony.bar_ticks,hi=lo+a.harmony.bar_ticks;
            size_t x=0,y=0,n=0,m=0;
            while(x<counts[t]&&old[t][x].start<lo)x++;
            while(y<a.pattern.tracks[t].count&&a.pattern.tracks[t].notes[y].start<lo)y++;
            while(x+n<counts[t]&&old[t][x+n].start<hi)n++;
            while(y+m<a.pattern.tracks[t].count&&a.pattern.tracks[t].notes[y+m].start<hi)m++;
            if(n==m&&!memcmp(old[t]+x,a.pattern.tracks[t].notes+y,n*sizeof(gg_note)))unchanged++;
        }assert(unchanged>=2);
    }
    assert(!gr_variation(&a,15)&&!gr_variation(&b,15));compare(&a,&b);assert(same_track(&a,2));
    snapshot(&a);gg_harmony h=a.harmony;
    assert(!gr_continue(&a,2)&&!gr_continue(&b,2));compare(&a,&b);assert(a.pattern.bars==6);
    for(unsigned t=0;t<4;t++){assert(a.pattern.tracks[t].count>=counts[t]);assert(!memcmp(a.pattern.tracks[t].notes,old[t],counts[t]*sizeof(gg_note)));}
    assert(same_track(&a,2));assert(!memcmp(a.harmony.degree,h.degree,4)&&!memcmp(a.harmony.tones,h.tones,4));
    snapshot(&a);assert(gr_continue(&a,32)==GG_INVALID);for(unsigned t=0;t<4;t++)assert(same_track(&a,t));
    a.clock.running=1;assert(gr_mutate(&a,1,50)==GG_INVALID&&gr_continue(&a,1)==GG_INVALID);
    a.clock.running=0;
    unsigned selected=0;
    gg_note first=a.pattern.tracks[0].notes[0];size_t count=a.pattern.tracks[0].count;
    gg_note edited=first;edited.vel=1;
    assert(!gr_note_edit(&a,0,0,GR_NOTE_REPLACE,edited,&selected));
    assert(a.pattern.tracks[0].notes[selected].vel==1);
    assert(gr_note_edit(&a,0,selected,GR_NOTE_INSERT,edited,&selected)==GG_INVALID);
    assert(a.pattern.tracks[0].count==count);
    assert(!gr_note_edit(&a,0,selected,GR_NOTE_DELETE,edited,&selected));
    assert(a.pattern.tracks[0].count==count-1);
    assert(!gr_note_edit(&a,0,0,GR_NOTE_INSERT,first,&selected)&&a.pattern.tracks[0].count==count);
    gb_row rows[3];gb_song song={.name="Draft",.bpm=120,.passes=1,.rows=rows};
    assert(!gb_song_insert(&song,0,(gb_row){7,1,0,0},3));
    assert(!gb_song_insert(&song,0,(gb_row){2,2,90,12},3));
    assert(!gb_song_insert(&song,1,(gb_row){5,3,0,0},3));
    assert(song.count==3&&rows[0].pattern==2&&rows[1].pattern==5&&rows[2].pattern==7);
    assert(gb_song_insert(&song,3,(gb_row){1,1,0,0},3)==SS_FULL);
    assert(!gb_song_remove(&song,1)&&song.count==2&&rows[1].pattern==7);
    assert(gb_song_remove(&song,2)==SS_BAD);
    puts("Variation, mutation, continuation, manual note edits and song draft operations passed");
    return 0;
}
