/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef MASHINA_AUDIO_OUTPUT_H
#define MASHINA_AUDIO_OUTPUT_H
#include <stdint.h>
/* Analog only. The caller has already limited each channel to signed Q15. */
static volatile uint8_t audio_out_mono;
static inline int32_t audio_mono_sample(int32_t l,int32_t r) { return (l+r)/2; }
#endif
