/* SPDX-License-Identifier: GPL-3.0-only
 * Experimental per-hit adapter for X0X (Charles Vestal), pinned in CI.
 * Separate instances own all sounding state. Scratch is caller-owned and used
 * only at setup; production must allocate it off the audio stack.
 */
#pragma once
#include "drum808.h"
#include "drum909.h"
enum { C8_KICK,C8_SNARE,C8_LT,C8_MT,C8_HT,C8_LC,C8_MC,C8_HC,C8_RIM,C8_CLAVE,C8_MARACAS,C8_CLAP,C8_COWBELL,C8_CH,C8_OH,C8_CYM,C8_COUNT };
enum { C9_KICK,C9_SNARE,C9_LT,C9_MT,C9_HT,C9_RIM,C9_CLAP,C9_CH,C9_OH,C9_CRASH,C9_RIDE,
       C9_KICK2,C9_SNARE2,C9_PEDAL,C9_RIDE_BELL,C9_SPLASH,C9_COUNT };
#define CLASSIC_BLOCK 32
/* Eight stable per-layer bytes, independent of model and sound. */
enum { CE_TUNE,CE_DECAY,CE_ATTACK,CE_TONE,CE_BODY,CE_SNAP,CE_DRIVE,CE_GRAIN,CE_COUNT };
#define CLASSIC_EDIT_DEFAULTS {64,64,0,64,64,64,0,0}
typedef struct {
    float tone,body,snap,drive,attack_step,attack,lo,mid,transient,hold,grain_scale;
    uint32_t age;
    uint8_t grain_period,grain_left,enabled;
} classic_edit_state_t;
typedef struct {
    union {
        d8_bd_t bd;d8_sd_t sd;d8_tom_t tom;d8_rim_t rim;d8_clave_t clave;d8_ma_t ma;d8_cp_t clap;
        struct {d8_cb_t cb;d8_bank_t bank;} cb;
        struct {d8_hat_t hat;d8_bank_t bank;} hat;
        struct {d8_cy_t cym;d8_bank_t bank;} cym;
    } v;
    classic_edit_state_t edit;
    d8_shp_t shape;
    float gain,trim,peak,crush[2];
    uint32_t quiet;
    uint8_t kind,active,dist;
} classic8_hit_t;
typedef struct {
    union {
        d9_bt_t bt;
        struct {d9_tom_t voice;d9_shape_t shape;} tom;
        d9_rim_t rim;d9_clap_t clap;d9_smp_t smp;
    } v;
    classic_edit_state_t edit;
    uint32_t noise;
    uint8_t kind,base,active;
} classic9_hit_t;
typedef union {classic8_hit_t eight;classic9_hit_t nine;} classic_hit_t;
typedef union {drum808_t eight;drum909_t nine;} classic_setup_t;
/* Pots are the upstream per-lane descriptors. -1 retains default.
 * For 909 extensions, defaults are voiced first, then user pot overrides.
 * No whole-machine render functions are called by the per-hit renderer. */
void classic8_start(classic8_hit_t *,classic_setup_t *,unsigned kind,unsigned velocity,uint32_t seed,const int8_t *pots,unsigned n);
void classic9_start(classic9_hit_t *,classic_setup_t *,unsigned kind,unsigned velocity,uint32_t seed,const int8_t *pots,unsigned n);
int classic8_render(classic8_hit_t *,float *out,unsigned n);
int classic9_render(classic9_hit_t *,float *out,unsigned n);
/* EDIT patch bytes are 0..127; NULL is the unchanged classic voicing. */
void classic8_start_edit(classic8_hit_t *,classic_setup_t *,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t edit[CE_COUNT]);
void classic9_start_edit(classic9_hit_t *,classic_setup_t *,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t edit[CE_COUNT]);
