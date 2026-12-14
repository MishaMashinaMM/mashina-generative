/* SPDX-License-Identifier: GPL-3.0-only
 * Adapted from MIDI control contribution by ChanceTheMaker (2026).
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Portions Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* Shared USB/TRS channel controls. Included by seq.c after its input helpers.
 * USB and TRS intentionally share channel state, matching the existing routing.
 * A synth part has one live bend/wheel state; channels assigned to the same part
 * share it (last controller wins). Drum hits ignore bend and sustain. CC1 keeps the existing matrix routing. */
typedef struct {
    int16_t bend;                           /* signed 14-bit value, zero = centre */
    uint8_t wheel, pedal, targets;
    uint8_t owned[NTRK];                    /* held/pedal notes per track, at most 128 per channel */
    uint8_t ready, semis, cents;
    uint8_t rpn_msb, rpn_lsb;
} midi_channel_t;
static midi_channel_t midi_ch[MIDI_STATE_CHANNELS] MIDI_STATE_MEMORY;
/* One byte per channel/note: six owner bits and one pedal flag (2 KiB total).
 * A release belongs to the original owners, never to the current selection. */
#define MIDI_TRACK_MASK ((1u << NTRK) - 1u)
#define MIDI_PEDAL_NOTE 0x80u
_Static_assert(NTRK >= 4 && NTRK <= 6, "MIDI ownership fits six track bits");
static uint8_t midi_sel_on[MIDI_STATE_CHANNELS][128] MIDI_STATE_MEMORY;
static uint32_t mn_get(uint32_t ch, uint32_t note) { return midi_sel_on[ch][note & 127u]; }
static void mn_set(uint32_t ch, uint32_t note, uint32_t v) { midi_sel_on[ch][note & 127u] = (uint8_t)v; }
static uint16_t midi_owners[NTRK];
/* Transposed MIDI note snapshots. The former 16*128*6 dense table used 12 KiB
 * even when no notes were held and overflowed the FM1's RAM region.
 * Each track can hold up to 128 simultaneous source-note/channel owners; beyond
 * that capacity, new notes are ignored BEFORE ownership or playback is acquired.
 * ch1 = 0 for a free slot, otherwise MIDI channel + 1. Three bytes per slot.
 * No recording in project/global settings: this is transient MIDI state. */
#define MIDI_SNAPSHOT_SLOTS 128u
typedef struct { uint8_t ch1, note, pitch; } midi_pitch_slot_t;
static midi_pitch_slot_t midi_pitch[NTRK][MIDI_SNAPSHOT_SLOTS] MIDI_STATE_MEMORY;
_Static_assert(sizeof(midi_pitch_slot_t) == 3, "MIDI snapshot must remain compact");
/* At most 16 MIDI channels can hold the same sounding pitch on one track. */
static uint8_t midi_pitch_count[NTRK][128] MIDI_STATE_MEMORY;

static int midi_pitch_save(uint32_t ch, uint32_t note, uint32_t track, uint32_t pitch)
{
    uint32_t j;
    midi_pitch_slot_t *slots = midi_pitch[track];
    for (j = 0; j < MIDI_SNAPSHOT_SLOTS; j++)
        if (!slots[j].ch1) {
            slots[j].ch1 = (uint8_t)(ch + 1u);
            slots[j].note = (uint8_t)note;
            slots[j].pitch = (uint8_t)pitch;
            return 1;
        }
    return 0; /* saturated: caller MUST reject this owner and its note-on */
}
static uint32_t midi_pitch_take(uint32_t ch, uint32_t note, uint32_t track)
{
    midi_pitch_slot_t *slots = midi_pitch[track];
    for (uint32_t j = 0; j < MIDI_SNAPSHOT_SLOTS; j++)
        if (slots[j].ch1 == ch + 1u && slots[j].note == note) {
            uint32_t pitch = slots[j].pitch;
            slots[j].ch1 = 0;
            return pitch;
        }
    return note; /* defensive fallback; all actual owners have a snapshot */
}
static uint32_t midi_pitch_peek(uint32_t ch, uint32_t note, uint32_t track)
{
    midi_pitch_slot_t *slots = midi_pitch[track];
    for (uint32_t j = 0; j < MIDI_SNAPSHOT_SLOTS; j++)
        if (slots[j].ch1 == ch + 1u && slots[j].note == note)
            return slots[j].pitch;
    return 0xFFu;
}
/* Temporary per-track routing: CC88–90 select CH1/CH2 by value; 0 = saved RX. */
static volatile uint8_t midi_live_rx[NTRK];
static uint32_t midi_live_channel(uint32_t i)
{
    return midi_live_rx[i] ? midi_live_rx[i] : midi_rx_channel(i);
}
static void midi_live_split_reset(void)
{
    memset((void *)midi_live_rx, 0, sizeof midi_live_rx);
}
static int midi_command_cc(uint32_t cc) { return (cc >= 85u && cc <= 90u); }


