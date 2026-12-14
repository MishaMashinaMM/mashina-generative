/* SPDX-License-Identifier: GPL-3.0-only
 * Explicit local arm, normal M-UPGRADE handshake, isolated OTA staging.
 * The database gate is never armed by the updater.
 */
static uint32_t gr_update_at;
static uint8_t gr_update_enable;
static int gr_update_armed(void){
    if(gr_update_enable&&(fm1_ms-gr_update_at>=60000u||gr_running||gr_request||gr_song_mode||grweb.active||!usb.config))
        gr_update_enable=0;
    return gr_update_enable;
}
static void gr_update_arm(void){
    if(gr_running||gr_request||gr_song_mode||grdb_write_busy||grweb.active||gui_clean||!usb.config)return;
    gr_update_at=fm1_ms;gr_update_enable=1;gui_refresh=1;
}
static void gr_update_service(void){
    int armed=gr_update_armed();
    if(!usb.ota_req)return;
    usb.ota_req=0;
    if(!armed)return;
    gr_update_enable=0;
    uint32_t irq=irq_save(),id=FL_FAR(fl_jedec_ram)();irq_restore(irq);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;gui_refresh=1;return;}
    irq=irq_save();grdb_write_busy=1;RING_PUBLISH();gr_silence();audio_silence();irq_restore(irq);
    (void)ota_session();
    /* Returns only if no reboot occurred. */
    irq=irq_save();gr_ota_gate=0;grdb_hal_write_gate=0;gr_discard_input();RING_PUBLISH();grdb_write_busy=0;irq_restore(irq);
    gui_refresh=1;
}
