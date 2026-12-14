/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Portions Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* Phase distortion. The waveforms are a C port of the oscillator of
 * CrispyZebra (Leo Kuroshita, GPL-3.0, github.com/hugelton/CrispyZebra), the
 * author's own phase-distortion core: a -cos table read through a bent phase whose
 * bend is DCW. WAVE2 alternates with WAVE every other cycle. A second
 * line (DTN) can be mixed or ring-modulated; SUB adds a sine an octave down.
 * Envelopes are Felucca's own (ADSR, ENV -> DCW).
 * (JIANT 0.4) FB: phase feedback, line 1's output (the mean of its last two samples, as a DX operator's) bends its
 * own phase further, up to a quarter cycle: from a harder edge through growl to noise; the ENV / LFO / matrix move it
 * as E8. */
static const char *const N_PD_WAVE[] = {"SAW", "SQR", "PLS", "DSIN", "SPLS", "RSAW", "RTRI", "RTRP"};
static const char *const N_PD_WAVE2[] = {"-", "SAW", "SQR", "PLS", "DSIN", "SPLS", "RSAW", "RTRI", "RTRP"};
static const char *const N_PD_LINE[] = {"MIX", "RING"};

static inline int32_t pd_cos(uint32_t ph16)             /* -cos, Q15, from the 16-bit PD phase */
{
    return -sine_i(((ph16 & 0xFFFFu) << 16) + 0x40000000u);
}

/* one wave's bend for a block: break points and the slopes of the bent phase
 * (Q16 reciprocals), so a sample costs a multiply instead of a divide (the
 * bent phase comes out the same or 1 lower in 65536) */
typedef struct {
    uint32_t w, x, peak, rez;
    uint32_t k0, k1;
} pd_t;

static inline uint32_t pd_slope(uint32_t span, uint32_t len) { return (span << 16) / (len ? len : 1u); }

static void pd_setup(pd_t *b, uint32_t w, uint32_t dcw)
{
    uint32_t x;
    b->w = w;
    switch (w) {
    case 0:                                                  /* SAW */
        x = 32768u + ((dcw * 32767u) >> 16);
        b->k0 = pd_slope(32768u, x);
        b->k1 = pd_slope(32767u, 65535u - x);
        break;
    case 1:                                                  /* SQUARE */
        x = 32768u - ((dcw * 31120u) >> 16);
        b->k0 = pd_slope(32768u, x);
        b->k1 = pd_slope(32767u, x);
        break;
    case 2:                                                  /* PULSE */
        x = 65535u - ((dcw * 63487u) >> 16);
        b->k0 = pd_slope(65535u, x);
        break;
    case 3:                                                  /* DOUBLE SINE */
        x = 65535u - ((dcw * 49151u) >> 16);
        b->k0 = pd_slope(65535u, x);
        b->k1 = pd_slope(65535u, 65535u - x);
        break;
    case 4:                                                  /* SAW-PULSE */
        x = 65535u - ((dcw * 32767u) >> 16);
        b->peak = (x * (32768u + ((dcw * 29491u) >> 16))) >> 16;
        if (!b->peak)
            b->peak = 1;
        b->k0 = pd_slope(32768u, b->peak);
        b->k1 = pd_slope(32767u, x - b->peak);
        break;
    default:                                                 /* RESONANCE */
        x = 0;
        b->rez = (dcw * 44000u) >> 16;
        break;
    }
    b->x = x;
}

#if MASHINA_RENDER_EXPERIMENT
typedef struct {uint32_t key;pd_t pd;} render_pd_cache_t;
static render_pd_cache_t render_pd_cache[2][4];
static __attribute__((noinline)) void pd_setup_cached(pd_t *p,uint32_t w,uint32_t dcw)
{
    uint32_t key=1u+(w<<16)+dcw;
    render_pd_cache_t *entry=&render_pd_cache[MC_CPU()&1u][w&3u];
    if(entry->key!=key){
        /* pd_setup writes only the fields relevant to its waveform. */
        pd_setup(&entry->pd,w,dcw);
        entry->key=key;
    }
    *p=entry->pd;
}
#else
#define pd_setup_cached pd_setup
#endif

