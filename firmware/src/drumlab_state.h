/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MASHINA_DRUMLAB_STATE_H
#define MASHINA_DRUMLAB_STATE_H
typedef struct {
    uint32_t phase, phase2, phase3, seed, base_inc;
    uint32_t age_samples;
    int32_t body_env, snap_env, sweep_env, wire_env; /* Q24, initially 1.0 */
    int32_t noise_lp, wire_lp;                   /* Q15 one-pole states */
    int32_t body_fast_lp, body_slow_lp;          /* Stage 23C snare low-mid band */
    uint8_t active;
    int8_t perf_timbre;                           /* per-hit velocity-to-sound offset */
} dlab_voice_t;
#endif
