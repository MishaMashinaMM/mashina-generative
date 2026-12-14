/* SPDX-License-Identifier: GPL-3.0-only
 * Native audit. Only verified GDB1 stores admit guarded save-as-new.
 * No auto-format or legacy import. Writes run in foreground while stopped.
 * Separate flash ownership from inherited flash_ok (kept zero).
 */
#define STUDIO_FREESTANDING 1
#include "../../generative/db_runtime.h"
#if GR_NATIVE_SONG
#include "../../generative/song_play.h"
#endif
_Static_assert(FL_DATA_HI-FL_DATA_LO==SS_PHYS*SS_PAGE,"GDB candidate region geometry");
static ss_store grdb_store;
static uint8_t grdb_wire[GB_SONG_HEAD+GB_ROW_BYTES*GB_ROWS] __attribute__((section(".lowbuf")));
static gb_stats grdb_stats;
static uint16_t grdb_selected,grdb_loaded;
static int grdb_status=SS_MISSING;
#if GR_NATIVE_SONG
static uint8_t grdb_type=GB_PATTERN;
static gs_player grdb_player;
static gb_song grdb_song;
static gb_row grdb_rows[GB_ROWS];
static gt_event grdb_next_events[GR_EVENTS] __attribute__((section(".pool")));
static gp_pattern grdb_scratch;
static void grdb_restore_pattern(void){
    const gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    if(gr_work.valid&&gt_prepare(&gr_work.image,&gr_work.pattern,route)!=GG_OK)gr_work.valid=0;
    RING_PUBLISH();gr_song_mode=0;
}
static int gr_song_begin(void){return gs_begin(&grdb_player,FS,gr_sink,0);}
static int gr_song_advance(unsigned n){
    int rc=gs_advance(&grdb_player,n,gr_sink,0);
    if(rc)grdb_status=rc;
    return rc||!grdb_player.running;
}
static void gr_song_end(void){gs_stop(&grdb_player,gr_sink,0);}
static void grdb_prepare_song(void){
    const gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
    unsigned drums=0;
    grdb_status=gb_load_song(&grdb_store,grdb_selected,&grdb_song,grdb_rows,GB_ROWS,grdb_wire,sizeof grdb_wire);
    if(grdb_status)return;
    for(unsigned t=0;t<4;t++){
        if(trk[t].eng_req==ENGI_DRUMAC)drums|=1u<<t;
        grdb_scratch.tracks[t]=(gg_buffer){gr_work.banks[gr_work.bank^1u][t],GR_NOTES,0};
    }
    grdb_player.image[0]=(gt_image){gr_work.events,GR_EVENTS,0,0,0};
    grdb_player.image[1]=(gt_image){grdb_next_events,GR_EVENTS,0,0,0};
    grdb_status=gs_prepare(&grdb_player,&grdb_store,&grdb_song,route,drums,&grdb_scratch,grdb_wire,sizeof grdb_wire);
    if(grdb_status){grdb_restore_pattern();return;}
    RING_PUBLISH();gr_song_mode=1u;
}
/* Foreground prefetch owns only the inactive image while next_ready=0.
 * IRQ-off windows cover only snapshots/publication, never storage reads
 * or sorting. ISR underrun/stop may occur while reading; discard then. */
