/* SPDX-License-Identifier: GPL-3.0-only
 * First dedicated GENERATIVE panel pages. State is foreground-owned.
 * Keep page memory separate for each family, not inherited UI layers.
 */
enum { GUI_GLOBAL, GUI_PART, GUI_ACTION, GUI_MIX, GUI_DB, GUI_PLAY, GUI_SOUND, GUI_N };
enum { GUI_GENERATE, GUI_REGEN, GUI_VARIATION, GUI_MUTATE, GUI_CONTINUE };
static uint8_t gui_page,gui_sub[GUI_N],gui_action,gui_amount=25,gui_extra=1;
static const uint8_t gui_pages[GUI_N]={3,4,1,2,1,1,12};
static const char *const gui_page_name[GUI_N]={"GLOBAL RULES","TRACK RULES","COMPOSE","MIXER","LIBRARY","PLAYBACK","SOUND"};
static const char *const gui_roles[]={"OFF","BASS","LEAD","PAD","CHORD","ARP","COUNTER","TEXTURE","DRUMS"};
static const char *const gui_scales[]={"MAJOR","MINOR","DORIAN","MIXOLYD","PHRYG","LYDIAN","LOCRIAN"};
static const char *const gui_roots[]={"C","C#","D","D#","E","F","F#","G","G#","A","A#","B"};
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
    if(!pg&&e==GJ_DRUM&&k==2){gui_pad[t]=(uint8_t)clamp((int32_t)gui_pad[t]+delta,0,15);return;}
    uint32_t irq=irq_save();int rc=SS_OK;
    if(!gns_quiet(t)){irq_restore(irq);gr_error=GG_INVALID;return;}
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
        gr_edit=gr_work.profile;
#if FELUCCA_FLASH
        grdb_loaded=0;
#if GR_NATIVE_SONG
        grdb_profile_id=0;
#endif
#endif
    }
}
