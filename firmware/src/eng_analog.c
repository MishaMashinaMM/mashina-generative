/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* ANALOG: two band-limited oscillators (saw / square / tri / sine / PWM),
 * noise, drive and a trapezoidal low-pass. (JIANT 0.4, TRIO folded in: TRIO's sounds play here, project.c) three more
 * WAVEs in a loop of their own (analog_ext): SYNC (osc 2's saw restarted by osc 1, DTN its ratio 1 .. 8.9: the sync
 * lead's sweep), RING (osc 1's saw times osc 2's sine at that ratio: bells, metal), SAW3 (three saws, osc 2 DTN cents up,
 * osc 3 down: TRIO's fat stack). MIX: osc 1 against the other(s) as before. INT (0.4, once KTR): osc 2 INT semitones
 * from osc 1, as a classic two-oscillator synth (fifths, octaves; SAW3: its osc 2). */
static const char *const N_ANALOG_WAVE[] = {"SAW", "SQR", "TRI", "SIN", "PWM", "SYNC", "RING", "SAW3"};
enum { AW_SYNC = 5, AW_RING, AW_SAW3 };
/* (JIANT 0.5) FILTER TYPE (P_FTYPE): LP as before (analog_render's loop); HP BP from the same state-variable filter
 * (analog_ext's loop, every WAVE); COMB the filter open, the part's sum through a feedback comb tuned to the newest
 * note and CUT (+-32 semitones about it), RES its feedback (voice.c track_comb) */
enum { FT_LP, FT_HP, FT_BP, FT_COMB };
static inline int32_t svf_mode(const tsvf_t *c, int32_t in, int32_t *ic1, int32_t *ic2, uint32_t ft, int32_t k)
{
    int32_t v3 = in - *ic2;
    int32_t v1 = (c->a1 * *ic1 + c->a2 * v3) >> 13;
    int32_t v2 = *ic2 + ((c->a2 * *ic1 + c->a3 * v3) >> 13);
    *ic1 = clamp(2 * v1 - *ic1, -150000, 150000);
    *ic2 = clamp(2 * v2 - *ic2, -150000, 150000);
    return ft == FT_HP ? in - v2 - ((k * v1) >> 12) : ft == FT_BP ? (k * v1) >> 12 : ft == FT_COMB ? in : v2;
}

static void analog_note_on(track_t *t, voice_t *v)
{
    (void)t;
#if MASHINA_RENDER_EXPERIMENT
    if(render_half(t) && !v->env_out)v->s[7]=0;
#endif
    v->ph[1] = v->ph[0] + 0x40000000u;
    v->s[0] = v->s[1] = 0;                            /* filter */
    if (!v->s[2])
        v->s[2] = 0x1234567 + (int32_t)v->age;        /* noise state */
}

/* (0.6.45) MORPH: the plain WAVEs (SAW SQR TRI SIN) on towards the next ones: the place, Q8 from WAVE (0..1536), the
 * knob and the SHAPE modulation (LFO / ENV -> SHAPE) together; -1: none (the WAVE as it is). (0.6.81) Round in a
 * loop: SIN on towards SAW (it did nothing from SIN) */
static int32_t an_mpos(const int16_t *p, int32_t mq8, const vmod_t *m)   /* (mq8: the morph Q8, track_t.mo_cur) */
{
    int32_t mo;
    if (p[P_E0] >= 4 || (!mq8 && m->shape == (64 << 8)))
        return -1;
    mo = clamp(mq8 + m->shape - (64 << 8), 0, 127 << 8);
    return clamp(p[P_E0] * 256 + mo * 768 / (127 << 8), 0, 1536);
}
/* (0.6.81) MORPH on PWM SYNC RING SAW3 (and the SHAPE modulation on the last three, which had none): how far, Q8
 * 0..127 << 8, the knob and SHAPE together */
static int32_t an_mext(int32_t mq8, const vmod_t *m)
{
    return clamp(mq8 + m->shape - (64 << 8), 0, 127 << 8);
}
static inline int32_t an_osc(uint32_t w, uint32_t ph, uint32_t inc)
{
    w &= 3u;
    return w == 1u ? osc_pulse(ph, inc, 0x80000000u) : w == 2u ? osc_tri(ph) : w == 3u ? osc_sine(ph) : osc_saw(ph, inc);
}
static inline int32_t an_morph(int32_t pos, uint32_t ph, uint32_t inc)
{
    int32_t a = an_osc((uint32_t)pos >> 8, ph, inc), f = pos & 255;
    return f ? a + (((an_osc(((uint32_t)pos >> 8) + 1u, ph, inc) - a) * f) >> 8) : a;
}

/* (0.6.45) MORPH: the plain WAVEs blended toward the next (an_mpos), osc 2 as analog_render's, the same noise, drive
 * and filter as analog_ext (a loop of its own: the others' as they were) */
static __attribute__((noinline)) void analog_morph(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m,
                                                   int32_t mpos0, int32_t mpos1)   /* (0.6.50: ramped mpos0 -> mpos1) */
{
    const int16_t *p = t->p;
    uint32_t i, inc1 = m->inc, ph0 = v->ph[0], ph1 = v->ph[1], ft = (uint32_t)p[P_FTYPE] & 3u;
    uint32_t inc2 = p[P_E1] || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, p[P_E1], 0), m->fine) : inc1;
    int32_t m2 = p[P_E2] * 258, m1 = 32767 - m2, nz = p[P_E3] * 200, drv = p[P_E6], kd = 8192 - p[P_E5] * 7600 / 127;
    int32_t drive = 32768 + drv * 512, cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_t flt;
    tsvf_coef_cached(&flt, cut, p[P_E5]);
    int32_t dq = ((mpos1 - mpos0) << 8) / (int32_t)(n ? n : 1u);
    for (i = 0; i < n; i++) {
        int32_t mpos = mpos0 + ((dq * (int32_t)i) >> 8);
        int32_t s=mulq15(an_morph(mpos,ph0,inc1),m1);
        if(m2)s+=mulq15(an_morph(mpos,ph1,inc2),m2);
        ph0 += inc1;
        ph1 += inc2;
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);
        out[i] += voice_amp(soft_knee(svf_mode(&flt, s >> 1, &ic1, &ic2, ft, kd), 16000) << 1, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}

/* PWM's width: SHAPE as before, (0.6.81) MORPH narrowing it further (toward ~4 %) */
static uint32_t an_pw(const track_t *t, const vmod_t *m)
{
    int32_t q = (m->shape - (64 << 8)) + (t->p[P_E0] == 4 ? t->mo_cur * 2 : 0);
    return 0x80000000u + (uint32_t)(clamp(q, -16384, 65000) << 15);
}

/* SYNC RING SAW3 (see the top): a render of their own (the other WAVEs' loop untouched), the same noise, drive and
 * filter */
static __attribute__((noinline)) void analog_ext(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i, inc1 = m->inc, ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], r, inc2, inc3;
    uint32_t ft = (uint32_t)p[P_FTYPE] & 3u, pw = an_pw(t, m);
    int32_t mx = wave >= AW_SYNC ? an_mext(t->mo_cur, m) : 0;   /* (0.6.81) MORPH, SHAPE on SYNC RING SAW3 */
    int32_t det = p[P_E1] + (wave == AW_SAW3 ? mx * 40 / (127 << 8) : 0), m2 = p[P_E2] * 258, m1 = 32767 - m2, nz = p[P_E3] * 200, drv = p[P_E6], kd = 8192 - p[P_E5] * 7600 / 127;
    int32_t drive = 32768 + drv * 512, cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_t flt;
    tsvf_coef_cached(&flt, cut, p[P_E5]);
    r = 16u + (uint32_t)det + (wave != AW_SAW3 ? (uint32_t)(mx * 64 / (127 << 8)) : 0u);   /* SYNC / RING: osc 2 at r / 16
                                                         * of osc 1 (1 .. 8.9; 0.6.81: MORPH up to 4 more) */
    inc2 = wave == AW_SAW3 ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : (inc1 >> 4) * r;   /* (SAW3: osc 2 at INT) */
    if (wave != AW_SAW3 && p[P_E7]) {                   /* (JIANT 0.5) SYNC / RING: INT moves osc 2 too, semitones */
        inc2 = (fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, 0, 0), m->fine) >> 4) * r;
        r = inc1 >> 8 ? (inc2 / (inc1 >> 8)) >> 4 : r; /* (its ratio to osc 1, x16: the restart below) */
        if (r < 1u) r = 1u;
    }
    inc3 = wave == AW_SAW3 ? fine_pitch_inc(cents_inc(m->pitch16, -det, 0), m->fine) : 0u;
    if (wave < AW_SYNC)                                 /* (JIANT 0.5: HP BP COMB) the plain WAVEs: osc 2 as analog_render */
        inc2 = det || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : inc1;
    for (i = 0; i < n; i++) {
        int32_t a,b=0,s;
        if(wave<AW_SYNC){
            a=wave==4?osc_pulse(ph0,inc1,pw):an_osc(wave,ph0,inc1);
            if(m2)b=wave==4?osc_pulse(ph1,inc2,pw):an_osc(wave,ph1,inc2);
        }else{
            a=osc_saw(ph0,inc1);
            if(wave==AW_SAW3){
                if(m2)b=(osc_saw(ph1,inc2)+osc_saw(ph2,inc3))>>1;
                ph2+=inc3;
            }else if(m2){
                b=wave==AW_SYNC?osc_saw(ph1,inc2):
                  ((a>>1)*(osc_sine(ph1)>>1))>>13;
            }
        }
        ph1 += inc2;
        if (wave == AW_SYNC && ph0 + inc1 < ph0)        /* osc 1 starts a cycle: osc 2 with it */
            ph1 = ((ph0 + inc1) >> 4) * r;              /* (the new cycle's fraction, at osc 2's rate) */
        ph0 += inc1;
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);
        out[i] += voice_amp(soft_knee(svf_mode(&flt, s >> 1, &ic1, &ic2, ft, kd), 16000) << 1, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}