/* Note and ordinary controller destinations. TRACKS is the only activity limit. */
static uint32_t midi_route_mask(uint32_t ch)
{
    uint32_t i, mask = 0, limit;
    ch &= 15u; /* transport bank never changes the MIDI channel */
    if (midi_live_rx[0] || midi_live_rx[1] || midi_live_rx[2]) {
        for (i = 0; i < trk_live; i++)
            if (midi_live_channel(i) == ch + 1u)
                mask |= 1u << i;
        return mask;
    }
    if (song.g[G_ROUTE] == 1u)
        return song.sel < trk_live ? 1u << song.sel : 0u;
    limit = song.g[G_ROUTE] == 2u ? trk_live : 4u;
    if(limit>NTRK)limit=NTRK;
    for (i = 0; i < limit; i++)
        if (midi_rx_channel(i) == ch + 1u)
            mask |= 1u << i;
    return mask;
}

static midi_channel_t *midi_channel(uint32_t ch)
{
    midi_channel_t *c = &midi_ch[ch];
    if (!c->ready) {
        c->semis = 2;
        c->rpn_msb = c->rpn_lsb = 127;
        c->ready = 1;
    }
    return c;
}

static uint32_t midi_targets(uint32_t ch)
{
    return midi_channel(ch)->targets | midi_route_mask(ch);
}

static void midi_expression(track_t *t, const midi_channel_t *c)
{
    int32_t range = ((int32_t)c->semis * 100 + c->cents) * 256 / 100;
    if (drum_track(t))
        return;
    midi_bend_target[trk_index(t)] = (int32_t)c->bend * range / (c->bend < 0 ? 8192 : 8191);
}

static void midi_expression_channel(uint32_t ch)
{
    uint32_t i, mask = midi_targets(ch);
    for (i = 0; i < NPART; i++)
        if (mask & (1u << i))
            midi_expression(&trk[i], midi_channel(ch));
}

/* a MIDI note of track t sounds note */
static int midi_note_held(const track_t *t, uint32_t note)
{
    return note < 128u && midi_pitch_count[trk_index(t)][note] != 0u;
}

/* a key held on track t sounds note */
static int midi_local_held(const track_t *t, uint32_t note)
{
    uint32_t k;
    for (k = 0; k < 27u; k++)
        if (kb_on[k] && kb_trk[k] == trk_index(t)) {   /* (0.6.81: a key's chord, the notes started) */
            uint32_t i;
            for (i = 0; i < kb_on[k]; i++)
                if (kb_snd[k][i] == note)
                    return 1;
        }
    return 0;
}

/* Release only these owners; preset panic and routing edits must preserve siblings. */
static void midi_release_mask(uint32_t ch, uint32_t note, uint32_t mask)
{
    uint32_t i, v = mn_get(ch, note), owners = v & mask & MIDI_TRACK_MASK;
    v &= ~owners;
    mn_set(ch, note, (v & MIDI_TRACK_MASK) ? v : 0u);
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        if (!(owners & (1u << i)))
            continue;
        uint32_t pitch = midi_pitch_take(ch, note, i);
        if (midi_pitch_count[i][pitch]) midi_pitch_count[i][pitch]--;
        midi_owners[i]--;
        if (!--midi_ch[ch].owned[i])
            midi_ch[ch].targets &= (uint8_t)~(1u << i);
#if FELUCCA_NO_SEQUENCER
        if (!midi_note_held(t, pitch) && !midi_local_held(t, pitch))
            input_off(t, pitch);
#else
        if (drum_track(t) && drum_oct_of(note)) {
            dxo_off(t, DXO_MIDI + (ch << 7) + note);
            if (!midi_local_held(t, drum_oct_base(note)))
                input_off(t, drum_oct_base(note));
        } else if (!midi_local_held(t, note))
            input_off(t, note);              /* also checks other MIDI owners */
#endif
    }
}
static void midi_release(uint32_t ch, uint32_t note)
{
    midi_release_mask(ch, note, MIDI_TRACK_MASK);
}

