/* SPDX-License-Identifier: GPL-3.0-only
 * Stage 20A: electronic percussion engine. Stage 19B's fixed-point synthesis
 * runs in Jiant's existing voice/mixer path; DRUM-X is entirely unaffected.
 * First milestone: MIDI notes 36 (kick), 38 (snare), and neighboring octave
 * keys play independent one-shots. Per-sound editing follows in Stage 20B.
 */
#include "drumlab_voice.c"

#include "percussion_state.h"
/* Stage 20B work-in-progress: one independent 11-parameter patch for each
 * chromatic note C2..B2, per track. RAM-only until project serialization and
 * the per-lane editor are added. Never share DRUM-X's kit storage. */
#define DLAB_LANES 12u
/* The exact SOUND labels shared by EDIT and the live MIDI Map. */
static const char *const LAB_NAMES[DLAB_LANES] = {
    "K1", "S1", "SN", "S2", "K2", "K3", "S3", "K4", "S4", "K5", "S5", "K6"
};
static const char *const LAB_TYPES[DLAB_KIND_COUNT] = {
    "KICK", "SNARE", "SNARE", "CLAP", "C-HAT", "O-HAT", "TOM", "METAL", "CRASH", "TOM 2"
};
static const char *const LAB_SHORT[DLAB_KIND_COUNT] = {
    "KIK", "SNR", "SNR", "CLP", "CH", "OH", "TOM", "MTL", "CRH", "TM2"
};
static dlab_patch_t drumlab_kit[NPART][DLAB_LANES];
static uint8_t drumlab_kit_ready[NPART];
static uint16_t drumlab_kit_dirty[NPART]; /* sparse project encoding: 12 bits per track */
/* Stage 25E: a second, independent kit-wide layer. 100 is transparent;
 * legacy P_E0..P_E7 remain the seed values for unedited pad patches. */
static uint8_t drumlab_global[NPART][8];
static uint8_t drumlab_global_ready[NPART];
static void drumlab_global_reset(uint32_t ti)
{
    if (ti >= NPART) return;
    for (uint32_t i = 0; i < 8u; i++) drumlab_global[ti][i] = 100u;
    drumlab_global_ready[ti] = 1u;
}
static void drumlab_global_ensure(uint32_t ti)
{
    if (ti < NPART && !drumlab_global_ready[ti]) drumlab_global_reset(ti);
}
static void drumlab_global_patch(uint32_t ti, dlab_patch_t *patch)
{
    uint8_t *fields = &patch->pitch;
    drumlab_global_ensure(ti);
    if (ti >= NPART) return;
    for (uint32_t i = 0; i < 8u; i++)
        if (drumlab_global[ti][i] != 100u)
            fields[i] = (uint8_t)(((uint32_t)fields[i] * drumlab_global[ti][i]) / 100u);
}
/* Stage 22A: MIDI input-to-pad assignment. Until a map is enabled, retain
 * Stage 21B's octave-wrapped note behavior for old projects. */
static uint8_t drumlab_midi_note[NPART][DLAB_LANES];
static uint8_t drumlab_midi_custom[NPART];

/* eng_drumac.c is included after this module; its canonical pad note
 * sequence is identical to this local compile-order-independent table. */
static const uint8_t DLAB_AC_NOTES[12] =
    {36, 38, 37, 42, 46, 41, 43, 45, 47, 39, 40, 44};
static int drumlab_note_set(track_t *t, uint32_t lane, uint32_t note)
{
    uint32_t ti = (uint32_t)(t - trk), i;
    if (ti >= NPART || lane >= DLAB_LANES || note > 127u) return 0;
    if (!drumlab_midi_custom[ti]) {
        for (i = 0; i < DLAB_LANES; i++)
            drumlab_midi_note[ti][i] = (uint8_t)(t->eng_req == ENGI_DRUMAC ?
                                               DLAB_AC_NOTES[i] : 36u + i);
        drumlab_midi_custom[ti] = 1u;
    }
    drumlab_midi_note[ti][lane] = (uint8_t)note;
    return 1;
}