static __attribute__((noinline)) void analog_render(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i;
    int32_t det = p[P_E1], mix = p[P_E2], noise = p[P_E3];
    int32_t cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    tsvf_t flt;
    int32_t drive = 32768 + p[P_E6] * 512;                       /* 1x .. 3x */
    uint32_t inc1 = m->inc;
    uint32_t inc2 = det || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : inc1;   /* (JIANT 0.4) osc 2: INT
                                                         * semitones away, DTN cents */
    uint32_t pw = an_pw(t, m);
    int32_t m2 = mix * 258, m1 = 32767 - m2;                    /* osc mix Q15 */
    int32_t nz = noise * 200, drv = p[P_E6];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1];                  /* state in locals: out[] may alias v->s[] */
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_coef_cached(&flt, cut, p[P_E5]);
    for (i = 0; i < n; i++) {
        int32_t a=wave==4?osc_pulse(ph0,inc1,pw):an_osc(wave,ph0,inc1);
        int32_t b=m2?(wave==4?osc_pulse(ph1,inc2,pw):an_osc(wave,ph1,inc2)):0;
        int32_t s;
        ph0 += inc1;
        ph1 += inc2;
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);   /* pre-shifts: drive is up to 3x, no overflow */
        {   /* filter, linear up to half scale, then a soft knee (only resonance peaks saturate); soft_knee()
             * written out: the host compiler makes this loop 1 % slower with the call */
            int32_t y = tsvf_lp(&flt, s >> 1, &ic1, &ic2), a = y < 0 ? -y : y;
            if (a > 16000) {
                a = 16000 + (softclip((a - 16000) * 2) >> 1);
                y = y < 0 ? -a : a;
            }
            s = y << 1;
        }
        out[i] += voice_amp(s, m, i) << 1;
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
}