static void grdb_service(void){
    if(gr_song_mode==3u&&!gr_running&&!gr_request){grdb_restore_pattern();return;}
    uint32_t f=irq_save();
    if(gr_song_mode!=2u||!gr_running||gr_request||!grdb_player.running||
       grdb_player.next_ready||!gs_has_next(&grdb_player)){
        irq_restore(f);return;
    }
    unsigned row=gs_follow(&grdb_player),current=grdb_player.row,slot=grdb_player.slot^1u;
    if(row==current){irq_restore(f);return;}
    irq_restore(f);
    int rc=gs_load(&grdb_player,row,slot,&grdb_scratch,grdb_wire,sizeof grdb_wire);
    f=irq_save();
    if(gr_song_mode==2u&&gr_running&&!gr_request&&grdb_player.running&&
       grdb_player.row==current&&grdb_player.slot!=(uint8_t)slot&&!grdb_player.next_ready){
        if(rc){grdb_status=rc;gr_request=2u;}
        else{grdb_player.next_row=(uint16_t)row;RING_PUBLISH();grdb_player.next_ready=1;}
    }
    irq_restore(f);
}
static void grdb_switch_type(void){
    if(gr_running||gr_request)return;
    if(gr_song_mode==1u){gr_song_mode=3u;grdb_service();}
    if(gr_song_mode)return;
    grdb_type=grdb_type==GB_PATTERN?GB_SONG:GB_PATTERN;
    grdb_selected=0;
    if(grdb_store.ready)grdb_status=gbr_browse_type(&grdb_store,grdb_type,0,1,&grdb_selected);
}
#endif
static int grdb_read(void *ctx,uint32_t off,void *dst,uint32_t n){
    (void)ctx;
    if(off>SS_PHYS*SS_PAGE||n>SS_PHYS*SS_PAGE-off)return -1;
    return st_read(FL_DATA_LO+off,dst,n);
}
static int grdb_no_erase(void *ctx,uint8_t sector){(void)ctx;(void)sector;return -1;}
static int grdb_no_prog(void *ctx,uint32_t off,const void *src,uint32_t n){
    (void)ctx;(void)off;(void)src;(void)n;return -1;
}
#if GR_NATIVE_SONG
/* Both callbacks are bound only after a successful verified GDB1 open.
 * Gate only the actual RAM operation, never a whole transaction. */
