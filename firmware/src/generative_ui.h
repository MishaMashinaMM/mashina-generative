/* SPDX-License-Identifier: GPL-3.0-only
 * First dedicated GENERATIVE panel pages. State is foreground-owned.
 * Keep page memory separate for each family, not inherited UI layers.
 */
#include "../../generative/pattern_view.h"
#if GR_NATIVE_SONG
#include "../../generative/db_runtime.h"
static gbr_list gui_pattern_list;
#endif
enum { GUI_GLOBAL, GUI_PART, GUI_ACTION, GUI_MIX, GUI_DB, GUI_PLAY, GUI_SOUND, GUI_NOTE, GUI_SONG, GUI_N };
enum { GUI_GENERATE, GUI_REGEN, GUI_VARIATION, GUI_MUTATE, GUI_CONTINUE };
static uint8_t gui_refresh;
static uint8_t gui_page,gui_sub[GUI_N],gui_action,gui_amount=25,gui_extra=1;
static const uint8_t gui_pages[GUI_N]={3,4,1,7,1,1,12,5,2};
static const char *const gui_page_name[GUI_N]={"GLOBAL RULES","TRACK RULES","COMPOSE","MIXER","LIBRARY","PLAYBACK","SOUND","NOTE EDIT","SONG EDIT"};
static const char *const gui_roles[]={"OFF","BASS","LEAD","PAD","CHORD","ARP","COUNTER","TEXTURE","DRUMS"};
static const char *const gui_scales[]={"MAJOR","MINOR","DORIAN","MIXOLYD","PHRYG","LYDIAN","LOCRIAN"};
static const char *const gui_roots[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
static const char *const gui_outputs[]={"INTERNAL","BOTH","USB MIDI"};
static const char *const gui_actions[]={"GENERATE","REGEN","VARIATION","MUTATE","CONTINUE"};
static const char *const gui_types[]={"","PATTERN","SONG","PROFILE","SOUND","PROJECT"};
typedef struct {const char *label,*name;uint32_t value,min,max;uint8_t hex;} gui_field;
static gui_field gui_number(const char *label,unsigned value,unsigned min,unsigned max){
    return (gui_field){label,0,value,min,max,0};
}
static gui_field gui_enum(const char *label,unsigned value,unsigned max,const char *const *names){
    return (gui_field){label,names[value<=max?value:0],value,0,max,0};
}
static unsigned gui_track(void){return song.sel%4u;}
#if GR_NATIVE_SONG
/* First-install confirmation state: warning must have been drawn, all
 * buttons released, then a fresh REC+SAVE hold for three seconds.
 * A different key, encoder motion, timeout or upload cancels it. */
static uint8_t gui_clean,gui_clean_shown,gui_clean_released;
static uint32_t gui_clean_since,gui_clean_hold;
static void gui_clean_cancel(void){gui_clean=gui_clean_shown=gui_clean_released=0;gui_clean_hold=0;}
static uint8_t gui_pad[4],gui_custom[4];
static const char *const gui_engines[]={"ANALOG","FM6","LOFI","DRUM"};
static const char *const gui_pads[]={"KICK","SNARE","CLAP","RIM","CLOSED","OPEN","PEDAL","RIDE","CRASH","SPLASH","LOW TOM","MID TOM","HIGH TOM","COWBELL","SHAKER","CLAVE"};
static const char *const gui_models[]={"AC","808","909"};
static const char *const gui_drum_fields[]={"TUNE","DECAY","ATTACK","TONE","BODY","SNAP","DRIVE","GRAIN"};
static unsigned gui_sound_engine(unsigned t){
    for(unsigned e=0;e<4;e++)if(trk[t].eng_req==gns_engines[e])return e;
    return GJ_ANALOG;
}
static unsigned gui_sound_param(unsigned pg,unsigned k){
    static const uint8_t ids[7][4]={
        {P_E0,P_E1,P_E2,P_E3},{P_E4,P_E5,P_E6,P_E7},
        {P_ATK,P_DEC,P_SUS,P_REL},{P_FTYPE,P_FCUT,P_FRES,P_ED_FLT},
        {P_LRATE,P_LWAVE,P_LPHASE,P_LFADE},{P_LD_PIT,P_LD_FLT,P_LD_SHP,P_LD_AMP},
        {P_DIST,P_CHOR,P_DLY,P_REV}
    };
    if(pg>=1&&pg<=7)return ids[pg-1][k];
    if(pg>=8&&pg<=11){
        if(k==3)return P_COUNT;
        return P_M1SRC+(pg-8u)*3u+k;
    }
    return k==2?P_VOICE:k==3?P_GLIDE:P_COUNT;
}
static gui_field gui_sound_get(unsigned t,unsigned pg,unsigned k){
    unsigned e=gui_sound_engine(t);
    if(!pg){
        if(k==0)return gui_enum("ENGINE",e,3,gui_engines);
        if(k==1)return (gui_field){"FACTORY",gui_custom[t]?"CUSTOM":gns_factory_name(e,trk[t].preset),trk[t].preset,0,gns_factory_count(e)-1,0};
        if(e==GJ_DRUM&&k==2)return gui_enum("PAD",gui_pad[t],15,gui_pads);
        if(e==GJ_DRUM&&k==3){
            unsigned model=gh_ready[t]?gh_kit[t].pad[gui_pad[t]].model:GD_909;
            return gui_enum("MODEL",model-GD_AC,2,gui_models);
        }
    }
    if(e==GJ_DRUM&&pg>=1&&pg<=3){
        gd_kit fallback;const gd_pad *p;
        if(gh_ready[t])p=&gh_kit[t].pad[gui_pad[t]];else{gd_acoustic(&fallback);p=&fallback.pad[gui_pad[t]];}
        if(pg<3){
            unsigned i=(pg-1u)*4u+k;
            if(p->model==GD_AC&&(i==2||i==6||i==7))return (gui_field){gui_drum_fields[i],"N/A",0,0,0,0};
            return gui_number(gui_drum_fields[i],p->edit[i],0,127);
        }
        if(k==0)return gui_number("LEVEL",p->level,0,127);
        if(k==1)return gui_number("PAN",p->pan,0,127);
        if(k==2)return gui_number("GM NOTE",gd_note[gui_pad[t]],0,0);
        return (gui_field){"PAD",gui_pads[gui_pad[t]],0,0,0,0};
    }
    unsigned id=gui_sound_param(pg,k);
    if(id>=P_COUNT)return (gui_field){"","",0,0,0,0};
    const param_desc_t *d=track_desc(&trk[t],id);
    int value=clamp(trk[t].p[id],d->min,d->max);
    const char *name=0;
    if(d->names){uint32_t n;unsigned i=name_of(d,value,&n);if(i<n)name=d->names[i];}
    return (gui_field){d->label,name,(uint32_t)(value+128),(uint32_t)(d->min+128),(uint32_t)(d->max+128),0};
}
static void gui_sound_turn(unsigned t,unsigned pg,unsigned k,int32_t delta){
    unsigned e=gui_sound_engine(t);
    if(!delta)return;
    if(!pg&&e==GJ_DRUM&&k==2){gui_pad[t]=(uint8_t)clamp((int32_t)gui_pad[t]+delta,0,15);gr_error=0;return;}
    uint32_t irq=irq_save();int rc=SS_OK;
    if(!pg&&k<=1){
        unsigned engine=k==0?(unsigned)clamp((int32_t)e+delta,0,3):e;
        unsigned index=k==0?0:(unsigned)clamp((int32_t)trk[t].preset+delta,0,gns_factory_count(e)-1);
        if(engine!=e||index!=trk[t].preset||gui_custom[t]){rc=gns_factory(t,engine,index);if(!rc)gui_custom[t]=0;}
    }else if(!pg&&e==GJ_DRUM&&k==3){
        unsigned pad=gui_pad[t],old=gh_ready[t]?gh_kit[t].pad[pad].model:GD_909;
        unsigned model=old;int step=delta>0?1:-1;
        for(int m=(int)old+step;m>=GD_AC&&m<=GD_909;m+=step){
            if((m==GD_AC&&gd_ac_kind(pad)<0)||(m==GD_909&&pad>=GD_COWBELL))continue;
            model=(unsigned)m;break;
        }
        if(model!=old){rc=gns_pad_model(t,pad,model);if(!rc)gui_custom[t]=1;}
    }else if(e==GJ_DRUM&&pg>=1&&pg<=3){
        gui_field f=gui_sound_get(t,pg,k);
        if(f.max>f.min){
            unsigned field=pg==3?8u+k:(pg-1u)*4u+k;
            rc=gns_pad_edit(t,gui_pad[t],field,(unsigned)clamp((int32_t)f.value+delta,0,127));
            if(!rc)gui_custom[t]=1;
        }
    }else{
        unsigned id=gui_sound_param(pg,k);
        if(id<P_COUNT){
            const param_desc_t *d=track_desc(&trk[t],id);
            trk[t].p[id]=(int16_t)param_turn(d,trk[t].p[id],delta);
            gui_custom[t]=1;
        }
    }
    RING_PUBLISH();irq_restore(irq);
    gr_error=rc?GG_INVALID:GG_OK;
}
#endif
static uint16_t gui_note_index[4],gui_song_row;
static uint8_t gui_name_cursor,gui_visual_dirty;
static const char *const gui_note_titles[]={"PIANO ROLL","ROLL 4 BARS","ALL TRACKS","NOTE EDIT","PATTERN NAME"};
static unsigned gui_name_pos(void){
    unsigned n=gr_work.valid?(unsigned)gp_strlen(gr_work.pattern.name):0;
    if(n>=GP_NAME)n=GP_NAME-1;
    if(gui_name_cursor>n)gui_name_cursor=(uint8_t)n;
    return gui_name_cursor;
}
static void gui_name_turn(unsigned k,int32_t d){
    if(!d||!gr_work.valid)return;
    char *name=gr_work.pattern.name;unsigned len=(unsigned)gp_strlen(name),i=gui_name_pos();
    if(k==0){gui_name_cursor=(uint8_t)clamp((int32_t)i+d,0,len<GP_NAME?len:GP_NAME-1);gui_visual_dirty=1;return;}
    if(k==1){
        int c=i<len?(uint8_t)name[i]:'A';
        c=clamp(c+d,i?32:33,126);
        name[i]=(char)c;
        if(i==len)name[i+1]=0;
        if(!gp_name_ok(name))return;
    }else if(k==2&&len>1&&i<len){
        for(unsigned j=i;j<len;j++)name[j]=name[j+1];
        gui_name_pos();
    }else return;
#if FELUCCA_FLASH
    grdb_loaded=0;
#endif
    gui_visual_dirty=1;
}
static unsigned gui_note_clamp(unsigned t){
    unsigned n=gr_work.valid?(unsigned)gr_work.pattern.tracks[t].count:0;
    if(!n)gui_note_index[t]=0;
    else if(gui_note_index[t]>=n)gui_note_index[t]=(uint16_t)(n-1u);
    return gui_note_index[t];
}
#if GR_NATIVE_SONG
static unsigned gui_note_pad(unsigned pitch){
    for(unsigned i=0;i<16;i++)if(gd_note[i]==pitch)return i;
    return 16u;
}
#endif
static void gui_note_change(unsigned op,unsigned k,int32_t delta){
    unsigned t=gui_track(),i=gui_note_clamp(t),selected=i;
    if(!gr_work.valid){gr_error=GG_INVALID;return;}
    const gg_buffer *b=&gr_work.pattern.tracks[t];
    unsigned len=gp_length(gr_work.pattern.bars,gr_work.pattern.beats,gr_work.pattern.unit);
    gg_note n=b->count?b->notes[i]:(gg_note){0,120,60,100};
    if(op==GR_NOTE_INSERT){
        unsigned at=b->count?n.start+n.dur:0;
        if(at>=len){gr_error=GG_INVALID;return;}
        n.start=(uint16_t)at;if(n.dur>len-at)n.dur=(uint16_t)(len-at);
#if GR_NATIVE_SONG
        if(!b->count&&gui_sound_engine(t)==GJ_DRUM)n.pitch=36;
#endif
    }else if(op==GR_NOTE_REPLACE){
        if(!b->count)return;
        if(k==0){
#if GR_NATIVE_SONG
            if(gui_sound_engine(t)==GJ_DRUM){
                unsigned pad=gui_note_pad(n.pitch);
                if(pad>=16)pad=delta<0?15u:0u;
                else pad=(unsigned)clamp((int32_t)pad+delta,0,15);
                n.pitch=gd_note[pad];
            }else
#endif
            n.pitch=(uint8_t)clamp((int32_t)n.pitch+delta,0,127);
        }
        else if(k==1)n.start=(uint16_t)clamp((int32_t)n.start+delta,0,(int32_t)(len-n.dur));
        else if(k==2)n.dur=(uint16_t)clamp((int32_t)n.dur+delta,1,(int32_t)(len-n.start));
        else n.vel=(uint8_t)clamp((int32_t)n.vel+delta,1,127);
    }
    gr_error=gr_note_edit(&gr_work,t,i,op,n,&selected);
    if(!gr_error){gui_note_index[t]=(uint16_t)selected;gui_visual_dirty=1;
#if FELUCCA_FLASH
        grdb_loaded=0;
#endif
    }
}
#if GR_NATIVE_SONG
static unsigned gui_row_clamp(void){
    if(!grdb_song.count)gui_song_row=0;
    else if(gui_song_row>=grdb_song.count)gui_song_row=grdb_song.count-1u;
    return gui_song_row;
}
static void gui_song_turn(unsigned pg,unsigned k,int32_t d){
    if(!d)return;
    unsigned row=gui_row_clamp();
    if(!pg){
        if(!grdb_song.count)return;
        gb_row *r=&grdb_song.rows[row];
        if(!k){grdb_song_edit(2,row,d);return;}
        if(k==1)r->repeat=(uint16_t)clamp((int32_t)r->repeat+d,1,127);
        if(k==2){int x=(r->bpm?r->bpm-19:0)+d;x=clamp(x,0,281);r->bpm=x?(uint16_t)(x+19):0;}
        if(k==3)r->transpose=(int8_t)clamp((int32_t)r->transpose+d,-36,36);
    }else{
        if(!grdb_song.rows)return;
        if(k==0)grdb_song.bpm=(uint16_t)clamp((int32_t)grdb_song.bpm+d,20,300);
        if(k==1)grdb_song.loop=(uint8_t)clamp((int32_t)grdb_song.loop+d,0,1);
        if(k==2)grdb_song.passes=(uint16_t)clamp((int32_t)grdb_song.passes+d,1,127);
        if(k==3)return;
    }
    grdb_song_dirty=1;grdb_song_id=0;
}
#endif
static unsigned gui_max_bars(unsigned beats,unsigned unit){
    unsigned n=65535u/(beats*GG_PPQN*4u/unit);return n>GG_BARS?GG_BARS:n;
}
static int gui_dirty(void){
    uint8_t a[GF_BYTES],b[GF_BYTES];
    if(!gr_work.has_profile)return 1;
    return gf_encode(&gr_edit,a,sizeof a)||gf_encode(&gr_work.profile,b,sizeof b)||memcmp(a,b,sizeof a)!=0;
}
static gui_field gui_get(unsigned k){
    gg_global *g=&gr_edit.global;gg_part *p=&gr_edit.part[gui_track()];
    unsigned pg=gui_sub[gui_page],t=gui_track();
#if GR_NATIVE_SONG
    if(gui_page==GUI_SOUND)return gui_sound_get(t,pg,k);
#endif
    if(gui_page==GUI_NOTE){
        unsigned i=gui_note_clamp(t);
        if(!gr_work.valid||!gr_work.pattern.tracks[t].count)return (gui_field){"EMPTY","-",0,0,0,0};
        gg_note n=gr_work.pattern.tracks[t].notes[i];
        unsigned len=gp_length(gr_work.pattern.bars,gr_work.pattern.beats,gr_work.pattern.unit);
        if(k==0){
#if GR_NATIVE_SONG
            if(gui_sound_engine(t)==GJ_DRUM){
                unsigned pad=gui_note_pad(n.pitch);
                return (gui_field){"PAD",pad<16?gui_pads[pad]:"UNKNOWN",pad<16?pad:0,0,15,0};
            }
#endif
            return gui_number("PITCH",n.pitch,0,127);
        }
        if(k==1)return gui_number("START",n.start,0,len-n.dur);
        if(k==2)return gui_number("LENGTH",n.dur,1,len-n.start);
        return gui_number("VELOCITY",n.vel,1,127);
    }
#if GR_NATIVE_SONG
    if(gui_page==GUI_SONG){
        if(!pg){
            unsigned row=gui_row_clamp();
            if(!grdb_song.count)return (gui_field){"EMPTY","-",0,0,0,0};
            gb_row r=grdb_song.rows[row];
            if(k==0)return gui_number("PATTERN",r.pattern,1,65535);
            if(k==1)return gui_number("REPEAT",r.repeat,1,127);
            if(k==2)return (gui_field){"BPM",r.bpm?0:"SONG",r.bpm,0,300,0};
            return gui_number("TRANS",r.transpose+36,0,72);
        }
        if(k==0)return gui_number("BPM",grdb_song.bpm?grdb_song.bpm:120,20,300);
        if(k==1)return (gui_field){"MODE",grdb_song.loop?"LOOP":"FINITE",grdb_song.loop,0,1,0};
        if(k==2)return gui_number("PASSES",grdb_song.passes?grdb_song.passes:1,1,127);
        return gui_number("ROWS",grdb_song.count,0,GB_ROWS);
    }
#endif
    if(gui_page==GUI_GLOBAL){
        if(pg==0){
            if(k==0)return (gui_field){"SEED",0,g->seed,0,0xffffffffu,1};
            if(k==1)return gui_number("BPM",gr_edit.bpm,20,300);
            if(k==2)return gui_enum("ROOT",g->root,11,gui_roots);
            return gui_enum("SCALE",g->scale,GG_SCALE_N-1,gui_scales);
        }
        if(pg==1){
            if(k==0)return gui_number("BARS",g->bars,1,gui_max_bars(g->beats,g->unit));
            if(k==1)return gui_number("BEATS",g->beats,1,12);
            if(k==2)return gui_number("UNIT",g->unit,4,8);
            return gui_number("SWING",g->swing,0,100);
        }
        if(k==0)return gui_number("HARMONY",g->harmony,0,100);
        if(k==1)return gui_number("CHANGES",g->changes,0,100);
        if(k==2)return gui_number("TENSION",g->tension,0,100);
        return gui_number("EXPERIM",g->experiment,0,100);
    }
    if(gui_page==GUI_PART){
        if(pg==0){
            if(k==0)return gui_enum("ROLE",p->role,GG_ROLE_N-1,gui_roles);
            if(k==1)return gui_number("DENSITY",p->density,0,100);
            if(k==2)return gui_number("PLAYFUL",p->playfulness,0,100);
            return gui_number("REPEAT",p->repetition,0,100);
        }
        if(pg==1){
            if(k==0)return gui_number("COMPLEX",p->complexity,0,100);
            if(k==1)return gui_number("MOVE",p->movement,0,100);
            if(k==2)return gui_number("GATE",p->gate,1,100);
            return gui_number("INTERACT",p->interaction,0,100);
        }
        if(pg==2){
            if(k==0)return gui_number("LOW",p->low,0,p->high);
            if(k==1)return gui_number("HIGH",p->high,p->low,127);
            if(k==2)return gui_number("VELOCITY",p->velocity,1,127);
            return gui_number("DYNAMICS",p->dynamics,0,100);
        }
        if(k==0)return gui_number("HUMAN",p->humanize,0,100);
        if(k==1)return (gui_field){"LOCK",(gr_edit.locks&(1u<<t))?"ON":"OFF",(gr_edit.locks>>t)&1u,0,1,0};
        if(k==2)return gui_number("NOTES",gr_work.valid?gr_work.pattern.tracks[t].count:0,0,GR_NOTES);
        return (gui_field){"VARIANT",0,gr_edit.variant[t],0,0xffffffffu,1};
    }
    if(gui_page==GUI_ACTION){
        if(k==0)return gui_enum("ACTION",gui_action,GUI_CONTINUE,gui_actions);
        if(k==1)return gui_number("MUTATE %",gui_amount,0,100);
        if(k==2)return gui_number("ADD BARS",gui_extra,1,32);
        return (gui_field){"SCOPE",gui_action==GUI_REGEN?"TRACK":"UNLOCKED",0,0,0,0};
    }
    if(gui_page==GUI_MIX){
        if(!pg){
            if(k==0)return gui_number("CHANNEL",midi_rx_channel(t),1,16);
            if(k==1)return gui_number("LEVEL",trk[t].p[P_LEVEL],0,127);
            if(k==2)return gui_number("PAN",trk[t].p[P_PAN]+64,0,127);
            return (gui_field){"MUTE",trk[t].p[P_MUTE]?"ON":"OFF",!!trk[t].p[P_MUTE],0,1,0};
        }
#if GR_NATIVE_SONG
        if(pg>=3){
            unsigned id=gns_global_ids[(pg-3u)*4u+k];
            const param_desc_t *d=&GP[id];
            int v=clamp(song.g[id],d->min,d->max);const char *name=0;
            if(d->names){uint32_t n;unsigned i=name_of(d,v,&n);if(i<n)name=d->names[i];}
            return (gui_field){d->label,name,(uint32_t)(v+128),(uint32_t)(d->min+128),(uint32_t)(d->max+128),0};
        }
#endif
        if(pg==2){
            if(k==0)return gui_enum("OUTPUT",gr_output,2,gui_outputs);
            if(k==1)return (gui_field){"USB",usb.config?"LINK":"NONE",0,0,0,0};
            if(k==2)return (gui_field){"MIDI",gr_midi_fault?"ERROR":"READY",0,0,0,0};
            return (gui_field){"PORT","USB",0,0,0,0};
        }
        if(k==0)return gui_number("TRANS",midi_transpose[t]+36,0,72);
        if(k==1)return gui_number("DIST",trk[t].p[P_DIST],0,127);
        if(k==2)return gui_number("DELAY",trk[t].p[P_DLY],0,127);
        return gui_number("REVERB",trk[t].p[P_REV],0,127);
    }
    if(gui_page==GUI_DB){
#if FELUCCA_FLASH
#if GR_NATIVE_SONG
        if(k==0)return (gui_field){"OBJECT",gui_types[grdb_type<=5?grdb_type:0],grdb_type,1,5,0};
#else
        if(k==0)return (gui_field){"OBJECT","PATTERN",1,1,1,0};
#endif
        if(k==1)return gui_number("ID",grdb_selected,0,65535);
        if(k==2)return (gui_field){"LOAD","SAVE",0,0,0,0};
        return (gui_field){"NEW","GLO+SAVE",0,0,0,0};
#endif
    }
    if(k==0)return gui_number("BPM",gr_work.valid?gr_work.pattern.bpm:0,0,300);
    if(k==1)return gui_number("BARS",gr_work.valid?gr_work.pattern.bars:0,0,32);
    if(k==2)return gui_number("TRACK",t+1,1,4);
    return (gui_field){"STATE",gr_running?"PLAY":"STOP",0,0,0,0};
}
/* These hints describe the encoders actually consumed by ui_input.
 * Read-only fields never imply that their knob changes a value. */
static const char *gui_select_hint(void){
    if(gui_page==GUI_DB)return "SELECT: ID";
    if(gui_page==GUI_SONG)return "SELECT: ROW";
    return "SELECT: TRACK";
}
static const char *gui_algo_hint(void){
    return gui_pages[gui_page]>1?"ALGORITHM: PAGE":"ALGORITHM: --";
}
static const char *gui_presets_hint(void){
    if(gui_page==GUI_SOUND)return "PRESETS: FACTORY";
    if(gui_page==GUI_NOTE)return gui_sub[GUI_NOTE]==2||gui_sub[GUI_NOTE]==4?"PRESETS: --":"PRESETS: NOTE";
    return "PRESETS: --";
}
static int gui_knob_editable(unsigned k,gui_field f){
    if(gui_page==GUI_PLAY)return 0;
    if(gui_page==GUI_DB)return k==0;
    if(gui_page==GUI_PART&&gui_sub[GUI_PART]==3&&k==2)return 0;
    if(gui_page==GUI_SONG){
#if GR_NATIVE_SONG
        if(!gui_sub[GUI_SONG]&&!grdb_song.count)return 0;
        if(gui_sub[GUI_SONG]&&k==3)return 0;
#else
        return 0;
#endif
    }
    return f.max>f.min||f.hex;
}
static void gui_open(unsigned page){
    if(gui_page==page)gui_sub[page]=(uint8_t)((gui_sub[page]+1u)%gui_pages[page]);
    gui_page=(uint8_t)page;
}
static void gui_turn(unsigned k,int32_t d){
    if(!d)return;
    gg_global *g=&gr_edit.global;gg_part *p=&gr_edit.part[gui_track()];
    gui_field f=gui_get(k);unsigned pg=gui_sub[gui_page],t=gui_track();
#if GR_NATIVE_SONG
    if(gui_page==GUI_SOUND){gui_sound_turn(t,pg,k,d);return;}
#endif
    if(gui_page==GUI_NOTE){if(pg==4)gui_name_turn(k,d);else if(pg!=2)gui_note_change(GR_NOTE_REPLACE,k,d);return;}
#if GR_NATIVE_SONG
    if(gui_page==GUI_SONG){gui_song_turn(pg,k,d);return;}
#endif
    if(f.hex&&gui_page==GUI_GLOBAL){g->seed+=(uint32_t)d;return;}
    if(f.hex&&gui_page==GUI_PART){gr_edit.variant[t]+=(uint32_t)d;return;}
    unsigned v=(unsigned)clamp((int32_t)f.value+d,(int32_t)f.min,(int32_t)f.max);
    if(gui_page==GUI_GLOBAL){
        if(!pg){if(k==1)gr_edit.bpm=(uint16_t)v;else if(k==2)g->root=v;else if(k==3)g->scale=v;}
        else if(pg==1){
            if(k==0)g->bars=v;else if(k==1)g->beats=v;else if(k==2)g->unit=d>0?8:4;else g->swing=v;
            unsigned max=gui_max_bars(g->beats,g->unit);if(g->bars>max)g->bars=(uint8_t)max;
        }else{uint8_t *a[]={&g->harmony,&g->changes,&g->tension,&g->experiment};*a[k]=(uint8_t)v;}
    }else if(gui_page==GUI_PART){
        if(!pg){uint8_t *a[]={&p->role,&p->density,&p->playfulness,&p->repetition};*a[k]=(uint8_t)v;}
        else if(pg==1){uint8_t *a[]={&p->complexity,&p->movement,&p->gate,&p->interaction};*a[k]=(uint8_t)v;}
        else if(pg==2){uint8_t *a[]={&p->low,&p->high,&p->velocity,&p->dynamics};*a[k]=(uint8_t)v;}
        else if(k==0)p->humanize=(uint8_t)v;
        else if(k==1){
            gr_edit.locks=(uint8_t)((gr_edit.locks&~(1u<<t))|(v<<t));
            if(gr_work.has_profile)gr_work.profile.locks=gr_edit.locks;
        }
    }else if(gui_page==GUI_ACTION){
        if(k==0)gui_action=(uint8_t)v;else if(k==1)gui_amount=(uint8_t)v;else if(k==2)gui_extra=(uint8_t)v;
    }else if(gui_page==GUI_MIX){
        if(!pg){
            if(k==0)midi_rx[t]=(uint8_t)v;else if(k==1)trk[t].p[P_LEVEL]=(int16_t)v;
            else if(k==2)trk[t].p[P_PAN]=(int16_t)v-64;else trk[t].p[P_MUTE]=(int16_t)v;
        }
#if GR_NATIVE_SONG
        else if(pg>=3){
            unsigned id=gns_global_ids[(pg-3u)*4u+k];
            song.g[id]=(int16_t)param_turn(&GP[id],song.g[id],d);
        }
#endif
        else if(pg==2){
            if(k==0){gr_output=(uint8_t)v;gr_error=0;}
        }else{
            if(k==0)midi_transpose[t]=(int8_t)((int)v-36);
            else{static const uint8_t ids[4]={P_TRANS,P_DIST,P_DLY,P_REV};trk[t].p[ids[k]]=(int16_t)v;}
        }
    }
}
static void gui_execute(void){
    unsigned t=gui_track(),action=gui_page==GUI_ACTION?gui_action:GUI_GENERATE;
    if(action==GUI_GENERATE)gr_error=gr_generate(&gr_work,&gr_edit,15);
    else if(action==GUI_REGEN)gr_error=gr_generate(&gr_work,&gr_edit,1u<<t);
    else if(gui_dirty())gr_error=GG_INVALID;
    else if(action==GUI_VARIATION)gr_error=gr_variation(&gr_work,15);
    else if(action==GUI_MUTATE)gr_error=gr_mutate(&gr_work,15,gui_amount);
    else gr_error=gr_continue(&gr_work,gui_extra);
    if(!gr_error){
        gr_edit=gr_work.profile;memset(gui_note_index,0,sizeof gui_note_index);gui_name_cursor=0;gui_visual_dirty=1;
#if FELUCCA_FLASH
        grdb_loaded=0;
#if GR_NATIVE_SONG
        grdb_profile_id=0;
#endif
#endif
    }
}