#if MASHINA_RENDER_EXPERIMENT
/* HALF variants: same synthesis topology with one sample per pair;
 * private per-voice interpolation and filter state are safe across cores. */
static __attribute__((noinline)) void analog_morph_half(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m,
                                                   int32_t mpos0, int32_t mpos1)   /* (0.6.50: ramped mpos0 -> mpos1) */
{
    const int16_t *p = t->p;
    uint32_t i, inc1 = m->inc, ph0 = v->ph[0], ph1 = v->ph[1], ft = (uint32_t)p[P_FTYPE] & 3u;
    uint32_t inc2 = p[P_E1] || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, p[P_E1], 0), m->fine) : inc1;
    int32_t m2 = p[P_E2] * 258, m1 = 32767 - m2, nz = p[P_E3] * 200, drv = p[P_E6], kd = 8192 - p[P_E5] * 7600 / 127;
    int32_t drive = 32768 + drv * 512, cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_t flt;
    tsvf_coef_half(&flt, cut, p[P_E5]);
    int32_t dq = ((mpos1 - mpos0) << 8) / (int32_t)(n ? n : 1u);
    if(inc1>HALF_INC_MAX || inc2>HALF_INC_MAX){
        int32_t before=out[n-1u];analog_morph(t,v,out,n,m,mpos0,mpos1);v->s[7]=out[n-1u]-before;return;
    }
    inc1<<=1;inc2<<=1;
    int32_t prev=v->s[7];
    for (i = 0; i < n; i+=2u) {
        int32_t mpos = mpos0 + ((dq * (int32_t)i) >> 8);
        int32_t s=mulq15(an_morph(mpos,ph0,inc1),m1);
        if(m2)s+=mulq15(an_morph(mpos,ph1,inc2),m2);
        ph0 += inc1;
        ph1 += inc2;
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);
        half_emit(out,i,voice_amp(soft_knee(svf_mode(&flt,s>>1,&ic1,&ic2,ft,kd),16000)*2,m,i)*2,&prev);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
    v->s[7] = prev;
    v->vjit = 1; /* actual HALF block, not merely requested */
}

