/* SPDX-License-Identifier: GPL-3.0-only
 * Full reference-based project SAVE/LOAD integration over simulated NOR.
 * Compile-time gates here are test-only: no physical FM1 is ever touched.
 */
#define FELUCCA_FLASH 1
#define FELUCCA_LIB32 1
#define FELUCCA_LIB32_WRITE 1
#define FELUCCA_PROJECT_REFS 1
#define FELUCCA_PROJECT_REFS_WRITE 1
#define FELUCCA_PROJECT_REFS_FORMAT 1 /* host NOR only, never a firmware release */
#define FELUCCA_CLEAN_INSTALL_LAYOUT 1 /* full 40-sector preflight, simulated NOR ONLY */
#define MASHINA_LIB_HOST_FLASH 1
#define MASHINA_MPRS_HOST_FLASH 1
#define main hostsim_main
#include "hostsim.c"
#undef main

static int32_t fm1_enc_take(uint32_t e){(void)e;return 0;}
static void fm1_irq_off(void){}
static void fm1_irq_on(void){}
static void lcd_fill(uint32_t x,uint32_t y,uint32_t w,uint32_t h,uint16_t col)
{ (void)x;(void)y;(void)w;(void)h;(void)col; }
static void lcd_sync(void){}
static void lcd_power(uint32_t s){(void)s;}
static void lcd_wake_now(void){}
static void lcd_blit(uint32_t x,uint32_t y,uint32_t w,uint32_t h,const uint16_t *p)
{(void)x;(void)y;(void)w;(void)h;(void)p;}
#include "../firmware/src/gfx.c"
#include "../firmware/src/panel.c"
#include "../firmware/src/ui.c"
static void panel_setup(void){}

static uint8_t nor[0x100000],flash_ok=1;
/* Production storage_hw.c declares this marker; the standalone host NOR
 * harness provides its identical boot-gate state without device HAL. */
static uint8_t clean_layout_normal_writes;
static uint32_t erases,writes,outside;
/* Simulate a single brownout/failing NOR erase during clean installation. */
static uint32_t fail_erase_at=0xFFFFFFFFu,fail_prog_at=0xFFFFFFFFu;
static uint32_t torn_erase_at=0xFFFFFFFFu;
static int st_read(uint32_t off,void *dst,uint32_t n)
{
    if(off>0x100000u || n>0x100000u-off)return -1;
    memcpy(dst,nor+off,n);return 0;
}
static int st_erase(uint32_t off)
{
    if(off>=0x100000u || (off&4095u)){outside++;return -1;}
    if(erases==fail_erase_at){fail_erase_at=0xFFFFFFFFu;return -1;}
    if(erases==torn_erase_at){
        /* Brownout during NOR erase: unknown partially erased sector, not
         * a valid legacy record and not blank. Must NEVER auto-retry. */
        torn_erase_at=0xFFFFFFFFu;
        memset(nor+off,0xFF,2048);
        return -1;
    }
    memset(nor+off,0xFF,4096);erases++;return 0;
}
static int st_prog(uint32_t off,const void *src,uint32_t n)
{
    if(off>=0x100000u || n>0x100000u-off){outside++;return -1;}
    if(off==fail_prog_at){fail_prog_at=0xFFFFFFFFu;return -1;}
    const uint8_t *s=src;
    for(uint32_t i=0;i<n;i++)nor[off+i]&=s[i];
    writes++;return 0;
}
static uint32_t irq_save(void){return 0;}
static void irq_restore(uint32_t f){(void)f;}
static uint32_t fl_jedec_ram(void){return 0x856014u;}
static void fl_plain_window_init(void){}
#define FL_FAR(fn) (fn)
#include "../firmware/src/storage.c"
#include "../firmware/src/upreset.c"
static int lib_host_read(uint32_t off,void *dst,uint32_t n)
{
    if(off<0xC0000u || off>0xC8000u || n>0xC8000u-off){outside++;return -1;}
    return st_read(off,dst,n);
}
static int lib_host_erase(uint32_t off)
{
    if(off<0xC0000u || off>=0xC8000u || (off&4095u)){outside++;return -1;}
    return st_erase(off);
}
static int lib_host_prog(uint32_t off,const void *p,uint32_t n)
{
    if(off<0xC0000u || off>0xC8000u || n>0xC8000u-off ||
       (off&255u)+n>256u){outside++;return -1;}
    return st_prog(off,p,n);
}
#include "../firmware/src/preset_library_runtime.c"
/* The gated clean-break formatter references the watchdog before project.c
 * finishes including its helper modules. Declare the host stub first. */
static void fm1_wdt_feed(void){}
#include "../firmware/src/project.c"
/* Include EXACTLY the same read-only classifier shipped by the diagnostic.
 * The clean-install preflight must agree with it on host-simulated real
 * storage, independent from whole-sector CRC fingerprint collisions. */
#define FELUCCA_FLASH_DIAG 1
#include "../firmware/src/flash_diagnostic.c"
#undef FELUCCA_FLASH_DIAG

/* Existing WebMIDI backup commands: chunked read/write of all 8xA-D MPR1
 * sections and independent USER/settings objects. */
enum { ED_BACKUP_LIST=65,ED_BACKUP_GET,ED_BACKUP_PUT };
static uint8_t ed_rep[4096];
static uint32_t ed_rep_n;
static void ed_b(uint32_t v)
{
    if(ed_rep_n<sizeof ed_rep)ed_rep[ed_rep_n++]=(uint8_t)(v&127u);
}
static uint32_t ed_unpack7(const uint8_t *a,uint32_t na,uint8_t *out,uint32_t max)
{
    uint32_t n=0;
    while(na && n<max){
        uint32_t mask=*a++;
        na--;
        uint32_t k=na>7u?7u:na;
        if(!k || n+k>max || (mask>>k))return 0;
        for(uint32_t j=0;j<k;j++,na--)
            out[n++]=(uint8_t)(*a++|(((mask>>j)&1u)<<7));
    }
    return na?0:n;
}
static uint8_t ed_smp_buf[512];
static int ed_flash_stop(void){return transport_busy();}
#include "../firmware/src/editor_backup.c"

