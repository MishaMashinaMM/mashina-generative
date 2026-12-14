/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments */
/* Shared DSP building blocks for the Felucca engines (all fixed point).
 * Voice output convention: add sample * amp to out[], where a full-scale
 * oscillator at amp = 1.0 (Q15 32767) contributes VOICE_FS. */
#define VOICE_FS 24000           /* per-voice level: one voice peaks near -6 dBFS before the master */

static inline int32_t mulq15(int32_t a, int32_t b) { return (a * b) >> 15; }
/* a * k / 65536 without 64-bit: a up to 2^31, k Q16 */
static inline int32_t mulq16(int32_t a, uint32_t k)
{
    return (int32_t)(((a >> 16) * (int32_t)k) + (int32_t)(((uint32_t)(a & 0xFFFF) * k) >> 16));
}
static inline int32_t clamp(int32_t v, int32_t lo, int32_t hi) { return v < lo ? lo : v > hi ? hi : v; }

/* sine, linearly interpolated between the 1024 table points (plain lookup: THD -55 dB) */
static inline int32_t sine_i(uint32_t ph)
{
    uint32_t i = ph >> 22;
    int32_t a = SINE[i], b = SINE[(i + 1u) & 1023u];
    return a + (((b - a) * (int32_t)((ph >> 7) & 0x7FFFu)) >> 15);
}
static inline int32_t osc_sine(uint32_t ph) { return sine_i(ph); }

/* polyBLEP residual (Q15) around a wrap of a phase accumulator */
static inline int32_t blep(uint32_t ph, uint32_t inc)
{
    uint32_t d = inc >> 15;
    int32_t x;
    if (!d)
        return 0;
    if (ph < inc) {
        x = (int32_t)(ph / d);                       /* 0..32767 */
        return x + x - ((x * x) >> 15) - 32768;
    }
    if (ph > 0xFFFFFFFFu - inc) {
        x = -(int32_t)((0xFFFFFFFFu - ph) / d);       /* -32767..0 */
        return ((x * x) >> 15) + x + x + 32768;
    }
    return 0;
}

static inline int32_t osc_saw(uint32_t ph, uint32_t inc)
{
    return ((int32_t)(ph >> 16) - 32768) - blep(ph, inc);
}

static inline int32_t osc_pulse(uint32_t ph, uint32_t inc, uint32_t pw)
{
    return (osc_saw(ph, inc) - osc_saw(ph + pw, inc)) >> 1;
}

static inline int32_t osc_tri(uint32_t ph)
{
    int32_t s = (int32_t)(ph >> 15);                 /* 0..131071 */
    return s < 65536 ? s - 32768 : 98303 - s;
}

/* tanh(x / 32768) * 32767, linearly interpolated (a plain lookup gives
 * 256-unit steps, audible on quiet signals) */
static inline int32_t softclip(int32_t x)
{
    int32_t a = x < 0 ? -x : x, i = a >> 8, y;
    if (i >= 256)
        y = TANH_Q15[256];                           /* continuous with the table */
    else
        y = TANH_Q15[i] + (((TANH_Q15[i + 1] - TANH_Q15[i]) * (a & 255)) >> 8);
    return x < 0 ? -y : y;
}

/* xorshift32 */
static inline uint32_t noise32(int32_t *st)
{
    uint32_t s = (uint32_t)*st;
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    *st = (int32_t)s;
    return s;
}

/* Trapezoidal SVF (A. Simper), unconditionally stable. Coefficients per
 * block in Q13; signals stay within +-150000 so products fit in 32 bits. */