static __attribute__((noinline)) void analog_ext_half(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i, inc1 = m->inc, ph0 = v->ph[0], ph1 = v->ph[1], ph2 = v->ph[2], r, inc2, inc3;
    uint32_t ft = (uint32_t)p[P_FTYPE] & 3u, pw = an_pw(t, m);
    int32_t mx = wave >= AW_SYNC ? an_mext(t->mo_cur, m) : 0;   /* (0.6.81) MORPH, SHAPE on SYNC RING SAW3 */
    int32_t det = p[P_E1] + (wave == AW_SAW3 ? mx * 40 / (127 << 8) : 0), m2 = p[P_E2] * 258, m1 = 32767 - m2, nz = p[P_E3] * 200, drv = p[P_E6], kd = 8192 - p[P_E5] * 7600 / 127;
    int32_t drive = 32768 + drv * 512, cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_t flt;
    tsvf_coef_half(&flt, cut, p[P_E5]);
    r = 16u + (uint32_t)det + (wave != AW_SAW3 ? (uint32_t)(mx * 64 / (127 << 8)) : 0u);   /* SYNC / RING: osc 2 at r / 16
                                                         * of osc 1 (1 .. 8.9; 0.6.81: MORPH up to 4 more) */
    if((wave==AW_SYNC || wave==AW_RING) &&
        (uint64_t)((p[P_E7]?fine_pitch_inc(cents_inc(m->pitch16+p[P_E7]*16,0,0),m->fine):inc1)>>4)*r>HALF_INC_MAX){
        int32_t before=out[n-1u];analog_ext(t,v,out,n,m);v->s[7]=out[n-1u]-before;return;
    }
    inc2 = wave == AW_SAW3 ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : (inc1 >> 4) * r;   /* (SAW3: osc 2 at INT) */
    if (wave != AW_SAW3 && p[P_E7]) {                   /* (JIANT 0.5) SYNC / RING: INT moves osc 2 too, semitones */
        inc2 = (fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, 0, 0), m->fine) >> 4) * r;
        r = inc1 >> 8 ? (inc2 / (inc1 >> 8)) >> 4 : r; /* (its ratio to osc 1, x16: the restart below) */
        if (r < 1u) r = 1u;
    }
    inc3 = wave == AW_SAW3 ? fine_pitch_inc(cents_inc(m->pitch16, -det, 0), m->fine) : 0u;
    if (wave < AW_SYNC)                                 /* (JIANT 0.5: HP BP COMB) the plain WAVEs: osc 2 as analog_render */
        inc2 = det || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : inc1;
    if(inc1>HALF_INC_MAX || inc2>HALF_INC_MAX || inc3>HALF_INC_MAX || (wave==AW_RING && inc1+inc2>HALF_INC_MAX)){
        int32_t before=out[n-1u];analog_ext(t,v,out,n,m);v->s[7]=out[n-1u]-before;return;
    }
    inc1<<=1;inc2<<=1;inc3<<=1;
    int32_t prev=v->s[7];
    for (i = 0; i < n; i+=2u) {
        int32_t a,b=0,s;
        if(wave<AW_SYNC){
            a=wave==4?osc_pulse(ph0,inc1,pw):an_osc(wave,ph0,inc1);
            if(m2)b=wave==4?osc_pulse(ph1,inc2,pw):an_osc(wave,ph1,inc2);
        }else{
            a=osc_saw(ph0,inc1);
            if(wave==AW_SAW3){
                if(m2)b=(osc_saw(ph1,inc2)+osc_saw(ph2,inc3))>>1;
                ph2+=inc3;
            }else if(m2){
                b=wave==AW_SYNC?osc_saw(ph1,inc2):
                  ((a>>1)*(osc_sine(ph1)>>1))>>13;
            }
        }
        ph1 += inc2;
        if (wave == AW_SYNC && ph0 + inc1 < ph0)        /* osc 1 starts a cycle: osc 2 with it */
            ph1 = ((ph0 + inc1) >> 4) * r;              /* (the new cycle's fraction, at osc 2's rate) */
        ph0 += inc1;
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);
        half_emit(out,i,voice_amp(soft_knee(svf_mode(&flt,s>>1,&ic1,&ic2,ft,kd),16000)*2,m,i)*2,&prev);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->ph[2] = ph2;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
    v->s[7] = prev;
    v->vjit = 1; /* actual HALF block, not merely requested */
}

