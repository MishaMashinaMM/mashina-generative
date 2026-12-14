/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/pattern.h"
#define N 512u
static gg_note src[GG_TRACKS][N],dst[GG_TRACKS][N];
static uint8_t wire[GP_HEADER+GG_TRACKS*N*6],bad[sizeof wire];
int main(void){
    gg_global g={101,0,GG_MINOR,4,3,4,60,80,0,0,0};
    gg_harmony h;
    gg_part part={GG_BASS,36,84,65,70,80,90,40,0,0,0,0,0};
    gp_pattern p={.name="Trial 1",.bpm=107,.bars=4,.beats=3,.unit=4},q={0};
    size_t n=0,t,k,total;unsigned modes;
    assert(!gg_harmonize(&g,&h));
    for(t=0;t<GG_TRACKS;t++){
        p.tracks[t]=(gg_buffer){src[t],N,0};q.tracks[t]=(gg_buffer){dst[t],N,0};
        part.role=(uint8_t)(t==3?GG_DRUMS:GG_BASS+t);
        assert(!gg_generate_track(&g,&h,&part,(unsigned)t,&p.tracks[t]));
    }
    assert(!gp_plan(&p,&total,&modes));
    assert(!gp_encode(&p,wire,sizeof wire,&n)&&n==total);
    assert(!gp_decode(&q,wire,n));
    assert(!strcmp(p.name,q.name)&&p.bpm==q.bpm&&p.bars==q.bars&&p.beats==q.beats&&p.unit==q.unit);
    for(t=0;t<GG_TRACKS;t++){
        assert(p.tracks[t].count==q.tracks[t].count);
        assert(!memcmp(src[t],dst[t],p.tracks[t].count*sizeof(gg_note)));
    }
    for(k=0;k<n;k++)assert(gp_decode(&q,wire,k)!=GG_OK);
    memcpy(bad,wire,n);bad[2]=2;assert(gp_decode(&q,bad,n)==GG_INVALID);
    memcpy(bad,wire,n);bad[33]=1;assert(gp_decode(&q,bad,n)==GG_INVALID);
    memcpy(bad,wire,n);bad[n]=0;assert(gp_decode(&q,bad,n+1)==GG_INVALID);
    q.tracks[0].capacity=0;assert(gp_decode(&q,wire,n)==GG_FULL&&q.tracks[0].count==p.tracks[0].count);
    q.tracks[0].capacity=N;
    bad[0]=42;assert(gp_encode(&p,bad,n-1,&total)==GG_FULL&&bad[0]==42);
    for(t=0;t<GG_TRACKS;t++)p.tracks[t].count=0;
    p.tracks[0].count=1;src[0][0]=(gg_note){100,50,60,100};
    p.tracks[1].count=1;src[1][0]=(gg_note){5000,200,65,95};
    assert(!gp_plan(&p,&total,&modes)&&modes==1u);
    assert(!gp_encode(&p,wire,sizeof wire,&n)&&!gp_decode(&q,wire,n));
    assert(q.tracks[1].notes[0].start==5000&&q.tracks[1].notes[0].dur==200);
    puts("GENERATIVE four-track pattern codec: round trip, adaptive encoding and invalid/truncated record checks passed");
    return 0;
}
