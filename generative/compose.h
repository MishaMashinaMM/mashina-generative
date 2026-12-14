/* SPDX-License-Identifier: GPL-3.0-only
 * GENERATIVE first portable composition core. No HAL, heap, audio or I/O.
 * All musical decisions occur in the foreground at generation time.
 * Notes use the same six-byte in-memory layout as STUDIO sm_note.
 * Prototype rules/seed version 2; no persistent wire format yet.
 */
#ifndef GENERATIVE_COMPOSE_H
#define GENERATIVE_COMPOSE_H
#include <stdint.h>
#include <stddef.h>
#define GG_TRACKS 4u
#define GG_PPQN 480u
#define GG_BARS 32u
#define GG_VERSION 2u
enum { GG_OK=0, GG_INVALID=-1, GG_FULL=-2 };
enum { GG_OFF, GG_BASS, GG_LEAD, GG_PAD, GG_CHORD, GG_ARP, GG_COUNTER, GG_TEXTURE, GG_DRUMS, GG_ROLE_N };
enum { GG_MAJOR, GG_MINOR, GG_DORIAN, GG_MIXOLYDIAN, GG_PHRYGIAN, GG_LYDIAN, GG_LOCRIAN, GG_SCALE_N };
typedef struct { uint16_t start,dur; uint8_t pitch,vel; } gg_note;
typedef struct {
    uint32_t seed;
    uint8_t root,scale,bars,beats,unit; /* meter numerator, denominator (4 or 8) */
    uint8_t harmony,changes; /* percent; seventh-chord chance, chord-change chance */
    uint8_t tension,experiment,swing; /* cadence freedom, chromatic chance, offbeat delay */
} gg_global;
typedef struct {
    uint8_t role,low,high,density,playfulness,gate,velocity,dynamics;
    uint8_t repetition,complexity,movement,humanize,interaction;
} gg_part;
typedef struct { uint8_t degree[GG_BARS],tones[GG_BARS]; uint16_t bar_ticks,length; } gg_harmony;
typedef struct { gg_note *notes; size_t capacity,count; } gg_buffer;
static const uint8_t gg_scales[GG_SCALE_N][7]={
    {0,2,4,5,7,9,11},{0,2,3,5,7,8,10},{0,2,3,5,7,9,10},
    {0,2,4,5,7,9,10},{0,1,3,5,7,8,10},{0,2,4,6,7,9,11},{0,1,3,5,6,8,10}
};
static uint32_t gg_rng(uint32_t *s){
    uint32_t x=*s; if(!x)x=0x6d2b79f5u;
    x^=x<<13; x^=x>>17; x^=x<<5; return *s=x;
}
static unsigned gg_rand(uint32_t *s,unsigned n){ return gg_rng(s)%n; }
static uint32_t gg_stream(uint32_t seed,unsigned tag){
    uint32_t x=seed^(0x9e3779b9u*(tag+1u));
    x^=x>>16; x*=0x7feb352du; x^=x>>15; x*=0x846ca68bu; x^=x>>16;
    return x?x:1u;
}
static int gg_global_ok(const gg_global *g){
    if(!g||g->root>11||g->scale>=GG_SCALE_N||!g->bars||g->bars>GG_BARS||
       !g->beats||g->beats>12||(g->unit!=4&&g->unit!=8)||g->harmony>100||g->changes>100||g->tension>100||g->experiment>100||g->swing>100)return 0;
    return (uint32_t)g->bars*g->beats*GG_PPQN*4u/g->unit<=65535u;
}
static int gg_part_ok(const gg_part *p){
    return p&&p->role<GG_ROLE_N&&p->low<=p->high&&p->high<128&&p->density<=100&&
        p->playfulness<=100&&p->gate>=1&&p->gate<=100&&p->velocity>=1&&p->velocity<=127&&p->dynamics<=100&&
        p->repetition<=100&&p->complexity<=100&&p->movement<=100&&p->humanize<=100&&p->interaction<=100;
}
static int gg_harmonize(const gg_global *g,gg_harmony *h){
    static const uint8_t next[7][6]={{3,4,5,1,0,4},{4,4,0,6,3,5},{5,3,4,0,1,5},
        {4,0,1,5,4,0},{0,0,5,0,3,5},{3,1,4,0,2,4},{0,0,5,4,0,2}};
    uint32_t rng; unsigned b; uint8_t d=0;
    if(!gg_global_ok(g)||!h)return GG_INVALID;
    rng=gg_stream(g->seed,0);
    h->bar_ticks=(uint16_t)(g->beats*GG_PPQN*4u/g->unit);
    h->length=(uint16_t)((uint32_t)h->bar_ticks*g->bars);
    for(b=0;b<GG_BARS;b++){
        if(b>=g->bars){h->degree[b]=0;h->tones[b]=0;continue;}
        if(b&&gg_rand(&rng,100)<g->changes){
            if(gg_rand(&rng,100)<g->tension/2u)d=(uint8_t)gg_rand(&rng,7);
            else d=next[d][gg_rand(&rng,6)];
            /* Strong phrase endings favor tonic; TENSION weakens the cadence. */
            if((b+1u==g->bars||(b+1u)%4u==0u)&&gg_rand(&rng,100)>=g->tension)d=0;
        }
        h->degree[b]=d;
        h->tones[b]=(uint8_t)(gg_rand(&rng,100)<g->harmony?4u:3u);
    }
    return GG_OK;
}
static int gg_harmony_ok(const gg_global *g,const gg_harmony *h){
    unsigned b; if(!gg_global_ok(g)||!h||h->bar_ticks!=g->beats*GG_PPQN*4u/g->unit||
        h->length!=(uint32_t)h->bar_ticks*g->bars)return 0;
    for(b=0;b<g->bars;b++)if(h->degree[b]>6||(h->tones[b]!=3&&h->tones[b]!=4))return 0;
    return 1;
}
static int gg_pitch(const gg_global *g,const gg_part *p,unsigned degree,int target){
    unsigned pc=(g->root+gg_scales[g->scale][degree%7u])%12u;
    int k,best=-1,dist=1000;
    for(k=p->low+(int)((pc+12u-p->low%12u)%12u);k<=p->high;k+=12){
        int d=k-target;if(d<0)d=-d;
        if(d<dist){best=k;dist=d;}
    }
    return best;
}
/* Choose the closest available pitch class without scanning the whole MIDI range. */
static int gg_pc(const gg_part *p,unsigned pc,int target){
    int k,best=-1,dist=1000;
    for(k=p->low+(int)((pc+12u-p->low%12u)%12u);k<=p->high;k+=12){
        int d=k-target;if(d<0)d=-d;
        if(d<dist){best=k;dist=d;}
    }
    return best;
}
static unsigned gg_vel(const gg_part *p,uint32_t *rng,int accent){
    int spread=p->dynamics*32/100;
    int v=p->velocity+accent+(int)gg_rand(rng,(unsigned)(2*spread+1))-spread;
    return (unsigned)(v<1?1:v>127?127:v);
}
/* Emit once for counting, once for writing; no partial output on GG_FULL. */
typedef struct { gg_note *out; size_t n; } gg_writer;
static void gg_emit(gg_writer *w,unsigned at,unsigned dur,int pitch,unsigned vel,unsigned end){
    if(pitch<0||pitch>127||at>=end||!dur)return;
    if(dur>end-at)dur=end-at;
    if(w->out)w->out[w->n]=(gg_note){(uint16_t)at,(uint16_t)dur,(uint8_t)pitch,(uint8_t)vel};
    w->n++;
}
/* Standard GM notes. Engine kit mapping must implement these exact keys. */
static void gg_drum(gg_writer *w,const gg_part *p,uint32_t *rng,unsigned at,unsigned step,unsigned beat_steps,unsigned steps,unsigned bar,unsigned len,unsigned span){
    unsigned d=p->density,play=p->playfulness,c=p->complexity,beat=step/beat_steps,pos=step%beat_steps;
    unsigned dur=span<48u?span:48u; /* prevent overlapping retriggers */
    if(!pos){
        if((beat%2u==0&&gg_rand(rng,100)<d)||(beat%2u&&gg_rand(rng,100)<d*play/100u))
            gg_emit(w,at,dur,36,gg_vel(p,rng,10),len);
        if(beat%2u&&gg_rand(rng,100)<d){
            int snare=c&&gg_rand(rng,100)<c/5u?39:38;
            gg_emit(w,at,dur,snare,gg_vel(p,rng,6),len);
        }
        if(!step&&bar%4u==0&&gg_rand(rng,100)<d*c/200u)
            gg_emit(w,at,dur,49,gg_vel(p,rng,5),len);
    }else if(gg_rand(rng,100)<d*play/200u)gg_emit(w,at,dur,36,gg_vel(p,rng,-9),len);
    if(gg_rand(rng,100)<d*(pos%2u?play:100u)/100u){
        int hat=gg_rand(rng,100)<play/5u?46:42;
        if(c&&gg_rand(rng,100)<c/4u)hat=51;
        gg_emit(w,at,dur,hat,gg_vel(p,rng,pos?-9:0),len);
    }
    if(c&&step+beat_steps>=steps&&bar%4u==3u&&gg_rand(rng,100)<d*c/150u){
        static const uint8_t toms[]={45,47,50};
        int tom=toms[gg_rand(rng,3)];
        gg_emit(w,at,dur,tom,gg_vel(p,rng,-5),len);
    }
}
/* Timing is materialized once. Use a separate stream so timing changes do
 * not accidentally alter pitch/rhythm decisions. Same-step notes share
 * a timestamp. Jitter +/-24 ticks; swing delays odd sixteenths <=40 ticks.
 * The resulting timestamps stay strictly ordered and inside their bar. */