static uint32_t drumlab_lane(uint32_t note)
{
    return (note + 120u - 36u) % DLAB_LANES;
}

static uint32_t drumlab_slot(const track_t *t, const voice_t *v)
{
    return (uint32_t)(v - t->v);
}

/* MIDI 36..47: alternate bass and snare voices. All voices are independent,
 * retriggering the same note restarts its existing voice. The sound controls
 * affect the entire prototype kit until per-lane patches are introduced. */
static uint32_t drumlab_is_snare(uint32_t note)
{
    static const uint8_t SNARE[12] = {0, 1, 1, 1, 0, 0, 1, 0, 1, 0, 1, 0};
    return SNARE[drumlab_lane(note)];
}
static uint8_t drumlab_default_kind(uint32_t lane)
{
    return drumlab_is_snare(36u + lane) ? DLAB_HEAVY_SNARE : DLAB_KICK;
}
static const char *drumlab_type_name(uint32_t kind)
{
    return LAB_TYPES[kind < DLAB_KIND_COUNT ? kind : DLAB_KICK];
}
static void drumlab_pad_label(uint32_t lane, uint32_t kind, char *b)
{
    const char *s = LAB_SHORT[kind < DLAB_KIND_COUNT ? kind : DLAB_KICK];
    uint32_t j = 0;
    b[0] = (char)('0' + (lane + 1u) / 10u);
    b[1] = (char)('0' + (lane + 1u) % 10u);
    b[2] = ' ';
    while (s[j] && j < 8u) { b[3u + j] = s[j]; j++; }
    b[3u + j] = 0;
}

static dlab_patch_t drumlab_default_patch(const track_t *t, uint32_t note)
{
    const int16_t *p = t->p;
    uint32_t snare = drumlab_is_snare(note);
    dlab_patch_t patch = {
        (uint8_t)(snare ? DLAB_HEAVY_SNARE : DLAB_KICK),
        (uint8_t)clamp(p[P_E0], 0, 127),
        (uint8_t)clamp(p[P_E1], 0, 127),
        (uint8_t)clamp(p[P_E2], 0, 127),
        (uint8_t)clamp(p[P_E3], 0, 127),
        (uint8_t)clamp(p[P_E4], 0, 127),
        (uint8_t)clamp(p[P_E5], 0, 127),
        (uint8_t)clamp(p[P_E6], 0, 127),
        (uint8_t)clamp(p[P_E7], 0, 127),
        110, 20,
    };
    return patch;
}

static void drumlab_kit_ensure(track_t *t)
{
    uint32_t ti = (uint32_t)(t - trk), lane;
    if (ti >= NPART || drumlab_kit_ready[ti]) return;
    for (lane = 0; lane < DLAB_LANES; lane++) {
        dlab_patch_t patch = drumlab_default_patch(t, 36u + lane);
        /* Individual starting characters; each can later be edited. */
        if (lane == 0u) { patch.pitch = 16; patch.body = 75; patch.drive = 30; }
        if (lane == 2u) { patch.pitch = 34; patch.body = 96; patch.drive = 118; patch.wire = 74; }
        if (lane == 4u) { patch.pitch = 34; patch.sweep = 127; patch.body = 34; patch.drive = 95; }
        if (lane == 7u) { patch.pitch = 23; patch.body = 120; patch.wire = 105; }
        drumlab_kit[ti][lane] = patch;
    }
    drumlab_kit_ready[ti] = 1;
}

/* Stage 20B editor/persistence integration can call this without exposing
 * the bank layout. Bounds checking also protects MIDI-invalid notes. */
static dlab_patch_t *drumlab_patch_of(track_t *t, uint32_t note)
{
    uint32_t ti = (uint32_t)(t - trk);
    if (ti >= NPART) return 0;
    drumlab_kit_ensure(t);
    return &drumlab_kit[ti][drumlab_lane(note)];
}