/* a MIDI note-on (ch, note) of track t. A note another key or MIDI note holds already sounds: not started again */
static void midi_play(track_t *t, uint32_t ch, uint32_t note, uint32_t vel)
{
#if !FELUCCA_NO_SEQUENCER
    if (drum_track(t) && drum_oct_of(note)) {          /* (0.8.5) the kit in another octave: its sound, ratcheted /
                                                         * damped (seq.c dxo_on) */
        dxo_on(t, drum_oct_base(note), drum_oct_of(note), vel, DXO_MIDI + (ch << 7) + note);
        return;
    }
#endif
    if (!midi_note_held(t, note) && !midi_local_held(t, note))
        input_on(t, note, vel);
}

static void midi_note_event(uint32_t ch, uint32_t note, uint32_t vel)
{
    midi_channel_t *c = midi_channel(ch);
    uint32_t i, owners = mn_get(ch, note) & MIDI_TRACK_MASK;
    if (vel) {
        uint32_t mask = midi_route_mask(ch);
        /* Repeated notes replace the previous press, including pedal-held owners. */
        if (owners)
            midi_release(ch, note);
        for (i = 0; i < NTRK; i++) {
            track_t *t = &trk[i];
            int32_t pitch;
            if (!(mask & (1u << i)))
                continue;
            /* Zone applies to source pitch and velocity before transpose.
             * Rejected notes never acquire an owner; Note Off follows old owners. */
            if (!midi_zone_accept(i, note, vel)) {
                mask &= ~(1u << i);
                continue;
            }
            int drum_input=drum_track(t)||t->eng_req==ENGI_DRUMLAB;
#if defined(MASHINA_GENERATIVE_HYBRID) && MASHINA_GENERATIVE_HYBRID
            if(t->eng_req==ENGI_DRUMAC)drum_input=1;
#endif
            pitch = (int32_t)note + (drum_input ? 0 : midi_transpose[i]);
            if (pitch < 0 || pitch > 127) {
                mask &= ~(1u << i); /* out-of-range notes do not acquire ownership */
                continue;
            }
            midi_expression(t, c);
            if (t != TSEL)
                midi_hint = (uint8_t)(i + 1u);
            /* Reserve a snapshot before sounding a note: a rejected overflow
             * must never leave an untracked sounding pitch or stuck Note Off. */
            if (!midi_pitch_save(ch, note, i, (uint32_t)pitch)) {
                mask &= ~(1u << i);
                continue;
            }
            midi_play(t, ch, (uint32_t)pitch, midi_sound_velocity(i, vel));
            midi_pitch_count[i][pitch]++;
            midi_owners[i]++;
            c->owned[i]++;
        }
        c->targets |= (uint8_t)mask;
        mn_set(ch, note, mask);
    } else if (owners) {
        uint32_t release = owners;
        if (c->pedal) {
            for (i = 0; i < NTRK; i++)
                if (!drum_track(&trk[i]))
                    release &= ~(1u << i);
            mn_set(ch, note, owners | MIDI_PEDAL_NOTE);
        }
        midi_release_mask(ch, note, release);
    }
}

static void midi_pedal_up(uint32_t ch)
{
    uint32_t note;
    midi_channel(ch)->pedal = 0;
    for (note = 0; note < 128u; note++)
        if (mn_get(ch, note) & MIDI_PEDAL_NOTE)
            midi_release(ch, note);
}

/* Preset/project panic and CC120 must discard ownership so a later pedal-up
 * or note-off cannot release notes subsequently started on another patch. */