typedef struct { int32_t a1, a2, a3; } tsvf_t;
static inline void tsvf_coef_k(tsvf_t *c, int32_t cut, int32_t k)   /* cut: 0..127 << 8, k: damping Q12 */
{
    int32_t i, g, den;
    cut = clamp(cut, 0, 127 << 8);
    i = cut >> 8;
    g = SVF_G[i];
    if (i < 127)                                       /* between table points: sweeps without 128 steps */
        g += ((SVF_G[i + 1] - g) * (cut & 255)) >> 8;
    den = 4096 + ((g * (g + k)) >> 12);
    c->a1 = (int32_t)((4096u << 13) / (uint32_t)den);
    c->a2 = (c->a1 * g) >> 12;
    c->a3 = (c->a2 * g) >> 12;
}
static inline void tsvf_coef(tsvf_t *c, int32_t cut, int32_t reso)   /* reso 0..127: damping 2.0 .. ~0.15 */
{
    tsvf_coef_k(c, cut, 8192 - reso * 7600 / 127);
}

#if MASHINA_RENDER_EXPERIMENT
/* Exact coefficient memoization. Four direct-mapped entries per core,
 * keyed by effective cutoff and resonance, not the stored patch.
 * No cache sharing between parallel voices on opposite cores. */
typedef struct { uint32_t key; tsvf_t coef; } render_svf_cache_t;
static render_svf_cache_t render_svf_cache[2][4];
static __attribute__((noinline)) void tsvf_coef_cached(tsvf_t *c,int32_t cut,int32_t res)
{
    if ((uint32_t)res>127u) {tsvf_coef(c,cut,res);return;}
    cut=clamp(cut,0,127<<8);
    uint32_t key=1u+((uint32_t)cut<<7)+(uint32_t)res;
    render_svf_cache_t *entry=&render_svf_cache[MC_CPU()&1u][((uint32_t)(cut>>8)^(uint32_t)res)&3u];
    if(entry->key!=key){
        tsvf_coef(&entry->coef,cut,res);
        entry->key=key;
    }
    *c=entry->coef;
}
/* Half-rate cutoff prewarp: preserve frequency in Hz until the new
 * Nyquist region, then cap at 0.45*22050 Hz. Reuse the full-rate table.
 * tan(2*x) = 2*tan(x)/(1-tan(x)^2); fixed point Q12.
 * Separate cache key namespace, no additional coefficient buffer. */
static __attribute__((noinline)) void tsvf_coef_half(tsvf_t *c,int32_t cut,int32_t res)
{
    cut=clamp(cut,0,127<<8);res=clamp(res,0,127);
    uint32_t key=0x80000000u| (1u+((uint32_t)cut<<7)+(uint32_t)res);
    render_svf_cache_t *entry=&render_svf_cache[MC_CPU()&1u][((uint32_t)(cut>>8)^(uint32_t)res)&3u];
    if(entry->key!=key){
        int32_t i=cut>>8,g=SVF_G[i];
        if(i<127)g+=((SVF_G[i+1]-g)*(cut&255))>>8;
        /* Avoid division near the pole, keep g*(g+k) within int32. */
        if(g>=3498)g=25861;
        else g=clamp((g*8192)/(4096-((g*g)>>12)),0,25861);
         int32_t k=8192-res*7600/127,den=4096+((g*(g+k))>>12);
        entry->coef.a1=(int32_t)((4096u<<13)/(uint32_t)den);
        entry->coef.a2=(entry->coef.a1*g)>>12;
        entry->coef.a3=(entry->coef.a2*g)>>12;
        entry->key=key;
    }
    *c=entry->coef;
}
/* RAM-only per-track test setting; changed only while idle. */
static uint8_t render_half_request[NPART];
static inline int render_half_supported(uint32_t e)
{
    return e==ENGI_ANALOG || e==ENGI_ATMOS || e==ENGI_INDUSTRIAL ||
           e==ENGI_BRASS || e==ENGI_WHEEL || e==ENGI_PHASE || e==ENGI_VOICE ||
           e==ENGI_FM6 || e==ENGI_LOFI || e==ENGI_NOISE;
}
static inline int render_half_available(const track_t *t)
{
    return render_half_supported(t->engine);
}
static inline int render_half(const track_t *t)
{
    uint32_t k=(uint32_t)(t-trk);
    return k<NPART && render_half_request[k] && render_half_available(t);
}
/* VOICE owns all generic state slots and uses vjit for WORDS. Keep
 * interpolation history and proof of actual rate separate (no voice ABI
 * or persisted data change). RATE persists across a silent/legato block;
 * ACTUAL is evidence for this block's allocator discount only. */
