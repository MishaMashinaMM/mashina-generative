/* SPDX-License-Identifier: GPL-3.0-only
 * GN1 native USB service. Foreground only; never calls storage in ISR.
 * Upload staging aliases grdb_wire, so panel edits are inhibited until
 * completion, timeout or USB reset. All writes use the existing gate.
 */
#include "../../generative/protocol.h"
static gw_session grweb;
static uint32_t grweb_at,grweb_reset;
static uint8_t grweb_raw[GW_RAW],grweb_reply[GW_RAW],grweb_frame[GW_FRAME];
static uint32_t ota_now_ms(void){return fm1_ms;}
static void ota_idle(void){fm1_wdt_feed();}
static int grweb_put(void *ctx,uint8_t type,uint16_t id,const uint8_t *b,uint16_t n){
    (void)ctx;int rc=SS_BAD;so_rec rec;
    if(type==GB_PATTERN){
        gp_pattern p={0};unsigned bank=gr_work.bank^1u;
        for(unsigned t=0;t<4;t++)p.tracks[t]=(gg_buffer){gr_work.banks[bank][t],GR_NOTES,0};
        if(gp_decode(&p,b,n))return SS_BAD;
        const gt_route route[4]={{1,0,0},{2,0,0},{3,0,0},{10,0,0}};
        gt_image im={grdb_next_events,GR_EVENTS,0,0,0};
        if(gt_prepare(&im,&p,route))return SS_BAD;
    }else if(type==GB_PROFILE){
        gf_profile p;if(gf_decode(&p,b,n))return SS_BAD;
    }else if(type==GB_SONG){
        gb_song p={0};if(gb_song_head(b,n,&p))return SS_BAD;
        for(unsigned i=0;i<p.count;i++){
            gb_row row;if(gb_row_read(b+GB_SONG_HEAD+i*GB_ROW_BYTES,&row))return SS_BAD;
            if((rc=so_find(&grdb_store,GB_PATTERN,row.pattern,&rec)))return rc;
        }
    }else if(type==GB_SOUND){
        gj_sound *p=&grdb_project.track[0].sound;
        if(gj_sound_decode(p,b,n)||!gns_valid(p))return SS_BAD;
    }else if(type==GB_PROJECT){
        if(gj_decode(&grdb_project,b,n)||!gns_global_valid(&grdb_project))return SS_BAD;
        for(unsigned t=0;t<4;t++)if(!gns_valid(&grdb_project.track[t].sound))return SS_BAD;
        if((rc=gj_refs(&grdb_store,&grdb_project)))return rc;
    }else return SS_BAD;
    uint32_t irq=irq_save();grdb_write_busy=1;RING_PUBLISH();gr_silence();audio_silence();irq_restore(irq);
    rc=so_put(&grdb_store,type,id,b,n);
    if(!rc)grdb_status=gb_measure(&grdb_store,&grdb_stats);
    else grdb_status=rc;
    irq=irq_save();grdb_hal_write_gate=0;gr_discard_input();RING_PUBLISH();grdb_write_busy=0;irq_restore(irq);
    return rc;
}
static void grweb_service(void){
    if(grweb_reset!=usb.resets||!usb.config){
        memset(&grweb,0,sizeof grweb);grweb_reset=usb.resets;
    }
    if(grweb.active&&fm1_ms-grweb_at>10000u)grweb.active=0;
    const uint8_t *p;uint32_t n;
    if(!ota_frame_get(&p,&n))return;
    unsigned bytes=gw_decode(p,n,grweb_raw);ota_frame_done();
    if(!bytes||grweb_raw[1]>GW_ABORT||!grweb_raw[1]||!usb.config)return;
    uint8_t cmd=grweb_raw[1];unsigned reply=0;int rc;
    grweb_reply[0]=1;grweb_reply[1]=cmd|128u;
    grweb_reply[2]=grweb_raw[2];grweb_reply[3]=grweb_raw[3];
    if(gr_running||gr_request||gr_song_mode||grdb_write_busy)rc=SS_BUSY;
    else{
        if(cmd==GW_INFO&&!grdb_store.ready&&!grweb.active)grdb_probe();
        /* Compact command plus body, removing sequence and version. */
        grweb_raw[3]=cmd;
        rc=gw_handle(&grweb,&grdb_store,grdb_wire,sizeof grdb_wire,grweb_raw+3,bytes-3,
                     grweb_reply+5,&reply,grweb_put,0);
        if(!rc&&grweb.active)grweb_at=fm1_ms;
    }
    grweb_reply[4]=(uint8_t)rc;
    unsigned w=gw_encode(grweb_reply,5+reply,grweb_frame);
    if(w)ota_wire_send(grweb_frame,w);
}

static int grweb_upload_active(void){return grweb.active;}