static void __attribute__((noinline)) midi_forget_track(uint32_t track)
{
    uint32_t ch, note;
    for (ch = 0; ch < MIDI_STATE_CHANNELS; ch++) {
        if (!(midi_ch[ch].targets & (1u << track)))
            continue;
        for (note = 0; note < 128u; note++)
            if (mn_get(ch, note) & (1u << track)) {
                uint32_t v = mn_get(ch, note) & ~(1u << track);
                mn_set(ch, note, (v & MIDI_TRACK_MASK) ? v : 0u);
                (void)midi_pitch_take(ch, note, track);
            }
        midi_ch[ch].targets &= (uint8_t)~(1u << track);
        midi_ch[ch].owned[track] = 0;
    }
    midi_owners[track] = 0;
    memset(midi_pitch[track], 0, sizeof midi_pitch[track]);
    memset(midi_pitch_count[track], 0, sizeof midi_pitch_count[track]);
    midi_bend_q8[track] = midi_bend_target[track] = 0;
}

static void midi_silence_track(uint32_t track)
{
    track_t *t = &trk[track];
    uint32_t i;
    trk_all_off(t);
    if (track < NPART)
        dxo_n[track] = 0;                     /* (0.8.5) a held ratchet stops */
    t->nheld = t->arp_phys = t->rh_n = 0;
    arp_forget(t);
    t->seq_n = t->seq_hold = t->slide_glide = 0;
    for (i = 0; i < NVOICE; i++)
        if (t->v[i].active)
            voice_kill(&t->v[i]);             /* one-block fade, regardless of RELEASE */
    slicer_drop();                            /* do not keep replaying captured sound (the SLICER's bus) */
    midi_forget_track(track);
}

static int midi_track_held(uint32_t track)
{
    uint32_t k;
    if (midi_owners[track])
        return 1;
    for (k = 0; k < 27u; k++)
        if ((fm1_in.notes & (1u << k)) && kb_trk[k] == track)
            return 1;
    return 0;
}

/* The standard CC map (#103): always on, these CCs only, on the track the channel plays (ROUT as notes). A CC
 * sets its parameter as a knob would, 0..127 over the parameter's range (64: the middle of a bipolar one), and
 * AUTOMATION records it as a knob move (motion_capture: the selected track, armed and playing). CC74 / CC71 are
 * the engine's own brightness / resonance (MIDI_CC_ENG); an engine without one ignores them. CC121 resets none
 * of them (RP-015: they are the sound's) */
