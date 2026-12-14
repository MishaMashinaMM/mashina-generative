/* SPDX-License-Identifier: GPL-3.0-only
 * Integer-only interface to separately compiled FM1 floating-point kernels.
 * All start calls run on core 0; render state belongs to exactly one voice.
 */
#pragma once
#include <stdint.h>
#define UD_CLASSIC_808 21u
#define UD_CLASSIC_909 22u
#define UD_CLASSIC_COUNT 8u
#define UD_CLASSIC_DEFAULTS {64,64,0,64,64,64,0,0}
typedef union {uint64_t alignment;uint8_t bytes[528];} ud_classic_state_t;
void ud_classic_start8(void *state,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t *patch,int32_t pitch16);
void ud_classic_start9(void *state,unsigned kind,unsigned velocity,uint32_t seed,const uint8_t *patch,int32_t pitch16);
int ud_classic_render8(void *state,int32_t *out,unsigned n);
int ud_classic_render9(void *state,int32_t *out,unsigned n);