static uint8_t grdb_init_busy;
static int grdb_can_write(void){
    return grdb_write_busy&&grdb_store.ready&&!grdb_store.cur.pending&&
           !gr_running&&!gr_request&&!gr_song_mode;
}
static int grdb_erase(void *ctx,uint8_t sector){
    (void)ctx;
    if(grdb_init_busy||!grdb_can_write()||sector>=SS_PHYS)return -1;
    uint32_t off=FL_DATA_LO+(uint32_t)sector*SS_PAGE,took;
    uint32_t stage=flash_checkpoint_begin(DBG_FLASH_ERASE);
    lcd_sync();
    uint32_t f=irq_save();
    FL_LED_QUIET();audio_silence();
    grdb_hal_write_gate=1;
    int rc=FL_FAR(fl_erase4k_ram)(off,&took);
    grdb_hal_write_gate=0;
    irq_restore(f);flash_checkpoint_end(stage);
    return rc;
}
static int grdb_prog(void *ctx,uint32_t off,const void *src,uint32_t n){
    (void)ctx;
    if(!n||n>256u||off>=SS_PHYS*SS_PAGE||n>SS_PHYS*SS_PAGE-off||(off&255u)+n>256u)return -1;
    if(grdb_init_busy){
        /* First initialization can only program root-0 header and marker.
         * No erase and no writes anywhere else, even if a caller errs. */
        if(!grdb_write_busy||gr_running||gr_request||gr_song_mode||
           !((off<SS_ROOT_BYTES&&n<=SS_ROOT_BYTES-off)||(off==SS_PAGE-4u&&n==4u)))return -1;
    }else if(!grdb_can_write())return -1;
    uint32_t stage=flash_checkpoint_begin(DBG_FLASH_PROG),took;
    lcd_sync();
    uint32_t f=irq_save();
    FL_LED_QUIET();audio_silence();
    grdb_hal_write_gate=1;
    int rc=FL_FAR(fl_prog_ram)(FL_DATA_LO+off,src,n,&took);
    grdb_hal_write_gate=0;
    irq_restore(f);flash_checkpoint_end(stage);
    return rc;
}
static void grdb_init_blank(void){
    if(gr_running||gr_request||gr_song_mode||grdb_write_busy||grdb_store.ready)return;
    lcd_sync();
    uint32_t f=irq_save(),id=FL_FAR(fl_jedec_ram)();
    irq_restore(f);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;return;}
    ss_io io={0,grdb_read,grdb_no_erase,grdb_prog};
    f=irq_save();grdb_write_busy=1;grdb_init_busy=1;RING_PUBLISH();
    gr_silence();audio_silence();irq_restore(f);
    grdb_status=gb_init_blank(&grdb_store,io);
    f=irq_save();grdb_init_busy=0;grdb_hal_write_gate=0;
    gr_discard_input();RING_PUBLISH();grdb_write_busy=0;irq_restore(f);
    if(!grdb_status){
        grdb_store.io.erase=grdb_erase;
        grdb_selected=grdb_loaded=0;grdb_type=GB_PATTERN;
        grdb_status=gb_measure(&grdb_store,&grdb_stats);
    }
}
static void grdb_save_new(void){
    if(gr_running||gr_request||gr_song_mode||grdb_type!=GB_PATTERN||
       !grdb_store.ready||!gr_work.valid||grdb_status!=SS_OK)return;
    uint16_t id=0;
    /* Exclusive foreground transaction. Silence input before the first
     * erase/program, then leave audio owner in charge of voice state. */
    uint32_t f=irq_save();
    grdb_write_busy=1;RING_PUBLISH();
    gr_silence();audio_silence();
    irq_restore(f);
    grdb_status=gbr_save_new(&grdb_store,&gr_work,grdb_wire,sizeof grdb_wire,&id);
    if(!grdb_status){
        grdb_selected=grdb_loaded=id;
        grdb_status=gb_measure(&grdb_store,&grdb_stats);
    }
    /* Failed COW I/O invalidates the handle. HOME must re-open before retry. */
    f=irq_save();
    grdb_hal_write_gate=0;gr_discard_input();RING_PUBLISH();grdb_write_busy=0;
    irq_restore(f);
}
#endif
static void grdb_probe(void){
    if(gr_running||gr_request)return;
#if GR_NATIVE_SONG
    if(gr_song_mode)return;
#endif
    grdb_selected=0;grdb_store.ready=0;
    memset(&grdb_stats,0,sizeof grdb_stats);
    lcd_sync();
    uint32_t f=irq_save(),id=FL_FAR(fl_jedec_ram)();
    irq_restore(f);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;return;}
    ss_io io={0,grdb_read,grdb_no_erase,grdb_no_prog};
    grdb_status=gb_open(&grdb_store,io);
    if(!grdb_status)grdb_status=gb_measure(&grdb_store,&grdb_stats);
#if GR_NATIVE_SONG
    if(!grdb_status){grdb_store.io.erase=grdb_erase;grdb_store.io.prog=grdb_prog;}
#endif
    if(!grdb_status){
#if GR_NATIVE_SONG
        grdb_status=gbr_browse_type(&grdb_store,grdb_type,0,1,&grdb_selected);
#else
        grdb_status=gbr_browse(&grdb_store,0,1,&grdb_selected);
#endif
    }
}
static void grdb_move(int direction){
    if(gr_running||gr_request||!grdb_store.ready||!direction)return;
    uint16_t selected;
#if GR_NATIVE_SONG
    if(gr_song_mode)return;
    grdb_status=gbr_browse_type(&grdb_store,grdb_type,grdb_selected,direction,&selected);
#else
    grdb_status=gbr_browse(&grdb_store,grdb_selected,direction,&selected);
#endif
    if(!grdb_status)grdb_selected=selected;
}
static void grdb_load_selected(void){
    if(gr_running||gr_request||!grdb_selected||!grdb_store.ready)return;
#if GR_NATIVE_SONG
    if(gr_song_mode)return;
    if(grdb_type==GB_SONG){grdb_prepare_song();return;}
#endif
    grdb_status=gbr_load(&grdb_store,grdb_selected,&gr_work,grdb_wire,sizeof grdb_wire);
    if(!grdb_status){grdb_loaded=grdb_selected;gr_error=0;}
}