static __attribute__((noinline)) void analog_render_half(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    const int16_t *p = t->p;
    uint32_t wave = (uint32_t)p[P_E0], i;
    int32_t det = p[P_E1], mix = p[P_E2], noise = p[P_E3];
    int32_t cut = (p[P_E4] << 8) + m->cutoff + ((v->pitch16 - 60 * 16) << 2);
    tsvf_t flt;
    int32_t drive = 32768 + p[P_E6] * 512;                       /* 1x .. 3x */
    uint32_t inc1 = m->inc;
    uint32_t inc2 = det || p[P_E7] ? fine_pitch_inc(cents_inc(m->pitch16 + p[P_E7] * 16, det, 0), m->fine) : inc1;   /* (JIANT 0.4) osc 2: INT
                                                         * semitones away, DTN cents */
    uint32_t pw = an_pw(t, m);
    int32_t m2 = mix * 258, m1 = 32767 - m2;                    /* osc mix Q15 */
    int32_t nz = noise * 200, drv = p[P_E6];
    uint32_t ph0 = v->ph[0], ph1 = v->ph[1];                  /* state in locals: out[] may alias v->s[] */
    int32_t ic1 = v->s[0], ic2 = v->s[1], nst = v->s[2];
    tsvf_coef_half(&flt, cut, p[P_E5]);
    if(inc1>HALF_INC_MAX || inc2>HALF_INC_MAX){
        int32_t before=out[n-1u];analog_render(t,v,out,n,m);v->s[7]=out[n-1u]-before;return;
    }
    inc1<<=1;inc2<<=1;
    int32_t prev=v->s[7];
    for (i = 0; i < n; i+=2u) {
        int32_t a=wave==4?osc_pulse(ph0,inc1,pw):an_osc(wave,ph0,inc1);
        int32_t b=m2?(wave==4?osc_pulse(ph1,inc2,pw):an_osc(wave,ph1,inc2)):0;
        int32_t s;
        ph0 += inc1;
        ph1 += inc2;
        s = mulq15(a, m1) + mulq15(b, m2);
        if (nz)
            s += mulq15((int32_t)(noise32(&nst) >> 17) - 16384, nz);
        if (drv)
            s = softclip(((s >> 2) * (drive >> 2)) >> 11);   /* pre-shifts: drive is up to 3x, no overflow */
        {   /* filter, linear up to half scale, then a soft knee (only resonance peaks saturate); soft_knee()
             * written out: the host compiler makes this loop 1 % slower with the call */
            int32_t y = tsvf_lp(&flt, s >> 1, &ic1, &ic2), a = y < 0 ? -y : y;
            if (a > 16000) {
                a = 16000 + (softclip((a - 16000) * 2) >> 1);
                y = y < 0 ? -a : a;
            }
            s = y << 1;
        }
        half_emit(out,i,voice_amp(s,m,i)*2,&prev);
    }
    v->ph[0] = ph0;
    v->ph[1] = ph1;
    v->s[0] = ic1;
    v->s[1] = ic2;
    v->s[2] = nst;
    v->s[7] = prev;
    v->vjit = 1; /* actual HALF block, not merely requested */
}
#endif

