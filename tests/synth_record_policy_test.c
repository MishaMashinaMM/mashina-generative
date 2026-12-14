/* Production record policy; legacy test suite remains separate. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#define __attribute__(x)
#define UP_HOST 1
#define MASHINA_SYNTH_ONLY 1
#include "../firmware/src/core.h"
#include "../firmware/src/upreset.c"
/* Use production storage geometry rather than duplicating wire constants.
 * No flash accesses are needed for this validation-only test. */
#define FELUCCA_LIB96 1
#include "../firmware/src/preset_library_store.c"
static int lib_flash_read(uint32_t off, void *dst, uint32_t n)
{ (void)off; (void)dst; (void)n; return -1; }
static int lib_flash_erase(uint32_t off)
{ (void)off; return -1; }
static int lib_flash_prog(uint32_t off, const void *src, uint32_t n)
{ (void)off; (void)src; (void)n; return -1; }
#include "../firmware/src/preset_library_wire.c"
#include "../firmware/src/mashina_synth_factory_records.h"
int main(void)
{
    uint8_t raw[304], old[304];
    const uint8_t retired[]={1,4,6,8,9,10,13,14,15,19,20};
    for(uint32_t i=0;i<96;i++){
        if(mashina_factory_decode(i,raw))return 1;
        up_rec_t r; memcpy(&r,raw,sizeof r);
        if(!up_valid(&r)||!lib_record_valid(raw))return 2;
        up_rec_t before=r;up_migrate(&r);
        if(memcmp(&r,&before,sizeof r))return 3;
    }
    memcpy(old,raw,sizeof old);
    for(uint32_t i=0;i<sizeof retired;i++){
        raw[2]=retired[i];up_rec_t r;memcpy(&r,raw,sizeof r);
        if(up_valid(&r)||lib_record_valid(raw))return 4;
    }
    for(uint32_t i=0;i<3;i++){
        memcpy(raw,old,sizeof raw);
        if(i==0)raw[1]=3;else if(i==1)raw[3]=126;else raw[159]=0;
        up_rec_t r;memcpy(&r,raw,sizeof r);
        if(up_valid(&r)||lib_record_valid(raw))return 5;
    }
    puts("PASS: 96 current records accepted byte-exactly; old layouts and retired engines rejected");
    return 0;
}