#define MCC_CUT 0xFEu
#define MCC_RES 0xFFu
static const uint8_t MIDI_CC_MAP[][2] = {
    {5, P_GLIDE}, {7, P_LEVEL}, {10, P_PAN}, {71, MCC_RES}, {72, P_REL}, {73, P_ATK}, {74, MCC_CUT}, {75, P_DEC},
    {91, P_REV}, {93, P_CHOR}, {94, P_DLY},
    /* (0.6.96) the engine's own eight values (EDIT 1 / EDIT 2's knobs, whatever the engine: CC16..23 = E1..E8), the
     * post filter, drive and sustain (CC102..105) */
    {16, P_E0}, {17, P_E1}, {18, P_E2}, {19, P_E3}, {20, P_E4}, {21, P_E5}, {22, P_E6}, {23, P_E7},
    {102, P_FCUT}, {103, P_FRES}, {104, P_DIST}, {105, P_SUS},
};
/* per engine (ENGINES[] order): CC74's E index + 1 in the high nibble, CC71's in the low one, 0 = none */
static const uint8_t MIDI_CC_ENG[NENGINES] = {
    0x56, 0x00, 0x30, 0x80, 0x50, 0x07, 0x67, 0x00,   /* ANALOG CUT RES, -, PHASE DCW, LOFI TONE, SAMPLE CUT, VOICE Q,
                                                       * TRIO CUT RES, WHEEL - */
    0x80, 0x30, 0x30, 0x34, 0x30,                     /* GRAIN TONE, PHYS BRIT, DRUM TONE, NOISE FREQ RES, FM6 MLVL */
    0x80,                                             /* SLICE TONE (retired: ANALOG's played) */
    0x23,                                             /* ANIMAL PRESS (TOUCH CLICK BUZZ MOUTH), CHAOS (COUPLE Q DRIFT ROUGH) */
};
/* a CC sets parameter id of track t as a knob would: 0..127 over its range (the map's and MIDI LEARN's) */
static void midi_cc_set(track_t *t, uint32_t id, uint32_t value)
{
    if (eng_idx(t->eng_req) == ENGI_DRUMLAB && id >= P_E0 && id < P_E0 + 8u) {
        uint32_t ti = (uint32_t)(t - trk);
        uint8_t scaled = (uint8_t)((value * 100u + 63u) / 127u);
        drumlab_global_ensure(ti);
        drumlab_global[ti][id - P_E0] = scaled;
        return;
    }
    const param_desc_t *d = param_desc_of(eng_idx(t->eng_req), id);
    int32_t v = d->min + ((int32_t)value * (d->max - d->min) + 63) / 127;
    if (d->max <= d->min || t->p[id] == v)
        return;
    t->p[id] = (int16_t)v;
    (void)motion_capture(t, id, (int16_t)v);
}
/* MIDI LEARN (JIANT 0.9.12, from Felucca 1.5 by Leo Kuroshita, Discussion #170; midi_learn.c the UI): up to ML_N CCs,
 * each set to one parameter of one track, whatever channel it comes on (a channel ROUT ignores stays ignored) and over
 * USB or the TRS jack alike (one queue: seq.c events_block). Kept with the settings in a favourites row no engine
 * uses (DIGITAL's, engine 1: retired, its byte 0 the old stars' migration, settings_persist.c; bytes 2..31 0 in every
 * older setting = nothing learned): an entry three bytes, the CC | 0x80 (0: empty), the track, the parameter's code: a
 * common parameter its P_* id + 1 (1 .. ML_E0 - 1: their ids never move, new ones go before P_E0), an engine
 * parameter ML_E0 + k for P_E0 + k (P_E0 moves when common ones are added). The CCs with a meaning of their own are
 * never learned (ml_free_cc): CC0 / 32 bank select, CC1 the wheel, CC6 / 38 / 96..101 data entry and RPN, CC11 EXPR,
 * CC64 the pedal, CC120..127 the channel modes, and the standard map's (MIDI_CC_MAP): so a learned CC and the map never
 * meet. The UI writes the entries with the interrupts off; ml.arm / ml.heard hand it a CC heard while learning. Its
 * state in the pool (not among the globals the audio ISR reaches) */
#define ML_N 32u
#define ML_OLD_N 10u
#define FELUCCA_MIDI_LEARN 1
/* JLD REC MIDI macros: separate from the legacy 32-entry MIDI LEARN table.
 * Seven bytes per row: CC, (track << 4 | incoming channel-1), engine,
 * parameter id, flags (type/reverse/enabled), endpoints A and B.
 * Kept with the project. REC editing is wired separately. */
#define CM_N 32u
#define CM_ROW_SIZE 7u
#define CM_TGL 1u
#define CM_REV 2u
#define CM_ON 4u
static uint8_t cm_count;
static uint8_t cm_rows[CM_N][CM_ROW_SIZE];
/* REC editor state is deliberately transient; the rows alone are project data.
 * Capture happens in the same MIDI receive path as normal CC handling. */
static uint8_t cm_ui_open, cm_pick, cm_delete, cm_wait;
static uint8_t cm_heard_cc, cm_heard_ch;
#define ML_E0 120u
typedef char ml_ids_fit[P_E0 < ML_E0 && P_COUNT - P_E0 <= 256u - ML_E0 && NTRK <= 8 ? 1 : -1];
static uint8_t ml_table[3u * ML_N];          /* runtime mirror: first ten migrate from PER5, rest from PER6 */
static uint8_t *const ml_tab = ml_table;
static struct {
    uint8_t on, pick, trk, id;               /* LEARN on; a parameter picked (a knob turned): track, P_* id */
    volatile uint8_t arm, heard;             /* the UI waits for a CC; the CC that came meanwhile + 1 (0 none) */
} ml __attribute__((section(".pool")));
static uint32_t ml_id(uint32_t code)        /* an entry's code -> P_* id, P_COUNT: none this firmware knows */
{
    return code >= ML_E0 ? P_E0 + code - ML_E0 : code && code <= P_E0 ? code - 1u : P_COUNT;
}
#include "midi_randomization.c"

