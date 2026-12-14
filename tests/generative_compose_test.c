/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../generative/compose.h"
#define CAP 2048u
static gg_note a[CAP],b[CAP];
static void verify(const gg_global *g,const gg_harmony *h,const gg_part *p,const gg_buffer *v){
    size_t i; unsigned last=0;
    for(i=0;i<v->count;i++){
        gg_note n=v->notes[i];unsigned k,ok=0;
        assert(n.start>=last&&n.start<h->length&&n.dur&&n.dur<=h->length-n.start);
        assert(n.pitch<128&&n.vel>0&&n.vel<128);
        if(p->role==GG_DRUMS)assert(n.pitch==36||n.pitch==38||n.pitch==42||n.pitch==46);
        else{
            assert(n.pitch>=p->low&&n.pitch<=p->high);
            for(k=0;k<7;k++)ok|=(n.pitch%12u)==((g->root+gg_scales[g->scale][k])%12u);
            assert(ok);
        }
        last=n.start;
    }
}
int main(void){
    gg_global g={42,2,GG_DORIAN,4,4,4,60,75};
    gg_part p={GG_LEAD,48,84,75,40,80,95,30};
    gg_harmony h,h2;
    gg_buffer x={a,CAP,0},y={b,CAP,0};
    unsigned seed,role,t,scale,unit;
    assert(sizeof(gg_note)==6);
    assert(!gg_harmonize(&g,&h));
    assert(!gg_harmonize(&g,&h2)&&!memcmp(&h,&h2,sizeof h));
    assert(!gg_generate_track(&g,&h,&p,0,&x)&&x.count);
    assert(!gg_generate_track(&g,&h,&p,0,&y)&&x.count==y.count&&!memcmp(a,b,x.count*sizeof *a));
    assert(!gg_generate_track(&g,&h,&p,1,&y));
    assert(x.count!=y.count||memcmp(a,b,x.count*sizeof *a));
    y.capacity=0;y.count=123;b[0]=(gg_note){77,66,55,44};
    assert(gg_generate_track(&g,&h,&p,0,&y)==GG_FULL&&y.count==123&&b[0].start==77);
    y.capacity=CAP;
    for(seed=0;seed<80;seed++)for(scale=0;scale<GG_SCALE_N;scale++)for(unit=4;unit<=8;unit+=4){
        g.seed=seed;g.scale=(uint8_t)scale;g.root=seed%12;g.unit=(uint8_t)unit;g.beats=3+seed%5;g.bars=1+seed%8;
        g.changes=seed%101;g.harmony=(seed*7)%101;
        assert(!gg_harmonize(&g,&h));
        for(role=0;role<GG_ROLE_N;role++)for(t=0;t<GG_TRACKS;t++){
            p.role=(uint8_t)role;p.density=(seed*11)%101;p.playfulness=(seed*13)%101;
            p.gate=1+seed%100;p.dynamics=seed%101;
            assert(!gg_generate_track(&g,&h,&p,t,&x));
            verify(&g,&h,&p,&x);
            assert(!gg_generate_track(&g,&h,&p,t,&y));
            assert(x.count==y.count&&!memcmp(a,b,x.count*sizeof *a));
            if(!p.density||!role)assert(!x.count);
        }
    }
    g.bars=32;g.beats=12;g.unit=4;assert(gg_harmonize(&g,&h)==GG_INVALID);
    puts("GENERATIVE composition core: deterministic, bounded, scale/meter and role checks passed");
    return 0;
}