static int drumlab_patch_set(track_t *t, uint32_t lane, uint32_t field, uint32_t value)
{
    dlab_patch_t *p;
    uint8_t *parameters;
    if (lane >= DLAB_LANES || field >= 10u || value > 127u) return 0;
    p = drumlab_patch_of(t, 36u + lane);
    if (!p) return 0;
    parameters = &p->pitch; /* pitch..metal are ten adjacent 7-bit controls */
    parameters[field] = (uint8_t)value;
    drumlab_kit_dirty[t - trk] |= (uint16_t)(1u << lane);
    return 1;
}
static int drumlab_type_set(track_t *t, uint32_t lane, uint32_t kind)
{
    dlab_patch_t *p;
    if (lane >= DLAB_LANES || kind >= DLAB_KIND_COUNT || kind == DLAB_SNARE) return 0;
    p = drumlab_patch_of(t, 36u + lane);
    if (!p) return 0;
    p->kind = (uint8_t)kind;
    drumlab_kit_dirty[t - trk] |= (uint16_t)(1u << lane);
    return 1;
}

static void drumlab_note_on(track_t *t, voice_t *v)
{
    dlab_patch_t *patch = drumlab_patch_of(t, v->note);
    dlab_patch_t sounding;
    uint32_t slot = drumlab_slot(t, v), lane = drumlab_lane(v->note);
    if (slot >= NVOICE || !patch) return;
    sounding = *patch;
    drumlab_global_patch((uint32_t)(t - trk), &sounding);
    dlab_trigger(&LAB_STATE(t - trk,slot), &sounding,
                 0x13579BDFu ^ ((uint32_t)v->note << 16) ^ (uint32_t)v->age);
    LAB_STATE(t - trk,slot).perf_timbre = (int8_t)clamp(
        (((int32_t)v->vel - 64) * drum_perf_sound[t - trk][lane]) / 127, -64, 63);
    if (drum_pad_pitch[t - trk][lane]) {
        int32_t note = 24 + (int32_t)sounding.pitch * 60 / 127 + drum_pad_pitch[t - trk][lane];
        LAB_STATE(t - trk,slot).base_inc = pitch_inc((uint32_t)clamp(note, 0, 127) * 16u);
    }
}

static int32_t drumlab_amp(track_t *t, voice_t *v, int32_t adsr)
{
    uint32_t slot = drumlab_slot(t, v);
    if (slot >= NVOICE || !LAB_STATE(t - trk,slot).active) {
        v->active = v->gate = 0;
        v->stage = 0;
        v->env = 0;
        return 0;
    }
    if (v->stage == 4u) return adsr;
    v->env = 1 << 24;
    return 32767;
}