/* Reserved on every channel for the dedicated live sound randomization commands. */
static int midi_random_cc(uint32_t cc) { return cc >= 85u && cc <= 87u; }

static int ml_free_cc(uint32_t cc)
{
    uint32_t i;
    if (midi_command_cc(cc) || cc < 2u || cc == 6u || cc == 11u || cc == 32u || cc == 38u || cc == 64u || (cc >= 96u && cc <= 101u) || cc >= 120u)
        return 0;
    for (i = 0; i < NELEM(MIDI_CC_MAP); i++)
        if (MIDI_CC_MAP[i][0] == cc)
            return 0;
    return 1;
}
/* 1: cc is learned (set here) or taken by MIDI LEARN waiting for one (a CC never learned still does its own) */
static int __attribute__((noinline)) midi_learned(uint32_t cc, uint32_t value)
{
    const uint8_t *e;
    uint32_t i, id, hit = 0;
    if (!ml_tab)
        return 0;
    if (ml.arm) {
        if (!ml.heard)
            ml.heard = (uint8_t)(cc + 1u);
        return ml_free_cc(cc);
    }
    for (i = 0, e = ml_tab; i < ML_N; i++, e += 3)
        if (e[0] == (0x80u | cc) && e[1] < NTRK && (id = ml_id(e[2])) < P_COUNT) {
            midi_cc_set(&trk[e[1]], id, value);
            hit = 1;
        }
    return hit;
}

/* A saved macro is bound to the engine present at capture time. Incompatible
 * track presets suspend the assignment without clearing its saved ON flag. */
static int __attribute__((noinline)) cm_apply(uint32_t ch, uint32_t cc, uint32_t value)
{
    uint32_t i, hit = 0;
    for (i = 0; i < cm_count && i < CM_N; i++) {
        const uint8_t *r = cm_rows[i];
        uint32_t ti = r[1] >> 4, eng = r[2], id = r[3];
        const param_desc_t *d;
        uint32_t a, b, out;
        if (r[0] != cc || (r[1] & 15u) != ch || !(r[4] & CM_ON) ||
            ti >= NTRK || eng >= NENGINES || id >= P_COUNT ||
            r[4] > (CM_TGL | CM_REV | CM_ON) || r[5] > 127u || r[6] > 127u ||
            eng_idx(trk[ti].eng_req) != eng)
            continue;
        d = track_desc(&trk[ti], id);
        if (!d || !d->label || d->label[0] == '-' || d->max <= d->min)
            continue;
        a = r[4] & CM_REV ? r[6] : r[5];
        b = r[4] & CM_REV ? r[5] : r[6];
        out = r[4] & CM_TGL ? (value < 64u ? a : b) :
              (a * (127u - value) + b * value + 63u) / 127u;
        midi_cc_set(&trk[ti], id, out);
        hit = 1;
    }
    return hit;
}

static void __attribute__((noinline)) midi_cc_map(track_t *t, uint32_t cc, uint32_t value)
{
    uint32_t i, id = 0xFFFFu, e;
    for (i = 0; i < NELEM(MIDI_CC_MAP); i++)
        if (MIDI_CC_MAP[i][0] == cc)
            id = MIDI_CC_MAP[i][1];
    if (id >= MCC_CUT) {
        if (id == 0xFFFFu)
            return;
        e = MIDI_CC_ENG[eng_idx(t->eng_req)] >> (id == MCC_CUT ? 4 : 0) & 15u;
        if (!e)
            return;
        id = P_E0 + e - 1u;
    }
    midi_cc_set(t, id, value);
}

