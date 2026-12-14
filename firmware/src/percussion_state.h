/* SPDX-License-Identifier: GPL-3.0-only
 * Per-slot mutually exclusive acoustic, industrial and electronic percussion state.
 * Engine switching retires old voices before reusing state. Different
 * tracks/slots can play AC and IND concurrently. */
#ifndef MASHINA_PERCUSSION_STATE_H
#define MASHINA_PERCUSSION_STATE_H
typedef struct {
    uint32_t phase[3], inc, seed, age;
    int32_t body, transient, noise_lp, noise_fast, wires_lp;
    uint8_t kind, active;
} ac_voice_t;
typedef struct {
    uint32_t rng, age;
    int32_t lp, mid, slow, rough, band, band_low, bright_lp, amp, hit;
    uint8_t kind, active;
} ind_voice_t;
#include "drumlab_state.h"
typedef union {
    struct { ac_voice_t voice; int32_t plate[3]; } ac;
    ind_voice_t ind;
    dlab_voice_t lab;
} percussion_state_t;
_Static_assert(sizeof(percussion_state_t) <= sizeof(ind_voice_t) + 3 * sizeof(int32_t),
               "shared percussion state must not increase POOL usage");
static percussion_state_t percussion_state[NPART][NVOICE] __attribute__((section(".pool")));
#define AC_STATE(t,i) (percussion_state[(t)][(i)].ac.voice)
#define AC_PLATE(t,i) (percussion_state[(t)][(i)].ac.plate)
#define IND_STATE(t,i) (percussion_state[(t)][(i)].ind)
#define LAB_STATE(t,i) (percussion_state[(t)][(i)].lab)
#endif
