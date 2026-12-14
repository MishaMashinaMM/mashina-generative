/* SPDX-License-Identifier: GPL-3.0-only
 * INDUSTRIAL: playable dual-oscillator bass and lead synth.
 * Reuses Felucca's band-limited oscillators, tanh softclip and trapezoidal SVF.
 * No dynamically allocated state, samples, additional voices or effect buses.
 * Feedback is bounded, and drive uses a pre-scaled 32-bit multiply.
 */
static const char *const N_IND_WAVE[] = {"SAW", "PULSE", "SAW+SQR", "RING", "TRI", "SQR"};
/* Extra controls share four existing DRUM-only parameter IDs, never used for
 * industrial synthesis by other engines. No persistent data layout changes. */
enum { IND_WAVE2 = P_LN8, IND_MIX = P_LN9, IND_SUB = P_LN10, IND_MODE = P_LN11 };
static const char *const N_IND_WAVE2[] = {"FOLLOW", "SAW", "SQR", "TRI", "SIN", "PULSE"};
static const char *const N_IND_MODE[] = {"LP", "HP", "BP"};
static const param_desc_t INDUSTRIAL_EXTRA[4] = {
    {"WAVE2", F_ENUM, 0, 5, 0, N_IND_WAVE2, 0},
    {"MIX", F_PCT, 0, 127, 25, 0, 0},
    {"SUB", F_PCT, 0, 127, 32, 0, 0},
    {"MODE", F_ENUM, 0, 2, 0, N_IND_MODE, 0},
};
/* Corresponding factory preset defaults in unchanged preset index order. */
static const uint8_t INDUSTRIAL_EXTRA_PRESETS[][4] = {
    {0, 0, 38, 0},
    {0, 0, 38, 0},
    {1, 26, 63, 0},
    {0, 32, 32, 0},
    {0, 0, 101, 0},
    {0, 127, 89, 0},
    {1, 51, 64, 0},
    {5, 51, 63, 0},
    {5, 51, 63, 0},
    {5, 51, 51, 0},
    {0, 0, 64, 0},
    {2, 19, 63, 0},

};


static void industrial_note_on(track_t *t, voice_t *v)
{
    (void)t;
    v->ph[1] = v->ph[0] + 0x40000000u; /* fat oscillator starts out of phase */
    v->ph[2] = v->ph[0] >> 1;
    v->s[0] = v->s[1] = 0;             /* SVF integrators */
    v->s[2] = 0;                       /* bounded previous sample feedback */
    v->s[3] = 0;                       /* sample hold for CRUSH */
    v->s[4] = 0;                       /* decimation counter */
#if MASHINA_RENDER_EXPERIMENT
    if(render_half(t)&&!v->env_out)v->s[7]=0;
#endif
}

/* Pure oscillator lookup: FOLLOW is resolved once per control block.
 * Inactive oscillators still advance phase for smooth live parameter changes. */
