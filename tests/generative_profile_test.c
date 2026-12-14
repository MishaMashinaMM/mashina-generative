/* SPDX-License-Identifier: GPL-3.0-only */
#include <assert.h>
#include <stdio.h>
#include "../generative/profile.h"
#define CAP 512u
static gg_note a[GG_TRACKS][CAP],old[GG_TRACKS][CAP];
int main(void){
    gf_profile p={.name="Dorian study",.global={123,2,GG_DORIAN,4,4,4,50,80,25,0,60},.bpm=115};
    gf_profile q={0};uint8_t wire[GF_BYTES],check[GF_BYTES];gg_harmony h;gg_buffer b[GG_TRACKS];
    size_t old_count[GG_TRACKS];unsigned t;
    for(t=0;t<GG_TRACKS;t++){
        p.part[t]=(gg_part){(uint8_t)(t==3?GG_DRUMS:GG_BASS+t),36,84,85,65,75,100,25,50,40,30,20,50};
        p.variant[t]=t;
        b[t]=(gg_buffer){a[t],CAP,0};
    }
    assert(!gf_encode(&p,wire,sizeof wire)&&!gf_decode(&q,wire,sizeof wire));
    assert(!gf_encode(&q,check,sizeof check)&&!memcmp(wire,check,sizeof wire));
    assert(!gg_harmonize(&q.global,&h));
    assert(!gf_generate(&q,&h,15,b));
    for(t=0;t<GG_TRACKS;t++){assert(b[t].count);old_count[t]=b[t].count;memcpy(old[t],a[t],b[t].count*sizeof(gg_note));}
    q.locks=5;q.variant[1]++;
    b[3].capacity=0;
    assert(gf_generate(&q,&h,15,b)==GG_FULL);
    for(t=0;t<GG_TRACKS;t++)assert(old_count[t]==b[t].count&&!memcmp(old[t],a[t],b[t].count*sizeof(gg_note)));
    b[3].capacity=CAP;
    assert(!gf_generate(&q,&h,15,b));
    for(t=0;t<GG_TRACKS;t++)if(t!=1)assert(old_count[t]==b[t].count&&!memcmp(old[t],a[t],b[t].count*sizeof(gg_note)));
    assert(b[1].count!=old_count[1]||memcmp(old[1],a[1],b[1].count*sizeof(gg_note)));
    wire[3]=255;assert(gf_decode(&q,wire,sizeof wire)==GG_INVALID);
    assert(q.locks==5);
    puts("GENERATION profile round trip, track locks and atomic capacity checks passed");return 0;
}
