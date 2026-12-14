/* SPDX-License-Identifier: GPL-3.0-only
 * Read-only native audit. No auto-format, erase, program or legacy import.
 * Called in foreground only while generated playback is stopped.
 * Separate flash ownership from inherited flash_ok (kept zero).
 */
#define STUDIO_FREESTANDING 1
#include "../../generative/db_runtime.h"
_Static_assert(FL_DATA_HI-FL_DATA_LO==SS_PHYS*SS_PAGE,"GDB candidate region geometry");
static ss_store grdb_store;
static uint8_t grdb_wire[GB_PATTERN_MAX] __attribute__((section(".lowbuf")));
static gb_stats grdb_stats;
static uint16_t grdb_selected,grdb_loaded;
static int grdb_status=SS_MISSING;
static int grdb_read(void *ctx,uint32_t off,void *dst,uint32_t n){
    (void)ctx;
    if(off>SS_PHYS*SS_PAGE||n>SS_PHYS*SS_PAGE-off)return -1;
    return st_read(FL_DATA_LO+off,dst,n);
}
static int grdb_no_erase(void *ctx,uint8_t sector){(void)ctx;(void)sector;return -1;}
static int grdb_no_prog(void *ctx,uint32_t off,const void *src,uint32_t n){
    (void)ctx;(void)off;(void)src;(void)n;return -1;
}
static void grdb_probe(void){
    if(gr_running||gr_request)return;
    grdb_selected=0;grdb_store.ready=0;
    memset(&grdb_stats,0,sizeof grdb_stats);
    lcd_sync();
    uint32_t f=irq_save(),id=FL_FAR(fl_jedec_ram)();
    irq_restore(f);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;return;}
    ss_io io={0,grdb_read,grdb_no_erase,grdb_no_prog};
    grdb_status=gb_open(&grdb_store,io);
    if(!grdb_status)grdb_status=gb_measure(&grdb_store,&grdb_stats);
    if(!grdb_status)grdb_status=gbr_browse(&grdb_store,0,1,&grdb_selected);
}
static void grdb_move(int direction){
    if(gr_running||gr_request||!grdb_store.ready||!direction)return;
    uint16_t selected;
    grdb_status=gbr_browse(&grdb_store,grdb_selected,direction,&selected);
    if(!grdb_status)grdb_selected=selected;
}
static void grdb_load_selected(void){
    if(gr_running||gr_request||!grdb_selected||!grdb_store.ready)return;
    grdb_status=gbr_load(&grdb_store,grdb_selected,&gr_work,grdb_wire,sizeof grdb_wire);
    if(!grdb_status){grdb_loaded=grdb_selected;gr_error=0;}
}
