/* SPDX-License-Identifier: GPL-3.0-only
 * Dedicated GENERATIVE pattern browser and note views. Existing 240x150
 * canvas, no full framebuffer. Only the old/new playhead columns are sent
 * to the LCD during steady playback; static contents redraw on edits.
 */
#define GV_X 44
#define GV_W 192
#define GV_Y 15
#define GV_H 128
static const char *const gv_pitch_names[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
static void gv_note_name(char *s,unsigned p){
    const char *n=gv_pitch_names[p%12u];unsigned i=0;
    while(n[i]){s[i]=n[i];i++;}
    int octave=(int)(p/12u)-1;if(octave<0){s[i++]='-';octave=-octave;}
    s[i++]=(char)('0'+octave);s[i]=0;
}
static void gv_cat(char *s,const char *tail){unsigned i=0;while(s[i])i++;do{s[i++]=*tail;}while(*tail++); }
static unsigned gv_drum_pad(unsigned pitch){
#if GR_NATIVE_SONG
    return gui_note_pad(pitch);
#else
    (void)pitch;
#endif
    return 16;
}
static int gv_is_drum(unsigned t){
#if GR_NATIVE_SONG
    return gui_sound_engine(t)==GJ_DRUM;
#else
    (void)t;return 0;
#endif
}
static const char *const gv_drum_names[]={"KICK","SNARE","CLAP","RIM","CH","OH","PEDAL","RIDE","CRASH","SPLASH","TOM L","TOM M","TOM H","COWBL","SHAKER","CLAVE"};
typedef struct {gv_time time;unsigned t,pg,low,sel,drum;} gv_draw;
static unsigned gv_row_height(const gv_draw *v){return v->pg==2?32u:v->drum?16u:10u;}
static void gv_plot(const gv_draw *v,int offset,int labels){
    const gp_pattern *p=&gr_work.pattern;unsigned rh=gv_row_height(v);
    unsigned rows=v->pg==2?4u:v->drum?8u:12u;
    unsigned y0=labels?GV_Y:0;
    for(unsigned r=0;r<rows;r++){
        unsigned y=y0+r*rh;uint16_t bg=T_SURF;
        if(v->pg==2)bg=r==v->t?T_RAISE:T_SURF;
        else if(v->drum)bg=r&1u?T_RAISE:T_SURF;
        else {unsigned n=(v->low+11u-r)%12u;bg=n==1||n==3||n==6||n==8||n==10?T_BG:T_SURF;}
        cv_rect(GV_X-offset,y,GV_W,rh-1,bg);
        if(labels){
            char name[8];const char *s=name;
            if(v->pg==2){name[0]='T';name[1]=(char)('1'+r);name[2]=0;}
            else if(v->drum)s=gv_drum_names[v->low+r];
            else gv_note_name(name,v->low+11u-r);
            /* At 10 px per pitch use the compact bitmap font. */
            if(v->pg!=2&&!v->drum){if((r%2u)==0u||((v->low+11u-r)%12u)==0u)cv_text_fit(2,y,&AF_X,s,T_TEXT,T_BG,GV_X-3);}
            else cv_text_fit(2,y+(rh>16u?8:1),&AF_X,s,T_TEXT,T_BG,GV_X-3);
        }
    }
    unsigned beat=GG_PPQN*4u/p->unit,step=beat;
    if(v->pg==0&&v->time.length/beat<=12u)step=beat/4u;
    if(v->time.length/step>48u)step=v->time.bar;
    for(unsigned tick=v->time.first;tick<v->time.first+v->time.length;tick+=step){
        unsigned x=(tick-v->time.first)*GV_W/v->time.length;
        cv_rect(GV_X+(int)x-offset,y0,1,rh*rows,tick%v->time.bar==0?T_MID:T_DIM);
        if(labels&&tick%v->time.bar==0){
            char b[8];fmt_int(b,(int32_t)(tick/v->time.bar+1u));
            unsigned stride=(22u*v->time.length+GV_W*v->time.bar-1u)/(GV_W*v->time.bar);
            if(x+12<GV_W&&(!x||((tick-v->time.first)/v->time.bar)%stride==0))cv_text(GV_X+x+2,0,&AF_X,b,T_TEXT);
        }
    }
    for(unsigned t=0;t<4;t++){
        if(v->pg!=2&&t!=v->t)continue;
        const gg_buffer *b=&p->tracks[t];unsigned lo=127,hi=0;
        if(v->pg==2)for(unsigned i=0;i<b->count;i++){unsigned q=b->notes[i].pitch;if(q<lo)lo=q;if(q>hi)hi=q;}
        for(unsigned i=0;i<b->count;i++){
            gg_note n=b->notes[i];unsigned x,w,y,h;
            if(!gv_rect(v->time,n,GV_W,&x,&w))continue;
            if(v->pg==2){y=t*rh+3u+(hi>lo?(hi-n.pitch)*23u/(hi-lo):11u);h=3;}
            else if(v->drum){unsigned pad=gv_drum_pad(n.pitch);if(pad<v->low||pad>=v->low+8u)continue;y=(pad-v->low)*rh+2u;h=rh-4u;}
            else {if(n.pitch<v->low||n.pitch>=v->low+12u)continue;y=(v->low+11u-n.pitch)*rh+1u;h=rh-2u;}
            cv_rect(GV_X+(int)x-offset,y0+y,w,h,(v->pg!=2&&i==v->sel)?T_TEXT:T_THEME);
        }
    }
}
static void gv_draw_name(int change){
    if(!change)return;
    cv_begin(240,146,T_BG);
    if(gr_work.valid){
        unsigned i=gui_name_pos();const char *s=gr_work.pattern.name;
        cv_text_in(0,8,240,&AF_M,"PATTERN NAME",T_TEXT,T_BG);
        for(unsigned j=0;j<GP_NAME;j++){
            char a[2]={j<gp_strlen(s)?s[j]:'_',0};
            int x=8+(int)(j%8u)*28,y=39+(int)(j/8u)*33;
            uint16_t bg=j==i?T_THEME:T_SURF;
            cv_rect(x,y,25,28,bg);cv_text_in(x,y+5,25,&AF_M,a,T_TEXT,bg);
        }
        cv_text_in(0,113,240,&AF_S,"K1 POSITION   K2 CHARACTER",T_MID,T_BG);
        cv_text_in(0,130,240,&AF_S,"K3 DELETE   K4 --",T_MID,T_BG);
    }else cv_text_in(0,50,240,&AF_M,"NO PATTERN",T_TEXT,T_BG);
    cv_blit(0,48);lcd_sync();
    draw_text_line(0,198,240,&AF_S,"ALGORITHM: VIEW",T_MID,T_BG,1);
    draw_text_line(0,214,240,&AF_S,"SAVE: NEW PATTERN",T_THEME,T_BG,1);
    draw_text_line(0,227,240,&AF_X,"SEQ: SAVED PATTERNS",T_MID,T_BG,1);
}
static void gui_draw_visual(unsigned t,unsigned pg,int change){
    static gv_draw old;static int old_head=-1;static unsigned old_tick_ms;
    static int old_valid=-1,old_run=-1,old_err=999;static uint8_t old_note_page=255;
    change|=gui_visual_dirty;gui_visual_dirty=0;
    if(pg==4){gv_draw_name(change||old_note_page!=pg);old_note_page=(uint8_t)pg;return;}
    if(old_note_page!=pg){change=1;old_note_page=(uint8_t)pg;}
    if(old_valid!=gr_work.valid||old_run!=gr_running||old_err!=gr_error){change=1;old_valid=gr_work.valid;old_run=gr_running;old_err=gr_error;}
    if(!gr_work.valid){
        if(change){cv_begin(240,146,T_BG);cv_text_in(0,56,240,&AF_M,"NO PATTERN",T_TEXT,T_BG);cv_blit(0,48);lcd_sync();
            draw_text_line(0,200,240,&AF_S,"GENERATE OR LOAD A PATTERN",T_MID,T_BG,1);
            draw_text_line(0,220,240,&AF_S,"ALGORITHM: VIEW",T_MID,T_BG,1);}
        old_head=-1;return;
    }
    const gp_pattern *p=&gr_work.pattern;const gg_buffer *b=&p->tracks[t];
    unsigned sel=gui_note_clamp(t);gg_note n=b->count?b->notes[sel]:(gg_note){0,1,60,100};
    int playing=gr_running;
#if GR_NATIVE_SONG
    if(gr_song_mode)playing=0;
#endif
    unsigned tick=playing?gr_work.clock.tick:n.start;
    gv_draw v={gv_window(p,pg==2?0:pg==1?4:1,tick),t,pg,0,sel,(unsigned)gv_is_drum(t)};
    if(v.drum){unsigned pad=gv_drum_pad(n.pitch);v.low=pad<16?pad/8u*8u:0;}
    else v.low=gv_pitch_low(n.pitch);
    if(!v.time.length)return;
    int head=playing&&tick>=v.time.first&&tick<v.time.first+v.time.length?
        (int)(GV_X+(tick-v.time.first)*GV_W/v.time.length):-1;
    if(old.time.first!=v.time.first||old.time.length!=v.time.length||old.t!=t||old.low!=v.low||old.sel!=sel||old.drum!=v.drum||old.pg!=pg)change=1;
    if(change){
        cv_begin(240,146,T_BG);gv_plot(&v,0,1);
        if(head>=0)cv_rect(head,GV_Y,1,GV_H,T_TEXT);
        cv_blit(0,48);lcd_sync();
        char line[48]="",num[12];
        if(pg==2){
            gv_cat(line,p->name);gv_cat(line," / ");fmt_int(num,p->bars);gv_cat(line,num);gv_cat(line," BARS");
        }else if(b->count){
            if(v.drum&&gv_drum_pad(n.pitch)<16)gv_cat(line,gv_drum_names[gv_drum_pad(n.pitch)]);
            else {gv_note_name(num,n.pitch);gv_cat(line,num);}
            gv_cat(line,"  T:");fmt_int(num,n.start);gv_cat(line,num);
            gv_cat(line,"  L:");fmt_int(num,n.dur);gv_cat(line,num);
            gv_cat(line,"  V:");fmt_int(num,n.vel);gv_cat(line,num);
        }else gv_cat(line,"EMPTY TRACK / REC: INSERT");
        draw_text_line(0,196,240,&AF_X,line,T_TEXT,T_BG,1);
        draw_text_line(0,209,240,&AF_X,pg==2?"SELECT: TRACK  ALGORITHM: VIEW":"SELECT: TRACK  ALG: VIEW  PRESETS: NOTE",T_MID,T_BG,1);
        const char *knobs=pg==2?"ALL TRACKS / PLAY: AUDITION":playing?"PLAY: STOP / NOTE EDIT LOCKED":
            v.drum?"K1 PAD  K2 TIME  K3 LEN  K4 VEL":"K1 PITCH  K2 TIME  K3 LEN  K4 VEL";
        draw_text_line(0,220,240,&AF_X,knobs,T_MID,T_BG,1);
        draw_text_line(0,230,240,&AF_X,gr_error?"EDIT REJECTED / CHECK NOTES":pg==2?"SAVE: NEW PATTERN":"REC: INSERT / OCT-: DELETE",T_THEME,T_BG,1);
        old=v;old_head=head;old_tick_ms=fm1_ms;
    }else if(head!=old_head&&(fm1_ms-old_tick_ms>=45u||head<0)){
        /* Restore the previous column with exactly the same note/grid raster.
         * A 1-pixel canvas avoids a 70 KiB full-grid DMA on every playhead step. */
        if(old_head>=0){cv_begin(1,GV_H,T_BG);gv_plot(&v,old_head,0);cv_blit(old_head,48+GV_Y);lcd_sync();}
        if(head>=0){cv_begin(1,GV_H,T_TEXT);cv_blit(head,48+GV_Y);lcd_sync();}
        old_head=head;old_tick_ms=fm1_ms;
    }
}
#if GR_NATIVE_SONG
static void gui_draw_pattern_list(int change){
    static int old_db=999,old_err=999;static uint16_t old_loaded=65535u;static unsigned old_preview=255u;
    int refreshed=grdb_pattern_list_refresh();
    if(!change&&!refreshed&&old_db==grdb_status&&old_err==gr_error&&old_loaded==grdb_loaded&&old_preview==grdb_preview_active)return;
    old_db=grdb_status;old_err=gr_error;old_loaded=grdb_loaded;old_preview=grdb_preview_active;
    cv_begin(240,146,T_BG);
    char b[32],n[12];
    fmt_int(b,gui_pattern_list.rank);gv_cat(b,"/");fmt_int(n,gui_pattern_list.count);gv_cat(b,n);
    cv_text(5,0,&AF_X,"ID",T_MID);cv_text(43,0,&AF_X,"PATTERN",T_MID);
    cv_text_r(197,0,&AF_X,"BARS",T_MID,T_BG);cv_text_r(234,0,&AF_X,"BPM",T_MID,T_BG);
    if(!gui_pattern_list.shown){
        cv_text_in(0,59,240,&AF_M,grdb_status?"STORAGE NOT READY":"NO SAVED PATTERNS",T_TEXT,T_BG);
    }
    for(unsigned i=0;i<gui_pattern_list.shown;i++){
        const gbr_row *r=&gui_pattern_list.rows[i];unsigned y=16u+18u*i;
        uint16_t bg=r->id==grdb_selected?T_THEME:T_SURF;
        cv_rect(2,y,236,17,bg);
        fmt_int(n,r->id);cv_text_on(5,y+2,&AF_X,n,T_TEXT,bg);
        cv_text_fit(43,y+2,&AF_S,r->name,T_TEXT,bg,128);
        fmt_int(n,r->bars);cv_text_r(197,y+2,&AF_X,n,T_TEXT,bg);
        fmt_int(n,r->bpm);cv_text_r(234,y+2,&AF_X,n,T_TEXT,bg);
        if(r->id==grdb_loaded)cv_rect(39,y+3,2,11,T_TEXT);
    }
    cv_blit(0,48);lcd_sync();
    draw_text_line(3,196,177,&AF_X,grdb_preview_active?"PREVIEW / DRAFT PRESERVED":"SELECT: PATTERN  K1: TYPE",T_MID,T_BG,0);
    draw_text_line(180,196,57,&AF_X,b,T_TEXT,T_BG,2);
    draw_text_line(0,209,240,&AF_X,grdb_status==GB_NOT_BLANK?"REC: CLEAN INIT":grdb_status?"HOME: SCAN / GLO+HOME: INIT":"PLAY: PREVIEW / SAVE: LOAD",grdb_status?T_THEME:T_MID,T_BG,1);
    draw_text_line(0,223,240,&AF_X,grdb_status?"CHECK STORAGE":gr_error?"PREVIEW ERROR":"GLO+SAVE: NEW / ARP: PIANO ROLL",T_THEME,T_BG,1);
}
#endif