/* the engine's render: SYNC RING SAW3 (0.4) and the FILTER TYPEs HP BP COMB (0.5) in analog_ext, the rest (LP) here
 * (a dispatch of its own: analog_render's loop as before) */
static void analog_dispatch(track_t *t, voice_t *v, int32_t *out, uint32_t n, const vmod_t *m)
{
    int32_t m1 = an_mpos(t->p, t->mo_cur, m), m0 = an_mpos(t->p, t->mo_prev, m);
#if MASHINA_RENDER_EXPERIMENT
    if(render_half(t))v->vjit=0;
    if(render_half(t) && n==CTL){
        if(m1>=0 || m0>=0){
            int32_t base=(int32_t)t->p[P_E0]*256;
            analog_morph_half(t,v,out,n,m,m0<0?base:m0,m1<0?base:m1);
        }else if((uint32_t)t->p[P_E0]>=AW_SYNC || t->p[P_FTYPE])
            analog_ext_half(t,v,out,n,m);
        else analog_render_half(t,v,out,n,m);
        return;
    }
#endif
    if (m1 >= 0 || m0 >= 0) {                         /* (0.6.45) MORPH; (0.6.50) ramped from the last block's */
        int32_t base = (int32_t)t->p[P_E0] * 256;      /* (as it leaves or comes: the plain WAVE) */
        analog_morph(t, v, out, n, m, m0 < 0 ? base : m0, m1 < 0 ? base : m1);
    }
    else if ((uint32_t)t->p[P_E0] >= AW_SYNC || t->p[P_FTYPE])
        analog_ext(t, v, out, n, m);
    else
        analog_render(t, v, out, n, m);
}