static void midi_control(uint32_t ch, uint32_t cc, uint32_t value)
{
    midi_channel_t *c = midi_channel(ch);
    uint32_t i, mask;
    /* Until the dedicated command handler is installed, swallow reserved CCs
     * before REC capture, legacy MIDI LEARN, macros, and the standard map. */
    if (midi_command_cc(cc)) {
        if (midi_random_cc(cc)) random_command(ch & 15u, cc, value);
        else {
            uint32_t k = cc - 88u;
            midi_live_rx[k] = (uint8_t)(value >= 64u ? 1u : 2u);
        }
        return;
    }
#if FELUCCA_NO_SEQUENCER
    if (cm_wait == 1u) {                              /* REC > ADD: capture CC and its actual incoming channel */
        if (ml_free_cc(cc)) {
            cm_heard_cc = (uint8_t)cc;
            cm_heard_ch = (uint8_t)(ch & 15u);
            cm_wait = 2u;                              /* next: select track/page, turn parameter knob */
            cm_ui_open = 0u;
            return;
        }
    }
#endif
    /* An armed legacy learner must still capture the incoming CC. Otherwise
     * enabled macros take priority over learned mappings of the same CC. */
    if (!ml.arm && cm_apply(ch & 15u, cc, value))
        return;
    if (midi_learned(cc, value))                   /* (0.9.12) MIDI LEARN's (a learned CC is the user's) */
        return;
    switch (cc) {
    case 1:
        c->wheel = (uint8_t)value;
        break;
    case 120:                                      /* All Sound Off: ignores the pedal */
        mask = midi_targets(ch);
        for (i = 0; i < NTRK; i++)
            if (mask & (1u << i))
                midi_silence_track(i);
        break;
    case 123:                                      /* All Notes Off: normal releases, honours pedal */
        mask = midi_targets(ch);
        for (i = 0; i < 128u; i++)
            if (mn_get(ch, i))
                midi_note_event(ch, i, 0);
        for (i = 0; i < NTRK; i++)
            if ((mask & (1u << i)) && !midi_track_held(i)) {
                trk_all_off(&trk[i]);
                trk[i].nheld = trk[i].arp_phys = trk[i].rh_n = 0;
                arp_forget(&trk[i]);
            }
        break;
    case 121:                                      /* Reset All Controllers, keep bend sensitivity */
        c->bend = 0;
        c->wheel = 0;
        c->rpn_msb = c->rpn_lsb = 127;
        midi_expression_channel(ch);
        midi_pedal_up(ch);
        break;
    case 64:
        if (value >= 64u)
            c->pedal = 1;
        else
            midi_pedal_up(ch);
        break;
    case 101: c->rpn_msb = (uint8_t)value; break;
    case 100: c->rpn_lsb = (uint8_t)value; break;
    case 99: case 98:                              /* NRPN selection cancels RPN data entry */
        c->rpn_msb = c->rpn_lsb = 127;
        break;
    case 6: case 38:
        if (!c->rpn_msb && !c->rpn_lsb) {           /* RPN 0: +/-0..24 semitones, 0..99 cents */
            if (cc == 6u)
                c->semis = (uint8_t)(value > 24u ? 24u : value);
            else
                c->cents = (uint8_t)(value > 99u ? 99u : value);
            midi_expression_channel(ch);
        }
        break;
    default:
        mask = midi_route_mask(ch);
        for (i = 0; i < NTRK; i++)
            if (mask & (1u << i))
                midi_cc_map(&trk[i], cc, value);
        break;
    }
}

/* Snapshot comparison costs six byte reads per control block, with no table scan
 * unless setup changes. Selection in SEL deliberately does not trigger cleanup. */
static uint32_t midi_route_setup;
static void midi_route_update(void)
{
    uint32_t i, ch, note, setup = (uint32_t)(song.g[G_ROUTE] == 1u) | (uint32_t)trk_live << 1;
    if (midi_live_rx[0] || midi_live_rx[1] || midi_live_rx[2]) {
        setup = (uint32_t)trk_live << 1 | 1u << 31;
        for (i = 0; i < trk_live; i++)
            setup |= (midi_live_channel(i) - 1u) << (5u + 4u * i);
    } else if (song.g[G_ROUTE] != 1u)
        for (i = 0; i < (song.g[G_ROUTE] == 2u ? trk_live : 4u); i++)
            setup |= (midi_rx_channel(i) - 1u) << (5u + 4u * i);
    if (setup == midi_route_setup)
        return;
    midi_route_setup = setup;
    for (ch = 0; ch < MIDI_STATE_CHANNELS; ch++) {
        uint32_t mask = midi_route_mask(ch), removed = midi_ch[ch].targets & ~mask;
        if (removed)
            for (note = 0; note < 128u; note++)
                if (mn_get(ch, note) & removed)
                    midi_release_mask(ch, note, removed);
        if (!mask) {
            midi_ch[ch].pedal = midi_ch[ch].wheel = 0;
            midi_ch[ch].bend = 0;
            midi_ch[ch].rpn_msb = midi_ch[ch].rpn_lsb = 127;
        }
    }
    for (i = 0; i < NTRK; i++) {
        midi_bend_target[i] = 0;
        if ((midi_live_rx[0] || midi_live_rx[1] || midi_live_rx[2]) && i < trk_live)
            midi_expression(&trk[i], midi_channel(midi_live_channel(i) - 1u));
        else if (!(midi_live_rx[0] || midi_live_rx[1] || midi_live_rx[2]) && song.g[G_ROUTE] != 1u && i < (song.g[G_ROUTE] == 2u ? trk_live : 4u))
            midi_expression(&trk[i], midi_channel(midi_rx_channel(i) - 1u));
    }
}