enum { FMT_HALF_RATE=1u, FMT_HALF_ACTUAL=2u };
static uint8_t fmt_half_flags[NPART][NVOICE];
static int32_t fmt_half_last[NPART][NVOICE];
static inline uint8_t *fmt_half_flag(const track_t *t,const voice_t *v)
{
    return &fmt_half_flags[t-trk][v-t->v];
}
static inline int32_t *fmt_half_history(const track_t *t,const voice_t *v)
{
    return &fmt_half_last[t-trk][v-t->v];
}
static inline int render_half_actual(const track_t *t,const voice_t *v)
{
    return t->engine==ENGI_VOICE ? !!(*fmt_half_flag(t,v)&FMT_HALF_ACTUAL) : v->vjit==1;
}
static inline void render_half_clear_actual(const track_t *t,voice_t *v)
{
    if(t->engine==ENGI_VOICE)*fmt_half_flag(t,v)&=(uint8_t)~FMT_HALF_ACTUAL;
    else v->vjit=0;
}
#define HALF_INC_MAX 0x39999999u /* 0.225*full Fs, 0.45*half Fs */
/* Evaluate at even full-rate indices and emit the interpolated preceding
 * midpoint plus current sample, a one-output-sample causal delay.
 * Per-voice last output uses an unused engine state slot; no new buffers. */
static inline void half_emit(int32_t *out,uint32_t i,int32_t sample,int32_t *prev)
{
    out[i]+=(*prev+sample)>>1;
    out[i+1u]+=sample;
    *prev=sample;
}
#else
#define tsvf_coef_cached tsvf_coef
#define render_half(t) 0
#endif

static inline int32_t tsvf_lp(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    *ic1 = clamp(2 * v1 - *ic1, -150000, 150000);
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return v2;
}

/* amplitude ramp over the block. Blocks are always CTL long, so x / CTL is a
 * shift (rounded towards zero, as a division); the compiler at -Os keeps
 * even constant divisions as a hardware divide, once per sample and voice */
#define CTL_LOG2 5
#if (1 << CTL_LOG2) != CTL
#error "CTL_LOG2 does not match CTL"
#endif
static inline int32_t amp_at(const vmod_t *m, uint32_t i)
{
    int32_t x = (m->amp1 - m->amp0) * (int32_t)i;
    return m->amp0 + ((x + ((x >> 31) & (CTL - 1))) >> CTL_LOG2);
}

/* a voice's sample s (Q15) at the amplitude ramp's sample i, scaled to the voice level (VOICE_FS);
 * engines whose signal peaks near half scale add it << 1 */
static inline int32_t voice_amp(int32_t s, const vmod_t *m, uint32_t i)
{
    return mulq15(mulq15(s, amp_at(m, i)), VOICE_FS);
}

/* linear up to k, then a soft knee: only the peaks above k saturate (|y| - k must stay < 2^30) */
static inline int32_t soft_knee(int32_t y, int32_t k)
{
    int32_t a = y < 0 ? -y : y;
    if (a <= k)
        return y;
    a = k + (softclip((a - k) * 2) >> 1);
    return y < 0 ? -a : a;
}

/* phase increment of pitch16 (1/16 semitone) plus ct cents: whole 1/16 semitones from the table,
 * the rest (and fine, in 1/4096) as a factor (1 ct = 2.367 / 4096) */
static inline uint32_t cents_inc(int32_t pitch16, int32_t ct, int32_t fine)
{
    int32_t d16 = ct * 16 / 100, rem = ct * 16 - d16 * 100;          /* rem: 1/1600 semitone */
    uint32_t inc = pitch_inc(clamp(pitch16 + d16, 0, 2047));
    return inc + (uint32_t)((int32_t)(inc >> 12) * (rem * 2367 / 16000 + fine));
}