/* one sample at phase ph (16 bit): bipolar Q15 */
static int32_t pd_wave(const pd_t *b, uint32_t ph)
{
    uint32_t pd, x = b->x;
    switch (b->w) {
    case 0:                                                  /* SAW */
        pd = ph < x ? (ph * b->k0) >> 16 : 32768u + (((ph - x) * b->k1) >> 16);
        break;
    case 1:                                                  /* SQUARE */
        if (ph < x)
            pd = (ph * b->k0) >> 16;
        else if (ph < 32768u)
            pd = 32768u;
        else if (ph < 32768u + x)
            pd = 32768u + (((ph - 32768u) * b->k1) >> 16);
        else
            pd = 65535u;
        break;
    case 2:                                                  /* PULSE */
        pd = ph < x ? (ph * b->k0) >> 16 : 65535u;
        break;
    case 3:                                                  /* DOUBLE SINE */
        pd = ph < x ? (ph * b->k0) >> 16 : ((ph - x) * b->k1) >> 16;
        break;
    case 4:                                                  /* SAW-PULSE */
        if (ph >= x)
            pd = 65535u;
        else if (ph < b->peak)
            pd = (ph * b->k0) >> 16;
        else
            pd = 32768u + (((ph - b->peak) * b->k1) >> 16);
        break;
    default: {                                               /* RESONANCE: windowed sine, rez = pitch of the core */
        uint32_t rp = (ph + ((ph * b->rez) >> 16) * 7u) & 0xFFFFu, win;
        int32_t core = (pd_cos(rp) * 5) >> 3;
        if (b->w == 5)
            win = 65535u - ph;                               /* saw window */
        else if (b->w == 6)
            win = ph < 32768u ? ph << 1 : (65535u - ph) << 1; /* triangle window */
        else
            win = ph < 16384u ? ph << 2 : ph > 49152u ? (65535u - ph) << 2 : 65535u;   /* trapezoid */
        if (win > 65535u)
            win = 65535u;
        return (core * (int32_t)win) >> 16;                  /* |core| <= 20479: fits 32 bits */
    }
    }
    return pd_cos(pd);
}

static void phase_note_on(track_t *t, voice_t *v)
{
    v->s[4] = t->p[P_E7] << 8;   /* (0.6.81) FB as it plays, Q8 (glides to the knob's) */
    v->ph[1] = 0;
    v->ph[2] = 0;
    v->s[0] = 0;                 /* WAVE / WAVE2 toggle, line 1 */
    v->s[1] = 0;                 /* line 2 */
    v->s[2] = v->s[3] = 0;       /* (FB) line 1's last two samples */
#if MASHINA_RENDER_EXPERIMENT
    if(render_half(t)&&!v->env_out)v->s[7]=0;
#endif
}

