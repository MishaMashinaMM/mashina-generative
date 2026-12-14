/* SPDX-License-Identifier: GPL-3.0-only
 * Normal M-UPGRADE handshake, matching other MASHINA installers.
 * Accept only while stopped and idle; preserve the isolated OTA staging
 * gate, JEDEC checks and existing package verification. No local arm.
 */
static void gr_update_service(void){
    if(!usb.ota_req)return;
    usb.ota_req=0;
    if(gr_running||gr_request||gr_song_mode||grdb_write_busy||
       grweb.active||grdb_preview_active||gui_clean||!usb.config)return;
    uint32_t irq=irq_save(),id=FL_FAR(fl_jedec_ram)();irq_restore(irq);
    if(id!=0x856014u&&id!=0xB36014u){grdb_status=SS_IO;gui_refresh=1;return;}
    irq=irq_save();grdb_write_busy=1;RING_PUBLISH();gr_silence();audio_silence();irq_restore(irq);
    (void)ota_session();
    /* Returns only if no reboot occurred. */
    irq=irq_save();gr_ota_gate=0;grdb_hal_write_gate=0;gr_discard_input();RING_PUBLISH();grdb_write_busy=0;irq_restore(irq);
    gui_refresh=1;
}
