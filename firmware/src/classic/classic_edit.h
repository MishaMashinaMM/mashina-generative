/* SPDX-License-Identifier: GPL-3.0-only
 * Shared timbre processing for all independent classic one-shots.
 * No allocation, per-hit histories, exact neutral bypass.
 */
#pragma once
static float ce_bip(uint8_t x){return x>=64?(float)(x-64)/63.0f:(float)((int)x-64)/64.0f;}
static float ce_ratio(uint8_t x,float octaves){return fm_exp2f(ce_bip(x)*octaves);}
static float ce_limit(float x,float lo,float hi){return x<lo?lo:x>hi?hi:x;}
static void ce_init(classic_edit_state_t *s,const uint8_t *p){
    if(!p)return;
    s->tone=ce_bip(p[CE_TONE])*0.88f;
    s->body=ce_bip(p[CE_BODY])*0.92f;
    s->snap=ce_bip(p[CE_SNAP])*0.9f;
    s->drive=(float)p[CE_DRIVE]*(7.0f/127.0f);
    if(p[CE_ATTACK]){float x=(float)p[CE_ATTACK]/127.0f;s->attack_step=1.0f/(1.0f+1764.0f*x*x);}
    else s->attack=1.0f;
    if(p[CE_GRAIN]){
        unsigned bits=16u-12u*p[CE_GRAIN]/127u;
        s->grain_scale=(float)(1u<<(bits-1));
        s->grain_period=(uint8_t)(1u+11u*p[CE_GRAIN]/127u);
    }
    s->enabled=s->tone!=0||s->body!=0||s->snap!=0||s->drive!=0||s->attack_step!=0||s->grain_period!=0;
}
static void ce_process(classic_edit_state_t *s,float *out,unsigned n){
    if(!s->enabled)return;
    for(unsigned i=0;i<n;++i){
        float x=out[i];
        // BODY: low/low-mid band; TONE: upper-mid and treble shelf.
        if(s->body!=0){s->lo+=0.035f*(x-s->lo);x+=s->body*s->lo;}
        if(s->tone!=0){s->mid+=0.22f*(x-s->mid);x+=s->tone*(x-s->mid);}
        // SNAP: signed short transient emphasis, strongest at onset.
        if(s->snap!=0){
            s->transient+=0.10f*(x-s->transient);
            float e=s->age<1323u?1.0f-(float)s->age/1323.0f:0.0f;
            x+=s->snap*e*(x-s->transient);
        }
        if(s->attack<1.0f){s->attack=ce_limit(s->attack+s->attack_step,0.0f,1.0f);x*=s->attack;}
        // DRIVE: symmetric saturation, input gain compensated at large levels.
        if(s->drive!=0){float g=1.0f+s->drive;float u=x*g;x=u/(1.0f+fm_fabsf(u));}
        // GRAIN: continuously coarsen amplitude and increase sample hold.
        if(s->grain_period){
            if(!s->grain_left){
                float q=ce_limit(x,-8.0f,8.0f)*s->grain_scale;
                s->hold=(float)(int32_t)(q+(q>=0?0.5f:-0.5f))/s->grain_scale;
                s->grain_left=s->grain_period;
            }
            --s->grain_left;x=s->hold;
        }
        out[i]=x;if(s->age<0xffffffffu)++s->age;
    }
}