static void drumlab_render(track_t *t, voice_t *v, int32_t *out,
                           uint32_t n, const vmod_t *m)
{
    int32_t hit[CTL];
    dlab_patch_t *patch = drumlab_patch_of(t, v->note);
    uint32_t i, slot = drumlab_slot(t, v);
    if (slot >= NVOICE || !patch) return;
    dlab_voice_t *state = &LAB_STATE(t - trk,slot);
    dlab_patch_t perf_patch;
    if (state->perf_timbre) {
        perf_patch = *patch;
        perf_patch.noise = (uint8_t)clamp((int32_t)patch->noise + state->perf_timbre, 0, 127);
        /* A driven snare is already saturated: changing DRIVE alone barely
         * changes its timbre. V>S must also move the spectral filter and
         * transient, with no change whatsoever when the amount is zero. */
        perf_patch.tone = (uint8_t)clamp((int32_t)patch->tone + 2 * (int32_t)state->perf_timbre, 0, 127);
        perf_patch.snap = (uint8_t)clamp((int32_t)patch->snap + state->perf_timbre, 0, 127);
        perf_patch.drive = (uint8_t)clamp((int32_t)patch->drive + state->perf_timbre / 2, 0, 127);
        patch = &perf_patch;
    }
    if(drumlab_global_ready[t-trk]){
        uint32_t k;
        for(k=0;k<8u;k++)if(drumlab_global[t-trk][k]!=100u)break;
        if(k<8u){
            if(patch!=&perf_patch){perf_patch=*patch;patch=&perf_patch;}
            drumlab_global_patch((uint32_t)(t-trk),&perf_patch);
        }
    }
    if (patch->kind == DLAB_HEAVY_SNARE)
        dlab_run_heavy_snare(state, patch, hit, n);
    else if (patch->kind == DLAB_KICK || patch->kind == DLAB_SNARE)
        dlab_run(state, patch, hit, n);
    else
        dlab_run_extra(state, patch, hit, n);
    {
        uint32_t lane = drumlab_lane(v->note);
        /* Reuse the twelve already-persisted DRUM-X LEVELS parameters.
         * Full level preserves the approved DRUM-LAB sound bit for bit. */
        int32_t level = clamp(t->p[lane < 8u ? P_LN0 + lane : P_LN8 + lane - 8u], 0, 127);
        int32_t gain = level == 127 ? 32768 : (level * level * 32768) / 16129;
        int32_t p0 = dx_lpan0[lane], dp = (int32_t)dx_lpan[lane] - p0;
        int32_t pq = p0 * 256, step = n ? dp * 256 / (int32_t)n : 0;
        for (i = 0; i < n; i++, pq += step) {
            int32_t x = voice_amp((int32_t)(((int64_t)hit[i] * gain) >> 15), m, i), pan = pq >> 8;
            out[i] += x;
            if (dx_xon & 1u) {
                if (pan > 0) dx_sl[i] += (x >> 6) * pan;
                else if (pan < 0) dx_sr[i] += (x >> 6) * -pan;
            }
        }
    }
}

static const preset_t DRUMLAB_PRESETS[] = {
    {"ZIZEK-1", {34, 24, 96, 115, 95, 55, 118, 74}, {0, 127, 127, 127}, 0, TAG(DRUM)},
    {"ZIZEK-2", {16, 100, 75, 12, 10, 90, 18, 50}, {0, 127, 127, 127}, 0, TAG(DRUM)},
    {"ZIZEK-3", {34, 127, 80, 100, 100, 90, 118, 74}, {0, 127, 127, 127}, 0, TAG(DRUM)},
};

static const engine_t ENG_DRUMLAB = {
    .name = "DRUM-LAB",
    .page_title = {"STRIKE", "BODY"},
    .edit = {
        {"PITCH", F_PCT, 0, 127, 34, 0, 0},
        {"SWEEP", F_PCT, 0, 127, 24, 0, 0},
        {"BODY", F_PCT, 0, 127, 96, 0, 0},
        {"SNAP", F_PCT, 0, 127, 115, 0, 0},
        {"NOISE", F_PCT, 0, 127, 95, 0, 0},
        {"TONE", F_PCT, 0, 127, 55, 0, 0},
        {"DRIVE", F_PCT, 0, 127, 118, 0, 0},
        {"WIRES", F_PCT, 0, 127, 74, 0, 0},
    },
    .presets = DRUMLAB_PRESETS,
    .npresets = NELEM(DRUMLAB_PRESETS),
    #if !MASHINA_SYNTH_ONLY

#if !MASHINA_GENERATIVE_PLATFORM
    .note_on = drumlab_note_on,
#endif


#if !MASHINA_GENERATIVE_PLATFORM
    .render = drumlab_render,
#endif

#else
    
#endif

#if !MASHINA_GENERATIVE_PLATFORM
    .amp = drumlab_amp,
#endif

    .knob = {P_E0, P_E2, P_E4, P_E6},
    .poly = NVOICE,
    .oneshot = 1,
};
