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
static gj_project grdb_project;
static uint16_t grdb_profile_id,grdb_song_id;
static gs_player grdb_player;
static gb_song grdb_song;
static gb_row grdb_rows[GB_ROWS];
static uint8_t grdb_song_dirty;
static gt_event grdb_next_events[GR_EVENTS] __attribute__((section(".pool")));
static gp_pattern grdb_scratch;
static gbr_preview grdb_preview;
static uint32_t grdb_list_gen;
static uint16_t grdb_list_id;
static uint8_t grdb_list_valid,grdb_list_ready;
static int grdb_pattern_list_refresh(void){
    if(gr_running||gr_request||gr_song_mode)return 0;
    unsigned ready=gb_ready(&grdb_store);
    if(grdb_list_valid&&grdb_list_ready==ready&&grdb_list_id==grdb_selected&&
       (!ready||grdb_list_gen==grdb_store.cur.gen))return 0;
    grdb_list_valid=1;grdb_list_ready=(uint8_t)ready;grdb_list_gen=grdb_store.cur.gen;
    memset(&gui_pattern_list,0,sizeof gui_pattern_list);
    if(ready){
        int rc=gbr_pattern_list(&grdb_store,grdb_selected,&gui_pattern_list);
        if(rc){memset(&gui_pattern_list,0,sizeof gui_pattern_list);grdb_status=rc;}
        else grdb_selected=gui_pattern_list.selected;
    }
    grdb_list_id=grdb_selected;
    return 1;
}
static void grdb_preview_toggle(void){
    if(gr_running||gr_request){gr_toggle();return;}
    if(gr_song_mode||!grdb_selected||!gb_ready(&grdb_store))return;
    grdb_status=gbr_preview_begin(&grdb_store,grdb_selected,&gr_work,&grdb_preview,
                                  grdb_next_events,GR_EVENTS,grdb_wire,sizeof grdb_wire);
    if(grdb_status)return;
    grdb_preview_active=1;gr_toggle();
    if(!gr_request){gbr_preview_end(&gr_work,&grdb_preview);grdb_preview_active=0;}
    gui_refresh=1;
}
static void grdb_restore_pattern(void){
    gt_route route[4];gr_routes(route);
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
static void grdb_prepare_draft(void){
    if(gr_running||gr_request||gr_song_mode||!gb_ready(&grdb_store)||!grdb_song.count){grdb_status=SS_BAD;return;}
    gt_route route[4];gr_routes(route);
    unsigned drums=0;
    for(unsigned t=0;t<4;t++){
        if(trk[t].eng_req==ENGI_DRUMAC)drums|=1u<<t;
        grdb_scratch.tracks[t]=(gg_buffer){gr_work.banks[gr_work.bank^1u][t],GR_NOTES,0};
    }
    grdb_player.image[0]=(gt_image){gr_work.events,GR_EVENTS,0,0,0};
    grdb_player.image[1]=(gt_image){grdb_next_events,GR_EVENTS,0,0,0};
    grdb_player.midi_strict=gr_output!=GR_OUT_INTERNAL;
    grdb_status=gs_prepare(&grdb_player,&grdb_store,&grdb_song,route,drums,&grdb_scratch,grdb_wire,sizeof grdb_wire);
    if(grdb_status){grdb_restore_pattern();return;}
    RING_PUBLISH();gr_song_mode=1u;
}
/* Draft shares the existing song-player row memory; never edit it while
 * prepared/playing. Row pattern selection browses actual saved IDs. */
static void grdb_song_edit(unsigned op,unsigned row,int32_t value){
    if(gr_running||gr_request||gr_song_mode||!gb_ready(&grdb_store))return;
    int rc=SS_OK;uint16_t id=0;
    if(!grdb_song.rows){
        memset(&grdb_song,0,sizeof grdb_song);memcpy(grdb_song.name,"Song",5);
        grdb_song.rows=grdb_rows;grdb_song.bpm=gr_work.valid?gr_work.pattern.bpm:120;grdb_song.passes=1;
    }
    if(op==0){ /* insert at row, default to active saved pattern or first */
        if(grdb_loaded)id=grdb_loaded;
        else rc=gbr_browse(&grdb_store,0,1,&id);
        if(!rc&&!id)rc=SS_MISSING;
        if(!rc)rc=gb_song_insert(&grdb_song,row,(gb_row){id,1,0,0},GB_ROWS);
    }else if(op==1)rc=gb_song_remove(&grdb_song,row);
    else if(op==2){
        if(row>=grdb_song.count)return;
        rc=gbr_browse(&grdb_store,grdb_song.rows[row].pattern,value>0?1:-1,&id);
        if(!rc&&!id)rc=SS_MISSING;
        if(!rc)grdb_song.rows[row].pattern=id;
    }else return;
    grdb_status=rc;
    if(!rc){grdb_song_dirty=1;grdb_song_id=0;}
}
static void grdb_load_song_draft(void){
    grdb_status=gb_load_song(&grdb_store,grdb_selected,&grdb_song,grdb_rows,GB_ROWS,grdb_wire,sizeof grdb_wire);
    if(!grdb_status){grdb_song_id=grdb_selected;grdb_song_dirty=0;}
}
/* Foreground prefetch owns only the inactive image while next_ready=0.
 * IRQ-off windows cover only snapshots/publication, never storage reads
 * or sorting. ISR underrun/stop may occur while reading; discard then. */
static void grdb_service(void){
    if(grdb_preview_active&&!gr_running&&!gr_request){
        gbr_preview_end(&gr_work,&grdb_preview);grdb_preview_active=0;gui_refresh=1;
    }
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
    grdb_type=grdb_type==GB_PROJECT?GB_PATTERN:(uint8_t)(grdb_type+1u);grdb_list_valid=0;gui_refresh=1;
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
    if(sector>=SS_PHYS)return -1;
    if(grdb_init_busy){
        if(grdb_init_busy!=2||!grdb_write_busy||gr_running||gr_request||gr_song_mode||grdb_store.ready)return -1;
    }else if(!grdb_can_write())return -1;
    fm1_wdt_feed();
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
static void grdb_initialize(int clean){
    if(gr_running||gr_request||gr_song_mode||grdb_write_busy||grdb_store.ready)return;
    if(clean&&grdb_status!=GB_NOT_BLANK)return;
    lcd_sync();
    uint32_t f=irq_save(),id=FL_FAR(fl_jedec_ram)();
    irq_restore(f);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;return;}
    ss_io io={0,grdb_read,clean?grdb_erase:grdb_no_erase,grdb_prog};
    f=irq_save();grdb_write_busy=1;grdb_init_busy=clean?2u:1u;RING_PUBLISH();
    gr_silence();audio_silence();irq_restore(f);
    grdb_status=clean?gb_clean_initialize(&grdb_store,io,1):gb_init_blank(&grdb_store,io);
    f=irq_save();grdb_init_busy=0;grdb_hal_write_gate=0;
    gr_discard_input();RING_PUBLISH();grdb_write_busy=0;irq_restore(f);
    if(!grdb_status){
        grdb_store.io.erase=grdb_erase;
        grdb_selected=grdb_loaded=grdb_profile_id=grdb_song_id=0;grdb_type=GB_PATTERN;
        memset(&grdb_song,0,sizeof grdb_song);grdb_song_dirty=0;
        grdb_status=gb_measure(&grdb_store,&grdb_stats);
    }
}
static void grdb_init_blank(void){grdb_initialize(0);}
static void grdb_init_confirmed(void){grdb_initialize(1);}
static void grdb_save_new(void){
    if(gr_running||gr_request||gr_song_mode||!grdb_store.ready||grdb_status!=SS_OK)return;
    uint16_t id=0;
    if(grdb_type==GB_SONG&&!grdb_song.count)return;
    if(grdb_type==GB_PATTERN&&!gr_work.valid)return;
    if(grdb_type==GB_SOUND||grdb_type==GB_PROJECT){
        uint32_t irq=irq_save();
        if(grdb_type==GB_SOUND)grdb_status=gns_capture(song.sel%4u,&grdb_project.track[0].sound);
        else{
            memset(&grdb_project,0,sizeof grdb_project);
            memcpy(grdb_project.name,"Project",8);
            grdb_project.pattern=grdb_loaded;grdb_project.profile=grdb_profile_id;grdb_project.song=grdb_song_id;
            gns_global_capture(&grdb_project);
            for(unsigned t=0;t<4&&!grdb_status;t++)grdb_status=gns_capture_track(t,&grdb_project.track[t]);
        }
        irq_restore(irq);if(grdb_status)return;
    }
    /* Exclusive foreground transaction. Silence input before the first
     * erase/program, then leave audio owner in charge of voice state. */
    uint32_t f=irq_save();
    grdb_write_busy=1;RING_PUBLISH();
    gr_silence();audio_silence();
    irq_restore(f);
    if(grdb_type==GB_PATTERN)grdb_status=gbr_save_new(&grdb_store,&gr_work,grdb_wire,sizeof grdb_wire,&id);
    else{
        grdb_status=gbr_next_id(&grdb_store,grdb_type,&id);
        if(!grdb_status){
            if(grdb_type==GB_SONG)grdb_status=gb_save_song(&grdb_store,id,&grdb_song,grdb_wire,sizeof grdb_wire);
            else if(grdb_type==GB_PROFILE)grdb_status=gb_save_profile(&grdb_store,id,&gr_edit);
            else if(grdb_type==GB_SOUND)grdb_status=gj_save_sound(&grdb_store,id,&grdb_project.track[0].sound,grdb_wire,sizeof grdb_wire);
            else if(grdb_type==GB_PROJECT)grdb_status=gj_save(&grdb_store,id,&grdb_project,grdb_wire,sizeof grdb_wire);
        }
    }
    if(!grdb_status){
        grdb_selected=id;
        if(grdb_type==GB_PATTERN)grdb_loaded=id;
        if(grdb_type==GB_PROFILE)grdb_profile_id=id;
        if(grdb_type==GB_SONG){grdb_song_id=id;grdb_song_dirty=0;}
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
#if GR_NATIVE_SONG
    grdb_list_valid=0;
#endif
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
#if GR_NATIVE_SONG
/* Stage everything before the short silent commit. The current pattern's
 * note bank survives validation failures. Song ID is remembered for later
 * explicit song selection; no playback begins during a project load. */
static void grdb_load_project(void){
    gf_profile profile=gr_defaults();gp_pattern next={0};gt_route route[4];
    unsigned bank=gr_work.bank^1u;
    grdb_status=gj_load(&grdb_store,grdb_selected,&grdb_project,grdb_wire,sizeof grdb_wire);
    if(grdb_status)return;
    if(!gns_global_valid(&grdb_project)){grdb_status=SS_BAD;return;}
    for(unsigned t=0;t<4;t++){
        const gj_track *v=&grdb_project.track[t];
        if(!gns_valid(&v->sound)){grdb_status=SS_BAD;return;}
        route[t]=(gt_route){v->channel,v->mute,v->sound.engine==GJ_DRUM?0:v->transpose};
        next.tracks[t]=(gg_buffer){gr_work.banks[bank][t],GR_NOTES,0};
    }
    if(grdb_project.profile&&(grdb_status=gb_load_profile(&grdb_store,grdb_project.profile,&profile)))return;
    if(grdb_project.pattern&&(grdb_status=gb_load_pattern(&grdb_store,grdb_project.pattern,&next,grdb_wire,sizeof grdb_wire)))return;
    /* Prepare into unused song event image before the commit. */
    gt_image im={grdb_next_events,GR_EVENTS,0,0,0};
    if(grdb_project.pattern&&gt_prepare(&im,&next,route)!=GG_OK){grdb_status=SS_BAD;return;}
    uint32_t f=irq_save();
    for(unsigned t=0;t<4;t++)if(!gns_quiet(t)){irq_restore(f);grdb_status=SS_BUSY;return;}
    gr_silence();
    for(unsigned t=0;t<4;t++)gns_apply_track(t,&grdb_project.track[t]);
    gns_global_apply(&grdb_project);
    gr_work.valid=!!grdb_project.pattern;gr_work.has_profile=0;
    if(gr_work.valid){
        memcpy(gr_work.events,im.events,im.count*sizeof(gt_event));
        im.events=gr_work.events;gr_work.image=im;gr_work.pattern=next;gr_work.bank=(uint8_t)bank;
    }
    gr_edit=profile;grdb_loaded=grdb_project.pattern;grdb_profile_id=grdb_project.profile;grdb_song_id=grdb_project.song;
    gr_error=0;RING_PUBLISH();irq_restore(f);
}
#endif
static void grdb_load_selected(void){
    if(gr_running||gr_request||!grdb_selected||!grdb_store.ready)return;
#if GR_NATIVE_SONG
    if(gr_song_mode)return;
    if(grdb_type==GB_SONG){grdb_load_song_draft();return;}
    if(grdb_type==GB_PROFILE){
        grdb_status=gb_load_profile(&grdb_store,grdb_selected,&gr_edit);
        if(!grdb_status)grdb_profile_id=grdb_selected;
        return;
    }
    if(grdb_type==GB_SOUND){
        gj_sound *v=&grdb_project.track[0].sound;unsigned t=song.sel%4u;
        grdb_status=gj_load_sound(&grdb_store,grdb_selected,v,grdb_wire,sizeof grdb_wire);
        if(grdb_status)return;
        if(!gns_valid(v)){grdb_status=SS_BAD;return;}
        uint32_t f=irq_save();
        if(gns_quiet(t)){gr_silence();gns_apply(t,v);RING_PUBLISH();}
        else grdb_status=SS_BUSY;
        irq_restore(f);return;
    }
    if(grdb_type==GB_PROJECT){grdb_load_project();return;}
#endif
    grdb_status=gbr_load(&grdb_store,grdb_selected,&gr_work,grdb_wire,sizeof grdb_wire);
    if(!grdb_status){grdb_loaded=grdb_selected;gr_error=0;memset(gui_note_index,0,sizeof gui_note_index);gui_name_cursor=0;gui_visual_dirty=1;}
}
