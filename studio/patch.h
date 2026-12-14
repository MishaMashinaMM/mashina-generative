/* STUDIO portable instrument patch. Signed values fit one byte.
 * Preset IDs remain distinct from per-song editable snapshots.
 */
#ifndef STUDIO_PATCH_H
#define STUDIO_PATCH_H
#define ST_PATCH_N 18u
#define ST_PATCH_BANK 8u
typedef struct {int8_t v[ST_PATCH_N];} st_patch;
static const char *const st_names[ST_PATCH_BANK]={"ACID BASS","SOFT TRI","PULSE LEAD","WARM PAD","SINE PLUCK","OCTAVE PWM","DARK BASS","NOISY KEYS"};
static const st_patch st_bank[ST_PATCH_BANK]={
    {{0,6,18,0,66,22,0,0,35,92,24,0,0,0,0,0,0,0}},
    {{2,0,0,0,127,0,0,14,36,105,44,0,0,0,0,0,0,0}},
    {{1,8,32,0,105,12,0,0,28,112,20,0,0,0,0,0,0,0}},
    {{0,9,48,4,79,12,0,55,55,100,75,0,0,0,0,0,0,0}},
    {{3,0,0,0,127,0,0,0,40,0,30,0,0,0,0,0,0,0}},
    {{4,7,24,0,92,18,12,2,48,95,35,0,0,0,0,0,0,0}},
    {{0,5,55,12,45,50,-12,0,35,65,18,0,0,0,0,0,0,0}},
    {{2,0,12,24,94,0,12,3,54,66,40,0,0,0,0,0,0,0}}
};
static const int8_t st_lo[ST_PATCH_N]={0,0,0,0,0,0,-36,0,0,0,0,0,-64,-64,0,0,0,0};
static const int8_t st_hi[ST_PATCH_N]={4,127,127,127,127,127,36,127,127,127,127,127,63,63,127,127,127,127};
static void st_default(st_patch *p,unsigned track,unsigned id){
    unsigned i;
    if(track==5){for(i=0;i<ST_PATCH_N;i++)p->v[i]=0;}
    else *p=st_bank[id<ST_PATCH_BANK?id:0];
}
static int st_valid(const st_patch *p,unsigned track){
    unsigned i;
    for(i=0;i<ST_PATCH_N;i++)
        if(p->v[i]<st_lo[i]||p->v[i]>st_hi[i]||(track==5&&i<14&&p->v[i]))return 0;
    return 1;
}
#endif
