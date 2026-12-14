/* SPDX-License-Identifier: GPL-3.0-only
 * Produce wire fixtures with the actual C serializers for JS parity tests. */
#include <assert.h>
#include <stdio.h>
#include "../generative/database.h"
static void write_file(const char *path,const uint8_t *b,size_t n){
    FILE *f=fopen(path,"wb");assert(f);assert(fwrite(b,1,n,f)==n);assert(!fclose(f));
}
int main(int argc,char **argv){
    assert(argc==4);
    uint8_t b[7000];size_t n;
    gg_note a[]={{0,120,60,100},{120,120,60,90}},c[]={{240,240,65,80}},drum[]={{0,48,36,110}};
    gp_pattern p={.name="Alpha",.bpm=90,.bars=1,.beats=1,.unit=4,
        .tracks={{a,2,2},{c,1,1},{0,0,0},{drum,1,1}}};
    assert(!gp_encode(&p,b,sizeof b,&n));write_file(argv[1],b,n);
    p.name[0]='B';p.beats=3;p.unit=8;a[0].pitch=67;a[1].pitch=67;
    assert(!gp_encode(&p,b,sizeof b,&n));write_file(argv[2],b,n);
    gb_row rows[]={{1,2,0,0},{2,1,60,12}};
    gb_song song={.name="Arrangement",.bpm=120,.passes=2,.count=2,.rows=rows};
    assert(!gb_song_encode(&song,b,sizeof b,&n));write_file(argv[3],b,n);
    return 0;
}