static inline int32_t industrial_osc(uint32_t w,uint32_t ph,uint32_t inc)
{
    switch(w){
    case 2: return osc_pulse(ph,inc,0x80000000u);
    case 3: return osc_tri(ph);
    case 4: return osc_sine(ph);
    case 5: return osc_pulse(ph,inc,0x50000000u);
    default:return osc_saw(ph,inc);
    }
}
static void industrial_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], inc = m->inc, i;
    /* FAT is 0..127 cents. A nonzero FAT adds a second band-limited oscillator.
     * METAL progressively adds a pitch-related ring component rather than noise. */
    uint32_t inc2 = p[P_E1] ? fine_pitch_inc(cents_inc(m->pitch16, p[P_E1], 0), m->fine) : inc;
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], subph = v->ph[2];
    int32_t ic1 = v->s[0], ic2 = v->s[1], prev = v->s[2];
    int32_t held = v->s[3], count = v->s[4];
    int32_t mix = (int32_t)p[IND_MIX] * 258;       /* oscillator 2 balance, 0..32766 Q15 */
    int32_t metal = (int32_t)p[P_E3] * 220;           /* 0..27940 Q15 */
    int32_t feed = (int32_t)p[P_E5] * 160;            /* 0..20320 Q15 */
    int32_t gain = 32768 + (int32_t)p[P_E2] * 700;   /* 1..3.7x, applied to half-scale */
    int32_t holdstep = 1 + (int32_t)p[P_E4] / 18;    /* 1..8 samples, bounded */
    int32_t submix = (int32_t)p[IND_SUB] * 258;
    uint32_t w2 = (uint32_t)clamp(p[IND_WAVE2], 0, 5);
    uint32_t mode = (uint32_t)clamp(p[IND_MODE], 0, 2);
    int32_t fk = 8192 - (int32_t)p[P_E7] * 7600 / 127;
    int32_t cut = ((int32_t)p[P_E6] << 8) + m->cutoff;
    tsvf_t flt;
    tsvf_coef(&flt, cut, p[P_E7]);
    uint32_t w1=wave==1?5u:wave==4?3u:wave==5?2u:1u;
    if(!w2)w2=wave==1?5u:wave==2||wave==5?2u:wave==3?4u:wave==4?3u:1u;
    const int use_second=mix||metal;
    for (i = 0; i < n; i++) {
        int32_t s;
        subph += inc >> 1;
        /* With feedback disabled, discarded CRUSH input samples cannot
         * affect the held signal. Still advance every oscillator phase,
         * keep the last pre-hold sample for a later FEED change, and run
         * the filter at full rate. Feedback requires every input sample. */
        if (feed || count <= 0 || i + 1u == n) {
            int32_t a=industrial_osc(w1,ph0,inc);
            int32_t b=use_second?industrial_osc(w2,ph1,inc2):0;
            s = a + mulq15(b - a, mix);
            /* Preserve Q15 rounding even at SUB=0. */
            s = mulq15(s, 32767 - submix);
            if(submix)s+=mulq15(osc_sine(subph),submix);
            if(metal)s+=mulq15(mulq15(a,b)-s,metal);
            if(feed)s+=mulq15(prev,feed);
            s=clamp(s,-32767,32767);
            prev=softclip(((s >> 2) * (gain >> 2)) >> 11);
        }
        ph0 += inc;
        ph1 += inc2;
        if (count-- <= 0) {
            held = prev;
            count = holdstep - 1;
        }
        s = held;
        /* Existing trapezoidal SVF plus post-filter soft saturation. */
        s = svf_mode(&flt, s >> 1, &ic1, &ic2, mode, fk) << 1;
        s = softclip(s);
        out[i] += voice_amp(s, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = subph;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = prev;
    v->s[3] = held;
    v->s[4] = count;
}

#if MASHINA_RENDER_EXPERIMENT
static __attribute__((noinline)) void industrial_render_half(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], inc = m->inc, i;
    /* FAT is 0..127 cents. A nonzero FAT adds a second band-limited oscillator.
     * METAL progressively adds a pitch-related ring component rather than noise. */
    uint32_t inc2 = p[P_E1] ? fine_pitch_inc(cents_inc(m->pitch16, p[P_E1], 0), m->fine) : inc;
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1], subph = v->ph[2];
    int32_t ic1 = v->s[0], ic2 = v->s[1], prev = v->s[2];
    int32_t held = v->s[3], count = v->s[4];
    int32_t mix = (int32_t)p[IND_MIX] * 258;       /* oscillator 2 balance, 0..32766 Q15 */
    int32_t metal = (int32_t)p[P_E3] * 220;           /* 0..27940 Q15 */
    int32_t feed = (int32_t)p[P_E5] * 160;            /* 0..20320 Q15 */
    int32_t gain = 32768 + (int32_t)p[P_E2] * 700;   /* 1..3.7x, applied to half-scale */
    int32_t holdstep = 1 + (int32_t)p[P_E4] / 18;    /* 1..8 samples, bounded */
    int32_t submix = (int32_t)p[IND_SUB] * 258;
    uint32_t w2 = (uint32_t)clamp(p[IND_WAVE2], 0, 5);
    uint32_t mode = (uint32_t)clamp(p[IND_MODE], 0, 2);
    int32_t fk = 8192 - (int32_t)p[P_E7] * 7600 / 127;
    int32_t cut = ((int32_t)p[P_E6] << 8) + m->cutoff;
    tsvf_t flt;
    /* Keep pitch and real-time envelope. The native SVF uses half-rate coefficients.
     * Feedback and sample hold are intentionally lower-bandwidth in 22K. */
    if(inc>HALF_INC_MAX || inc2>HALF_INC_MAX ||
       (metal && (uint64_t)inc+inc2>HALF_INC_MAX)){
        int32_t before=out[n-1u];industrial_render(t,v,out,n,m);
        v->s[7]=out[n-1u]-before;return;
    }
    tsvf_coef_half(&flt,cut,p[P_E7]);
    /* Preserve the exact sub-phase increment even for odd inc. */
    uint32_t substep=(inc>>1)*2u;
    inc*=2u;inc2*=2u;
    int32_t last=v->s[7];
    if(holdstep<2)holdstep=2;
    uint32_t w1=wave==1?5u:wave==4?3u:wave==5?2u:1u;
    if(!w2)w2=wave==1?5u:wave==2||wave==5?2u:wave==3?4u:wave==4?3u:1u;
    const int use_second=mix||metal;
    for (i = 0; i < n; i+=2u) {
        int32_t s;
        subph += substep;
        /* With feedback disabled, discarded CRUSH input samples cannot
         * affect the held signal. Still advance every oscillator phase,
         * keep the last pre-hold sample for a later FEED change, and run
         * the filter at full rate. Feedback requires every input sample. */
        if (feed || count <= 0 || i + 2u == n) {
            int32_t a=industrial_osc(w1,ph0,inc);
            int32_t b=use_second?industrial_osc(w2,ph1,inc2):0;
            s = a + mulq15(b - a, mix);
            /* Preserve Q15 rounding even at SUB=0. */
            s = mulq15(s, 32767 - submix);
            if(submix)s+=mulq15(osc_sine(subph),submix);
            if(metal)s+=mulq15(mulq15(a,b)-s,metal);
            if(feed)s+=mulq15(prev,feed);
            s=clamp(s,-32767,32767);
            prev=softclip(((s >> 2) * (gain >> 2)) >> 11);
        }
        ph0 += inc;
        ph1 += inc2;
        if(count<=0){
            held=prev;
            count+=holdstep;
        }
        count-=2;
        s = held;
        /* Existing trapezoidal SVF plus post-filter soft saturation. */
        s = svf_mode(&flt, s >> 1, &ic1, &ic2, mode, fk) << 1;
        s = softclip(s);
        half_emit(out,i,voice_amp(s,m,i)*2,&last);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = subph;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = prev;
    v->s[3] = held;
    v->s[4] = count;
    v->s[7]=last;v->vjit=1;
}