static void phase_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t w1 = (uint32_t)p[P_E0] & 7u, w2 = (uint32_t)p[P_E1], i;
    int32_t depth = (p[P_E2] << 8) + m->cutoff + mulq15(m->envq15, p[P_E3] * 256);
    uint32_t dcw, inc = m->inc, inc2;
    int32_t det = p[P_E4], line2 = det != 0 || p[P_E5], ring = p[P_E5], sub = p[P_E6] * 200;
    int32_t d16 = det * 16 / 100, rem = det * 16 - d16 * 100;   /* (cents_inc(), written out: the host
                                                                 * compiler makes the loop slower with it) */
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2];
    int32_t tg0 = v->s[0], tg1 = v->s[1];                    /* WAVE / WAVE2 toggles */
    int32_t fb = v->s[4], f1 = v->s[2], f2 = v->s[3];        /* (JIANT 0.4) FB and its two samples; (0.6.81) FB
                                                              * ramped across the block to the knob's (Q8: a step of the
                                                              * knob jumped the phase: a click, louder the higher it was) */
    int32_t dfb = ((p[P_E7] << 8) - fb) / (int32_t)(n ? n : 1u);
    pd_t b1, b2, bm;
    int32_t mf = 0, dmf = 0;                                 /* (0.6.45) MORPH: line 1 towards the next WAVEs; (0.6.50)
                                                              * its blend ramped across the block, Q8 */
    depth = clamp(depth + (m->shape - (64 << 8)), 0, 127 << 8);
    dcw = (uint32_t)depth * 65535u / (127u << 8);
    dcw = (dcw * 56000u) >> 16;                              /* the classic range of the bend */
    inc2=0;
    if(line2){
        inc2 = pitch_inc(clamp(m->pitch16 + d16, 0, 2047));
        inc2 = fine_pitch_inc(inc2, (rem * 2367 / 16000) + m->fine);
    }
    if (t->mo_cur || t->mo_prev) {
        int32_t pos = (int32_t)w1 * 256 + t->mo_cur * 3 / 127, p0 = (int32_t)w1 * 256 + t->mo_prev * 3 / 127;   /* (x 768 / (127 << 8)) */
        w1 = ((uint32_t)pos >> 8) & 7u;
        mf = (pos & 255) << 8;
        dmf = (p0 >> 8) == (pos >> 8) ? (mf - ((p0 & 255) << 8)) / (int32_t)(n ? n : 1u) : 0;   /* (a wave crossed: no ramp) */
        mf -= dmf * (int32_t)n;                              /* (from the last block's) */
        pd_setup_cached(&bm, (w1 + 1u) & 7u, dcw);
    }
    pd_setup_cached(&b1, w1, dcw);
    const pd_t *alt=&b1;
    if(w2 && w2-1u!=w1){
        pd_setup_cached(&b2,w2-1u,dcw);
        alt=&b2;
    }
    /* Even with FB=0, retain the two previous samples for future ramps. */
    const int feedback=fb||dfb;
    for (i = 0; i < n; i++) {
        uint32_t old = ph0;
        int32_t s;
        {
            uint32_t pp=ph0>>16;
            if(feedback){
                pp=(pp+(uint32_t)((((f1+f2)>>1)*(fb>>8))>>8))&0xffffu;
                fb+=dfb;
            }
            s = pd_wave(tg0 ? alt : &b1, pp);
            if (mf && !tg0)
                s += ((pd_wave(&bm, pp) - s) * (mf >> 8)) >> 8;
            mf += dmf;
        }
        f2 = f1;
        f1 = s;
        ph0 += inc;
        if (ph0 < old)
            tg0 ^= 1;
        if (line2) {
            uint32_t old2 = ph1;
            int32_t s2 = pd_wave(tg1 ? alt : &b1, ph1 >> 16);
            ph1 += inc2;
            if (ph1 < old2)
                tg1 ^= 1;
            s = ring ? mulq15(s, s2) : (s + s2) >> 1;     /* both within +-32767 */
        }
        if (sub) {
            ph2 += inc >> 1;
            s += mulq15(osc_sine(ph2), sub);
        }
        out[i] += voice_amp(s, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[0] = tg0;
    v->s[1] = tg1;
    v->s[2] = f1;
    v->s[3] = f2;
    v->s[4] = p[P_E7] << 8;
}

#if MASHINA_RENDER_EXPERIMENT
static __attribute__((noinline)) void phase_render_half(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t w1 = (uint32_t)p[P_E0] & 7u, w2 = (uint32_t)p[P_E1], i;
    int32_t depth = (p[P_E2] << 8) + m->cutoff + mulq15(m->envq15, p[P_E3] * 256);
    uint32_t dcw, inc = m->inc, inc2;
    int32_t det = p[P_E4], line2 = det != 0 || p[P_E5], ring = p[P_E5], sub = p[P_E6] * 200;
    int32_t d16 = det * 16 / 100, rem = det * 16 - d16 * 100;   /* (cents_inc(), written out: the host
                                                                 * compiler makes the loop slower with it) */
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2];
    int32_t tg0 = v->s[0], tg1 = v->s[1];                    /* WAVE / WAVE2 toggles */
    int32_t fb = v->s[4], f1 = v->s[2], f2 = v->s[3];        /* (JIANT 0.4) FB and its two samples; (0.6.81) FB
                                                              * ramped across the block to the knob's (Q8: a step of the
                                                              * knob jumped the phase: a click, louder the higher it was) */
    int32_t dfb = ((p[P_E7] << 8) - fb) / (int32_t)(n ? n : 1u);
    pd_t b1, b2, bm;
    int32_t mf = 0, dmf = 0;                                 /* (0.6.45) MORPH: line 1 towards the next WAVEs; (0.6.50)
                                                              * its blend ramped across the block, Q8 */
    depth = clamp(depth + (m->shape - (64 << 8)), 0, 127 << 8);
    dcw = (uint32_t)depth * 65535u / (127u << 8);
    dcw = (dcw * 56000u) >> 16;                              /* the classic range of the bend */
    inc2=0;
    if(line2){
        inc2 = pitch_inc(clamp(m->pitch16 + d16, 0, 2047));
        inc2 = fine_pitch_inc(inc2, (rem * 2367 / 16000) + m->fine);
    }
    if (t->mo_cur || t->mo_prev) {
        int32_t pos = (int32_t)w1 * 256 + t->mo_cur * 3 / 127, p0 = (int32_t)w1 * 256 + t->mo_prev * 3 / 127;   /* (x 768 / (127 << 8)) */
        w1 = ((uint32_t)pos >> 8) & 7u;
        mf = (pos & 255) << 8;
        dmf = (p0 >> 8) == (pos >> 8) ? (mf - ((p0 & 255) << 8)) / (int32_t)(n ? n : 1u) : 0;   /* (a wave crossed: no ramp) */
        mf -= dmf * (int32_t)n;                              /* (from the last block's) */
        pd_setup_cached(&bm, (w1 + 1u) & 7u, dcw);
    }
    pd_setup_cached(&b1, w1, dcw);
    const pd_t *alt=&b1;
    if(w2 && w2-1u!=w1){
        pd_setup_cached(&b2,w2-1u,dcw);
        alt=&b2;
    }
    /* 22K is deliberately bandwidth-limited: keep half rate even with
     * bright waves, ring, feedback and extreme pitches. Preserve parity
     * of the two original phase wraps if a doubled increment overflows. */
    uint32_t wrap0=inc>>31,wrap1=inc2>>31;
    uint32_t substep=(inc>>1)*2u;
    inc*=2u;inc2*=2u;
    int32_t last=v->s[7];
    const int feedback=fb||dfb;
    for (i = 0; i < n; i+=2u) {
        uint32_t old = ph0;
        int32_t s;
        {
            uint32_t pp=ph0>>16;
            if(feedback){
                pp=(pp+(uint32_t)((((f1+f2)>>1)*(fb>>8))>>8))&0xffffu;
                fb+=dfb*2;
            }
            s = pd_wave(tg0 ? alt : &b1, pp);
            if (mf && !tg0)
                s += ((pd_wave(&bm, pp) - s) * (mf >> 8)) >> 8;
            mf += dmf*2;
        }
        f2 = f1;
        f1 = s;
        ph0 += inc;
        tg0 ^= (ph0 < old)^wrap0;
        if (line2) {
            uint32_t old2 = ph1;
            int32_t s2 = pd_wave(tg1 ? alt : &b1, ph1 >> 16);
            ph1 += inc2;
            tg1 ^= (ph1 < old2)^wrap1;
            s = ring ? mulq15(s, s2) : (s + s2) >> 1;     /* both within +-32767 */
        }
        if (sub) {
            ph2 += substep;
            s += mulq15(osc_sine(ph2), sub);
        }
        half_emit(out,i,voice_amp(s,m,i)*2,&last);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[0] = tg0;
    v->s[1] = tg1;
    v->s[2] = f1;
    v->s[3] = f2;
    v->s[4] = p[P_E7] << 8;
    v->s[7]=last;v->vjit=1;
}

static void phase_dispatch(track_t *t,voice_t *v,int32_t *out,uint32_t n,const vmod_t *m)
{
    if(render_half(t)){
        v->vjit=0;
        if(n==CTL){phase_render_half(t,v,out,n,m);return;}
        if(n){
            int32_t before=out[n-1u];phase_render(t,v,out,n,m);
            v->s[7]=out[n-1u]-before;return;
        }
    }
    phase_render(t,v,out,n,m);
}
#else
#define phase_dispatch phase_render
#endif

static const preset_t PHASE_PRESETS[] = {
    /* Full replacement: 10 user-bank PHASE sounds; no legacy PHASE factory presets. */
    {"PSEUDO-DIONY", {0, 3, 0, 63, 3, 0, 32, 0}, {8, 70, 90, 40}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"MAXIMUS", {0, 3, 25, 102, 0, 0, 32, 16}, {8, 70, 90, 40}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"AL-KINDI", {3, 2, 127, 32, 0, 0, 38, 51}, {0, 101, 0, 0}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"JOHN SCOTUS", {6, 5, 123, 0, 10, 0, 26, 0}, {60, 90, 115, 95}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"AL-FARABI", {6, 6, 0, 51, 12, 0, 0, 51}, {0, 85, 0, 106}, 0, TAG(NONE), FX(63, 0, 0, 0), PAT(0)},
    {"AVICENNA", {4, 0, 0, 127, 0, 1, 0, 64}, {0, 85, 0, 106}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"ANSELM", {0, 4, 63, 64, 5, 1, 25, 127}, {0, 124, 87, 87}, 0, TAG(NONE), FX(64, 0, 0, 0), PAT(0)},
    {"AVERROES", {5, 1, 64, 38, 5, 1, 19, 0}, {0, 85, 127, 87}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"COLUCCIO", {3, 3, 38, 51, 14, 0, 64, 0}, {77, 105, 32, 105}, 0, TAG(NONE), FX(0, 0, 38, 0), PAT(0)},
    {"GEMISTUS", {3, 3, 0, 114, 14, 0, 64, 51}, {77, 97, 63, 105}, 0, TAG(NONE), FX(0, 0, 38, 0), PAT(0)},

};

/* Load full common sound settings for each imported PHASE preset. */
#include "phase_factory_import.h"

static const engine_t ENG_PHASE = {
    .name = "PHASE",
    .page_title = {"PHS", "LINE"},
    .edit = {
        {"WAVE", F_ENUM, 0, 7, 0, N_PD_WAVE, 0},
        {"WAVE2", F_ENUM, 0, 8, 0, N_PD_WAVE2, 0},
        {"DCW", F_PCT, 0, 127, 60, 0, 0},
        {"ENV", F_PCT, 0, 127, 64, 0, 0},
        {"DETUNE", F_INT, 0, 127, 0, 0, "ct"},
        {"LINE", F_ENUM, 0, 1, 0, N_PD_LINE, 0},
        {"SUB", F_PCT, 0, 127, 0, 0, 0},
        {"FB", F_PCT, 0, 127, 0, 0, 0},
    },
    .presets = PHASE_PRESETS,
    .npresets = NELEM(PHASE_PRESETS),

#if !MASHINA_GENERATIVE_PLATFORM
    .note_on = phase_note_on,
#endif


#if !MASHINA_GENERATIVE_PLATFORM
    .render = phase_dispatch,
#endif

    .knob = {P_E2, P_E3, P_E4, P_REL},
};