static int check(const char *what,int yes)
{
    printf("MPR LIVE %-61s %s\n",what,yes?"PASS":"FAIL");
    return !yes;
}
#ifndef MPR_LIVE_NO_MAIN
int main(void)
{
    int bad=0;
    uint8_t saved[MPR_MAX_RECORD];
    /* The project/sound split MUST stay identical to the parameters kept
     * by a normal preset load. If a new engine adds project-only fields,
     * this regression forces an explicit MPR1 settings format review. */
    {
        int matched=1;
        for(uint32_t i=0;i<P_COUNT;i++)
            if(!!param_kept(i)!=!!mpr_is_project_param(i))
                matched=0;
        bad+=check("project-only parameter map equals actual sound-load retention",matched);
    }
    bad+=check("all 13 USER/auxiliary format sectors obey exact address whitelist",({
        int mapOK=1;
        for(uint32_t i=0;i<6u;i++)
            if(!clean_user_address_ok(i))mapOK=0;
        for(uint32_t i=0;i<7u;i++)
            if(!clean_aux_address_ok(i))mapOK=0;
        if(clean_user_address_ok(6u)||clean_aux_address_ok(7u))
            mapOK=0;
        mapOK;
    }));
    memset(nor,0xFF,sizeof nor);
    memset(&song,0,sizeof song);
    memset(trk,0,sizeof trk);
    memset(proj_slot,0,sizeof proj_slot);
    memset(up_bank,0,sizeof up_bank);
    settings_init();
    host_tracks_init();
    midi_zone_reset();
    for(uint32_t k=0;k<NTRK;k++)midi_rx[k]=(uint8_t)(k+1u);
    song.sel=0;
    set_engine_of(TSEL,0);
    TSEL->p[P_ATK]=49;
    {
        int r=up_store(0,"BASS ONE");
        bad+=check("create USER 001",(r==0||r==3)&&up_used(0));
    }
    bad+=check("assign USER 001 to track 1",!project_reference_load(0,0));
    bad+=check("assign built-in LIBRARY 033 to track 2",!project_reference_load(1,32));
    bad+=check("assign USER 001 to track 3",!project_reference_load(2,0));
    trk[3].p[P_MUTE]=0;
    bad+=check("active unassigned track cannot be silently lost on save",
               project_save_as(1,"SET B")==2 && !project_used(1));
    bad+=check("project SAVE error identifies active unreferenced track",
               ui.msg[0]=='T' && ui.msg[1]=='4');
    /* NAME editor integration belongs to ui_input.c / ui_name.c and is
     * verified in its own UI test. This firmware-host harness deliberately
     * only includes ui.c, so it must not reference NK_PROJ_SAVE. */
    for(uint32_t k=3;k<NTRK;k++)trk[k].p[P_MUTE]=1;
    /* MPR1 must not silently discard an edited sound simply because its
     * track still carries the source USER slot. */
    trk[0].p[P_ATK]=51;
    bad+=check("project save refuses edited but unsaved USER sound",
               project_save_as(1,"SET B")==2 && !project_used(1));
    bad+=check("project SAVE identifies edited-but-unsaved track",
               ui.msg[0]=='T' && ui.msg[1]=='1');
    bad+=check("reloading USER 001 restores source-sound identity",
               !project_reference_load(0,0));
    trk[0].p[P_LEVEL]=90;
    trk[1].p[P_PAN]=-12;
    midi_transpose[0]=12;
    midi_fine[1]=-15;
    midi_fixed_vel[0]=90; midi_fixed_vel[5]=127;
    midi_zone[2][Z_NOTE_MIN]=45;
    midi_zone[2][Z_NOTE_MAX]=79;
    cm_count=1u;cm_rows[0][0]=72u;
    {
        static uint8_t original[MPR_MAX_SETTINGS];
        project_capture(&proj_scratch);
        uint32_t n=mpr_project_settings_encode(&proj_scratch,original,sizeof original);
        mpr_capture_settings(&proj_scratch);
        uint32_t m=mpr_project_settings_encode(&proj_scratch,proj_wire_u.raw,MPR_MAX_SETTINGS);
        bad+=check("short capture preserves exact project settings bytes",
                   n && n==m && !memcmp(original,proj_wire_u.raw,n));
    }
    int res=project_save_as(1,"SET B");
    bad+=check("save section B with only six preset references",res==0&&project_used(1));
    bad+=check("project record has compact MPR1 magic",
               mpr_get32(proj_slot[1].raw)==MPR_MAGIC &&
               proj_slot[1].raw[8]==0 &&
               proj_slot[1].raw[9]==32 &&
               proj_slot[1].raw[10]==0 &&
               proj_slot[1].raw[11]==MPR_EMPTY);
    bad+=check("project record is at most 1824 bytes",mpr_get32(proj_slot[1].raw)==MPR_MAGIC &&
               (MPR_HEADER+(unsigned)(proj_slot[1].raw[6]|proj_slot[1].raw[7]<<8))<=MPR_MAX_RECORD);
    memcpy(saved,proj_slot[1].raw,sizeof saved);
    {
        uint8_t oldSlot=nor[0x99000u]; /* retired first-project B sector */
        live.dirty|=1u<<1u;
        bad+=check("dirty project flush uses only new compact A/B bank",
                   song_flush()==0 && nor[0x99000u]==oldSlot &&
                   !live.dirty && mpr_slot_used(1));
    }
    /* Persist across a simulated reboot/empty .noinit project cache. */
    {
        uint8_t retired=nor[0x99000u];
        live.dirty|=1u<<1u;
        song_poll();
        bad+=check("background song_poll never writes old FUN project sectors",
                   !live.dirty && nor[0x99000u]==retired &&
                   mpr_slot_used(1));
    }
    memset(proj_slot,0,sizeof proj_slot);
    proj_fetch(1);
    bad+=check("saved project survives reboot in atomic NOR bank",
               !memcmp(saved,proj_slot[1].raw,sizeof saved));
    song.sel=0;
    set_engine_of(TSEL,0);
    TSEL->p[P_ATK]=70;
    {
        int r=up_store(0,"BASS ONE");
        bad+=check("update shared USER 001 preset",r==0||r==3);
    }
    trk[0].p[P_LEVEL]=12;
    trk[1].p[P_PAN]=36;
    midi_transpose[0]=0;
    midi_fine[1]=0;
    memset(midi_fixed_vel,0,sizeof midi_fixed_vel);
    cm_count=0;
    project_load(1);
    bad+=check("changed preset updates all referenced project tracks",
               trk[0].p[P_ATK]==70 &&
               trk[2].p[P_ATK]==70 &&
               trk[0].user==1 && trk[2].user==1);
    bad+=check("independent project mix and tuning remain unchanged",
               trk[0].p[P_LEVEL]==90 &&
               trk[1].p[P_PAN]==-12 &&
               midi_transpose[0]==12 &&
               midi_fine[1]==-15 && midi_fixed_vel[0]==90 && midi_fixed_vel[5]==127);
    bad+=check("project-specific CC macros, MIDI zones remain unchanged",
               cm_count==1 && cm_rows[0][0]==72 &&
               midi_zone[2][Z_NOTE_MIN]==45 &&
               midi_zone[2][Z_NOTE_MAX]==79);
    bad+=check("unassigned tracks are always muted",
               trk[3].p[P_MUTE]==1 &&
               trk[4].p[P_MUTE]==1 &&
               trk[5].p[P_MUTE]==1);
    char name[PROJ_NAME_LEN+1u];
    bad+=check("project name comes from new record",
               project_name(1,name) && !strcmp(name,"SET B"));
    bad+=check("rename changes name but retains preset references",
               !project_rename(1,"SET NEW") && project_name(1,name) &&
               !strcmp(name,"SET NEW") &&
               proj_slot[1].raw[8]==0 && proj_slot[1].raw[9]==32);
    memset(proj_slot,0,sizeof proj_slot);
    proj_fetch(1);
    bad+=check("renamed project survives reboot",
               project_name(1,name)&&!strcmp(name,"SET NEW"));
    /* WebMIDI full-backup has a fixed 1824-byte project object in both the
     * current section aliases and 40..71 global project addresses. */
    {
        uint32_t length=0;
        const uint8_t *body;
        bad+=check("capture current live MPR1 state via existing WebMIDI backup",
                   ed_bk_capture()==0 &&
                   ed_bk_object(0,&length)==ED_BK_RAW &&
                   length==MPR_MAX_RECORD);
        /* A background SAVE > project-library scan used to reuse the
         * captured runtime buffer without advancing its generation. Exercise
         * the real LIST/GET protocol with scans between every GET chunk. */
        {
            uint8_t received[MPR_MAX_RECORD];
            uint8_t original[MPR_MAX_RECORD];
            char scan_name[PROJ_NAME_LEN+1u];
            uint32_t expected_crc=0;
            uint32_t old_erases=erases,old_writes=writes;
            int ok=1;
            ed_rep_n=0;
            ed_backup_handle(ED_BACKUP_LIST,0,0);
            ok=ed_rep_n>=14u && ed_rep[1]==0u && ed_rep[3]==0u &&
               ed_bk_r32(ed_rep+4)==MPR_MAX_RECORD;
            if(ok)expected_crc=ed_bk_r32(ed_rep+9);
            memcpy(original,ED_BK_RAW,MPR_MAX_RECORD);
            for(uint32_t off=0;ok && off<MPR_MAX_RECORD;off+=256u){
                uint32_t count=MPR_MAX_RECORD-off;
                if(count>256u)count=256u;
                uint8_t args[8]={0};
                for(uint32_t j=0;j<5u;j++)
                    args[1u+j]=(uint8_t)((off>>(7u*j))&127u);
                args[6]=(uint8_t)(count&127u);
                args[7]=(uint8_t)(count>>7);
                (void)lib_scan((song_cur+1u)%NSONG,scan_name);
                ed_rep_n=0;
                ed_backup_handle(ED_BACKUP_GET,args,sizeof args);
                ok=ed_rep_n>=9u && ed_rep[0]==0u && ed_rep[1]==0u &&
                   ed_bk_r32(ed_rep+2)==off &&
                   ((uint32_t)ed_rep[7]|((uint32_t)ed_rep[8]<<7))==count &&
                   ed_unpack7(ed_rep+9,ed_rep_n-9,received+off,count)==count;
            }
            bad+=check("background project scans preserve LIST/GET backup CRC and bytes",
                       ok && st_crc32(received,sizeof received)==expected_crc &&
                       !memcmp(received,original,sizeof received));
            bad+=check("interleaved backup and browser scans never write NOR",
                       erases==old_erases && writes==old_writes);
        }
        body=ed_bk_object(41u,&length);
        bad+=check("backup ID 41 exports project 1 section B MPR1 record",
                   body && length==MPR_MAX_RECORD &&
                   !memcmp(body,proj_slot[1].raw,MPR_MAX_RECORD));
        bad+=check("old FUN snapshots are forbidden on clean-break imports",
                   !proj_store_len(PROJ_STORE_SIZE) &&
                   proj_store_len(MPR_MAX_RECORD));
        memcpy(ED_BK_RAW,proj_slot[1].raw,MPR_MAX_RECORD);
        ed_bk_id=41u;ed_bk_len=MPR_MAX_RECORD;
        ed_bk_pos=ed_bk_len;ed_bk_crc=st_crc32(ED_BK_RAW,ed_bk_len);
        bad+=check("backup PUT commits a validated reference-only section",
                   ed_bk_commit()==0);
        ED_BK_RAW[37]^=1u;
        ed_bk_crc=st_crc32(ED_BK_RAW,ed_bk_len);
        bad+=check("backup PUT refuses damaged MPR1 data even with outer CRC",
                   ed_bk_commit()==2u);
        ED_BK_RAW[37]^=1u;
        ed_bk_crc=st_crc32(ED_BK_RAW,ed_bk_len);
        ed_bk_id=0u;
        bad+=check("restore live unsaved MPR1 state without changing a saved slot",
                   ed_bk_commit()==0u && project_used(1));
        /* Browser full restore expects the live section tag to normalize to
         * 0 after ID0 restore detaches the performance. Check REAL capture
         * and restore, including all musical settings, names and references. */
        {
            uint8_t source[MPR_MAX_RECORD];
            bad+=check("capture live section B for restore roundtrip",mpr_capture_unsaved(1u));
            memcpy(source,ED_BK_RAW,sizeof source);
            ed_bk_id=0u;ed_bk_len=MPR_MAX_RECORD;
            ed_bk_pos=ed_bk_len;ed_bk_crc=st_crc32(ED_BK_RAW,ed_bk_len);
            int restored=ed_bk_commit()==0u && proj_cur==PROJ_NO_SLOT;
            int captured=mpr_capture_unsaved(0u);
            int same=1;
            for(uint32_t k=0;k<MPR_MAX_RECORD;k++)
                if(k!=5u && !(k>=28u&&k<32u) && source[k]!=ED_BK_RAW[k])same=0;
            bad+=check("live restore detaches section tag but preserves musical bytes",
                restored && captured && ED_BK_RAW[5]==0u && same);
        }
    }
    /* Real USB BACKUP PUT of a DIFFERENT live performance, not the
     * previously tested no-op restore of identical references. Exercise
     * wire chunking, actual USER/LIBRARY loading, section detachment and
     * immediate readback after ordinary background project work. */
    {
        uint8_t original[MPR_MAX_RECORD],target[MPR_MAX_RECORD];
        uint8_t args[320];
        int ok=mpr_capture_unsaved(0u);
        memcpy(original,ED_BK_RAW,sizeof original);
        ok=ok && !project_reference_load(0,32u) && !project_reference_load(1,0u);
        trk[0].p[P_LEVEL]=57;
        ok=ok && mpr_capture_unsaved(0u);
        memcpy(target,ED_BK_RAW,sizeof target);
        project_load(1u); /* start from stored B, whose references differ */
        bad+=check("distinct live restore setup differs from saved section B",
                   ok && target[8]==32u && target[9]==0u &&
                   trk[0].user==1u && trk[1].user==33u);
        for(uint32_t pass=0;pass<2u;pass++){
            const uint8_t *source=pass?original:target;
            uint32_t oldErases=erases,oldWrites=writes;
            uint32_t crc=st_crc32(source,MPR_MAX_RECORD);
            args[0]=0;args[1]=0;
            for(uint32_t j=0;j<5u;j++){
                args[2+j]=(uint8_t)((MPR_MAX_RECORD>>(7u*j))&127u);
                args[7+j]=(uint8_t)((crc>>(7u*j))&127u);
            }
            ed_rep_n=0;ed_backup_handle(ED_BACKUP_PUT,args,12u);
            ok=ed_rep_n==3u && ed_rep[0]==0u && ed_rep[1]==0u && ed_rep[2]==0u;
            for(uint32_t off=0;ok && off<MPR_MAX_RECORD;off+=256u){
                uint32_t n=MPR_MAX_RECORD-off;if(n>256u)n=256u;
                args[0]=1;args[1]=0;
                for(uint32_t j=0;j<5u;j++)args[2+j]=(uint8_t)((off>>(7u*j))&127u);
                ed_rep_n=0;ed_bk_pack(source+off,n);
                uint32_t packed=ed_rep_n;
                memcpy(args+7,ed_rep,packed);
                ed_rep_n=0;ed_backup_handle(ED_BACKUP_PUT,args,7u+packed);
                ok=ed_rep_n==3u && ed_rep[0]==1u && ed_rep[1]==0u && ed_rep[2]==0u;
            }
            args[0]=2;args[1]=0;ed_rep_n=0;
            ed_backup_handle(ED_BACKUP_PUT,args,2u);
            ok=ok && ed_rep_n==3u && ed_rep[0]==2u && ed_rep[1]==0u && ed_rep[2]==0u;
            bad+=check(pass?"wire restores original live performance":"wire restores DIFFERENT USER/LIBRARY references",
                       ok && proj_cur==PROJ_NO_SLOT &&
                       trk[0].user==source[8]+1u && trk[1].user==source[9]+1u);
            {
                char title[PROJ_NAME_LEN+1u];
                (void)lib_scan((song_cur+1u)%NSONG,title);
            }
            ed_rep_n=0;ed_backup_handle(ED_BACKUP_LIST,0,0);
            bad+=check("live wire commit followed by exact LIST snapshot",
                       ed_rep_n>=14u && ed_rep[1]==0u &&
                       !memcmp(ED_BK_RAW,source,MPR_MAX_RECORD));
            bad+=check("live-only wire PUT never erases or writes NOR",
                       erases==oldErases && writes==oldWrites);
        }
    }
    /* RESTORE LAST must use the same six preset references as a manual
     * project save, never reintroduce the legacy embedded-sound snapshot.
     * The host NOR sim uses the real autosave storage sector pair. */
    {
        uint8_t baseline[MPR_MAX_RECORD],after[MPR_MAX_RECORD];
        int n;
        ui_prefs |= PREF_RESTORE_ON;
        for(uint32_t k=0;k<NTRK;k++)
            for(uint32_t v=0;v<NVOICE;v++)trk[k].v[v].active=0;
        fm1_in.notes=0;
        fm1_in.buttons=0;
        song.playing=0;
        bad+=check("prepare reference sources for compact autosave",
                   !project_reference_load(0,0u) &&
                   !project_reference_load(1,UP_SLOTS) &&
                   !project_reference_load(2,0u));
        for(uint32_t k=3;k<NTRK;k++)trk[k].user=0;
        trk[0].p[P_LEVEL]=73;
        trk[1].p[P_PAN]=-17;
        midi_transpose[0]=19;
        fm1_ms=100000u;
        autosave_poll();                  /* first observation, no write */
        fm1_ms=111000u;                   /* 11 s of silence and stable state */
        autosave_poll();
        n=st_load(OBJ_AUTOSAVE,baseline,sizeof baseline);
        bad+=check("reference-only idle autosave persists fixed MPR1 record",
                   n==MPR_MAX_RECORD &&
                   mpr_get32(baseline)==MPR_MAGIC &&
                   baseline[8]==0 && baseline[9]==UP_SLOTS &&
                   as.writes>=1u);
        /* EQ-only changes must trigger a new snapshot after the existing
         * wear protection interval, without touching either preset bank. */
        {
            uint32_t sig=autosave_sig(), count=as.writes;
            int8_t gain=(global_eq_gain[0]==7)?-7:7;
            global_eq_gain[0]=gain;
            bad+=check("EQ-only adjustment changes autosave signature",autosave_sig()!=sig);
            fm1_ms=180000u;
            autosave_poll();
            fm1_ms=191000u;
            autosave_poll();
            n=st_load(OBJ_AUTOSAVE,baseline,sizeof baseline);
            bad+=check("EQ-only adjustment commits new idle snapshot",
                       n==MPR_MAX_RECORD && as.writes==count+1u);
            global_eq_gain[0]=0;
            bad+=check("RESTORE LAST restores EQ-only adjustment",
                       autosave_boot(1)==1 && global_eq_gain[0]==gain);
            sig=autosave_sig();
            macro_v[0]^=1u;
            bad+=check("macro adjustment changes autosave signature",autosave_sig()!=sig);
            macro_v[0]^=1u;
        }
        /* An unsaved tone edit must NEVER replace the last good autosave:
         * this would otherwise silently serialize an inaccurate reference. */
        trk[0].p[P_ATK]=(int16_t)(trk[0].p[P_ATK]+1);
        fm1_ms=260000u;
        autosave_poll();
        fm1_ms=271000u;
        autosave_poll();
        n=st_load(OBJ_AUTOSAVE,after,sizeof after);
        bad+=check("unsaved sound edit cannot overwrite reference-only autosave",
                   n==MPR_MAX_RECORD && !memcmp(after,baseline,sizeof after));
        trk[0].p[P_LEVEL]=8;
        trk[1].p[P_PAN]=33;
        midi_transpose[0]=0;
        bad+=check("RESTORE LAST restores references and independent settings",
                   autosave_boot(1)==1 && trk[0].user==1u &&
                   trk[1].user==UP_SLOTS+1u &&
                   trk[0].p[P_LEVEL]==73 &&
                   trk[1].p[P_PAN]==-17 &&
                   midi_transpose[0]==19);
        trk[0].p[P_LEVEL]=35;
        bad+=check("crash/unsafe boot must never restore last performance",
                   autosave_boot(0)==0 && trk[0].p[P_LEVEL]==35);
    }
    bad+=check("clear the new project without touching presets",!project_clear_slot(1));
    bad+=check("cleared project remains empty after reboot",({
        memset(proj_slot,0,sizeof proj_slot);proj_fetch(1);!project_used(1);
    }));
    bad+=check("shared USER 001 remains usable after project clear",up_used(0));
    bad+=check("all project writes confined to simulated 1MiB flash",!outside);
    /* The new reference storage reuses former SONG 2..5 flash sectors. An
     * explicit fresh-start operation may erase only CRC-verified old records
     * or entirely blank sectors, never alien data or valid MPR1 projects. */
    {
        uint32_t prior=writes;
        bad+=check("first-install initializer refuses already-initialized MPR1 sectors",
                   mprs_init_clean_break()==1 && writes==prior);
        memset(nor+MPRS_BASE,0xFF,MPRS_BANKS*2u*MPRS_SECTOR);
        uint8_t legacy[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
        bad+=check("prepare CRC-validated legacy project section",
                   !st_save(OBJ_SONG1+3,legacy,sizeof legacy));
        uint8_t userBefore[sizeof up_bank[0]];
        memcpy(userBefore,&up_bank[0],sizeof userBefore);
        uint8_t originalOther=nor[0x97000u];
        bad+=check("explicit initializer clears verified OLD song sector",
                   mprs_init_clean_break()==0 && mprs_blank(3));
        bad+=check("initialization does not modify USER sound bank",
                   !memcmp(userBefore,&up_bank[0],sizeof userBefore));
        bad+=check("initialization does not touch old first-project sector",
                   nor[0x97000u]==originalOther);
        nor[MPRS_BASE+4095u]=0x33;
        prior=writes;
        bad+=check("unknown nonblank flash is never silently initialized",
                   mprs_init_clean_break()==1 && writes==prior &&
                   nor[MPRS_BASE+4095u]==0x33);
        nor[MPRS_BASE+4095u]=0xFF;
        uint8_t key[4]={0x4d,0x50,0x52,0x31};
        bad+=check("clean-break format is idempotent on erased project banks",
                   !mprs_init_clean_break());
    }
    /* Real boot calls these after generating legacy track defaults. All four
     * active tracks must receive genuine LIB32 source identities, so a fresh
     * four-track project can be saved without manually reassigning presets. */
    song.sel=0;
    trk_live=4;
    /* Model the real boot nesting: defaults load under a shared outer load;
     * LIBRARY assignments must happen only after that load has finished. */
    load_depth++;
    power_on_parts();
    load_depth--;
    power_on_reference_presets();
    {
        int valid=1, unmodified=1;
        for(uint32_t k=0;k<4u;k++){
            uint32_t factoryPreset=0,engine=library_factory_at(k,&factoryPreset);
            char name[16];
            library_track_name(&trk[k],name);
            if(trk[k].user!=UP_SLOTS+k+1u || engine>=NENGINES ||
               strncmp(name,ENGINES[engine]->presets[factoryPreset].name,12u))
                valid=0;
            if (mpr_source_modified(&trk[k])) unmodified=0;
        }
        bad+=check("boot assigns factory LIBRARY 033..036 to tracks 1..4",valid);
        bad+=check("boot leaves selected track at T1",song.sel==0u);
        bad+=check("boot references are fingerprint-clean on all four tracks",unmodified);
        bad+=check("T2 remains fingerprint-clean after motion rebase",({
            motion_rebase(&trk[1]); !mpr_source_modified(&trk[1]);
        }));
        bad+=check("fresh four-track project SAVE requires no manual preset assignments",
                   project_save_as(0,"BOOT FOUR")==0 && project_used(0));
    }
    /* PROPOSED CLEAN INSTALL: preflight ALL 53 active-state sectors
     * before erasing any of them. Never touch an actual device here. */
    {
        uint32_t beforeWrites=writes,beforeErases=erases;
        bad+=check("combined formatter rejects previously saved MPR1 records",
                   clean_layout_preflight()==1 && writes==beforeWrites &&
                   erases==beforeErases);
        memset(nor+MPRS_BASE,0xFF,MPRS_BANKS*2u*MPRS_SECTOR);
        memset(nor+LIB_BASE,0xFF,LIB_BANKS*2u*LIB_SECTOR);
        uint8_t oldData[24]={0x4D,0x41,0x53,0x48,0x49,0x4E,0x41,0x11};
        bad+=check("simulated retired project sector can be written as FUN",
                   !st_save(OBJ_SONG1+2u,oldData,sizeof oldData));
        bad+=check("simulated retired LIBRARY sector can be written as FUN",
                   !st_save(OBJ_SONG1+16u,oldData,sizeof oldData));
        bad+=check("simulated final LIBRARY bank can hold CRC-valid FUN",
                   !st_save(OBJ_SONG1+19u,oldData,sizeof oldData));
        /* Exercise old settings, song selection, RESTORE LAST and FM6
         * voice bank in their exact source-owned sectors. */
        memset(nor+0xFC000u,0xFF,8192u);
        memset(nor+0xD8000u,0xFF,8192u);
        memset(nor+0xE5000u,0xFF,12288u);
        bad+=check("prepare validated old settings record",
                   !st_save(OBJ_SETTINGS,oldData,sizeof oldData));
        bad+=check("prepare validated old song index record",
                   !st_save(OBJ_SONGIDX,oldData,sizeof oldData));
        bad+=check("prepare validated old RESTORE LAST record",
                   !st_save(OBJ_AUTOSAVE,oldData,sizeof oldData));
        /* The very last proposed 4 KiB sector is deliberately poisoned:
         * complete preflight MUST reject before erasing the first sector. */
        const uint32_t poisoned=LIB_BASE+LIB_BANKS*2u*LIB_SECTOR-1u;
        nor[poisoned]=0xA5u;
        beforeWrites=writes;beforeErases=erases;
        bad+=check("late unknown LIBRARY sector aborts ALL project erases",
                   clean_layout_initialize()==1 && writes==beforeWrites &&
                   erases==beforeErases &&
                   nor[st_sector(OBJ_SONG1+2u,0)]!=0xFFu);
        nor[poisoned]=0xFFu;
        /* A late foreign byte in USER companion must block project+LIBRARY
         * erasures too. ALL 53 sectors are preflighted before the first erase. */
        const uint32_t userPoison=0xFE000u+4095u;
        const uint8_t oldUserPoison=nor[userPoison];
        nor[userPoison]=0x21u;
        beforeWrites=writes;beforeErases=erases;
        bad+=check("unknown USER companion blocks ALL 40 project/LIBRARY erases",
                   clean_layout_initialize()==1 && writes==beforeWrites &&
                   erases==beforeErases);
        nor[userPoison]=oldUserPoison;
        /* A foreign byte in the very last auxiliary sector (FM6 voices)
         * must refuse to erase any earlier project/USER/settings sector. */
        const uint32_t auxPoison=0xE7FFFu;
        const uint8_t savedAux=nor[auxPoison];
        nor[auxPoison]=0x37u;
        beforeWrites=writes;beforeErases=erases;
        bad+=check("late FM6 voice-bank corruption refuses all 53-sector erases",
                   clean_layout_initialize()==1 &&
                   writes==beforeWrites && erases==beforeErases);
        nor[auxPoison]=savedAux;
        beforeWrites=writes;
        const uint8_t savedProject1=nor[0x97000u];
        const uint8_t savedUnusedLegacy=nor[0xC8000u];
        bad+=check("clean format accepts CRC-verified legacy and blank active stores",
                   clean_layout_initialize()==0);
        int allBlank=1;
        /* The first project bank holds a committed, logically EMPTY MPR1
         * record. Its valid magic prevents any second destructive reset. */
        uint32_t markerSeq=0;
        bad+=check("one-shot MPR1 empty project marker committed last",({
            int valid=mprs_latest(0u,&markerSeq)>=0 &&
                      !mprs_load(0u,saved);
            for(uint32_t i=0;i<MPR_MAX_RECORD;i++)
                if(saved[i]!=0u)valid=0;
            valid;
        }));
        for(uint32_t address=MPRS_BASE+2u*MPRS_SECTOR;
            address<LIB_BASE+LIB_BANKS*2u*LIB_SECTOR;address++)
            if(nor[address]!=0xFFu){allBlank=0;break;}
        for(uint32_t address=0xDC000u;address<0xE0000u;address++)
            if(nor[address]!=0xFFu){allBlank=0;break;}
        for(uint32_t address=0x9F000u;address<0xA0000u;address++)
            if(nor[address]!=0xFFu){allBlank=0;break;}
        for(uint32_t address=0xFE000u;address<0xFF000u;address++)
            if(nor[address]!=0xFFu){allBlank=0;break;}
        for(uint32_t index=0;index<7u;index++){
            const uint32_t base=clean_aux_address(index);
            for(uint32_t off=0;off<4096u;off++)
                if(nor[base+off]!=0xFFu){allBlank=0;break;}
        }
        bad+=check("all active sectors erased except deliberately committed empty MPR1 marker",
                   allBlank && writes>beforeWrites);
        bad+=check("unreferenced legacy P1 and extra songs are never erased",
                   nor[0x97000u]==savedProject1 &&
                   nor[0xC8000u]==savedUnusedLegacy);
        /* Clean-start USER state comes from flash, not stale RAM copies. */
        up_boot();
        bad+=check("freshly loaded USER 001..032 are all logically empty",({
            int empty=1;
            for(uint32_t slot=0;slot<UP_SLOTS;slot++)
                if(up_used(slot))empty=0;
            empty;
        }));
        bad+=check("old RESTORE LAST cannot revive a performance after fresh reset",
                   autosave_boot(1)==0);
        bad+=check("song index returns to default project after reset",({
            song_index_load();song_cur==0u;
        }));
        beforeErases=erases;beforeWrites=writes;
        bad+=check("one-shot marker refuses any second clean install",
                   clean_layout_initialize()==1 &&
                   erases==beforeErases && writes==beforeWrites);
        nor[LIB_BASE+4095u]=0x22u;
        beforeErases=erases;beforeWrites=writes;
        bad+=check("foreign bytes cannot bypass persistent one-shot marker",
                   clean_layout_initialize()==1 &&
                   erases==beforeErases && writes==beforeWrites);
        nor[LIB_BASE+4095u]=0xFFu;
    }
    /* Full first-boot behavior after a committed clean marker: USER is
     * empty, compiled LIBRARY 033..064 is available, and a newly created
     * project saves compact REFERENCES, not embedded sound data. */
    {
        uint32_t v0=0u;
        bad+=check("post-reset persistent marker remains valid",
                   mprs_latest(0u,&v0)>=0);
        bad+=check("all 32 new project sections start logically unassigned",({
            int empty=1;
            uint8_t record[MPR_MAX_RECORD];
            for(uint32_t slot=0u;slot<32u;slot++){
                memset(record,0xCC,sizeof record);
                if(mprs_load(slot,record)==0 &&
                   mpr_get32(record)==MPR_MAGIC)empty=0;
            }
            empty;
        }));
        bad+=check("all 32 factory LIBRARY fallback records are ready",({
            int valid=1;
            for(uint32_t slot=0u;slot<LIB_SLOTS;slot++)
                if(library_slot_ready(slot)!=0)valid=0;
            valid;
        }));
        song.sel=0u;trk_live=4u;
        load_depth++;
        power_on_parts();
        load_depth--;
        power_on_reference_presets();
        int factoryReady=1;
        for(uint32_t k=0;k<4u;k++)
            if(trk[k].user!=UP_SLOTS+k+1u)factoryReady=0;
        bad+=check("post-reset boot loads four distinct factory LIBRARY references",
                   factoryReady);
        bad+=check("first project save after clean initialization succeeds",
                   project_save_as(0,"FIRST NEW")==0 &&
                   project_used(0));
        bad+=check("first saved reference project survives simulated RAM reload",({
            memset(proj_slot,0,sizeof proj_slot);
            proj_fetch(0u);
            project_used(0u);
        }));
        bad+=check("post-install USER slots stay empty after project SAVE",({
            int empty=1;
            for(uint32_t k=0;k<UP_SLOTS;k++)if(up_used(k))empty=0;
            empty;
        }));
    }
    /* 53-sector reset power interruption test. A failure while erasing any
     * retired sector must leave a restartable mix of valid old and erased
     * sectors. Failure at the LAST commit must fail closed, never silently
     * retry and overwrite an ambiguous partial MPR1 header. */
    for(uint32_t trial=0;trial<4u;trial++){
        memset(nor,0xFF,sizeof nor);
        fail_erase_at=fail_prog_at=0xFFFFFFFFu;
        const uint8_t data[12]={0x4D,0x41,0x53,0x48,0x49,0x4E,0x41,3,2,1};
        int seeded=1;
        for(uint32_t bank=0;bank<20u;bank++)
            if(st_save(OBJ_SONG1+bank,data,sizeof data))seeded=0;
        for(uint32_t obj=0;obj<2u;obj++)
            if(st_save(OBJ_UPRESET0+obj,data,sizeof data))seeded=0;
        if(st_save(OBJ_UPFM6,data,sizeof data) ||
           st_save(OBJ_SETTINGS,data,sizeof data) ||
           st_save(OBJ_SONGIDX,data,sizeof data) ||
           st_save(OBJ_AUTOSAVE,data,sizeof data))seeded=0;
        bad+=check("prepare CRC-validated retired FUN/USER/settings NOR reset fixture",
                   seeded && clean_layout_preflight()==0);
        bad+=check("53 diagnostic classifications agree with safe clean preflight",({
            int agree=1;
            for(uint32_t i=0;i<53u;i++){
                uint32_t v=ed_diag_layout_sector(i);
                if(v!=0u && v!=2u)agree=0;
            }
            agree;
        }));
        uint32_t markerSequence=0u;
        if(trial<3u){
            const uint32_t nth[3]={0u,10u,24u};
            const uint32_t baseErases=erases;
            fail_erase_at=baseErases+nth[trial];
            bad+=check("interrupted erase stops before recording clean marker",
                       clean_layout_initialize()==2 &&
                       mprs_latest(0u,&markerSequence)<0 &&
                       fail_erase_at==0xFFFFFFFFu);
            bad+=check("erased plus old CRC-valid sectors permit safe resume",
                       clean_layout_preflight()==0);
            bad+=check("restarted erasure reaches final verified MPR1 marker",
                       clean_layout_initialize()==0 &&
                       mprs_latest(0u,&markerSequence)>=0);
        }else{
            fail_prog_at=MPRS_BASE; /* final committed MPR1 header */
            bad+=check("interrupted final marker program fails without succeeding",
                       clean_layout_initialize()==2 &&
                       fail_prog_at==0xFFFFFFFFu);
            uint32_t eraseCount=erases;
            bad+=check("partial committed MPR1 marker never retries automatically",
                       clean_layout_initialize()==1 &&
                       erases==eraseCount);
        }
        bad+=check("diagnostic rejects new-format or torn marker after reset",({
            uint32_t state=ed_diag_layout_sector(0u);
            state==1u || state==3u;
        }));
    }
    {
        /* A real brownout can leave sector bytes half-erased, rather than
         * failing the erase before changing any byte. That is a recovery
         * case, not an automatic permission to finish destroying data. */
        memset(nor,0xFF,sizeof nor);
        fail_erase_at=fail_prog_at=0xFFFFFFFFu;
        /* A tiny record lives entirely in the first 2 KiB; tearing that
         * range would accidentally leave a fully blank sector. Exercise a
         * real long FUN payload spanning BOTH halves instead. */
        uint8_t original[3072];
        for(uint32_t k=0;k<sizeof original;k++)original[k]=(uint8_t)(k*17u+3u);
        bad+=check("prepare long old FUN payload spanning torn erase boundary",
                   st_save(OBJ_SONG1,original,sizeof original)==0 &&
                   clean_layout_preflight()==0);
        torn_erase_at=erases;
        bad+=check("half-erased legacy sector interrupts clean initialization",
                   clean_layout_initialize()==2 &&
                   torn_erase_at==0xFFFFFFFFu);
        uint32_t erasesAtFailure=erases, writesAtFailure=writes;
        bad+=check("partial sector never passed as valid retired record or erased",
                   ed_diag_layout_sector(0u)==3u &&
                   clean_layout_preflight()==1);
        bad+=check("a second invocation never repairs torn erase destructively",
                   clean_layout_initialize()==1 &&
                   erases==erasesAtFailure && writes==writesAtFailure);
    }
    bad+=check("brownout simulations touched no out-of-bound flash",outside==0u);
    printf("MPR LIVE: %s (NOR erases=%u writes=%u)\n",bad?"FAIL":"ALL TESTS PASSED",erases,writes);
#if MASHINA_RENDER_EXPERIMENT
    {
        static uint8_t data[MPR_MAX_SETTINGS];
        mpr_capture_settings(&proj_scratch);
        proj_scratch.rsv=5;
        uint32_t n=mpr_project_settings_encode(&proj_scratch,data,sizeof data);
        memset(&proj_scratch,0,sizeof proj_scratch);
        bad+=check("FX quality v3 roundtrip",n && data[0]==3 &&
            mpr_project_settings_decode(&proj_scratch,data,n) && proj_scratch.rsv==5);
        fx_quality_unpack(5);bad+=check("FX bypass mask",fx_quality_pack()==5);
        proj_scratch.rsv=0x85u;
        n=mpr_project_settings_encode(&proj_scratch,data,sizeof data);
        memset(&proj_scratch,0,sizeof proj_scratch);
        bad+=check("DIST LITE v4 roundtrip",n && data[0]==4 &&
            mpr_project_settings_decode(&proj_scratch,data,n) && proj_scratch.rsv==0x85u);
        if(n){data[n-1]=0x88u;bad+=check("DIST LITE and OFF conflict rejected",!mpr_project_settings_decode(&proj_scratch,data,n));}
        proj_scratch.rsv=0x88u;
        bad+=check("DIST LITE and OFF not encoded",!mpr_project_settings_encode(&proj_scratch,data,sizeof data));
        fx_quality_unpack(0x85u);bad+=check("DIST LITE mask",fx_quality_pack()==0x85u);
        for(uint32_t combo=0;combo<81u;combo++){
            uint32_t x=combo;
            for(uint32_t k=0;k<4;k++){fx_quality[k]=(int16_t)(x%3u);x/=3u;}
            uint8_t mask=fx_quality_pack();
            mpr_capture_settings(&proj_scratch);
            n=mpr_project_settings_encode(&proj_scratch,data,sizeof data);
            memset(&proj_scratch,0,sizeof proj_scratch);
            int ok=n && mpr_project_settings_decode(&proj_scratch,data,n) && proj_scratch.rsv==mask;
            fx_quality_unpack(proj_scratch.rsv);
            x=combo;
            for(uint32_t k=0;k<4;k++){ok=ok && fx_quality[k]==(int16_t)(x%3u);x/=3u;}
            if(!ok){bad+=check("all FX modes roundtrip",0);break;}
        }
        fx_quality_unpack(0);
    }
#endif
    return !!bad;
}

#endif /* MPR_LIVE_NO_MAIN */