/* (JIANT 0.6.72) PROGRAM CHANGE n on the channel a track plays: the n + 1-th sound of the PRESETS list (every engine's
 * presets in their order, then the user presets; the favourites filter aside), loaded by the UI between frames (a
 * sound load is the main loop's: ui.c midi_pc_poll). 0 none, else n + 1 */
static volatile uint8_t midi_pc_req[NTRK];
/* (JIANT 0.6.80) PROGRAM CHANGE on channel 16, the song's own (never a track's, whatever ROUTE): 0..3 the section A..D
 * (in on the next bar, as the song layer's keys), 16..23 the project 1..8 (stopped only, as SAVE > PROJECT). The UI
 * takes it between frames (ui.c midi_pc_poll). 0 none, else n + 1 */
static volatile uint8_t midi_song_req;

/* Channel 16 Program Change remains reserved, even when a track receives CH16.
 * Ownership releases are accepted independently of the current route. */
static void __attribute__((noinline)) midi_event(uint32_t st, uint32_t ch, uint32_t d1, uint32_t d2)
{
    uint32_t i, mask;
    if (st == 0xC0u && (ch & 15u) == 15u) {
        midi_song_req = (uint8_t)(d1 + 1u);
        return;
    }
    /* Reserved live commands bypass normal note RX masks entirely. They must
     * also bypass mod_midi, MIDI Learn and REC macros on ALL 16 channels. */
    if (st == 0xB0u && midi_command_cc(d1)) {
        midi_control(ch, d1, d2);
        return;
    }
    mask = midi_route_mask(ch);
    if (st == 0x80u || (st == 0x90u && !d2)) {
        midi_note_event(ch, d1, 0);
        return;
    }
    if (!mask && !midi_ch[ch].targets)
        return;
    if (st == 0x90u)
        midi_note_event(ch, d1, d2);
    else if (st == 0xE0u) {
        midi_channel(ch)->bend = (int16_t)((int32_t)(d1 | (d2 << 7)) - 8192);
        midi_expression_channel(ch);
    } else if (st == 0xB0u) {
        for (i = 0; i < NTRK; i++)
            if (mask & (1u << i))
                mod_midi(&trk[i], st, d1, d2);
        midi_control(ch, d1, d2);
    } else if (st == 0xD0u || st == 0xC0u) {
        for (i = 0; i < NTRK; i++)
            if (mask & (1u << i)) {
                if (st == 0xD0u)
                    mod_midi(&trk[i], st, d1, d2);
                else
                    midi_pc_req[i] = (uint8_t)(d1 + 1u);
            }
    }
}

#if MIDI_BLE_INPUT
/* The marker is processed in order with incoming packets, on the audio
 * consumer only. Release BLE's notes and pedal owners, preserve wired notes
 * even at the very same channel and pitch. No global panic on link loss. */
static void midi_ble_release(uint32_t source)
{
    uint32_t base=(source-2u)*16u;
    for(uint32_t ch=base;ch<base+16u;ch++){
        uint32_t mask=midi_ch[ch].targets;
        if(mask)for(uint32_t note=0;note<128u;note++)
            if(mn_get(ch,note))midi_release(ch,note);
        memset(&midi_ch[ch],0,sizeof midi_ch[ch]);
    }
}
#endif