static void industrial_dispatch(track_t *t,voice_t *v,int32_t *out,uint32_t n,const vmod_t *m)
{
    if(render_half(t)){
        v->vjit=0;
        if(n==CTL){industrial_render_half(t,v,out,n,m);return;}
    }
    industrial_render(t,v,out,n,m);
}
#else
#define industrial_dispatch industrial_render
#endif

static const preset_t INDUSTRIAL_PRESETS[] = {
    /* Full replacement with 12 user-exported INDUSTRI factory sounds. */
    {"PASCAL", {0, 127, 127, 26, 0, 63, 99, 51}, {3, 75, 110, 35}, 12, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"CAVENDISH", {4, 127, 127, 26, 0, 63, 99, 51}, {3, 75, 110, 35}, 12, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"SPINOZA", {0, 0, 127, 0, 0, 38, 127, 0}, {3, 75, 110, 35}, 12, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"LOCKE", {0, 50, 127, 0, 0, 127, 67, 40}, {0, 68, 90, 26}, 20, TAG(NONE), FX(127, 0, 0, 0), PAT(0)},
    {"MALEBRANCHE", {4, 0, 0, 0, 0, 127, 25, 38}, {0, 70, 110, 26}, 12, TAG(NONE), FX(63, 0, 0, 0), PAT(0)},
    {"NEWTON", {3, 25, 127, 76, 0, 51, 71, 114}, {2, 66, 100, 38}, 10, TAG(NONE), FX(64, 0, 0, 0), PAT(0)},
    {"LEIBNIZ", {0, 15, 127, 13, 127, 63, 85, 0}, {0, 62, 95, 24}, 18, TAG(NONE), FX(63, 0, 0, 0), PAT(0)},
    {"VICO", {0, 50, 127, 102, 0, 38, 127, 0}, {0, 85, 32, 97}, 10, TAG(NONE), FX(0, 0, 18, 0), PAT(0)},
    {"BERKELEY", {4, 10, 25, 63, 0, 127, 85, 63}, {0, 0, 127, 81}, 10, TAG(NONE), FX(13, 0, 25, 0), PAT(0)},
    {"MONTESQUIEU", {4, 10, 25, 63, 0, 127, 90, 64}, {0, 96, 0, 81}, 10, TAG(NONE), FX(13, 0, 25, 0), PAT(0)},
    {"VOLTAIRE", {5, 5, 38, 63, 0, 82, 99, 0}, {95, 115, 0, 108}, 57, TAG(NONE), FX(0, 0, 25, 0), PAT(0)},
    {"LA METTRIE", {4, 0, 63, 64, 0, 13, 127, 0}, {0, 101, 127, 71}, 12, TAG(NONE), FX(127, 64, 0, 0), PAT(0)},

};

static const engine_t ENG_INDUSTRIAL = {
    .name = "INDUSTRIAL",
    .page_title = {"CORE", "GRIT"},
    .edit = {
        {"WAVE", F_ENUM, 0, 5, 0, N_IND_WAVE, 0},
        {"FAT", F_INT, 0, 127, 30, 0, "ct"},
        {"GRIND", F_PCT, 0, 127, 70, 0, 0},
        {"METAL", F_PCT, 0, 127, 8, 0, 0},
        {"CRUSH", F_PCT, 0, 127, 0, 0, 0},
        {"FEED", F_PCT, 0, 127, 12, 0, 0},
        {"CUT", F_CUTOFF, 0, 127, 72, 0, 0},
        {"RES", F_PCT, 0, 127, 25, 0, 0},
    },
    .presets = INDUSTRIAL_PRESETS,
    .npresets = NELEM(INDUSTRIAL_PRESETS),

#if !MASHINA_GENERATIVE_PLATFORM
    .note_on = industrial_note_on,
#endif


#if !MASHINA_GENERATIVE_PLATFORM
    .render = industrial_dispatch,
#endif

    .knob = {P_E2, P_E6, P_E1, P_E3},
};