static const preset_t ANALOG_PRESETS[] = {
    /* MASHINA ANALOG factory bank: 20 user-exported sounds: original 18 followed by two new sounds. */
    {"THALES", {7, 0, 63, 0, 80, 64, 63, -12}, {0, 0, 101, 0}, 23, TAG(NONE), FX(25, 0, 13, 0), PAT(0)},
    {"ANAXIMENES", {0, 10, 63, 19, 85, 38, 64, 12}, {0, 0, 101, 0}, 23, TAG(NONE), FX(0, 0, 13, 13), PAT(0)},
    {"ANAXIMANDER", {2, 0, 63, 26, 108, 51, 64, 12}, {0, 0, 101, 0}, 23, TAG(NONE), FX(6, 0, 13, 0), PAT(0)},
    {"ZENO", {6, 10, 51, 0, 72, 51, 64, 12}, {0, 107, 101, 0}, 23, TAG(NONE), FX(25, 0, 13, 0), PAT(0)},
    {"PARMENIDES", {7, 15, 64, 0, 71, 26, 0, -12}, {78, 127, 0, 106}, 13, TAG(NONE), FX(51, 0, 13, 0), PAT(0)},
    {"XENOPHANES", {0, 15, 89, 38, 33, 89, 63, -12}, {0, 87, 0, 74}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"HERACLITUS", {0, 15, 89, 38, 33, 89, 63, -24}, {0, 87, 0, 74}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"PYTHAGORAS", {6, 15, 63, 38, 39, 89, 64, -24}, {0, 96, 76, 64}, 0, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"EMPEDOCLES", {5, 3, 63, 0, 39, 89, 0, -3}, {0, 88, 0, 60}, 55, TAG(NONE), FX(0, 0, 0, 0), PAT(0)},
    {"PROTAGORAS", {1, 5, 38, 0, 72, 26, 38, 12}, {0, 62, 0, 40}, 60, TAG(NONE), FX(0, 0, 0, 13), PAT(0)},
    {"GORGIAS", {0, 15, 64, 26, 39, 0, 0, -12}, {70, 95, 120, 100}, 12, TAG(NONE), FX(0, 0, 0, 3), PAT(0)},
    {"ANAXAGORAS", {6, 19, 51, 51, 61, 38, 0, -12}, {64, 127, 0, 96}, 16, TAG(NONE), FX(64, 0, 13, 0), PAT(0)},
    {"LEUCIPPUS", {6, 19, 63, 19, 73, 32, 0, -12}, {19, 127, 0, 89}, 20, TAG(NONE), FX(63, 0, 45, 0), PAT(0)},
    {"SOCRATES", {6, 10, 51, 6, 47, 89, 63, -12}, {0, 73, 108, 0}, 23, TAG(NONE), FX(6, 0, 38, 0), PAT(0)},
    {"DEMOCRITUS", {7, 12, 76, 0, 71, 38, 127, 12}, {0, 15, 22, 0}, 23, TAG(NONE), FX(2, 0, 13, 0), PAT(0)},
    {"ANTISTENES", {7, 4, 51, 0, 74, 38, 127, -12}, {0, 69, 76, 0}, 23, TAG(NONE), FX(64, 0, 13, 0), PAT(0)},
    {"PRODICUS", {7, 0, 76, 0, 39, 13, 127, 12}, {0, 0, 101, 0}, 23, TAG(NONE), FX(127, 0, 13, 0), PAT(0)},
    {"ARCHYTAS", {0, 0, 38, 38, 33, 101, 0, -12}, {60, 90, 60, 80}, 50, TAG(NONE), FX(64, 0, 0, 0), PAT(0)},
    /* Additional ANALOG patches appended without changing existing indexes. */
    {"CICERO", {3, 20, 64, 0, 127, 0, 0, 0}, {78, 0, 127, 108}, 23, TAG(NONE), FX(0, 6, 0, 89), PAT(0)},
    {"PLUTARCH", {3, 30, 64, 0, 127, 0, 0, 24}, {78, 0, 127, 108}, 23, TAG(NONE), FX(0, 6, 0, 89), PAT(0)},

};

/* Full common sound parameters for imported presets, not their track-specific
 * mixer, arp, zone or step state. Kept separate from compact preset_t so the
 * user's modulation matrix, filter mode and other sound settings survive. */
#include "analog_factory_import.h"

static const engine_t ENG_ANALOG = {
    .name = "ANALOG",
    .page_title = {"OSC", "FLT"},
    .edit = {
        {"WAVE", F_ENUM, 0, 7, 0, N_ANALOG_WAVE, 0},
        {"DETUNE", F_INT, 0, 127, 10, 0, "ct"},
        {"MIX", F_PCT, 0, 127, 64, 0, 0},
        {"NOISE", F_PCT, 0, 127, 0, 0, 0},
        {"CUT", F_CUTOFF, 0, 127, 90, 0, 0},
        {"RES", F_PCT, 0, 127, 30, 0, 0},
        {"DRIVE", F_PCT, 0, 127, 0, 0, 0},
        {"INT", F_SEMI, -24, 24, 0, 0, 0},             /* (JIANT 0.4: osc 2's interval, was KTR: the filter's key
                                                         * tracking, fixed at its old default, half) */
    },
    .presets = ANALOG_PRESETS,
    .npresets = NELEM(ANALOG_PRESETS),
    .note_on = analog_note_on,
    .render = analog_dispatch,
    .knob = {P_E4, P_E5, P_ATK, P_REL},
    .keep = 0x03,                /* the filter */
};
