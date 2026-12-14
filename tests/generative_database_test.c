/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/database.h"
typedef struct {uint8_t b[SS_PHYS*SS_PAGE];int cut,ops;} nor;
static nor flash,base;
static ss_store store;
static uint8_t buf[9000];
static gg_note notes[4][256],loaded[4][256];
static int rd(void *c,uint32_t o,void *d,uint32_t n){nor *f=c;if(o>sizeof f->b||n>sizeof f->b-o)return -1;memcpy(d,f->b+o,n);return 0;}
static int er(void *c,uint8_t p){nor *f=c;assert(p<SS_PHYS);int fail=++f->ops==f->cut;memset(f->b+p*SS_PAGE,255,fail?SS_PAGE/2:SS_PAGE);return fail?-1:0;}
static int pr(void *c,uint32_t o,const void *d,uint32_t n){nor *f=c;const uint8_t *p=d;assert(n&&n<=256&&(o&255)+n<=256&&o+n<=sizeof f->b);int fail=++f->ops==f->cut;if(fail)n/=2;for(unsigned i=0;i<n;i++){assert((f->b[o+i]&p[i])==p[i]);f->b[o+i]&=p[i];}return fail?-1:0;}
static ss_io io={&flash,rd,er,pr};
int main(void){
    memset(&flash,255,sizeof flash);flash.ops=0;flash.cut=-1;
    assert(gb_open(&store,io)==SS_BAD&&flash.ops==0);
    assert(!ss_format(&store,io));
    gp_pattern p={.name="Four tracks",.bpm=120,.bars=2,.beats=4,.unit=4},q={0};
    gf_profile prof={.name="Profile",.global={42,0,GG_MINOR,2,4,4,40,80,20,0,0},.bpm=120},out={0};
    for(unsigned t=0;t<4;t++){
        p.tracks[t]=(gg_buffer){notes[t],256,16};
        q.tracks[t]=(gg_buffer){loaded[t],256,0};
        prof.part[t]=(gg_part){GG_BASS,36,60,80,30,75,95,15,50,35,40,15,35};
        for(unsigned i=0;i<16;i++)notes[t][i]=(gg_note){(uint16_t)(120*i),100,(uint8_t)(36+t*12+i%5),95};
    }
    assert(!gb_save_pattern(&store,1,&p,buf,sizeof buf));
    assert(!gb_save_profile(&store,1,&prof));
    gb_row rows[]={{1,2,0,0},{1,1,130,12}},copy[2];
    gb_song song={.name="Arrangement",.bpm=110,.passes=2,.count=2,.rows=rows},s={0};
    assert(!gb_save_song(&store,1,&song,buf,sizeof buf));
    rows[1].pattern=999;assert(gb_save_song(&store,2,&song,buf,sizeof buf)==SS_MISSING);rows[1].pattern=1;
    assert(!gb_open(&store,io));
    assert(!gb_load_song(&store,1,&s,copy,2,buf,sizeof buf)&&s.count==2&&s.passes==2&&copy[1].transpose==12);
    assert(!gb_load_profile(&store,1,&out)&&out.global.seed==42);
    assert(gb_delete(&store,GB_PATTERN,1)==SS_BUSY);
    assert(!gb_load_pattern(&store,1,&q,buf,sizeof buf));
    for(unsigned t=0;t<4;t++)assert(q.tracks[t].count==16&&!memcmp(notes[t],loaded[t],16*sizeof(gg_note)));
    base=flash; p.bpm=144; flash.ops=0;
    assert(!gb_save_pattern(&store,1,&p,buf,sizeof buf));int ops=flash.ops;
    for(int cut=1;cut<=ops;cut++){
        flash=base;flash.ops=0;flash.cut=cut;assert(!gb_open(&store,io));
        assert(gb_save_pattern(&store,1,&p,buf,sizeof buf)==SS_IO);
        flash.cut=-1;assert(!gb_open(&store,io));
        assert(!gb_load_pattern(&store,1,&q,buf,sizeof buf));assert(q.bpm==120||q.bpm==144);
        assert(!gb_load_profile(&store,1,&out)&&out.global.seed==42);
        assert(!gb_load_song(&store,1,&s,copy,2,buf,sizeof buf));
    }
    assert(!gb_delete(&store,GB_SONG,1)&&!gb_delete(&store,GB_PATTERN,1));
    assert(!gb_delete(&store,GB_PROFILE,1));
    unsigned count=0;
    for(unsigned id=1;id<1000;id++){
        int rc=gb_save_pattern(&store,(uint16_t)id,&p,buf,sizeof buf);
        if(rc==SS_FULL)break;
        assert(!rc);count++;
    }
    gb_stats stats;assert(!gb_measure(&store,&stats)&&stats.patterns==count);
    assert(stats.used+stats.free==SS_BYTES&&count>600);
    printf("GEN database: %d power cut positions, %u patterns of 64 notes, %u bytes used, %u free; store %zu bytes\n",ops,count,stats.used,stats.free,sizeof store);
    return 0;
}