static unsigned gg_time(const gg_global *g,const gg_part *p,uint32_t *rng,unsigned s,unsigned steps){
    int at=(int)(120u*s),j=p->humanize*24/100;
    if(s&1u)at+=g->swing*40/100;
    if(j)at+=(int)gg_rand(rng,(unsigned)(2*j+1))-j;
    if(at<0)at=0;
    if((unsigned)at>=steps*120u)at=(int)(steps*120u-1u);
    return (unsigned)at;
}
static size_t gg_run(const gg_global *g,const gg_harmony *h,const gg_part *p,unsigned track,uint32_t variation,gg_note *out){
    gg_writer w={out,0};
    uint32_t rng=gg_stream(g->seed^variation,track+1u),time_rng=gg_stream(g->seed^variation,track+9u);
    unsigned b,s,step_ticks=120,steps=h->bar_ticks/step_ticks,beat_steps=(GG_PPQN*4u/g->unit)/step_ticks;
    int center=((int)p->low+p->high)/2,prev=center;
    /* First-bar rhythm and relative degree cells can recur in later bars,
     * transposed to the current harmony. No mutable state survives generation. */
    uint8_t motif_on[48]={0},motif_degree[48]={0};
    if(p->role==GG_OFF||!p->density)return 0;
    for(b=0;b<g->bars;b++){
        unsigned chord=h->degree[b],base=b*h->bar_ticks,tones=h->tones[b];
        unsigned local_time=gg_time(g,p,&time_rng,0,steps);
        for(s=0;s<steps;s++){
            unsigned next_time=s+1u<steps?gg_time(g,p,&time_rng,s+1u,steps):h->bar_ticks;
            unsigned at=base+local_time,span=next_time-local_time,degree=chord,prob=p->density,voice_count=1,j;
            int target=prev,chosen;
            local_time=next_time;
            if(p->role==GG_DRUMS){gg_drum(&w,p,&rng,at,s,beat_steps,steps,b,h->length,span);continue;}
            switch(p->role){
            case GG_BASS:
                if(s%beat_steps)prob=prob*p->playfulness/100u;
                if(s%beat_steps&&gg_rand(&rng,100)<p->playfulness)degree+=gg_rand(&rng,7);
                else if(s&&gg_rand(&rng,100)<p->playfulness)degree+=4;
                target=center;break;
            case GG_PAD:
                if(s)continue;
                span=h->bar_ticks-(at-base);voice_count=tones;target=center-7;break;
            case GG_CHORD:
                if(s%beat_steps)prob=prob*p->playfulness/100u;
                voice_count=tones;target=center-7;break;
            case GG_ARP:
                degree+=2u*(s%tones);if(p->complexity&&gg_rand(&rng,100)<p->complexity/3u)degree+=7u-2u*(s%tones)+2u*gg_rand(&rng,tones);target=center;break;
            case GG_LEAD:case GG_COUNTER:case GG_TEXTURE:
                if(p->role==GG_COUNTER&&s%beat_steps==0)prob/=3u;
                if(p->role==GG_TEXTURE){prob/=4u;target=center;}
                if(gg_rand(&rng,100)<p->playfulness){
                    unsigned jump=2u+p->movement*10u/100u;
                    degree=gg_rand(&rng,7);target+=(int)gg_rand(&rng,2u*jump+1u)-(int)jump;
                }else degree+=2u*gg_rand(&rng,tones);
                if(s%beat_steps&&p->complexity&&gg_rand(&rng,100)<p->complexity/4u)degree=gg_rand(&rng,7);
                break;
            default:continue;
            }
            /* Interaction uses a shared metric accent grid, not another
             * track's mutable state. Lead/counter use complementary accents. */
            if(p->interaction){
                unsigned a=(s%beat_steps==0);
                if(p->role==GG_COUNTER)a=!a;
                if(a)prob+=(100u-prob)*p->interaction/200u;
                else prob-=prob*p->interaction/200u;
            }
            chosen=gg_rand(&rng,100)<prob;
            if(!b){motif_on[s]=(uint8_t)chosen;motif_degree[s]=(uint8_t)((degree+7u-chord)%7u);}
            else if(p->repetition&&gg_rand(&rng,100)<p->repetition){
                chosen=motif_on[s];degree=chord+motif_degree[s];
            }
            if(!chosen)continue;
            for(j=0;j<voice_count;j++){
                int pitch=gg_pitch(g,p,degree+2u*j,target+(int)j*4);
                unsigned dur=span*p->gate/100u;
                /* Chromatic passing tones only on weak melodic subdivisions;
                 * preserve the shared harmonic structure and drum mapping. */
                if(pitch>=0&&voice_count==1&&s%beat_steps&&g->experiment&&
                   gg_rand(&rng,100)<g->experiment/2u){
                    unsigned pc=(unsigned)(pitch+(gg_rand(&rng,2)?1:11))%12u;
                    int alt=gg_pc(p,pc,pitch);
                    if(alt>=0)pitch=alt;
                }
                if(pitch<0)continue;
                gg_emit(&w,at,dur?dur:1u,pitch,gg_vel(p,&rng,s%beat_steps?0:5),h->length);
                if(voice_count==1)prev=pitch;
            }
        }
    }
    return w.n;
}
/* Independent per-track random streams allow regeneration of selected tracks.
 * Caller owns the harmony and destination; selected tracks can be left intact.
 * Different track index is a different stream. Sound presets are not inputs.
 */
static int gg_generate_track_variant(const gg_global *g,const gg_harmony *h,const gg_part *p,unsigned track,uint32_t variant,gg_buffer *buf){
    size_t n;
    if(!gg_harmony_ok(g,h)||!gg_part_ok(p)||track>=GG_TRACKS||!buf||(!buf->notes&&buf->capacity))return GG_INVALID;
    n=gg_run(g,h,p,track,variant,NULL);
    if(n>buf->capacity)return GG_FULL;
    buf->count=gg_run(g,h,p,track,variant,buf->notes);
    return GG_OK;
}
static int gg_generate_track(const gg_global *g,const gg_harmony *h,const gg_part *p,unsigned track,gg_buffer *buf){
    return gg_generate_track_variant(g,h,p,track,0,buf);
}
#endif
