/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef JIANT_MIDI_RX_H
#define JIANT_MIDI_RX_H
/* Current receive-only setup. New projects save it; older projects without an RX
 * block keep the global fallback from settings. One-based channels. */
static uint8_t midi_rx[6] = {1, 2, 3, 4, 5, 6};
/* v0.6: project-specific incoming MIDI transpose, melodic tracks only. */
static int8_t midi_transpose[NTRK];
/* Per-project per-track fine tuning in cents, signed -50..+50.
 * Applies to pitched engines during rendering; no change to Note On owners. */
static int8_t midi_fine[NTRK];
/* Universal onset timing: offset per track for every engine (0..50 ms). */
static uint8_t drum_track_delay[NTRK];
/* Fixed sounding velocity, 0=OFF. Source velocity still controls zone eligibility. */
static uint8_t midi_fixed_vel[NTRK];
static inline uint32_t midi_sound_velocity(uint32_t track,uint32_t vel)
{
    return vel && midi_fixed_vel[track] ? midi_fixed_vel[track] : vel;
}
/* Per-track key/velocity zones (incoming MIDI BEFORE track transpose).
 * All endpoints inclusive. Velocity 0 means Note Off, never a Note On. */
enum { Z_NOTE_MIN, Z_NOTE_MAX, Z_VEL_MIN, Z_VEL_MAX, Z_FIELDS };
static uint8_t midi_zone[NTRK][Z_FIELDS] = {
    {0, 127, 1, 127}, {0, 127, 1, 127}, {0, 127, 1, 127}, {0, 127, 1, 127}
#if NTRK > 4
    , {0, 127, 1, 127}, {0, 127, 1, 127}
#endif
};
static void midi_zone_reset(void)
{
    for (uint32_t i = 0; i < NTRK; i++) {
        midi_zone[i][Z_NOTE_MIN] = 0;
        midi_zone[i][Z_NOTE_MAX] = 127;
        midi_zone[i][Z_VEL_MIN] = 1;
        midi_zone[i][Z_VEL_MAX] = 127;
    }
}
static int midi_zone_accept(uint32_t track, uint32_t note, uint32_t vel)
{
    const uint8_t *z = midi_zone[track];
    return note >= z[Z_NOTE_MIN] && note <= z[Z_NOTE_MAX] &&
           vel >= z[Z_VEL_MIN] && vel <= z[Z_VEL_MAX];
}

static uint32_t midi_rx_channel(uint32_t track)
{
    uint32_t v = midi_rx[track];
    return v >= 1u && v <= 16u ? v : track + 1u;
}
#endif
