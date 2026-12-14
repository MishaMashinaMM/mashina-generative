/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Portions Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* Projects: four slots. The slots live in .noinit RAM: they
 * survive resets and UBOOT entry. With FELUCCA_FLASH (default) every save
 * also goes to flash through storage.c, and an
 * empty RAM slot is filled from flash on load.
 *
 * Format 7 ("FUN7", written) stores P_COUNT (byte 66) and maps an older count as user presets do: FUN7 of
 * 89 parameters (before the chord keys P_CHRD / P_VOIC) loads its engine values at today's P_E0..P_E7,
 * the chord keys OFF / CLOSE, and its motion events' ids from its P_E0 on move up with them (proj_motion_ids).
 * 68 + 4 x (91 + 2 + 64 x 9) + chain + motion = 3040 of the 3372 bytes before the name: 332 spare, room for
 * 83 more track parameters (4 bytes each).
 * Format 6 ("FUN6") adds a 36-byte song chain before the checksum.
 * Format 5 ("FUN5", read only) = format 4 with the drum grid: a step is 10 bytes (step_t: its lane hits and
 * their accents after the 8 bytes it was), and each track has 40 reserved bytes (lane[8][5], written 0: room
 * for per-lane sounds of the DRUM engine). 4 ("FUN4": PROJ_NP_V4 parameters, the modulation matrix), 3
 * ("FUN3": PROJ_NP_V3, the SLICER), 2 ("FUN2") and 1 ("FUN1": PROJ_NP_V2) are read and converted, mapped by
 * count as user presets are (the first np - 8 are P_LEVEL.. in order, the last 8 P_E0..P_E7; the
 * parameters added since take their defaults: the SLICER OFF, every matrix slot OFF). Their steps get no
 * hits; on a DRUM track their notes that are a lane's note become its hits (proj_grid: the same notes and
 * velocities play, the grid shows them as its own).
 * Their engine bytes are kept: formats 1 and 2 had engines 0..7 (ANALOG .. WHEEL), and the engines
 * added since (SLICE 8, ..) were appended, no index moved.
 *
 * Track 4 was the GM drum part until 1.0 (no engine: its byte 0; its level and reverb send in the
 * globals G_DRLVL / G_DRREV, which are inert now). A project says which it has in `parts`: NPART
 * when written since, 0 before (a reserved byte, always written 0: the format and its size did not
 * change). proj_drums_to_part turns such a track 4 into a DRUM part with its default kit (the GM map, so
 * its drum steps still play drums; until 1.0.2 it was the SAMPLE engine's PERC set), keeping its steps, its
 * pattern and mix parameters (LEN DIV SWING GATE, PAN MUTE), its SLICER, and the drum level and reverb send
 * as LEVEL and REV.
 *
 * The byte `phys` (reserved, always 0, before 1.0) says what a PHYS track's MODEL means: 0 MODEL 2 was
 * DUST (dropped; PHYS itself is retired in TONIC: proj_phys_gone); 1 MODEL 4 was DRUM (the kit is the DRUM
 * engine since: such a track loads as DRUM, core.h drum_from_phys); 2 (PROJ_PHYS) as today. proj_phys.
 *
 * Format 8 ("FUN8", written since 1.0) = FUN7 with each track's FM6 patch (eng_fm6.c, the 128-byte packed
 * record, 4 x 128 bytes just before the name): a project is self-contained. On load an FM6 track's SLOT shows F n
 * when its patch is that factory one, else OWN (eng_fm6.c fm6_adopt; a stored 8..34, the B slots of the patch bank
 * before 1.0.3, is OWN too: the project has the patch).
 * It is 3584 bytes (FUN7: 3388); FUN7 is read (its tracks get the init patch). The retained cache (proj_slot,
 * .noinit) grew with it: after an update its slot 1 still starts with a FUN7 record, which is read; the other
 * slots fail their hash and come back from flash (persist_boot).
 *
 * Format 9 ("FUN9", written since 1.1) = FUN8 with 64 more bytes: the DRUM lane levels (P_LN0..P_LN7, #97) made
 * P_COUNT 99 (P_E0 91), and 68 + 4 x (99 + 2 + 576) + chain + motion = 3072 no longer fit before FUN8's patches
 * (3056). 3648 bytes, the patches at PROJ_FM6_OFF (3120): 48 spare, room for 12 more track parameters. FUN8 (3584,
 * its 91 parameters mapped by count: the lane levels 100 %) and FUN7 are read; the retained cache grew again (its
 * slot 1 still starts with the older record, read as above).
 *
 * Format A ("FUNA", written since JIANT 0.1) = FUN9 with 96 more bytes: the section's DRUM-X kit (drumx_voice.c
 * dx_lane_t[8], 88 bytes, then the group mutes, the sounds' mutes (dx_mute, 2 bytes), 1 = the SHIFT offsets (P_SOFS P_POFS, once the chord keys: 0 before it) and 5 reserved, written 0) at PROJ_DX_OFF, just before the FM6 patches. 3744 bytes (a
 * flash object holds 3840); the serialized part still ends by 3120 (FUN9's 48 spare bytes stay). FUN9 is read
 * (its kit: the factory one, DX_KIT_DEF), as every older format. JIANT 0.1 also keeps the punch-in lane (pfx.c) in
 * the 48 spare bytes before the kit: 64 nibbles at PROJ_PFX_OFF (3072), its tracks at 3104 (a FUN9 or an earlier
 * FUNA has zeros there: no lane), and the macros M1..M4 (mod.c macro_v, one byte each) right after, at 3105.
 *
 * Format B ("FUNB", written since JIANT 0.2) = FUNA with 96 more bytes (3840: a flash object's whole payload): 21 track
 * parameters before P_E0 (DIST TYPE TONE, the modulation sequence's LEN DIV SLEW and 16 levels: P_COUNT 120, P_E0 112; JIANT 0.5: the FILTER TYPE CUT RES, 123 and 115, no spare byte left),
 * so the data ends at 3156 and everything after it moved up by 96 (the punch-in block at PROJ_PFX_OFF 3168, the kit at
 * 3216); and nine globals past the header's 27 (G_DHPF .. G_DSPRY) after the macros: a 2 at PROJ_GX_OFF (1: the
 * first five, G_DHPF .. G_RPRE, saved by JIANT 0.2), then biased
 * bytes. FUNA (99 parameters, no new globals) and older load mapped by count, the new values their defaults.
 *
 * Parameter locks (1.1, core.h MOTION_LOCK) are motion records with bit 7 of their id byte set (P_COUNT 99 < 128:
 * the bit is free): no byte moved for them, and every project before 1.1 has none. FUN9 holds them. A FUN8 / FUN7
 * record of a 1.1 development build may hold some: on load their ids move to today's positions as the others do,
 * the lock bit kept (proj_motion_ids). Firmware before 1.1 refuses a project that holds a lock (an id out of its
 * range), as with RATCH below; FUN9 it refuses anyway (a newer format).
 *
 * A step's RATCH (core.h SF_RATCH, the hits - 1, 0..3) is in bit 7 of its velocity byte (bit 0) and of its chance
 * byte (bit 1) of FUN7 / FUN8: bits every firmware before wrote 0, so every older project loads with its steps x1,
 * and no format or size changed. Firmware before RATCH refuses a project that holds a ratchet (those bytes out
 * of their range), as it would a newer format. FUN6..FUN1 have none (x1).
 *
 * Engine ID 1 is retired; projects containing it are not accepted.
 *
 * SAMPLE's SET 4, PERC (the GM drum kit), was retired after 1.0.2: a SAMPLE track that selects it, in any
 * format, loads as the DRUM engine with its default kit (core.h drum_from_perc: the same GM key map, its steps
 * as they are, the rest of its sound kept; proj_perc, on every import). Its motion events on the
 * EDIT values are dropped (SAMPLE's meanings, not DRUM's).
 *
 * (JIANT 0.8.5) VOICE's lyrics (sing.c lyr_txt): each track's that is not empty, in FUNC's block 'L' 'Y' after the
 * others (track, length, its ASCII 32..126: 4 + length bytes; proj_packed_size counts it). A project without it (any
 * before 0.8.5, any format) loads with no lyrics; firmware before 0.8.5 stops reading at the block (it reads the
 * blocks it knows, in order, and this one comes last), so the rest of such a project loads there as before.
 *
 * Built on the Mac too (tests/project_test.c, -DPROJ_HOST): the part above the #ifndef
 * PROJ_HOST needs core.h, params.c (TP) and engines.c. */
#define PROJ_MAGIC 0x46554E43u                 /* "FUNC" (JIANT 0.6): six tracks, the steps packed (see proj_pack) */
#define PROJ_MAGIC_VB 0x46554E42u                 /* "FUNB": FUNA, 96 bytes longer (JIANT: DIST TYPE TONE, the modulation
                                                * sequence: 120 parameters; the buses' new globals) */
#define PROJ_MAGIC_VA 0x46554E41u              /* "FUNA": FUN9 + the DRUM-X kit (JIANT 0.1) */
#define PROJ_MAGIC_V9 0x46554E39u              /* "FUN9": FUN8, 64 bytes longer (the DRUM lane levels, 99 parameters) */
#define PROJ_MAGIC_V8 0x46554E38u              /* "FUN8": FUN7 + the tracks' FM6 patches */
#define PROJ_MAGIC_V7 0x46554E37u              /* "FUN7": serialized (byte params, packed steps), chain, motion */
#define PROJ_MAGIC_V6 0x46554E36u              /* FUN6: 69 parameters, drum grid, chain */
#define PROJ_MAGIC_V5 0x46554E35u              /* "FUN5": the grid, without the chain; read only */
#define PROJ_MAGIC_V4 0x46554E34u              /* "FUN4": four tracks, PROJ_NP_V4 parameters, 8-byte steps; read only */
#define PROJ_MAGIC_V3 0x46554E33u              /* "FUN3": four tracks, PROJ_NP_V3 parameters; read only */
#define PROJ_MAGIC_V2 0x46554E32u              /* "FUN2": four tracks, PROJ_NP_V2 parameters; read only */
#define PROJ_MAGIC_V1 0x46554E31u              /* "FUN1": one instrument; loads into track 1 */
#define PROJ_NP_V2 53u                         /* P_COUNT of formats 1 and 2 (P_E0 was 45) */
#define PROJ_NG_V2 27u                         /* G_COUNT of formats 1 and 2 */
#define PROJ_NP_V3 57u                         /* P_COUNT of format 3 (P_E0 was 49) */
#define PROJ_NP_V4 69u                         /* P_COUNT of format 4 (P_E0 61) */
#define PROJ_LT 4u                             /* the tracks of every format before FUNC */
#define PROJ_PHYS 2u                           /* project_t.phys: PHYS without DUST and DRUM (see the top) */
#define PROJ_NAME_LEN 12u                      /* the name: FUN7 bytes PROJ_NAME_OFF.. (the reserved tail's end) */
typedef struct {                               /* one track */
    int16_t p[P_COUNT];
    uint8_t engine, preset;
    step_t step[NSTEP];
} proj_trk_t;
typedef struct {
    uint32_t magic, size;
    int16_t g[G_COUNT];
    uint8_t sel;                               /* the selected track */
    uint8_t parts;                             /* NPART; 0: track 4 is the old GM drum part (see the top) */
    uint8_t phys;                              /* PROJ_PHYS: PHYS MODEL values as today; 1: MODEL 4 was DRUM;
                                                * 0 (a reserved byte before 1.0): MODEL 2 was DUST */
    uint8_t rsv;
    proj_trk_t t[NTRK];
    chain_config_t chain;
    motion_store_t motion;
    uint8_t fm6[NTRK][FM6_PACKED];             /* each track's FM6 patch, packed (eng_fm6.c) */
    dx_lane_t dx[8];                           /* the DRUM-X kit (drumx_voice.c) */
    dx_lane_t dx12[4];                         /* 9B2: B2/S2/O2/T2 independent patches */
    uint16_t lab_mask[NPART];                   /* Stage 20B: DRUM-LAB's edited pads only */
    uint8_t lab_patch[NPART][12][10];           /* pitch..metal, kind derived from MIDI note */
    uint8_t lab_kind[NPART][12];                /* Stage 24B: optional per-pad sound type */
    uint8_t lab_type_present[NPART];
    uint8_t lab_note_on[NPART];                  /* Stage 22A: custom MIDI assignments enabled */
    uint8_t lab_note[NPART][12];                /* independent note number for each pad */
    uint8_t dx_note_on[NPART];                   /* Stage 22: optional DRUM-X MIDI map */
    uint8_t dx_note[NPART][12];
    int8_t eq_gain[3];                           /* optional global EQ project block */
    uint8_t eq_on, eq_present;
    uint8_t rx_on;                               /* JLD: RX channels included in this project */
    uint8_t rx[6];                              /* one-based channels, 1..16 */
    int8_t transpose[NTRK];                     /* melodic MIDI transpose, -36..36 */
    int8_t fine[NTRK];                          /* per-track melodic fine cents, -50..50 */
    uint8_t drum_timing[NTRK];                  /* per-track onset ms, 0..50 */
    uint8_t zone_on;                            /* keyboard-zones optional 'Z''N' project block */
    uint8_t zone[NTRK][Z_FIELDS];              /* MIN, MAX, V.MIN, V.MAX per track */
    uint8_t cm_count;                           /* optional REC CC macros, zero in older projects */
    uint8_t cm_rows[CM_N][CM_ROW_SIZE];         /* 32 independent seven-byte assignments */
    int8_t pad_pan[NPART][12];                   /* Stage 22B: optional per-track drum pan */
    int8_t pad_pitch[NPART][12];                 /* Stage 22B: extra semitones, -24..+24 */
    uint8_t pad_timing[NPART][12];              /* per-pad extra onset ms, 0..50 */
    uint8_t perf_curve[NPART][12], perf_sound[NPART][12];
    uint8_t perf_choke[NPART][12], perf_retrigger[NPART][12];
    uint8_t lab_global[NPART][8];              /* Stage 25E: 100 = neutral, absent in older projects */
    uint8_t dx_snd12[4], dx_lay12[4];          /* their independent sends, layers and feedback */
    uint16_t dx_mute;                          /* its mutes (eng_drum.c: the groups DXG_* in the first reserved byte, the
                                                * sounds' DXM_LANE in the second) */
    uint8_t dx_mot[4];                         /* (0.5.1) the kit's X-MOD (eng_drum.c), in its reserved bytes 3..6 */
    uint8_t dx_tone;                           /* (0.6.36) the kit's TONE (drumx_voice.c: BP, FEEDBK), its byte 7 */
    uint8_t dx_hands;                          /* (0.7.9) the kit's HANDS (drumx_voice.c), byte 0's high nibble (0 before) */
    uint8_t dx_snd[8];                         /* (0.6.48) its sounds' SENDs (eng_drum.c): FUNC's 'D' 'S' block, 0 before */
    uint8_t dx_lay[8];                         /* (0.6.49) its sounds' LAYER, FEEDBK (drumx_voice.c): 'D' 'L', 0 before */
    uint8_t fugue[NTRK][3][2];                 /* (0.6.52) SEQ > FUGUE's heads (fugue.c): RATE | DIR << 4, INTERVAL (int8);
                                                * FUNC's 'F' 'G' block, none before */
    uint8_t pfx_lane[32], pfx_ltgt;            /* the punch-in lane (pfx.c), in FUN9's spare bytes (PROJ_PFX_OFF) */
    uint8_t macro[4];                          /* the macros M1..M4 (mod.c macro_v), 0..127: after the lane's tracks */
    char lyr[NTRK][LYR_LEN];                   /* (0.8.5) VOICE's lyrics (sing.c lyr_txt): FUNC's 'L' 'Y' blocks, "" before */
    char name[PROJ_NAME_LEN];                  /* the project's name: upper-case ASCII 32..126, 0-padded; "" = none */
    uint8_t fixed_vel[NTRK];                   /* MPR settings v2: 0=OFF */
    uint32_t sum;
} project_t;
/* Historical FUN5/6 types are frozen, independent of today's P_COUNT/step_t. */
typedef struct { uint8_t note[4], n, time, flags, vel, hit, acc; } step10_t;
typedef struct { int16_t p[69]; uint8_t engine, preset; step10_t step[NSTEP]; uint8_t lane[NLANE][5]; } proj_trk_v5_t;
typedef struct {                               /* format 5, before the song chain */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    uint8_t sel, parts, phys, rsv;
    proj_trk_v5_t t[PROJ_LT];
    uint32_t sum;
} project_v5_t;
typedef struct { uint32_t magic, size; int16_t g[PROJ_NG_V2]; uint8_t sel, parts, phys, rsv;
    proj_trk_v5_t t[PROJ_LT]; chain_config_t chain; uint32_t sum; } project_v6_t;
_Static_assert(sizeof(project_v5_t) == 3352u && sizeof(project_v6_t) == 3388u, "frozen formats 5 / 6 sizes");
/* Serialized FUN7 keeps the retained cache's exact extent. Params are biased
 * bytes, steps pack n/time/flags. Reserved tail is zero and covered by hash.
 * The tail's last 12 bytes (PROJ_NAME_OFF, just before the hash) are the project's name since 1.0:
 * ASCII 32..126 (upper case), 0-padded, all 0 = no name ("PROJECT A"). Firmware before wrote them 0 and
 * never reads them, so every FUN7 file stays valid both ways; FUN6..FUN1 imports get no name.
 * FUN8: the same, 3584 bytes, the four packed FM6 patches at PROJ_FM6_OFF (before the name); 16 bytes of the
 * reserved tail were left for parameters added later. FUN9: the same, 3648 bytes (see the top). */
#define PROJ_STORE_SIZE 3840u                  /* FUNB (a flash object's whole payload) */
#define PROJ_STORE_VA 3744u                    /* FUNA */
#define PROJ_STORE_V9 3648u                    /* FUN9 */
#define PROJ_STORE_V8 3584u                    /* FUN8 */
#define PROJ_STORE_V7 3388u                    /* FUN7 */
#define PROJ_NAME_OFF (PROJ_STORE_SIZE - 4u - PROJ_NAME_LEN)
#define PROJ_FM6_OFF (PROJ_NAME_OFF - PROJ_LT * FM6_PACKED)   /* (FUNB's layout: the tail kept by FUNC) */
#define PROJ_DX_SIZE 96u                       /* the kit, 88 bytes, and 8 reserved */
#define PROJ_DX_OFF (PROJ_FM6_OFF - PROJ_DX_SIZE)
#define PROJ_PFX_OFF (PROJ_DX_OFF - 48u)        /* the punch-in lane (32) and its tracks (1): FUN9's 48 spare bytes, 0 in
                                                 * every FUN9 / FUNA written before it (proj_pack clears the store) */
typedef union { uint32_t align; uint8_t raw[PROJ_STORE_SIZE]; } project_store_t;
_Static_assert(G_NSTORE == 27u && G_NSTORE == PROJ_NG_V2, "FUN7 globals retain original IDs");
_Static_assert(sizeof(project_store_t) == 3840u && PROJ_STORE_V7 == sizeof(project_v6_t), "FUNB / FUN7 sizes");
_Static_assert(sizeof(dx_lane_t[8]) == 88u && PROJ_DX_OFF == 3216u, "the kit's place: FUNA's, 96 bytes on");
/* Experimental MPR1 clean-break project format: six preset references
 * plus project-owned controls. New flash banks remain WRITE LOCKED unless
 * explicit firmware flags permit them. Existing FUN* behavior is unchanged
 * in every normal build. */
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS && !defined(PROJ_HOST)
#include "project_refs.c"
#include "project_ref_settings.c"
#define MASHINA_MPRS_IN_POOL 1
#include "project_refs_store.c"
#undef MASHINA_MPRS_IN_POOL
#include "project_refs_hw.c"
#endif
#define PROJ_GX_OFF (PROJ_PFX_OFF + 37u)        /* (FUNB) after the lane, its tracks and the macros: 1, then the globals */
#define G_GX_END G_SLMODE                       /* (0.6.3: the SLICER's globals after them, in their own block) */
_Static_assert(37u + 1u + (G_GX_END - G_NSTORE) <= 48u, "the new globals in the punch-in block's spare bytes");
_Static_assert(G_GX_END - G_NSTORE == 10u, "marker 3 holds ten new globals");
_Static_assert(68u + PROJ_LT * (P_E0 + 8u + 2u + NSTEP * 9u) + sizeof(chain_config_t) + sizeof(motion_store_t) <= PROJ_PFX_OFF,
               "the punch-in lane after the serialized part");
typedef struct {                               /* a track of format 4, read only */
    int16_t p[PROJ_NP_V4];
    uint8_t engine, preset;
    step8_t step[NSTEP];
} proj_trk_v4_t;
typedef struct {                               /* format 4 (1.0 development builds), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    uint8_t sel, parts, phys, rsv;
    proj_trk_v4_t t[PROJ_LT];
    uint32_t sum;
} project_v4_t;
typedef struct {                               /* a track of format 3, read only */
    int16_t p[PROJ_NP_V3];
    uint8_t engine, preset;
    step8_t step[NSTEP];
} proj_trk_v3_t;
typedef struct {                               /* format 3 (0.9 .. 1.0), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    uint8_t sel, parts, rsv[2];
    proj_trk_v3_t t[PROJ_LT];
    uint32_t sum;
} project_v3_t;
#define PROJ_DEF_SOUND 0xFFu                   /* preset byte: the track's power-on sound, no steps (format 1) */
#define PROJ_DEF_KEEP 0xFEu                    /* .. DRUM's kit (once SAMPLE PERC), steps and the rest kept (old drums) */
typedef struct {                               /* a track of formats 1 and 2, read only */
    int16_t p[PROJ_NP_V2];
    uint8_t engine, preset;
    step8_t step[NSTEP];
} proj_trk_v2_t;
typedef struct {                               /* format 2 (until 0.9), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    uint8_t sel, rsv[3];
    proj_trk_v2_t t[PROJ_LT];
    uint32_t sum;
} project_v2_t;
typedef struct {                               /* format 1 (until 0.5 beta), read only */
    uint32_t magic, size;
    int16_t g[PROJ_NG_V2];
    proj_trk_v2_t t;
    uint32_t sum;
} project_v1_t;
_Static_assert(sizeof(project_v2_t) == 2552u && sizeof(project_v1_t) == 688u && sizeof(project_v3_t) == 2584u &&
               sizeof(project_v4_t) == 2680u, "formats 1 / 2 / 3 / 4 as they were stored");
project_store_t proj_slot[4] __attribute__((section(".noinit")));

static uint32_t proj_hash(const void *p, uint32_t n)   /* FNV-1a over n bytes */
{
    const uint8_t *b = (const uint8_t *)p;
    uint32_t i, s = 0x811C9DC5u;
    for (i = 0; i < n; i++)
        s = (s ^ b[i]) * 16777619u;
    return s;
}
static uint32_t proj_sum(const project_t *p) { return proj_hash(p, sizeof *p - 4u); }
static int proj_ok(const project_t *q) { return q->magic == PROJ_MAGIC && q->size == sizeof *q &&
    q->sum == proj_sum(q) && chain_valid(&q->chain) && motion_valid(&q->motion); }

/* G_RTYPE (id 24) was G_DRCH, the GM drum part's MIDI channel (0..16, 10 by default) until 1.0: a project of a
 * format before FUN7 may hold any channel there. FUN7 came after it was inert (always 0), so only those imports
 * set it: ROOM, the only reverb they knew */
static void proj_rtype_room(int16_t *g) { g[G_RTYPE] = 0; }

/* the globals of formats 1 and 2 (G_* unchanged since; any added later: their defaults) */
static void proj_g_from_v2(int16_t *g, const int16_t *g2)
{
    uint32_t i;
    for (i = 0; i < G_COUNT; i++)
        g[i] = i < PROJ_NG_V2 ? g2[i] : GP[i].def;
    proj_rtype_room(g);
}

/* np stored parameters, engine, preset and steps of an older track -> today's, mapped by count (see the top);
 * the steps without hits */
static void proj_trk_from(proj_trk_t *d, const int16_t *p, uint32_t np, uint8_t engine, uint8_t preset, const step8_t *step)
{
    int16_t def[P_E0];
    uint32_t k;
    for (k = 0; k < P_E0; k++)
        def[k] = TP[k].def;
    params_by_count(d->p, p, np, def);
    d->engine = engine;                         /* (indices 0..7 of formats 1 and 2 as they were) */
    d->preset = preset;
    for (k = 0; k < NSTEP; k++) {
        step_t *s = &d->step[k];
        memcpy(s->note, step[k].note, 4);
        s->n = step[k].n;
        s->time = step[k].time;
        s->flags = step[k].flags & 3u;          /* accent, slide: x1 (no RATCH then) */
        s->vel = step[k].vel;
        s->hit = s->acc = 0;
        s->lm[0] = s->lm[1] = s->lm[2] = 0;
    }
}

/* the DRUM tracks of a project of before the grid: their lanes' notes as hits (see the top) */
static void proj_grid(project_t *q)
{
    uint32_t k, i;
    for (k = 0; k < NTRK; k++)
        if (q->t[k].engine == ENGI_DRUM)
            for (i = 0; i < NSTEP; i++)
                step_to_grid(&q->t[k].step[i]);
    q->sum = proj_sum(q);
}
static void proj_trk_from_v2(proj_trk_t *d, const proj_trk_v2_t *s)
{
    proj_trk_from(d, s->p, PROJ_NP_V2, s->engine, s->preset, s->step);
}
/* (JIANT 0.6) the tracks from `from` on of a project read from a format of PROJ_LT tracks: their power-on sounds
 * (PROJ_DEF_SOUND: project_restore_runtime gives TRK_OLD's: 0.9.8's power-on, whatever today's is), no steps */
static void proj_new_tracks(project_t *q, uint32_t from)
{
    uint32_t i, k;
    for (i = from; i < NTRK; i++) {
        for (k = 0; k < P_COUNT; k++)
            q->t[i].p[k] = param_desc_of(trk_old_engine(i), k)->def;
        q->t[i].engine = (uint8_t)trk_old_engine(i);
        q->t[i].preset = PROJ_DEF_SOUND;
        for (k = 0; k < NSTEP; k++) {
            memset(&q->t[i].step[k], 0, sizeof q->t[i].step[k]);
            q->t[i].step[k].time = ST_REST;
        }
    }
}

/* a project written with the GM drum part as track 4 (parts 0) -> track 4 a part (see the top);
 * project_load gives it DRUM's kit (PROJ_DEF_KEEP; the SAMPLE PERC sound until 1.0.2). Idempotent */
static void proj_drums_to_part(project_t *q)
{
    proj_trk_t *d = &q->t[PROJ_LT - 1u];
    if (q->parts >= PROJ_LT)                    /* (4: a FUN7 .. FUNB, NPART: today's) */
        return;
    d->engine = ENGI_DRUM;                      /* DRUM's first kit: independent of today's power-on drum sound */
    d->preset = PROJ_DEF_KEEP;
    d->p[P_LEVEL] = (int16_t)clamp(q->g[G_DRLVL], 0, 127);   /* the drum part's level and reverb send */
    d->p[P_REV] = (int16_t)clamp(q->g[G_DRREV], 0, 127);
    q->g[G_DRLVL] = q->g[G_DRREV] = 0;          /* (their ids are PUNCH and DUCK now: off) */
    q->parts = NPART;
    q->sum = proj_sum(q);
}

/* PHYS tracks of a project written before PROJ_PHYS (see the top) -> today's: DUST as MODAL bowed, MODEL
 * DRUM as the DRUM engine (its E values moved, the preset its first). Idempotent */
static void proj_phys(project_t *q)
{
    uint32_t k;
    if (q->phys >= PROJ_PHYS)
        return;
    for (k = 0; k < NTRK; k++) {
        proj_trk_t *d = &q->t[k];
        if (d->engine != ENGI_PHYS)
            continue;
        if (drum_from_phys(d->engine, &d->p[P_E0])) {
            d->engine = ENGI_DRUM;
            d->preset = 0;
        }
    }
    q->phys = PROJ_PHYS;
    q->sum = proj_sum(q);
}

/* tracks of a retired engine (PHYS 9 in TONIC; SAMPLE 4, GRAIN 8, SLICE 13 in JIANT: core.h eng_gone) -> ANALOG with its first preset's EDIT values
 * and envelope; the mix, the sends, the matrix and the steps stay. Their motion events on the EDIT values go (PHYS's
 * meanings do not carry over). After proj_phys and proj_perc (a PHYS DRUM of before 1.0, a SAMPLE PERC are DRUM by
 * then). Idempotent */
static void proj_phys_gone(project_t *q)
{
    const preset_t *pr = &ENGINES[ENGI_PHYS_TO]->presets[0];
    uint32_t k, i, n, hit = 0;
    for (k = 0; k < NTRK; k++) {
        proj_trk_t *d = &q->t[k];
        if (!eng_gone(d->engine))
            continue;
        if (analog_from_trio(d->engine, &d->p[P_E0])) { /* (JIANT 0.4) TRIO: ANALOG's nearest, its envelope kept */
            d->engine = ENGI_PHYS_TO;
            if (d->preset < PROJ_DEF_KEEP)
                d->preset = 0;
            hit |= 1u << k;
            continue;
        }
        d->engine = ENGI_PHYS_TO;
        for (i = 0; i < 8u; i++)
            d->p[P_E0 + i] = (int16_t)pr->e[i];
        d->p[P_ATK] = pr->env[0];
        d->p[P_DEC] = pr->env[1];
        d->p[P_SUS] = pr->env[2];
        d->p[P_REL] = pr->env[3];
        if (d->preset < PROJ_DEF_KEEP)
            d->preset = 0;
        hit |= 1u << k;
    }
    if (!hit)
        return;
    for (i = n = 0; i < q->motion.count && i < MOTION_MAX; i++) {
        const motion_event_t *e = &q->motion.event[i];
        if (((hit >> MOTION_TRK(e)) & 1u) && MOTION_ID(e) >= P_E0)
            continue;
        q->motion.event[n++] = *e;
    }
    for (i = n; i < q->motion.count && i < MOTION_MAX; i++)
        memset(&q->motion.event[i], 0, sizeof q->motion.event[i]);
    q->motion.count = (uint8_t)n;
    q->sum = proj_sum(q);
}

/* SAMPLE tracks of the retired PERC set (SET 4) -> DRUM with its default kit (see the top; core.h drum_from_perc,
 * whatever format the project is: on every load, the stored record keeps what it holds until it is saved again).
 * Their motion events on the EDIT values go. Idempotent */
static void proj_perc(project_t *q)
{
    uint32_t k, i, n, hit = 0;
    for (k = 0; k < NTRK; k++) {
        proj_trk_t *d = &q->t[k];
        if (!drum_from_perc(d->engine, &d->p[P_E0]))
            continue;
        d->engine = ENGI_DRUM;
        if (d->preset < PROJ_DEF_KEEP)
            d->preset = 0;
        hit |= 1u << k;
    }
    if (!hit)
        return;
    for (i = n = 0; i < q->motion.count && i < MOTION_MAX; i++) {
        const motion_event_t *e = &q->motion.event[i];
        if (((hit >> MOTION_TRK(e)) & 1u) && MOTION_ID(e) >= P_E0)
            continue;
        q->motion.event[n++] = *e;
    }
    for (i = n; i < q->motion.count && i < MOTION_MAX; i++)
        memset(&q->motion.event[i], 0, sizeof q->motion.event[i]);
    q->motion.count = (uint8_t)n;
    q->sum = proj_sum(q);
}

/* a format 4 project (n bytes in *v4) -> slot q as format 6 */
static int proj_from_v4(project_t *q, const project_v4_t *v4, int n)
{
    uint32_t i;
    if (n != (int)sizeof *v4 || v4->magic != PROJ_MAGIC_V4 || v4->size != sizeof *v4 ||
        v4->sum != proj_hash(v4, sizeof *v4 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    proj_g_from_v2(q->g, v4->g);
    proj_rtype_room(q->g);
    q->sel = v4->sel;
    q->parts = v4->parts;
    q->phys = v4->phys;
    for (i = 0; i < PROJ_LT; i++)
        proj_trk_from(&q->t[i], v4->t[i].p, PROJ_NP_V4, v4->t[i].engine, v4->t[i].preset, v4->t[i].step);
    proj_new_tracks(q, PROJ_LT);
    q->sum = proj_sum(q);
    proj_drums_to_part(q);
    return 1;
}

/* a format 3 project (n bytes in *v3) -> slot q as format 6 */
static int proj_from_v3(project_t *q, const project_v3_t *v3, int n)
{
    uint32_t i;
    if (n != (int)sizeof *v3 || v3->magic != PROJ_MAGIC_V3 || v3->size != sizeof *v3 ||
        v3->sum != proj_hash(v3, sizeof *v3 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    proj_g_from_v2(q->g, v3->g);
    proj_rtype_room(q->g);
    q->sel = v3->sel;
    q->parts = v3->parts;
    for (i = 0; i < PROJ_LT; i++)
        proj_trk_from(&q->t[i], v3->t[i].p, PROJ_NP_V3, v3->t[i].engine, v3->t[i].preset, v3->t[i].step);
    proj_new_tracks(q, PROJ_LT);
    q->sum = proj_sum(q);
    proj_drums_to_part(q);                     /* (a format 3 of firmware before 1.0: parts 0) */
    return 1;
}

/* a format 2 project (n bytes in *v2) -> slot q as format 6 */
static int proj_from_v2(project_t *q, const project_v2_t *v2, int n)
{
    uint32_t i;
    if (n != (int)sizeof *v2 || v2->magic != PROJ_MAGIC_V2 || v2->size != sizeof *v2 ||
        v2->sum != proj_hash(v2, sizeof *v2 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    proj_g_from_v2(q->g, v2->g);
    q->sel = v2->sel;
    for (i = 0; i < PROJ_LT; i++)
        proj_trk_from_v2(&q->t[i], &v2->t[i]);
    proj_new_tracks(q, PROJ_LT);
    proj_drums_to_part(q);                     /* (format 2 had the drum track: parts 0) */
    return 1;
}

/* a format 1 project (n bytes in *v1) -> slot q as format 6: the instrument becomes track 1,
 * tracks 2..4 start empty (their sounds as at power-on) */
static int proj_from_v1(project_t *q, const project_v1_t *v1, int n)
{
    uint32_t i;
    if (n != (int)sizeof *v1 || v1->magic != PROJ_MAGIC_V1 || v1->size != sizeof *v1 ||
        v1->sum != proj_hash(v1, sizeof *v1 - 4u))
        return 0;
    memset(q, 0, sizeof *q);
    q->magic = PROJ_MAGIC;
    q->size = sizeof *q;
    proj_g_from_v2(q->g, v1->g);
    q->parts = NPART;                          /* (format 1 had no track 4) */
    proj_trk_from_v2(&q->t[0], &v1->t);
    (void)i;
    proj_new_tracks(q, 1u);                    /* the other tracks: their defaults, no steps */
    q->sum = proj_sum(q);
    return 1;
}

/* n bytes of a stored project (any format) -> slot q as format 6; 0 = not a project */
static int proj_unpack(project_t *q, const uint8_t *b, uint32_t size);
/* the init patch on every track (a project of a format before FUN8), the factory DRUM-X kit (before FUNA) */
static void proj_dx12_clone(project_t *q)
{
    static const uint8_t source[4] = {DV_KICK, DV_SNARE, DV_HATO, DV_TOM};
    uint32_t i;
    for (i = 0; i < 4u; i++) {
        q->dx12[i] = q->dx[source[i]];
        q->dx_snd12[i] = q->dx_snd[source[i]];
        q->dx_lay12[i] = q->dx_lay[source[i]];
    }
}
static int proj_dx12_changed(const project_t *q)
{
    static const uint8_t source[4] = {DV_KICK, DV_SNARE, DV_HATO, DV_TOM};
    uint32_t i;
    for (i = 0; i < 4u; i++)
        if (memcmp(&q->dx12[i], &q->dx[source[i]], sizeof q->dx12[i]) ||
            q->dx_snd12[i] != q->dx_snd[source[i]] || q->dx_lay12[i] != q->dx_lay[source[i]]) return 1;
    return 0;
}
static void proj_fm6_init(project_t *q)
{
    uint32_t t;
    for (t = 0; t < NTRK; t++)
        memcpy(q->fm6[t], FM6_INIT, FM6_PACKED);
    memcpy(q->dx, DX_KIT_DEF, sizeof q->dx);
    q->dx_mute = 0;
    memset(q->dx_mot, 0, sizeof q->dx_mot);
    q->dx_tone = 0;
    q->dx_hands = 0;
    memset(q->dx_snd, 0, sizeof q->dx_snd);
    memcpy(q->dx_lay, DX_LAY_DEF, sizeof q->dx_lay);   /* (0.6.49: a new project: the factory kit's) */
    proj_dx12_clone(q);
    memset(q->fugue, 0, sizeof q->fugue);              /* (0.6.52: no FUGUE) */
    q->sum = proj_sum(q);
}
static int proj_import_old(project_t *q, const void *b, int n);
static int proj_import_any(project_t *q, const void *b, int n);
static int proj_unpack_c(project_t *q, const uint8_t *b);
/* every track's engine one this firmware has (reserved ID 1 is rejected): a project of another number
 * is not one (it never was: no engine number past the last was ever stored) */
static int proj_engines_ok(const project_t *q)
{
    uint32_t t;
    for (t = 0; t < NTRK; t++)
        if (q->t[t].engine >= NENGINES || q->t[t].engine == ENGI_RESERVED_1
#if MASHINA_SYNTH_ONLY
            || eng_gone(q->t[t].engine)
#endif
            )
            return 0;
    return 1;
}
/* n bytes of a stored project (any format) -> q as today's, SAMPLE PERC tracks converted; 0 = not a
 * project */
/* (JIANT 0.6.3) a project of before the SLICER's bus (no block of it): the first track's SLICER that was on is the bus's
 * (its mode, pattern, rate, depth), the tracks whose SLICER was on go in, the effects' returns not (the old one cut the
 * dry sound before the sends); none on: the bus at its defaults (OFF, everything in) */
static uint8_t proj_sl_found;                           /* proj_unpack_c read the SLICER's block */
/* (JIANT 0.6.9) the old SLICER's slots are AUTO PAN's now (core.h): read by the migration, then AUTO PAN off */
static void proj_ap_clear(project_t *q)
{
    uint32_t i;
    for (i = 0; i < NTRK; i++) {
        q->t[i].p[P_APDEP] = TP[P_APDEP].def;
        q->t[i].p[P_APRATE] = TP[P_APRATE].def;
        q->t[i].p[P_APWAVE] = TP[P_APWAVE].def;
        q->t[i].p[P_APSYNC] = TP[P_APSYNC].def;
    }
}
static void proj_sl_migrate(project_t *q)
{
    uint32_t i, first = NTRK;
    for (i = 0; i < G_SL_N; i++)
        q->g[G_SLMODE + i] = GP[G_SLMODE + i].def;
    for (i = 0; i < NTRK; i++)
        if (q->t[i].p[P_SLCR] > 0 && q->t[i].p[P_SLCR] <= 2 && first == NTRK)
            first = i;
    if (first == NTRK) {
        proj_ap_clear(q);
        return;
    }
    q->g[G_SLMODE] = q->t[first].p[P_SLCR];
    q->g[G_SLPAT] = (int16_t)clamp(q->t[first].p[P_SLPAT], 1, 16);
    q->g[G_SLRATE] = (int16_t)clamp(q->t[first].p[P_SLRATE], 0, 5);
    q->g[G_SLDEP] = (int16_t)clamp(q->t[first].p[P_SLDEPTH], 0, 127);
    for (i = 0; i < NTRK; i++)
        q->g[G_SLT1 + i] = (int16_t)(q->t[i].p[P_SLCR] > 0 && q->t[i].p[P_SLCR] <= 2);
    q->g[G_SLFX] = 0;
    proj_ap_clear(q);
}
static int proj_import(project_t *q, const void *b, int n)
{
    proj_sl_found = 0;
    if (!proj_import_any(q, b, n) || !proj_engines_ok(q))
        return 0;
    if (!q->zone_on) {
        for (uint32_t zi = 0; zi < NTRK; zi++) {
            q->zone[zi][Z_NOTE_MIN] = 0u;
            q->zone[zi][Z_NOTE_MAX] = 127u;
            q->zone[zi][Z_VEL_MIN] = 1u;
            q->zone[zi][Z_VEL_MAX] = 127u;
        }
    }
#if !MASHINA_SYNTH_ONLY
    if (!proj_sl_found) {
        proj_sl_migrate(q);
        q->sum = proj_sum(q);
    }

    proj_perc(q);                                       /* (SAMPLE PERC: DRUM, before the retired engines) */
    proj_phys_gone(q);
    /* Normalize new optional TYPE defaults after *every* legacy importer,
     * not only the modern FUNC parser. Otherwise an old FUN7/FUN6 image
     * changes project_t bytes when it is saved and loaded a second time. */
    for (uint32_t t = 0; t < NPART; t++)
        if (!q->lab_type_present[t])
            for (uint32_t lane = 0; lane < 12u; lane++)
                q->lab_kind[t][lane] = drumlab_default_kind(lane);
    if (((const uint32_t *)b)[0] != PROJ_MAGIC)
        for (uint32_t t = 0; t < NPART; t++)
            for (uint32_t field = 0; field < 8u; field++)
                q->lab_global[t][field] = 100u;
#endif
    q->sum = proj_sum(q);
    return 1;
}
static int proj_import_any(project_t *q, const void *b, int n)
{
#if MASHINA_SYNTH_ONLY
    if (n == PROJ_STORE_SIZE && ((const uint32_t *)b)[0] == PROJ_MAGIC)
        return ((const uint8_t *)b)[66] == P_COUNT && ((const uint8_t *)b)[67] == NTRK && proj_unpack_c(q,b);
    if (n == (int)sizeof *q && proj_ok((const project_t *)b)) {
        if ((const void *)q != b) memcpy(q,b,sizeof *q);
        return 1;
    }
    return 0;
#else
    if (n == PROJ_STORE_SIZE && ((const uint32_t *)b)[0] == PROJ_MAGIC)
        return proj_unpack_c(q, b);                     /* (JIANT 0.6: six tracks, packed) */
    if (n == PROJ_STORE_SIZE && ((const uint32_t *)b)[0] == PROJ_MAGIC_VB)
        return proj_unpack(q, b, PROJ_STORE_SIZE);
    if (n == PROJ_STORE_SIZE && ((const uint32_t *)b)[1] >= 8u && ((const uint32_t *)b)[1] < PROJ_STORE_SIZE)
        n = (int)((const uint32_t *)b)[1];      /* a retained slot holding an older, shorter record: its own size
                                                 * (every format checks its magic and hash) */
    if (n == (int)PROJ_STORE_VA && ((const uint32_t *)b)[0] == PROJ_MAGIC_VA)
        return proj_unpack(q, b, PROJ_STORE_VA);      /* (JIANT 0.1: 99 parameters, no new globals) */
    if (n == (int)PROJ_STORE_V9 && ((const uint32_t *)b)[0] == PROJ_MAGIC_V9)
        return proj_unpack(q, b, PROJ_STORE_V9);
    if (n == (int)PROJ_STORE_V8 && ((const uint32_t *)b)[0] == PROJ_MAGIC_V8)
        return proj_unpack(q, b, PROJ_STORE_V8);
    if (n == (int)PROJ_STORE_V7 && ((const uint32_t *)b)[0] == PROJ_MAGIC_V7)
        return proj_unpack(q, b, PROJ_STORE_V7);
    if (n == (int)sizeof *q && proj_ok((const project_t *)b)) {
        memcpy(q, b, sizeof *q);
        proj_sl_found = 1;                              /* (today's own: its SLICER globals) */
        proj_drums_to_part(q);
        proj_phys(q);
        return 1;
    }
    if (!proj_import_old(q, b, n))
        return 0;
    proj_fm6_init(q);
    {
        uint32_t t;
        for (t = 0; t < NTRK; t++)                      /* (JIANT 0.4) LOFI's, ANALOG's E values as today's */
            sound_v04(q->t[t].engine, &q->t[t].p[P_E0]);
        q->sum = proj_sum(q);
    }
    return 1;
#endif
}
static int proj_import_old(project_t *q, const void *b, int n)
{
    if (n == (int)sizeof(project_v5_t) || n == (int)sizeof(project_v6_t)) {
        const project_v5_t *v = b;
        const project_v6_t *v6 = b;
        uint32_t bytes = n, i, k;
        if (((bytes == sizeof *v && v->magic == PROJ_MAGIC_V5) ||
             (bytes == sizeof *v6 && v->magic == PROJ_MAGIC_V6 && chain_valid(&v6->chain))) &&
            v->size == bytes && ((const uint32_t *)b)[bytes / 4u - 1u] == proj_hash(b, bytes - 4u)) {
            memset(q, 0, sizeof *q);
            q->magic = PROJ_MAGIC; q->size = sizeof *q;
            proj_g_from_v2(q->g, v->g);
            proj_rtype_room(q->g);
            q->sel = v->sel; q->parts = v->parts; q->phys = v->phys;
            for (i = 0; i < PROJ_LT; i++) {
                int16_t def[P_COUNT];
                if (v->t[i].engine >= NENGINES) return 0;
                for (k = 0; k < P_COUNT; k++) def[k] = param_desc_of(v->t[i].engine, k)->def;
                params_by_count(q->t[i].p, v->t[i].p, 69u, def);
                q->t[i].engine = v->t[i].engine; q->t[i].preset = v->t[i].preset;
                for (k = 0; k < NSTEP; k++) {
                    memcpy(&q->t[i].step[k], &v->t[i].step[k], sizeof(step10_t));
                    q->t[i].step[k].flags &= 3u;       /* (x1: no RATCH then) */
                }
            }
            proj_new_tracks(q, PROJ_LT);
            if (bytes == sizeof *v6) q->chain = v6->chain; else chain_defaults(&q->chain);
            q->sum = proj_sum(q); proj_drums_to_part(q); proj_phys(q);
            return 1;
        }
    }
    if (proj_from_v4(q, (const project_v4_t *)b, n) || proj_from_v3(q, (const project_v3_t *)b, n) ||
        proj_from_v2(q, (const project_v2_t *)b, n) || proj_from_v1(q, (const project_v1_t *)b, n)) {
        proj_phys(q);                          /* (formats 1..3 had no PHYS track: only the byte) */
        proj_grid(q);                          /* (after it: a PHYS DRUM track is DRUM now) */
        return 1;
    }
    return 0;
}

/* 12 stored name bytes -> d (PROJ_NAME_LEN + 1): up to the first 0, upper case; a byte outside 32..126 makes it
 * no name (a damaged tail never refuses the project) */
static uint32_t proj_name_get(char *d, const uint8_t *s)   /* its length */
{
    uint32_t i;
    for (i = 0; i < PROJ_NAME_LEN && s[i]; i++) {
        if (s[i] < 32u || s[i] > 126u) { i = 0; break; }
        d[i] = (char)(s[i] >= 'a' && s[i] <= 'z' ? s[i] - 32u : s[i]);
    }
    d[i] = 0;
    return i;
}

/* A stable serialized schema: first header retains FUN6's fields; at byte66
 * np, format flags, then four byte-param tracks and nine-byte steps; FUN8: the patches at PROJ_FM6_OFF (FUNB:
 * proj_unpack reads them all; JIANT 0.6 writes FUNC, below). */
/* (JIANT 0.6) FUNC: six tracks in FUNB's 3840 bytes (a flash object's payload, a section slot), packed. Bytes 0..67
 * as FUNB's (b[66] the parameters stored, np; b[67] the tracks: 6); then each track: engine, preset; a byte, 1 when its
 * FM6 patch follows (128 bytes: an FM6 track's, or one not the init patch); a map of its parameters that are not the
 * engine's default ((np + 7) / 8 bytes) and those alone (biased bytes, +64); a 64-bit map of its steps that are not
 * empty (step_clear's) and those alone, each: n | time << 3 | flags << 5 | X << 7; with X a byte x (bit 0 hit and
 * accent follow, bit 1 the chance follows, bit 2 RATCH bit 1, bit 3 all four notes); its n notes (4 with x's bit 3);
 * velocity | RATCH bit 0 << 7; hit, accent; chance. Then the chain, the motion's 4 header bytes and its records, (0.6.3) 'S' 'L' and the SLICER's globals. The tail at fixed places
 * from the end: the punch-in lane, the macros and the new globals (PROJC_PFX_OFF), the DRUM-X kit (PROJC_DX_OFF), the
 * name, the hash. A project too full to fit: proj_pack 0 and proj_full set (SECTION FULL) */
#define PROJC_DX_OFF (PROJ_NAME_OFF - PROJ_DX_SIZE)
#define PROJC_PFX_OFF (PROJC_DX_OFF - 48u)
#define PROJC_GX_OFF (PROJC_PFX_OFF + 37u)
#define PROJC_PMAP ((P_COUNT + 7u) / 8u)
static uint8_t proj_full;                               /* the last proj_pack failed for room (not for a value) */
static int proj_step_empty(const step_t *s)
{
    return !s->n && s->time == ST_REST && !s->flags && !s->vel && !s->hit && !s->acc && !s->probability && !s->comp &&
           !s->comp2 && !s->cwhen && !s->ctime && !step_lm_any(s);
}
static uint32_t proj_step_x(const step_t *s, uint32_t *nn)   /* its x byte (0: none), *nn the notes stored */
{
    uint32_t r = step_ratchet(s) - 1u, j, all = 0;
    for (j = s->n; j < 4u; j++)
        all |= s->note[j];
    *nn = all ? 4u : s->n;
    return (s->hit || s->acc ? 1u : 0u) | (s->probability ? 2u : 0u) | (r & 2u ? 4u : 0u) | (all ? 8u : 0u) |
           (s->comp ? 16u : 0u) |                       /* (0.6.39) a component: two bytes, its type and arguments */
           (s->comp2 || s->cwhen || s->ctime ? 32u : 0u) |   /* (0.6.82) the second, WHEN, DIV / LEN: four more */
           (step_lm_any(s) ? 64u : 0u);                 /* (0.8.5) the lanes' modes: three more (firmware before refuses) */
}
static uint32_t proj_step_size(const step_t *s)
{
    uint32_t nn, x = proj_step_x(s, &nn);
    return 2u + nn + (x ? 1u + (x & 1u ? 2u : 0u) + (x & 2u ? 1u : 0u) + (x & 16u ? 2u : 0u) + (x & 32u ? 4u : 0u) +
                          (x & 64u ? 3u : 0u) : 0u);
}
static int proj_fm_kept(const project_t *q, uint32_t t)
{
    return q->t[t].engine == ENGI_FM6 || memcmp(q->fm6[t], FM6_INIT, FM6_PACKED) != 0;
}
static int16_t proj_pdef(uint32_t engine, uint32_t i) { return param_desc_of(engine, i)->def; }
/* the bytes q takes as FUNC up to the tail (PROJC_PFX_OFF: the room); more than the room: SECTION FULL */
static int proj_fg_used(const project_t *q)            /* (0.6.52) a FUGUE head on: its block is written */
{
    uint32_t t, h;
    for (t = 0; t < NTRK; t++)
        for (h = 0; h < 3u; h++)
            if (q->fugue[t][h][0] & 15u)
                return 1;
    return 0;
}
static uint32_t proj_lyr_len(const char *s)            /* (0.8.5) a lyric's stored length: up to its 0, ASCII only */
{
    uint32_t n = 0;
    while (n < LYR_LEN - 1u && s[n] >= 32 && s[n] <= 126)
        n++;
    return n;
}
/* (0.9.1) the DJ FILTER's records (core.h MOT_DJF) among m's: FUNC keeps them apart, in a block after the others ('M' 'G':
 * their count, then the records), so firmware before 0.9.1, which refuses a record it does not know, loads the project
 * without them */
static uint32_t proj_djf_events(const motion_store_t *m)
{
    uint32_t i, n = 0;
    for (i = 0; i < m->count && i < MOTION_MAX; i++)
        n += MOTION_ID(&m->event[i]) == MOT_DJF;
    return n;
}
/* (0.9.1) MICRO's fine part (core.h SF_MFINE: the 64ths above the sixteenth cwhen holds): FUNC's block 'M' 'F' after the
 * others, a byte of the tracks it holds (bit t), then each of them: 64 steps x 2 bits (step i at byte i / 4, bits 2 (i %
 * 4)); only when a step has one. Firmware before 0.9.1 stops at the block: it plays such a step at the sixteenth below
 * (up to 3/64 of a step sooner), everything else as here; a project without the block: every MICRO its sixteenths x 4 */
static uint32_t proj_mf_tracks(const project_t *q)
{
    uint32_t t, i, m = 0;
    for (t = 0; t < NTRK; t++)
        for (i = 0; i < NSTEP; i++)
            if (q->t[t].step[i].flags & SF_MFINE)
                m |= 1u << t;
    return m;
}
/* (0.9.18) FUNC's block 'S' 'X', the last: what a step holds that firmware before 0.9.18 does not read, kept out of the
 * main step record so that firmware loads the rest as it was (it stops reading at a block it does not know). Its head:
 * 'S' 'X', a byte of the tracks it holds (bit t); then each of them: a 64-bit map of its steps that have something
 * here, and those alone, two bytes each: x0 the ECHO components' bits 3-5 (RATCH's RISE and pitch step: core.h
 * CP_ECHO_X), the first's in bits 0-2, the second's in 3-5; x1 0 (kept for the step's condition). A store without
 * the block: none (every ECHO a FADE or a FLAT one, no pitch step) */
static uint32_t proj_sx0(const step_t *s)
{
    return (s->comp == CP_ECHO ? (s->carg & CP_ECHO_X) >> 3 : 0u) | (s->comp2 == CP_ECHO ? (s->carg2 & CP_ECHO_X) : 0u);
}
static uint32_t proj_sx_tracks(const project_t *q, uint32_t *steps)
{
    uint32_t t, i, m = 0, n = 0;
    for (t = 0; t < NTRK; t++)
        for (i = 0; i < NSTEP; i++)
            if (proj_sx0(&q->t[t].step[i])) {
                m |= 1u << t;
                n++;
            }
    if (steps) *steps = n;
    return m;
}
static uint32_t proj_bits(uint32_t m)
{
    uint32_t n = 0;
    for (; m; m >>= 1)
        n += m & 1u;
    return n;
}
static uint32_t proj_perf_mask(const project_t *q, uint32_t t)
{
    uint32_t lane, mask = 0;
    if (q->t[t].engine != ENGI_DRUM && q->t[t].engine != ENGI_DRUMLAB)
        return 0;
    for (lane = 0; lane < 12u; lane++)
        if (q->perf_curve[t][lane] || q->perf_sound[t][lane] ||
            q->perf_choke[t][lane] || q->perf_retrigger[t][lane])
            mask |= 1u << lane;
    return mask;
}
static uint32_t proj_packed_size(const project_t *q)
{
    uint32_t n = 68u + sizeof q->chain + 4u + q->motion.count * sizeof q->motion.event[0] + 2u + G_SL_N, t, i;
    if (q->rx_on) n += 8u;                       /* 'R' 'X' and six MIDI channels */
    for (i = 0; i < NTRK; i++)
        if (q->transpose[i]) { n += 8u; break; } /* 'TR' legacy ±24, or 'T2' ±36 */
    for (i = 0; i < NTRK; i++)
        if (q->fine[i]) { n += 8u; break; } /* 'FN' six signed cents biased by 50 */
    for (i = 0; i < NTRK; i++) if (q->drum_timing[i]) { n += 2u + NTRK; break; }
    if (q->zone_on) {
        for (i = 0; i < NTRK; i++)
            if (q->zone[i][Z_NOTE_MIN] || q->zone[i][Z_NOTE_MAX] != 127u ||
                q->zone[i][Z_VEL_MIN] != 1u || q->zone[i][Z_VEL_MAX] != 127u) {
                n += 2u + NTRK * Z_FIELDS; /* 'Z' 'N' + 24 bytes, only nondefault */
                break;
            }
    }
    n += 6u;                                    /* 'E' 'Q', 3 signed gains biased by 15, ON */
    if (q->cm_count) n += 3u + q->cm_count * CM_ROW_SIZE;
    if (proj_djf_events(&q->motion))                    /* (0.9.1) the DJ FILTER's records: their block's head */
        n += 3u;
    if (proj_mf_tracks(q))                              /* (0.9.1) MICRO's 64ths: their block */
        n += 3u + 16u * proj_bits(proj_mf_tracks(q));
    {   /* (0.9.18) 'S' 'X': its head, each track's map, two bytes a step */
        uint32_t ns, m = proj_sx_tracks(q, &ns);
        if (m) n += 3u + 8u * proj_bits(m) + 2u * ns;
    }
    if (q->g[G_DMOD] != GP[G_DMOD].def)                 /* (0.6.86) the delay's MOD's, when not the default */
        n += 3u;
    if (q->g[G_DTYPE] || q->g[G_DPING])                 /* (0.6.90) its TYPE and PING-PONG's */
        n += 4u;
    if (q->g[G_PFXLEN] != 64 || q->g[G_PFXRES] != 1)    /* (0.6.99) the punch-in lane's LEN and RES, when not the default */
        n += 4u;
    for (i = 0; i < sizeof q->dx_snd; i++)              /* (0.6.48) the SENDs' block, when one is set */
        if (q->dx_snd[i]) { n += 2u + sizeof q->dx_snd; break; }
    for (i = 0; i < sizeof q->dx_lay; i++)              /* (0.6.49) the LAYERs' */
        if (q->dx_lay[i]) { n += 2u + sizeof q->dx_lay; break; }
    if (proj_dx12_changed(q)) n += 2u + sizeof q->dx12 + sizeof q->dx_snd12 + sizeof q->dx_lay12;
    {   /* optional sparse DRUM-LAB patch-bank block ('L' 'B', track mask, 12-bit pad mask per track) */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if ((q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND) && q->lab_mask[t])
                count += 2u + 10u * proj_bits(q->lab_mask[t] & 0x0FFFu);
        if (count) n += 3u + count;
    }
    {   /* optional per-track DRUM-LAB sound types ('L' 'T') */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUMLAB)
                for (i = 0; i < 12u; i++)
                    if (q->lab_kind[t][i] != drumlab_default_kind(i)) { count++; break; }
        if (count) n += 3u + 12u * count;
    }
    {   /* optional per-track DRUM-LAB MIDI map ('L' 'N') */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if ((q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND) && q->lab_note_on[t]) count++;
        if (count) n += 3u + 12u * count;
    }
    {   /* optional per-track DRUM-X MIDI map ('D' 'N') */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM && q->dx_note_on[t]) count++;
        if (count) n += 3u + 12u * count;
    }
    {   /* optional per-track fixed drum pan ('P' 'N'), signed -64..64 */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (i = 0; i < 12u; i++)
                    if (q->pad_pan[t][i]) { count++; break; }
        if (count) n += 3u + 12u * count;
    }
    {   /* optional per-track drum pitch offsets ('P' 'T'), signed -24..24 */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (i = 0; i < 12u; i++)
                    if (q->pad_pitch[t][i]) { count++; break; }
        if (count) n += 3u + 12u * count;
    }
    {   /* optional per-pad additive delay 'PD' */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (i = 0; i < 12u; i++)
                    if (q->pad_timing[t][i]) { count++; break; }
        if (count) n += 3u + 12u * count;
    }
    {   /* optional sparse per-pad performance ('P' 'F') */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++) {
            uint32_t mask = proj_perf_mask(q, t);
            if (mask) count += 2u + 2u * proj_bits(mask);
        }
        if (count) n += 3u + count;
    }
    {   /* optional global DRUM-LAB multipliers ('K' 'G') */
        uint32_t count = 0;
        for (t = 0; t < NPART; t++) if (q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
            for (i = 0; i < 8u; i++) if (q->lab_global[t][i] != 100u) { count++; break; }
        if (count) n += 3u + count * 8u;
    }
    if (proj_fg_used(q))                                /* (0.6.52) FUGUE's */
        n += 2u + sizeof q->fugue;
    for (t = 0; t < NTRK; t++)                          /* (0.8.5) the lyrics' */
        if (proj_lyr_len(q->lyr[t]))
            n += 4u + proj_lyr_len(q->lyr[t]);
    for (t = 0; t < NTRK; t++) {
        uint32_t e = q->t[t].engine < NENGINES ? q->t[t].engine : 0u;
        n += 3u + PROJC_PMAP + 8u + (proj_fm_kept(q, t) ? FM6_PACKED : 0u);
        for (i = 0; i < P_COUNT; i++)
            n += q->t[t].p[i] != proj_pdef(e, i);
        for (i = 0; i < NSTEP; i++)
            n += proj_step_empty(&q->t[t].step[i]) ? 0u : proj_step_size(&q->t[t].step[i]);
    }
    return n;
}
static int proj_pack(project_store_t *out, const project_t *q)
{
    uint8_t *b = out->raw; uint32_t pos = 68u, t, i; uint32_t magic = PROJ_MAGIC, size = PROJ_STORE_SIZE, sum;
    proj_full = 0;
    for (t = 0; t < NTRK; t++) {                        /* the values first: out untouched when one is wrong */
        if (q->t[t].engine >= NENGINES) return 0;
        for (i = 0; i < FM6_PACKED; i++)
            if (q->fm6[t][i] > 127u) return 0;
        for (i = 0; i < P_COUNT; i++)
            if (q->t[t].p[i] < -64 || q->t[t].p[i] > 127) return 0;
        for (i = 0; i < NSTEP; i++) {
            const step_t *s = &q->t[t].step[i];
            if (s->n > 4u || s->time > ST_REST || (s->flags & ~(3u | SF_RATCH | SF_MFINE)) || s->probability > 101u ||
                s->comp >= CP_N || s->comp2 >= CP_N || CT_DIV(s) >= CT_NDIV || s->ctime > 127u) return 0;
        }
    }
    if (!chain_valid(&q->chain) || !motion_valid(&q->motion) || P_COUNT > 127u || !dx_kit_ok(q->dx) ||
        q->cm_count > CM_N) return 0;
    if (proj_packed_size(q) > PROJC_PFX_OFF) { proj_full = 1; return 0; }
    memset(out, 0, sizeof *out); memcpy(b, &magic, 4); memcpy(b + 4, &size, 4);
    memcpy(b + 8, q->g, G_NSTORE * 2u); b[62] = q->sel; b[63] = q->parts; b[64] = q->phys; b[66] = P_COUNT;
    b[67] = NTRK;
    for (t = 0; t < NTRK; t++) {
        uint32_t e = q->t[t].engine, map, fm = (uint32_t)proj_fm_kept(q, t);
        b[pos++] = (uint8_t)e; b[pos++] = q->t[t].preset; b[pos++] = (uint8_t)fm;
        if (fm) { memcpy(b + pos, q->fm6[t], FM6_PACKED); pos += FM6_PACKED; }
        map = pos;
        pos += PROJC_PMAP;
        for (i = 0; i < P_COUNT; i++)
            if (q->t[t].p[i] != proj_pdef(e, i)) {
                b[map + i / 8u] |= (uint8_t)(1u << (i & 7u));
                b[pos++] = (uint8_t)(q->t[t].p[i] + 64);
            }
        map = pos;
        pos += 8u;                                      /* (the steps' map, filled below) */
        for (i = 0; i < NSTEP; i++) {
            const step_t *s = &q->t[t].step[i];
            uint32_t r = step_ratchet(s) - 1u, nn, x, j;   /* (what proj_unpack_c checks, so a saved project always
                                                         * loads: notes and velocity 0..127, accents only on hits) */
            if (proj_step_empty(s))
                continue;
            x = proj_step_x(s, &nn);
            b[map + i / 8u] |= (uint8_t)(1u << (i & 7u));
            b[pos++] = (uint8_t)(s->n | s->time << 3 | (s->flags & 3u) << 5 | (x ? 128u : 0u));
            if (x)
                b[pos++] = (uint8_t)x;
            for (j = 0; j < nn; j++)
                b[pos++] = s->note[j] > 127u ? 127u : s->note[j];
            b[pos++] = (uint8_t)((s->vel > 127u ? 127u : s->vel) | (r & 1u) << 7);
            if (x & 1u) { b[pos++] = s->hit; b[pos++] = s->acc & s->hit; }
            if (x & 2u) b[pos++] = s->probability;
            if (x & 16u) { b[pos++] = s->comp; b[pos++] = (uint8_t)(s->comp == CP_ECHO ? s->carg & ~CP_ECHO_X : s->carg); }
            if (x & 32u) {
                b[pos++] = s->comp2; b[pos++] = (uint8_t)(s->comp2 == CP_ECHO ? s->carg2 & ~CP_ECHO_X : s->carg2);
                b[pos++] = s->cwhen; b[pos++] = s->ctime;
            }
            if (x & 64u) { b[pos++] = s->lm[0]; b[pos++] = s->lm[1]; b[pos++] = s->lm[2]; }
        }
    }
    memcpy(b + pos, &q->chain, sizeof q->chain); pos += sizeof q->chain;
    {   /* the motion: its head (the count without the DJ FILTER's records), the others in order */
        uint32_t nd = proj_djf_events(&q->motion);
        memcpy(b + pos, &q->motion, 4u);
        b[pos] = (uint8_t)(q->motion.count - nd);
        pos += 4u;
        for (i = 0; i < q->motion.count; i++)
            if (MOTION_ID(&q->motion.event[i]) != MOT_DJF) {
                memcpy(b + pos, &q->motion.event[i], sizeof q->motion.event[0]);
                pos += sizeof q->motion.event[0];
            }
    }
    b[pos++] = 'S'; b[pos++] = 'L';                     /* (0.6.3) the SLICER's globals (biased bytes) */
    for (i = 0; i < G_SL_N; i++)
        b[pos++] = (uint8_t)(clamp(q->g[G_SLMODE + i], -64, 127) + 64);
    for (i = 0; i < sizeof q->dx_snd && !q->dx_snd[i]; i++)
        ;
    if (i < sizeof q->dx_snd) {                         /* (0.6.48) the kit's SENDs, when one is set */
        b[pos++] = 'D'; b[pos++] = 'S';
        memcpy(b + pos, q->dx_snd, sizeof q->dx_snd);
        pos += sizeof q->dx_snd;
    }
    for (i = 0; i < sizeof q->dx_lay && !q->dx_lay[i]; i++)
        ;
    if (i < sizeof q->dx_lay) {                         /* (0.6.49) the kit's LAYERs and FEEDBKs */
        b[pos++] = 'D'; b[pos++] = 'L';
        memcpy(b + pos, q->dx_lay, sizeof q->dx_lay);
        pos += sizeof q->dx_lay;
    }
    if (proj_dx12_changed(q)) {                         /* 9B2: optional four independent sounds */
        b[pos++] = 'D'; b[pos++] = '2';
        memcpy(b + pos, q->dx12, sizeof q->dx12); pos += sizeof q->dx12;
        memcpy(b + pos, q->dx_snd12, sizeof q->dx_snd12); pos += sizeof q->dx_snd12;
        memcpy(b + pos, q->dx_lay12, sizeof q->dx_lay12); pos += sizeof q->dx_lay12;
    }
    {   /* Stage 20B: only modified DRUM-LAB pads consume project capacity. */
        uint32_t mask = 0;
        for (t = 0; t < NPART; t++)
            if ((q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND) && q->lab_mask[t]) mask |= 1u << t;
        if (mask) {
            b[pos++] = 'L'; b[pos++] = 'B'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++) {
                uint32_t lane;
                uint16_t lanes = q->lab_mask[t] & 0x0FFFu;
                if (!(mask & (1u << t))) continue;
                b[pos++] = (uint8_t)lanes; b[pos++] = (uint8_t)(lanes >> 8);
                for (lane = 0; lane < 12u; lane++)
                    if (lanes & (1u << lane)) {
                        memcpy(b + pos, q->lab_patch[t][lane], 10u);
                        pos += 10u;
                    }
            }
        }
    }
    {   /* Stage 24B: sound-type assignments, stored only when customized. */
        uint32_t mask = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUMLAB)
                for (uint32_t lane = 0; lane < 12u; lane++)
                    if (q->lab_kind[t][lane] != drumlab_default_kind(lane)) {
                        mask |= 1u << t; break;
                    }
        if (mask) {
            b[pos++] = 'L'; b[pos++] = 'T'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++)
                if (mask & (1u << t)) {
                    memcpy(b + pos, q->lab_kind[t], 12u);
                    pos += 12u;
                }
        }
    }
    {   /* Stage 22A: save customized per-pad MIDI assignments only. */
        uint32_t mask = 0;
        for (t = 0; t < NPART; t++)
            if ((q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND) && q->lab_note_on[t]) mask |= 1u << t;
        if (mask) {
            b[pos++] = 'L'; b[pos++] = 'N'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++)
                if (mask & (1u << t)) {
                    memcpy(b + pos, q->lab_note[t], 12u);
                    pos += 12u;
                }
        }
    }
    {   /* Stage 22: optional DRUM-X 12-pad MIDI map, separate from DRUM-LAB. */
        uint32_t mask = 0;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM && q->dx_note_on[t]) mask |= 1u << t;
        if (mask) {
            b[pos++] = 'D'; b[pos++] = 'N'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++)
                if (mask & (1u << t)) {
                    memcpy(b + pos, q->dx_note[t], 12u);
                    pos += 12u;
                }
        }
    }
    {   /* Stage 22B: pan values only on tracks with a non-centred pad. */
        uint32_t mask = 0, lane;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (lane = 0; lane < 12u; lane++)
                    if (q->pad_pan[t][lane]) { mask |= 1u << t; break; }
        if (mask) {
            b[pos++] = 'P'; b[pos++] = 'N'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++)
                if (mask & (1u << t)) {
                    memcpy(b + pos, q->pad_pan[t], 12u);
                    pos += 12u;
                }
        }
    }
    {   /* Stage 22B: pitch offsets only on tracks with a changed pad. */
        uint32_t mask = 0, lane;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (lane = 0; lane < 12u; lane++)
                    if (q->pad_pitch[t][lane]) { mask |= 1u << t; break; }
        if (mask) {
            b[pos++] = 'P'; b[pos++] = 'T'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++)
                if (mask & (1u << t)) {
                    memcpy(b + pos, q->pad_pitch[t], 12u);
                    pos += 12u;
                }
        }
    }
    {   /* per-pad additive onset delay 'PD' */
        uint32_t mask = 0, lane;
        for (t = 0; t < NPART; t++)
            if (q->t[t].engine == ENGI_DRUM || q->t[t].engine == ENGI_DRUMLAB ||
                q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
                for (lane = 0; lane < 12u; lane++)
                    if (q->pad_timing[t][lane]) { mask |= 1u << t; break; }
        if (mask) {
            b[pos++] = 'P'; b[pos++] = 'D'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++) if (mask & (1u << t)) {
                memcpy(b + pos, q->pad_timing[t], 12u);
                pos += 12u;
            }
        }
    }
    {   /* Stage 25B: changed pads only, two bytes each: flags + V->SOUND. */
        uint32_t mask = 0, lane;
        for (t = 0; t < NPART; t++) if (proj_perf_mask(q, t)) mask |= 1u << t;
        if (mask) {
            b[pos++] = 'P'; b[pos++] = 'F'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++) if (mask & (1u << t)) {
                uint32_t lanes = proj_perf_mask(q, t);
                b[pos++] = (uint8_t)lanes;
                b[pos++] = (uint8_t)(lanes >> 8);
                for (lane = 0; lane < 12u; lane++) if (lanes & (1u << lane)) {
                    b[pos++] = (uint8_t)((q->perf_curve[t][lane] & 3u) |
                        ((q->perf_choke[t][lane] & 7u) << 2u) |
                        ((q->perf_retrigger[t][lane] & 1u) << 5u));
                    b[pos++] = q->perf_sound[t][lane];
                }
            }
        }
    }
    {   /* Stage 25E: kit-level multipliers, only non-neutral tracks. */
        uint32_t mask = 0;
        for (t = 0; t < NPART; t++) if (q->t[t].engine == ENGI_DRUMLAB || q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND)
            for (i = 0; i < 8u; i++) if (q->lab_global[t][i] != 100u) { mask |= 1u << t; break; }
        if (mask) {
            b[pos++] = 'K'; b[pos++] = 'G'; b[pos++] = (uint8_t)mask;
            for (t = 0; t < NPART; t++) if (mask & (1u << t)) {
                memcpy(b + pos, q->lab_global[t], 8u);
                pos += 8u;
            }
        }
    }
    if (proj_fg_used(q)) {                              /* (0.6.52) FUGUE's heads */
        b[pos++] = 'F'; b[pos++] = 'G';
        memcpy(b + pos, q->fugue, sizeof q->fugue);
        pos += sizeof q->fugue;
    }
    if (q->g[G_DMOD] != GP[G_DMOD].def) {               /* (0.6.86) the delay's MOD (biased), when not the default */
        b[pos++] = 'D'; b[pos++] = 'M';
        b[pos++] = (uint8_t)(clamp(q->g[G_DMOD], 0, 127) + 64);
    }
    if (q->g[G_DTYPE] || q->g[G_DPING]) {               /* (0.6.90) the delay's TYPE, PING-PONG */
        b[pos++] = 'D'; b[pos++] = 'T';
        b[pos++] = (uint8_t)clamp(q->g[G_DTYPE], 0, 1); b[pos++] = (uint8_t)clamp(q->g[G_DPING], 0, 1);
    }
    if (q->g[G_PFXLEN] != 64 || q->g[G_PFXRES] != 1) {  /* (0.6.99) the punch-in lane's LEN (1..64) and RES */
        b[pos++] = 'P'; b[pos++] = 'X';
        b[pos++] = (uint8_t)clamp(q->g[G_PFXLEN], 1, 64); b[pos++] = (uint8_t)clamp(q->g[G_PFXRES], 0, 2);
    }
    for (t = 0; t < NTRK; t++) {                        /* (0.8.5) VOICE's lyrics, last: older firmware stops before */
        uint32_t n = proj_lyr_len(q->lyr[t]);
        if (!n)
            continue;
        b[pos++] = 'L'; b[pos++] = 'Y'; b[pos++] = (uint8_t)t; b[pos++] = (uint8_t)n;
        memcpy(b + pos, q->lyr[t], n);
        pos += n;
    }
    if (proj_djf_events(&q->motion)) {                  /* (0.9.1) the DJ FILTER's records, after the lyrics: firmware
                                                         * before stops reading at the block, the rest loads */
        b[pos++] = 'M'; b[pos++] = 'G'; b[pos++] = (uint8_t)proj_djf_events(&q->motion);
        for (i = 0; i < q->motion.count; i++)
            if (MOTION_ID(&q->motion.event[i]) == MOT_DJF) {
                memcpy(b + pos, &q->motion.event[i], sizeof q->motion.event[0]);
                pos += sizeof q->motion.event[0];
            }
    }
    if (proj_mf_tracks(q)) {                            /* (0.9.1) MICRO's 64ths, last */
        uint32_t m = proj_mf_tracks(q);
        b[pos++] = 'M'; b[pos++] = 'F'; b[pos++] = (uint8_t)m;
        for (t = 0; t < NTRK; t++) {
            if (!((m >> t) & 1u))
                continue;
            for (i = 0; i < NSTEP; i++)
                b[pos + i / 4u] |= (uint8_t)(((q->t[t].step[i].flags & SF_MFINE) >> SF_MFINE_SH) << (2u * (i & 3u)));
            pos += 16u;
        }
    }
    if (proj_sx_tracks(q, 0)) {                         /* (0.9.18) 'S' 'X', the very last: what firmware before skips */
        uint32_t m = proj_sx_tracks(q, 0), map;
        b[pos++] = 'S'; b[pos++] = 'X'; b[pos++] = (uint8_t)m;
        for (t = 0; t < NTRK; t++) {
            if (!((m >> t) & 1u))
                continue;
            map = pos;
            pos += 8u;
            for (i = 0; i < NSTEP; i++) {
                const step_t *s = &q->t[t].step[i];
                if (!proj_sx0(s))
                    continue;
                b[map + i / 8u] |= (uint8_t)(1u << (i & 7u));
                b[pos++] = (uint8_t)proj_sx0(s);
                b[pos++] = 0;
            }
        }
    }
    if (q->rx_on) {                                     /* this fork: per-project GLO > MIXER receive channels */
        b[pos++] = 'R'; b[pos++] = 'X';
        for (i = 0; i < 6u; i++) b[pos++] = q->rx[i];
    }
    for (i = 0; i < NTRK; i++) if (q->transpose[i]) break;
    if (i < NTRK) {
        uint32_t extended = 0;
        for (i = 0; i < NTRK; i++)
            if (q->transpose[i] < -24 || q->transpose[i] > 24) extended = 1;
        b[pos++] = 'T'; b[pos++] = extended ? '2' : 'R';
        for (i = 0; i < NTRK; i++)
            b[pos++] = (uint8_t)(clamp(q->transpose[i], -36, 36) + (extended ? 36 : 24));
    }
    for (i = 0; i < NTRK; i++) if (q->fine[i]) break;
    if (i < NTRK) {
        b[pos++] = 'F'; b[pos++] = 'N';
        for (i = 0; i < NTRK; i++) b[pos++] = (uint8_t)(clamp(q->fine[i], -50, 50) + 50);
    }
    for (i = 0; i < NTRK; i++) if (q->drum_timing[i]) break;
    if (i < NTRK) {
        b[pos++] = 'T'; b[pos++] = 'D';
        memcpy(b + pos, q->drum_timing, NTRK);
        pos += NTRK;
    }
    if (q->zone_on) {
        for (i = 0; i < NTRK; i++)
            if (q->zone[i][Z_NOTE_MIN] || q->zone[i][Z_NOTE_MAX] != 127u ||
                q->zone[i][Z_VEL_MIN] != 1u || q->zone[i][Z_VEL_MAX] != 127u) break;
        if (i < NTRK) {
            b[pos++] = 'Z'; b[pos++] = 'N';
            memcpy(b + pos, q->zone, sizeof q->zone);
            pos += sizeof q->zone;
        }
    }
    if (q->cm_count) {
        b[pos++] = 'C'; b[pos++] = 'M'; b[pos++] = q->cm_count;
        memcpy(b + pos, q->cm_rows, q->cm_count * CM_ROW_SIZE);
        pos += q->cm_count * CM_ROW_SIZE;
    }
    b[pos++] = 'E'; b[pos++] = 'Q';
    for (i = 0; i < 3u; i++) b[pos++] = (uint8_t)(clamp(q->eq_gain[i], -15, 15) + 15);
    b[pos++] = (uint8_t)!!q->eq_on;
    memcpy(b + PROJC_PFX_OFF, q->pfx_lane, sizeof q->pfx_lane);
    b[PROJC_PFX_OFF + sizeof q->pfx_lane] = q->pfx_ltgt > 2u ? 0u : q->pfx_ltgt;
    for (i = 0; i < 4u; i++)
        b[PROJC_PFX_OFF + sizeof q->pfx_lane + 1u + i] = q->macro[i] & 127u;
    b[PROJC_GX_OFF] = 3u;                               /* the new globals (biased bytes, as FUNB's) */
    for (i = G_NSTORE; i < G_GX_END; i++)
        b[PROJC_GX_OFF + 1u + i - G_NSTORE] = (uint8_t)(clamp(q->g[i], -64, 127) + 64);
    memcpy(b + PROJC_DX_OFF, q->dx, sizeof q->dx);
    b[PROJC_DX_OFF + sizeof q->dx] = (uint8_t)((q->dx_mute & DXG_ALL) | (q->dx_hands & 15u) << 4);   /* (0.7.9: HANDS) */
    b[PROJC_DX_OFF + sizeof q->dx + 1u] = (uint8_t)(q->dx_mute >> 8);
    b[PROJC_DX_OFF + sizeof q->dx + 2u] = 4u;           /* (FUNB's marker 4: the values as today's) */
    memcpy(b + PROJC_DX_OFF + sizeof q->dx + 3u, q->dx_mot, sizeof q->dx_mot);
    b[PROJC_DX_OFF + sizeof q->dx + 7u] = q->dx_tone;   /* (0.6.36) TONE: 0 before it (off) */
    {   /* the name (0-padded; stops at the first 0) */
        char n[PROJ_NAME_LEN + 1u];
        memcpy(b + PROJ_NAME_OFF, n, proj_name_get(n, (const uint8_t *)q->name));
    }
    sum = proj_hash(b, PROJ_STORE_SIZE - 4u); memcpy(b + PROJ_STORE_SIZE - 4u, &sum, 4);
    return 1;
}
#ifdef PROJ_FUNB_WRITER
/* (tests only) the first PROJ_LT tracks of q as FUNB, as JIANT 0.2 .. 0.5 wrote it: the older formats' imports are
 * tested from it */
static int proj_pack_vb(project_store_t *out, const project_t *q)
{
    uint8_t *b = out->raw; uint32_t pos = 68u, t, i; uint32_t magic = PROJ_MAGIC_VB, size = PROJ_STORE_SIZE, sum;
    for (t = 0; t < PROJ_LT; t++)
        for (i = 0; i < FM6_PACKED; i++)
            if (q->fm6[t][i] > 127u) return 0;
    if (!chain_valid(&q->chain) || !motion_valid(&q->motion) || P_E0 + 8u > 127u) return 0;
    memset(out, 0, sizeof *out); memcpy(b, &magic, 4); memcpy(b + 4, &size, 4);
    memcpy(b + 8, q->g, G_NSTORE * 2u); b[62] = q->sel; b[63] = q->parts; b[64] = q->phys; b[66] = P_E0 + 8u;
    for (t = 0; t < PROJ_LT; t++) {
        for (i = 0; i < P_E0 + 8u; i++) {
            if (q->t[t].p[i] < -64 || q->t[t].p[i] > 127) return 0;
            b[pos++] = (uint8_t)(q->t[t].p[i] + 64);
        }
        b[pos++] = q->t[t].engine; b[pos++] = q->t[t].preset;
        for (i = 0; i < NSTEP; i++) {
            const step_t *s = &q->t[t].step[i];
            uint32_t r = step_ratchet(s) - 1u;          /* RATCH: bit 7 of the velocity and chance bytes (see the top) */
            if (s->n > 4u || s->time > ST_REST || (s->flags & ~(3u | SF_RATCH)) || s->probability > 101u) return 0;
            for (uint32_t j = 0; j < 4u; j++)           /* what proj_unpack checks, so a saved project always loads: */
                b[pos++] = s->note[j] > 127u ? 127u : s->note[j];   /* notes and velocity 0..127, accents */
            b[pos++] = (uint8_t)(s->n | s->time << 3 | (s->flags & 3u) << 5);   /* only on hits */
            b[pos++] = (uint8_t)((s->vel > 127u ? 127u : s->vel) | (r & 1u) << 7); b[pos++] = s->hit;
            b[pos++] = s->acc & s->hit;
            b[pos++] = (uint8_t)(s->probability | (r >> 1) << 7);
        }
    }
    if (pos + sizeof q->chain + sizeof q->motion > PROJ_DX_OFF || !dx_kit_ok(q->dx)) return 0;
    memcpy(b + pos, &q->chain, sizeof q->chain); pos += sizeof q->chain;
    memcpy(b + pos, &q->motion, sizeof q->motion);
    memcpy(b + PROJ_PFX_OFF, q->pfx_lane, sizeof q->pfx_lane);
    b[PROJ_PFX_OFF + sizeof q->pfx_lane] = q->pfx_ltgt > 2u ? 0u : q->pfx_ltgt;
    for (i = 0; i < 4u; i++)
        b[PROJ_PFX_OFF + sizeof q->pfx_lane + 1u + i] = q->macro[i] & 127u;
    b[PROJ_GX_OFF] = 3u;                                /* the new globals (biased bytes, as the parameters; 1: the
                                                         * first five, G_DHPF .. G_RPRE; 2: nine, to G_DSPRY; 3: ten, G_STRN) */
    for (i = G_NSTORE; i < G_GX_END; i++)
        b[PROJ_GX_OFF + 1u + i - G_NSTORE] = (uint8_t)(clamp(q->g[i], -64, 127) + 64);
    memcpy(b + PROJ_DX_OFF, q->dx, sizeof q->dx);
    b[PROJ_DX_OFF + sizeof q->dx] = (uint8_t)((q->dx_mute & DXG_ALL) | (q->dx_hands & 15u) << 4);   /* (0.7.9: HANDS) */
    b[PROJ_DX_OFF + sizeof q->dx + 1u] = (uint8_t)(q->dx_mute >> 8);
    b[PROJ_DX_OFF + sizeof q->dx + 2u] = 4u;                    /* 1 SHIFT: OFS / PIT where the chord keys were; 2 DRUM's E5 FM;
                                                                 * 4 (0.5.4) LOFI BYTE / FLOAT's MOTN, GRIT / DCY;
                                                                 * 3 (0.4) LOFI's and ANALOG's new E values (core.h sound_v04) */
    memcpy(b + PROJ_DX_OFF + sizeof q->dx + 3u, q->dx_mot, sizeof q->dx_mot);   /* (0.5.1) X-MOD: 0 before it (off) */
    b[PROJ_DX_OFF + sizeof q->dx + 7u] = q->dx_tone;
    memcpy(b + PROJ_FM6_OFF, q->fm6, PROJ_LT * FM6_PACKED);
    {   /* the name (0-padded; stops at the first 0) */
        char n[PROJ_NAME_LEN + 1u];
        memcpy(b + PROJ_NAME_OFF, n, proj_name_get(n, (const uint8_t *)q->name));
    }
    sum = proj_hash(b, PROJ_STORE_SIZE - 4u); memcpy(b + PROJ_STORE_SIZE - 4u, &sum, 4);
    return 1;
}
#endif
/* a FUNC store (3840 bytes) -> q; 0 = not one (its hash, a value out of range, a length past its room) */
static int proj_unpack_c(project_t *q, const uint8_t *b)
{
    uint32_t pos = 68u, t, i, size, sum, np = b[66], nt = b[67], room = PROJC_PFX_OFF, has_dx12 = 0;
    memcpy(&size, b + 4, 4); memcpy(&sum, b + PROJ_STORE_SIZE - 4u, 4);
    if (size != PROJ_STORE_SIZE || sum != proj_hash(b, PROJ_STORE_SIZE - 4u) || np < 8u || np > P_COUNT || !nt || nt > NTRK)
        return 0;
    memset(q, 0, sizeof *q); q->magic = PROJ_MAGIC; q->size = sizeof *q;
    memcpy(q->g, b + 8, G_NSTORE * 2u); q->sel = b[62];
    for (i = G_NSTORE; i < G_COUNT; i++) {
        uint32_t gm = b[PROJC_GX_OFF];
        q->g[i] = gm && gm <= 3u && i < G_NSTORE + (gm == 1u ? 5u : gm == 2u ? 9u : 10u)
                      ? (int16_t)clamp((int32_t)b[PROJC_GX_OFF + 1u + i - G_NSTORE] - 64, GP[i].min, GP[i].max) : GP[i].def;
    }
    q->parts = b[63]; q->phys = b[64];
    for (t = 0; t < nt; t++) {
        int16_t values[P_COUNT], def[P_COUNT];
        uint32_t map, e, nc = np - 8u, pm = (np + 7u) / 8u;
        if (pos + 3u > room) return 0;
        q->t[t].engine = (uint8_t)(e = b[pos++]); q->t[t].preset = b[pos++];
        if (e >= NENGINES || b[pos] > 1u) return 0;
        if (b[pos++]) {
            if (pos + FM6_PACKED > room) return 0;
            for (i = 0; i < FM6_PACKED; i++) q->fm6[t][i] = b[pos++] & 0x7Fu;
        } else {
            memcpy(q->fm6[t], FM6_INIT, FM6_PACKED);
        }
        for (i = 0; i < P_COUNT; i++) def[i] = proj_pdef(e, i);
        map = pos;
        pos += pm;
        if (pos > room) return 0;
        for (i = 0; i < np; i++) {                      /* (an older np: params_by_count's places, their defaults) */
            if (!((b[map + i / 8u] >> (i & 7u)) & 1u)) {
                values[i] = def[np == P_COUNT ? i : (i < nc ? i : P_E0 + i - nc)];
                continue;
            }
            if (pos >= room || b[pos] > 191u) return 0;
            values[i] = (int16_t)b[pos++] - 64;
        }
        params_by_count(q->t[t].p, values, np, def);
        if (pos + 8u > room) return 0;
        map = pos;
        pos += 8u;
        for (i = 0; i < NSTEP; i++) {
            step_t *s = &q->t[t].step[i]; uint32_t meta, x = 0, nn, j, r;
            if (!((b[map + i / 8u] >> (i & 7u)) & 1u)) {
                s->time = ST_REST;                      /* (an empty step: step_clear's) */
                continue;
            }
            if (pos + 1u > room) return 0;
            meta = b[pos++];
            s->n = meta & 7u; s->time = (meta >> 3) & 3u; s->flags = (meta >> 5) & 3u;
            if (s->n > 4u || s->time > ST_REST) return 0;
            nn = s->n;
            if (meta & 128u) {
                if (pos + 1u > room) return 0;
                x = b[pos++];
                if (!x || (x & ~127u)) return 0;
                if (x & 8u) nn = 4u;
            }
            if (pos + nn + 1u > room) return 0;
            for (j = 0; j < nn; j++)
                if ((s->note[j] = b[pos++]) > 127u) return 0;
            s->vel = b[pos] & 127u; r = b[pos++] >> 7;
            if (x & 1u) {
                if (pos + 2u > room) return 0;
                s->hit = b[pos++]; s->acc = b[pos++];
                if (s->acc & ~s->hit) return 0;
            }
            if (x & 2u) {
                if (pos + 1u > room || (s->probability = b[pos++]) > 101u || !s->probability) return 0;
            }
            s->comp = s->carg = 0;
            if (x & 16u) {                              /* (0.6.39) a component */
                if (pos + 2u > room || (s->comp = b[pos++]) >= CP_N || !s->comp) return 0;
                s->carg = b[pos++];
            }
            s->comp2 = s->carg2 = s->cwhen = s->ctime = 0;
            if (x & 32u) {                              /* (0.6.82) the second component, WHEN, DIV and LEN */
                if (pos + 4u > room || (s->comp2 = b[pos++]) >= CP_N) return 0;
                s->carg2 = b[pos++]; s->cwhen = b[pos++]; s->ctime = b[pos++];
                if (CT_DIV(s) >= CT_NDIV || s->ctime > 127u) return 0;
            }
            s->lm[0] = s->lm[1] = s->lm[2] = 0;
            if (x & 64u) {                              /* (0.8.5) the lanes' modes (0.9.16: a 7, LM_ONCE, kept) */
                uint32_t l;
                if (pos + 3u > room) return 0;
                s->lm[0] = b[pos++]; s->lm[1] = b[pos++]; s->lm[2] = b[pos++];
                for (l = 0; l < NLANE; l++)
                    step_set_lmode(s, l, step_lm_raw(s, l));
            }
            r |= (x >> 1) & 2u;
            step_set_ratchet(s, r + 1u);
        }
    }
    if (pos + sizeof q->chain + 4u > room) return 0;
    memcpy(&q->chain, b + pos, sizeof q->chain); pos += sizeof q->chain;
    memcpy(&q->motion, b + pos, 4u); pos += 4u;
    if (q->motion.count > MOTION_MAX || pos + q->motion.count * sizeof q->motion.event[0] > room) return 0;
    memcpy(q->motion.event, b + pos, q->motion.count * sizeof q->motion.event[0]);
    pos += q->motion.count * sizeof q->motion.event[0];
    if (!chain_valid(&q->chain) || !motion_valid(&q->motion)) return 0;
    if (pos + 2u + G_SL_N <= room && b[pos] == 'S' && b[pos + 1u] == 'L') {   /* (0.6.3) the SLICER's globals */
        for (i = 0; i < G_SL_N; i++)
            q->g[G_SLMODE + i] = (int16_t)clamp((int32_t)b[pos + 2u + i] - 64, GP[G_SLMODE + i].min, GP[G_SLMODE + i].max);
        proj_sl_found = 1;
        pos += 2u + G_SL_N;
    }
    memset(q->dx_snd, 0, sizeof q->dx_snd);
    memset(q->dx_lay, 0, sizeof q->dx_lay);
    if (pos + 2u + sizeof q->dx_snd <= room && b[pos] == 'D' && b[pos + 1u] == 'S') {   /* (0.6.48) the kit's SENDs */
        memcpy(q->dx_snd, b + pos + 2u, sizeof q->dx_snd);
        pos += 2u + sizeof q->dx_snd;
    }
    if (pos + 2u + sizeof q->dx_lay <= room && b[pos] == 'D' && b[pos + 1u] == 'L') {   /* (0.6.49) its LAYERs */
        memcpy(q->dx_lay, b + pos + 2u, sizeof q->dx_lay);
        pos += 2u + sizeof q->dx_lay;
    }
    if (pos + 2u + sizeof q->dx12 + sizeof q->dx_snd12 + sizeof q->dx_lay12 <= room &&
        b[pos] == 'D' && b[pos + 1u] == '2') {
        has_dx12 = 1;
        pos += 2u;
        memcpy(q->dx12, b + pos, sizeof q->dx12); pos += sizeof q->dx12;
        memcpy(q->dx_snd12, b + pos, sizeof q->dx_snd12); pos += sizeof q->dx_snd12;
        memcpy(q->dx_lay12, b + pos, sizeof q->dx_lay12); pos += sizeof q->dx_lay12;
    }
    memset(q->lab_mask, 0, sizeof q->lab_mask);
    if (pos + 3u <= room && b[pos] == 'L' && b[pos + 1u] == 'B') {
        uint32_t mask = b[pos + 2u], lane, field;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            uint16_t lanes;
            if (!(mask & (1u << t))) continue;
            if (pos + 2u > room || (q->t[t].engine != ENGI_DRUMLAB && q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND)) return 0;
            lanes = (uint16_t)(b[pos] | b[pos + 1u] << 8); pos += 2u;
            if (!lanes || (lanes & 0xF000u)) return 0;
            q->lab_mask[t] = lanes;
            for (lane = 0; lane < 12u; lane++) {
                if (!(lanes & (1u << lane))) continue;
                if (pos + 10u > room) return 0;
                for (field = 0; field < 10u; field++)
                    if (b[pos + field] > 127u) return 0;
                memcpy(q->lab_patch[t][lane], b + pos, 10u);
                pos += 10u;
            }
        }
    }
    for (t = 0; t < NPART; t++)
        for (uint32_t lane = 0; lane < 12u; lane++)
            q->lab_kind[t][lane] = drumlab_default_kind(lane);
    if (pos + 3u <= room && b[pos] == 'L' && b[pos + 1u] == 'T') {
        uint32_t mask = b[pos + 2u];
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if ((q->t[t].engine != ENGI_DRUMLAB && q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) || pos + 12u > room) return 0;
            for (uint32_t lane = 0; lane < 12u; lane++)
                if (b[pos + lane] >= DLAB_KIND_COUNT || b[pos + lane] == DLAB_SNARE) return 0;
            memcpy(q->lab_kind[t], b + pos, 12u);
            q->lab_type_present[t] = 1u;
            pos += 12u;
        }
    }
    memset(q->lab_note_on, 0, sizeof q->lab_note_on);
    if (pos + 3u <= room && b[pos] == 'L' && b[pos + 1u] == 'N') {
        uint32_t mask = b[pos + 2u], lane;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if ((q->t[t].engine != ENGI_DRUMLAB && q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) || pos + 12u > room) return 0;
            for (lane = 0; lane < 12u; lane++)
                if (b[pos + lane] > 127u) return 0;
            memcpy(q->lab_note[t], b + pos, 12u);
            pos += 12u;
            q->lab_note_on[t] = 1u;
        }
    }
    memset(q->dx_note_on, 0, sizeof q->dx_note_on);
    if (pos + 3u <= room && b[pos] == 'D' && b[pos + 1u] == 'N') {
        uint32_t mask = b[pos + 2u], lane;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if (q->t[t].engine != ENGI_DRUM || pos + 12u > room) return 0;
            for (lane = 0; lane < 12u; lane++)
                if (b[pos + lane] > 127u) return 0;
            memcpy(q->dx_note[t], b + pos, 12u);
            pos += 12u;
            q->dx_note_on[t] = 1u;
        }
    }
    memset(q->pad_pan, 0, sizeof q->pad_pan);
    if (pos + 3u <= room && b[pos] == 'P' && b[pos + 1u] == 'N') {
        uint32_t mask = b[pos + 2u], lane;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if ((q->t[t].engine != ENGI_DRUM && q->t[t].engine != ENGI_DRUMLAB &&
                 q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) ||
                pos + 12u > room) return 0;
            for (lane = 0; lane < 12u; lane++) {
                int32_t pan = (int8_t)b[pos + lane];
                if (pan < -64 || pan > 64) return 0;
            }
            memcpy(q->pad_pan[t], b + pos, 12u);
            pos += 12u;
        }
    }
    memset(q->pad_pitch, 0, sizeof q->pad_pitch);
    if (pos + 3u <= room && b[pos] == 'P' && b[pos + 1u] == 'T') {
        uint32_t mask = b[pos + 2u], lane;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if ((q->t[t].engine != ENGI_DRUM && q->t[t].engine != ENGI_DRUMLAB &&
                 q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) ||
                pos + 12u > room) return 0;
            for (lane = 0; lane < 12u; lane++) {
                int32_t pit = (int8_t)b[pos + lane];
                if (pit < -24 || pit > 24) return 0;
            }
            memcpy(q->pad_pitch[t], b + pos, 12u);
            pos += 12u;
        }
    }
    memset(q->pad_timing, 0, sizeof q->pad_timing);
    if (pos + 3u <= room && b[pos] == 'P' && b[pos + 1u] == 'D') {
        uint32_t mask = b[pos + 2u], lane;
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) {
            if (!(mask & (1u << t))) continue;
            if ((q->t[t].engine != ENGI_DRUM && q->t[t].engine != ENGI_DRUMLAB &&
                 q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) ||
                pos + 12u > room) return 0;
            for (lane = 0; lane < 12u; lane++)
                if (b[pos + lane] > 50u) return 0;
            memcpy(q->pad_timing[t], b + pos, 12u);
            pos += 12u;
        }
    }
    memset(q->perf_curve, 0, sizeof q->perf_curve);
    memset(q->perf_sound, 0, sizeof q->perf_sound);
    memset(q->perf_choke, 0, sizeof q->perf_choke);
    memset(q->perf_retrigger, 0, sizeof q->perf_retrigger);
    if (pos + 3u <= room && b[pos] == 'P' && b[pos + 1u] == 'F') {
        uint32_t tracks = b[pos + 2u], lane;
        if (!tracks || (tracks >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) if (tracks & (1u << t)) {
            uint32_t lanes;
            if ((q->t[t].engine != ENGI_DRUM && q->t[t].engine != ENGI_DRUMLAB) || pos + 2u > room) return 0;
            lanes = (uint32_t)b[pos] | ((uint32_t)b[pos + 1u] << 8u);
            pos += 2u;
            if (!lanes || (lanes & ~0xFFFu) || pos + 2u * proj_bits(lanes) > room) return 0;
            for (lane = 0; lane < 12u; lane++) if (lanes & (1u << lane)) {
                uint32_t flags = b[pos++], sound = b[pos++];
                if ((flags & 0xC0u) || ((flags >> 2u) & 7u) > 4u || sound > 127u) return 0;
                q->perf_curve[t][lane] = (uint8_t)(flags & 3u);
                q->perf_choke[t][lane] = (uint8_t)((flags >> 2u) & 7u);
                q->perf_retrigger[t][lane] = (uint8_t)((flags >> 5u) & 1u);
                q->perf_sound[t][lane] = (uint8_t)sound;
            }
        }
    }
    for (t = 0; t < NPART; t++)
        for (i = 0; i < 8u; i++) q->lab_global[t][i] = 100u;
    if (pos + 3u <= room && b[pos] == 'K' && b[pos + 1u] == 'G') {
        uint32_t mask = b[pos + 2u];
        if (!mask || (mask >> NPART)) return 0;
        pos += 3u;
        for (t = 0; t < NPART; t++) if (mask & (1u << t)) {
            if ((q->t[t].engine != ENGI_DRUMLAB && q->t[t].engine != ENGI_DRUMAC && q->t[t].engine != ENGI_DRUMIND) || pos + 8u > room) return 0;
            for (i = 0; i < 8u; i++)
                if (b[pos + i] > (q->t[t].engine == ENGI_DRUMAC || q->t[t].engine == ENGI_DRUMIND ? 200u : 100u))
                    return 0;
            memcpy(q->lab_global[t], b + pos, 8u);
            pos += 8u;
        }
    }
    memset(q->fugue, 0, sizeof q->fugue);
    if (pos + 2u + sizeof q->fugue <= room && b[pos] == 'F' && b[pos + 1u] == 'G') {   /* (0.6.52) FUGUE's heads */
        uint32_t k;
        memcpy(q->fugue, b + pos + 2u, sizeof q->fugue);
        for (k = 0; k < sizeof q->fugue; k += 2u) {     /* (in range) */
            uint8_t *f = &q->fugue[0][0][0] + k;
            if ((f[0] & 15u) >= 10u || (f[0] >> 4) > 3u) f[0] = 0;
            if ((int8_t)f[1] < -14 || (int8_t)f[1] > 14) f[1] = 0;
        }
        pos += 2u + sizeof q->fugue;
    }
    if (pos + 3u <= room && b[pos] == 'D' && b[pos + 1u] == 'M') {   /* (0.6.86) the delay's MOD (else its default) */
        q->g[G_DMOD] = (int16_t)clamp((int32_t)b[pos + 2u] - 64, GP[G_DMOD].min, GP[G_DMOD].max);
        pos += 3u;
    }
    if (pos + 4u <= room && b[pos] == 'D' && b[pos + 1u] == 'T') {   /* (0.6.90) its TYPE, PING-PONG (else ANALOG, OFF) */
        q->g[G_DTYPE] = (int16_t)(b[pos + 2u] & 1u);
        q->g[G_DPING] = (int16_t)(b[pos + 3u] & 1u);
        pos += 4u;
    }
    if (pos + 4u <= room && b[pos] == 'P' && b[pos + 1u] == 'X') {   /* (0.6.99) the punch-in lane's LEN, RES (else 64, 1/16) */
        q->g[G_PFXLEN] = (int16_t)clamp(b[pos + 2u], 1, 64);
        q->g[G_PFXRES] = (int16_t)(b[pos + 3u] > 2u ? 1u : b[pos + 3u]);
        pos += 4u;
    }
    while (pos + 4u <= room && b[pos] == 'L' && b[pos + 1u] == 'Y') {   /* (0.8.5) the lyrics (else none) */
        uint32_t lt = b[pos + 2u], n = b[pos + 3u], k;
        if (lt >= NTRK || !n || n >= LYR_LEN || pos + 4u + n > room) return 0;
        for (k = 0; k < n; k++) {
            uint8_t c = b[pos + 4u + k];
            if (c < 32u || c > 126u) return 0;
            q->lyr[lt][k] = (char)c;
        }
        q->lyr[lt][n] = 0;
        pos += 4u + n;
    }
    if (pos + 3u <= room && b[pos] == 'M' && b[pos + 1u] == 'G') {   /* (0.9.1) the DJ FILTER's records (else none) */
        uint32_t n = b[pos + 2u], k;
        if (!n || q->motion.count + n > MOTION_MAX || pos + 3u + n * sizeof q->motion.event[0] > room) return 0;
        memcpy(q->motion.event + q->motion.count, b + pos + 3u, n * sizeof q->motion.event[0]);
        for (k = 0; k < n; k++)
            if (MOTION_ID(&q->motion.event[q->motion.count + k]) != MOT_DJF) return 0;
        q->motion.count = (uint8_t)(q->motion.count + n);
        if (!motion_valid(&q->motion)) return 0;
        pos += 3u + n * sizeof q->motion.event[0];
    }
    if (pos + 3u <= room && b[pos] == 'M' && b[pos + 1u] == 'F') {   /* (0.9.1) MICRO's 64ths (else none: x 4 exactly) */
        uint32_t m = b[pos + 2u];
        if (!m || (m >> nt) || pos + 3u + 16u * proj_bits(m) > room) return 0;
        pos += 3u;
        for (t = 0; t < nt; t++) {
            if (!((m >> t) & 1u))
                continue;
            for (i = 0; i < NSTEP; i++) {
                step_t *s = &q->t[t].step[i];
                s->flags = (uint8_t)((s->flags & ~SF_MFINE) | ((b[pos + i / 4u] >> (2u * (i & 3u))) & 3u) << SF_MFINE_SH);
            }
            pos += 16u;
        }
    }
    if (pos + 3u <= room && b[pos] == 'S' && b[pos + 1u] == 'X') {   /* (0.9.18) RATCH's shape and pitch step (else
                                                         * none) */
        uint32_t m = b[pos + 2u];
        if (!m || (m >> nt)) return 0;
        pos += 3u;
        for (t = 0; t < nt; t++) {
            uint32_t map = pos;
            if (!((m >> t) & 1u))
                continue;
            if (pos + 8u > room) return 0;
            pos += 8u;
            for (i = 0; i < NSTEP; i++) {
                step_t *s = &q->t[t].step[i];
                uint32_t x0;
                if (!((b[map + i / 8u] >> (i & 7u)) & 1u))
                    continue;
                if (pos + 2u > room) return 0;
                x0 = b[pos];
                pos += 2u;
                if (s->comp == CP_ECHO) s->carg = (uint8_t)(s->carg | (x0 & 7u) << 3);
                if (s->comp2 == CP_ECHO) s->carg2 = (uint8_t)(s->carg2 | (x0 & 0x38u));
            }
        }
    }
    if (pos + 2u <= room && b[pos] == 'R' && b[pos + 1u] == 'X') {
        if (pos + 8u > room) return 0;
        for (i = 0; i < 6u; i++)
            if (b[pos + 2u + i] < 1u || b[pos + 2u + i] > 16u) return 0;
        memcpy(q->rx, b + pos + 2u, 6u);
        q->rx_on = 1u;
        pos += 8u;
    }
    if (pos + 2u <= room && b[pos] == 'T' &&
        (b[pos + 1u] == 'R' || b[pos + 1u] == '2')) {
        uint32_t extended = b[pos + 1u] == '2';
        if (pos + 8u > room) return 0;
        for (i = 0; i < NTRK; i++) {
            if (b[pos + 2u + i] > (extended ? 72u : 48u)) return 0;
            q->transpose[i] = (int8_t)((int32_t)b[pos + 2u + i] - (extended ? 36 : 24));
        }
        pos += 8u;
    }
    if (pos + 2u <= room && b[pos] == 'F' && b[pos + 1u] == 'N') {
        if (pos + 8u > room) return 0;
        for (i = 0; i < NTRK; i++) {
            if (b[pos + 2u + i] > 100u) return 0;
            q->fine[i] = (int8_t)((int32_t)b[pos + 2u + i] - 50);
        }
        pos += 8u;
    }
    memset(q->drum_timing, 0, sizeof q->drum_timing);
    if (pos + 2u <= room && b[pos] == 'T' && b[pos + 1u] == 'D') {
        if (pos + 2u + NTRK > room) return 0;
        for (i = 0; i < NTRK; i++) if (b[pos + 2u + i] > 50u) return 0;
        memcpy(q->drum_timing, b + pos + 2u, NTRK);
        pos += 2u + NTRK;
    }
    if (pos + 2u <= room && b[pos] == 'Z' && b[pos + 1u] == 'N') {
        if (pos + 2u + sizeof q->zone > room) return 0;
        memcpy(q->zone, b + pos + 2u, sizeof q->zone);
        for (i = 0; i < NTRK; i++)
            if (q->zone[i][Z_NOTE_MIN] > 127u ||
                q->zone[i][Z_NOTE_MAX] > 127u ||
                q->zone[i][Z_NOTE_MIN] > q->zone[i][Z_NOTE_MAX] ||
                q->zone[i][Z_VEL_MIN] < 1u ||
                q->zone[i][Z_VEL_MIN] > q->zone[i][Z_VEL_MAX] ||
                q->zone[i][Z_VEL_MAX] > 127u)
                return 0; /* corrupted project, never load invalid boundaries */
        q->zone_on = 1u;
        pos += 2u + sizeof q->zone;
    }
    if (pos + 3u <= room && b[pos] == 'C' && b[pos + 1u] == 'M') {
        uint32_t count = b[pos + 2u];
        if (!count || count > CM_N || pos + 3u + count * CM_ROW_SIZE > room) return 0;
        pos += 3u;
        for (i = 0; i < count; i++) {
            const uint8_t *r = b + pos + i * CM_ROW_SIZE;
            if (r[0] > 127u || (r[1] >> 4) >= NTRK || r[2] >= NENGINES ||
                r[3] >= P_COUNT || (r[4] & ~7u) || r[5] > 127u || r[6] > 127u)
                return 0;
        }
        q->cm_count = (uint8_t)count;
        memcpy(q->cm_rows, b + pos, count * CM_ROW_SIZE);
        pos += count * CM_ROW_SIZE;
    }
    if (pos + 2u <= room && b[pos] == 'E' && b[pos + 1u] == 'Q') {
        if (pos + 6u > room) return 0;
        for (i = 0; i < 3u; i++) {
            if (b[pos + 2u + i] > 30u) return 0;
            q->eq_gain[i] = (int8_t)((int)b[pos + 2u + i] - 15);
        }
        if (b[pos + 5u] > 1u) return 0;
        q->eq_on = b[pos + 5u];
        q->eq_present = 1u;
        pos += 6u;
    }
    proj_new_tracks(q, nt);                             /* (a FUNC of fewer tracks: the rest at power-on) */
    for (t = nt; t < NTRK; t++)
        memcpy(q->fm6[t], FM6_INIT, FM6_PACKED);
    memcpy(q->pfx_lane, b + PROJC_PFX_OFF, sizeof q->pfx_lane);
    q->pfx_ltgt = b[PROJC_PFX_OFF + sizeof q->pfx_lane] > 2u ? 0u : b[PROJC_PFX_OFF + sizeof q->pfx_lane];
    for (i = 0; i < 4u; i++)
        q->macro[i] = b[PROJC_PFX_OFF + sizeof q->pfx_lane + 1u + i] & 127u;
    memcpy(q->dx, b + PROJC_DX_OFF, sizeof q->dx);
    if (!dx_kit_ok(q->dx)) return 0;
    if (!has_dx12) proj_dx12_clone(q);
    q->dx_mute = (uint16_t)((b[PROJC_DX_OFF + sizeof q->dx] & DXG_ALL) | b[PROJC_DX_OFF + sizeof q->dx + 1u] << 8);
    memcpy(q->dx_mot, b + PROJC_DX_OFF + sizeof q->dx + 3u, sizeof q->dx_mot);
    q->dx_tone = b[PROJC_DX_OFF + sizeof q->dx + 7u];
    q->dx_hands = b[PROJC_DX_OFF + sizeof q->dx] >> 4;   /* (0.7.9) */
    q->dx_mot[XM_RATE] = q->dx_mot[XM_RATE] > 8u ? 0u : q->dx_mot[XM_RATE];
    q->dx_mot[XM_DPTH] &= 127u;
    q->dx_mot[XM_SHPE] = q->dx_mot[XM_SHPE] > 4u ? 0u : q->dx_mot[XM_SHPE];
    q->dx_mot[XM_RAND] &= 127u;
    {
        char n[PROJ_NAME_LEN + 1u];
        memcpy(q->name, n, proj_name_get(n, b + PROJ_NAME_OFF));
    }
    q->parts = NPART;
    q->sum = proj_sum(q);
    return 1;
}
/* the motion of a FUN7 / FUN8 written with np parameters (np < P_COUNT: a FUN7 of 89 before the chord keys, every
 * FUN8 of 91 before the DRUM lane levels) -> today's ids: an event names a parameter id, and the ids from that
 * store's P_E0 (np - 8) on moved up with P_E0, as its values did (params_by_count); the ones below kept theirs. A
 * lock's bit 7 (MOTION_LOCK) stays: the id moves under it (a FUN8 / FUN7 of a 1.1 development build may hold
 * locks). 0: an id that store could not have named (np or more) */
static int proj_motion_ids(motion_store_t *m, uint32_t np)
{
    uint32_t i;
    for (i = 0; i < m->count && i < MOTION_MAX; i++) {
        uint32_t id = MOTION_ID(&m->event[i]);
        if (id >= np) return 0;
        if (np < P_COUNT && id >= np - 8u)
            m->event[i].param = (uint8_t)((m->event[i].param & MOTION_LOCK) | (P_E0 + id - (np - 8u)));
    }
    return 1;
}
/* a stored FUNA (st = PROJ_STORE_SIZE), FUN9 (PROJ_STORE_V9: no kit, the factory one), FUN8 (PROJ_STORE_V8: as FUN9,
 * its tail 64 bytes shorter) or FUN7 (PROJ_STORE_V7: no patches, the init one) */
static int proj_unpack(project_t *q, const uint8_t *b, uint32_t st)
{
    uint32_t pos = 68u, t, i, magic, size, sum, np = b[66], v7 = st == PROJ_STORE_V7;
    uint32_t vb = st == PROJ_STORE_SIZE, va = vb || st == PROJ_STORE_VA;   /* (va: FUNA or FUNB, the kit's layout) */
    uint32_t name_off = st - 4u - PROJ_NAME_LEN, fm6_off = name_off - PROJ_LT * FM6_PACKED;
    uint32_t end = v7 ? name_off : va ? fm6_off - PROJ_DX_SIZE : fm6_off;
    memcpy(&magic, b, 4); memcpy(&size, b + 4, 4); memcpy(&sum, b + st - 4u, 4);
    if (magic != (v7 ? PROJ_MAGIC_V7 : st == PROJ_STORE_V8 ? PROJ_MAGIC_V8 : st == PROJ_STORE_V9 ? PROJ_MAGIC_V9 :
                  st == PROJ_STORE_VA ? PROJ_MAGIC_VA : PROJ_MAGIC_VB) ||
        size != st || sum != proj_hash(b, st - 4u) ||
        np < 8u || np > P_COUNT || 68u + PROJ_LT * (np + 2u + NSTEP * 9u) + sizeof q->chain + sizeof q->motion > end)
        return 0;
    memset(q, 0, sizeof *q); q->magic = PROJ_MAGIC; q->size = sizeof *q;
    memcpy(q->g, b + 8, G_NSTORE * 2u); q->sel = b[62];
    for (i = G_NSTORE; i < G_COUNT; i++) {              /* the new globals: FUNB's (marker 1: the first five, 2: nine, 3: ten), */
        uint32_t gm = vb ? b[end - 48u + 37u] : 0u;     /* else their defaults */
        q->g[i] = gm && gm <= 3u && i < G_NSTORE + (gm == 1u ? 5u : gm == 2u ? 9u : 10u)
                      ? (int16_t)clamp((int32_t)b[end - 48u + 38u + i - G_NSTORE] - 64, GP[i].min, GP[i].max) : GP[i].def;
    }
    q->parts = b[63]; q->phys = b[64];
    if (v7 && (q->g[G_RTYPE] < 0 || q->g[G_RTYPE] > 1))   /* a FUN7 may still hold the old drum channel there */
        proj_rtype_room(q->g);
    for (t = 0; t < PROJ_LT; t++) {
        int16_t values[P_COUNT], def[P_COUNT];
        for (i = 0; i < np; i++) { if (b[pos] > 191u) return 0; values[i] = (int16_t)b[pos++] - 64; }
        q->t[t].engine = b[pos++]; q->t[t].preset = b[pos++];
        if (q->t[t].engine >= NENGINES) return 0;
        for (i = 0; i < P_COUNT; i++) def[i] = param_desc_of(q->t[t].engine, i)->def;
        params_by_count(q->t[t].p, values, np, def);
        for (i = 0; i < NSTEP; i++) {
            step_t *s = &q->t[t].step[i]; uint32_t meta;
            memcpy(s->note, b + pos, 4); pos += 4; meta = b[pos++];
            s->n = meta & 7u; s->time = (meta >> 3) & 3u; s->flags = (meta >> 5) & 3u;
            s->vel = b[pos] & 127u; meta |= (b[pos++] & 128u) << 1;      /* (RATCH bit 0 at bit 8 of meta) */
            s->hit = b[pos++]; s->acc = b[pos++];
            s->probability = b[pos] & 127u; meta |= (b[pos++] & 128u) << 2;   /* (bit 1 at bit 9) */
            if ((meta & 255u) > 127u || s->n > 4u || s->time > ST_REST || s->probability > 101u) return 0;
            for (uint32_t j = 0; j < 4u; j++) if (s->note[j] > 127u) return 0;
            if (s->acc & ~s->hit) return 0;
            step_set_ratchet(s, (meta >> 8) + 1u);
        }
    }
    memcpy(&q->chain, b + pos, sizeof q->chain); pos += sizeof q->chain;
    memcpy(&q->motion, b + pos, sizeof q->motion);
    if (!proj_motion_ids(&q->motion, np) || !chain_valid(&q->chain) || !motion_valid(&q->motion)) return 0;
    for (t = 0; t < NTRK; t++) {
        if (v7 || t >= PROJ_LT)
            memcpy(q->fm6[t], FM6_INIT, FM6_PACKED);
        else
            for (i = 0; i < FM6_PACKED; i++)
                q->fm6[t][i] = b[fm6_off + t * FM6_PACKED + i] & 0x7Fu;
    }
    memset(q->pfx_lane, 0, sizeof q->pfx_lane);
    q->pfx_ltgt = 0;
    memset(q->macro, 0, sizeof q->macro);
    if (va) {                                           /* the punch-in lane (JIANT's; a FUN9's spare is zeros) */
        uint32_t lo = end - 48u;
        memcpy(q->pfx_lane, b + lo, sizeof q->pfx_lane);
        q->pfx_ltgt = b[lo + sizeof q->pfx_lane] > 2u ? 0u : b[lo + sizeof q->pfx_lane];
        for (i = 0; i < 4u; i++)                        /* the macros (0 before them) */
            q->macro[i] = b[lo + sizeof q->pfx_lane + 1u + i] & 127u;
    }
    if (va) {                                           /* the DRUM-X kit (a broken one: not a project) */
        memcpy(q->dx, b + end, sizeof q->dx);
        if (!dx_kit_ok(q->dx)) return 0;
        q->dx_mute = (uint16_t)((b[end + sizeof q->dx] & DXG_ALL) | b[end + sizeof q->dx + 1u] << 8);
        memcpy(q->dx_mot, b + end + sizeof q->dx + 3u, sizeof q->dx_mot);
        q->dx_tone = b[end + sizeof q->dx + 7u];
        q->dx_hands = b[end + sizeof q->dx] >> 4;      /* (0.7.9) */
        q->dx_mot[XM_RATE] = q->dx_mot[XM_RATE] > 8u ? 0u : q->dx_mot[XM_RATE];   /* (out of range: off) */
        q->dx_mot[XM_DPTH] &= 127u;
        q->dx_mot[XM_SHPE] = q->dx_mot[XM_SHPE] > 4u ? 0u : q->dx_mot[XM_SHPE];
        q->dx_mot[XM_RAND] &= 127u;
    }
    if (!va || b[end + sizeof q->dx + 2u] < 1u || b[end + sizeof q->dx + 2u] > 4u)   /* written before SHIFT: */
        for (t = 0; t < PROJ_LT; t++)                      /* its chord keys are no offset */
            q->t[t].p[P_SOFS] = q->t[t].p[P_POFS] = 0;
    if (!va || b[end + sizeof q->dx + 2u] < 2u || b[end + sizeof q->dx + 2u] > 4u)   /* (JIANT) before FM: DRUM's E5 */
        for (t = 0; t < PROJ_LT; t++)                      /* was ACC: FM off */
            if (q->t[t].engine == ENGI_DRUM)
                q->t[t].p[P_E5] = 0;
    if (!va || b[end + sizeof q->dx + 2u] < 3u || b[end + sizeof q->dx + 2u] > 4u)   /* (JIANT 0.4) LOFI's, ANALOG's E
                                                         * values as today's */
        for (t = 0; t < PROJ_LT; t++)
            sound_v04(q->t[t].engine, &q->t[t].p[P_E0]);
    if (!va || b[end + sizeof q->dx + 2u] < 4u || b[end + sizeof q->dx + 2u] > 4u)   /* (0.5.4) a LOFI BYTE / FLOAT: E4 was
                                                         * the old CUT (MOTN as written: 64), E5 its RES (GRIT, DCY: 0) */
        for (t = 0; t < PROJ_LT; t++)
            if (q->t[t].engine == 3u && q->t[t].p[P_E1] >= 5)
                q->t[t].p[P_E4] = 64, q->t[t].p[P_E5] = 0;
    if (!va) {
        memcpy(q->dx, DX_KIT_DEF, sizeof q->dx);
        q->dx_mute = 0;
        memset(q->dx_mot, 0, sizeof q->dx_mot);
        q->dx_tone = 0;
        q->dx_hands = 0;
    }
    memset(q->dx_snd, 0, sizeof q->dx_snd);            /* (0.6.48: none before FUNC's block) */
    memset(q->dx_lay, 0, sizeof q->dx_lay);            /* (0.6.49: none: the kit as it sounded) */
    proj_dx12_clone(q);
    memset(q->fugue, 0, sizeof q->fugue);              /* (0.6.52) */
    proj_new_tracks(q, PROJ_LT);                       /* (JIANT 0.6: tracks 5, 6 their power-on sounds) */
    {
        char n[PROJ_NAME_LEN + 1u];
        memcpy(q->name, n, proj_name_get(n, b + name_off));
    }
    q->sum = proj_sum(q); proj_drums_to_part(q); proj_phys(q);
    return 1;
}

#ifndef PROJ_HOST
/* the GM drum part of a project of before 1.0 (proj_drums_to_part): DRUM's first kit, as a preset load sets it
 * (until 1.0.2 the SAMPLE engine's PERC set, retired since) */
static void proj_legacy_drums(track_t *t)
{
    static const uint8_t FX_DEF[4] = {0, 24, 28, 36};
    const preset_t *pr = &ENGINES[ENGI_DRUM]->presets[0];
    uint32_t i;
    t->eng_req = ENGI_DRUM;
    t->preset = 0;
    for (i = 0; i < P_E0; i++)
        if (!param_kept(i))
            t->p[i] = TP[i].def;
    for (i = 0; i < 8u; i++)
        t->p[P_E0 + i] = pr->e[i];
    t->p[P_ATK] = pr->env[0];
    t->p[P_DEC] = pr->env[1];
    t->p[P_SUS] = pr->env[2];
    t->p[P_REL] = pr->env[3];
    t->p[P_ED_FLT] = pr->fenv;
    t->p[P_VOICE] = PR_MONO(pr) ? V_LEGATO : V_POLY;
    for (i = 0; i < 4u; i++)
        t->p[P_DIST + i] = (int16_t)(pr->fx[i] ? pr->fx[i] - 1 : FX_DEF[i]);
}

static project_t proj_scratch __attribute__((section(".pool")));   /* (0.8.5: the pool again, LOWBUF full with the steps'
                                                         * lane modes; 0.6.78 .. 0.8.4 LOWBUF) */   /* decoded main-loop work, never audio ISR (0.6: pool) */
static char proj_name[PROJ_NAME_LEN + 1u]    /* the name of the music as it is now (loaded, saved, the editor's */
    __attribute__((section(".pool")));       /* runtime restore); "" = none. A save takes it unless one is given */
#define PROJ_NO_SLOT 0xFFu
static uint8_t proj_cur = PROJ_NO_SLOT;      /* the slot the music was loaded from or last saved to (a rename of it
                                              * renames the music too); PROJ_NO_SLOT none (the editor's restore) */
/* the flash object of section `slot` of the current song (storage.c: song 1 is the four project slots) */
#if FELUCCA_FLASH
static uint32_t proj_obj(uint32_t slot)
{
    return song_cur ? OBJ_SONG1 + (song_cur - 1u) * 4u + (slot & 3u) : OBJ_PROJECT0 + (slot & 3u);
}
#else
#define proj_obj(slot) (slot)                /* (no flash: nothing stored) */
#endif
static union {                               /* serialized main-loop work; no retained expansion */
    project_store_t s;
    uint8_t raw[3840];                         /* (the staging of a backup object, up to a storage object: editor_backup.c) */
} proj_wire_u __attribute__((section(".pool")));   /* (0.8.4: in the pool, was .bss; main loop only) */
#define proj_wire (proj_wire_u.s)
static uint8_t proj_wire_gen;                /* +1 whenever proj_wire is rewritten (a backup's runtime copy lives there) */

static void proj_steps(step_t *s, uint32_t e)   /* a loaded sequence (engine e's) stays inside its fixed fields */
{
    uint32_t i, j;
    for (i = 0; i < NSTEP; i++) {
        if (s[i].n > 4u) s[i].n = 4;
        if (s[i].time > ST_REST) s[i].time = ST_REST;
        for (j = 0; j < 4u; j++) s[i].note[j] &= 127u;
        s[i].acc &= s[i].hit;
        step_norm(&s[i], e == ENGI_DRUM);    /* (0.9.18) ARP SCALE, TOUCH, OCT: as what replaced them */
    }
}

/* an imported older format may hold values FUN7 cannot pack: keep them inside the fields and ranges */
static void proj_bound(project_t *q)
{
    uint32_t t, i;
    for (t = 0; t < NTRK; t++) {
        proj_steps(q->t[t].step, q->t[t].engine);
        for (i = 0; i < NSTEP; i++) {
            step_t *s = &q->t[t].step[i];
            s->flags &= 3u | SF_RATCH | SF_MFINE;
            s->vel &= 127u;
            if (s->probability > 101u) s->probability = 0;
        }
        for (i = 0; i < P_COUNT; i++) {
            const param_desc_t *d = param_desc_of(q->t[t].engine % NENGINES, i);
            q->t[t].p[i] = (int16_t)param_fit(d, q->t[t].p[i]);   /* (a retired KIT: the kit it plays) */
        }
    }
    q->sum = proj_sum(q);
}

#if FELUCCA_FLASH
/* slot from flash into RAM (format 7, or format 6 / 5 / 4 / 3 / 2 / 1 converted) */
static void proj_fetch(uint32_t slot)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    /* The new bank contains two MPR1 project sections per redundant sector.
     * A blank/corrupt section is never interpreted as an old FUN snapshot. */
    memset(proj_slot[slot & 3u].raw,0,MPR_MAX_RECORD);
    if(mprs_load((uint32_t)song_cur*4u+(slot&3u),
                 proj_slot[slot&3u].raw))
        memset(proj_slot[slot&3u].raw,0,MPR_MAX_RECORD);
    proj_wire_gen++;
    return;
#endif

    project_store_t *q = &proj_slot[slot & 3u];
    int n;
    proj_wire_gen++;
    n = st_load(proj_obj(slot), &proj_wire, sizeof proj_wire);
    if (!proj_import(&proj_scratch, &proj_wire, n))
        memset(q->raw, 0, 4);
    else {
        proj_bound(&proj_scratch);
        if (!proj_pack(q, &proj_scratch))
            memset(q->raw, 0, 4);
    }
}
#endif

static void project_capture(project_t *p)
{
    uint32_t i;
    uint32_t f = motion_guard();
    memset(p, 0, sizeof *p);
    p->magic = PROJ_MAGIC;
    p->size = sizeof *p;
    for (i = 0; i < G_COUNT; i++)
        p->g[i] = song.g[i];
    for (i = 0; i < 3u; i++) p->eq_gain[i] = (int8_t)clamp(global_eq_gain[i], -15, 15);
    p->eq_on = (uint8_t)!!global_eq_on;
    p->eq_present = 1u;
    p->g[G_DJF] = motion_djf_value();                   /* (0.9.1) the knob's, not what its automation set */
    p->sel = song.sel;
    p->parts = NPART;
    p->phys = PROJ_PHYS;
    p->chain = chain_config;
    for (i = 0; i < NTRK; i++) {
        for (uint32_t j = 0; j < P_COUNT; j++) p->t[i].p[j] = motion_base_value(&trk[i], j);
        p->t[i].engine = trk[i].eng_req;
        p->t[i].preset = trk[i].preset;
        memcpy(p->t[i].step, trk[i].step, sizeof trk[i].step);
        fm6_pack(fm6_patch[i], p->fm6[i]);
    }
    p->rx_on = 1u;
    for (i = 0; i < 6u; i++) p->rx[i] = (uint8_t)midi_rx_channel(i);
    memcpy(p->transpose, midi_transpose, sizeof p->transpose);
    memcpy(p->fine, midi_fine, sizeof p->fine);
    memcpy(p->drum_timing, drum_track_delay, sizeof p->drum_timing);
    p->zone_on = 1u;
    memcpy(p->zone, midi_zone, sizeof p->zone);
    memcpy(p->fixed_vel, midi_fixed_vel, sizeof p->fixed_vel);
    p->cm_count = cm_count;
    memcpy(p->cm_rows, cm_rows, sizeof cm_rows);
    p->motion = motion;
    memcpy(p->dx, dx_kit, sizeof p->dx);
    memcpy(p->dx12, dx_kit12, sizeof p->dx12);
    for (i = 0; i < NPART; i++) {
        uint32_t lane;
        if (trk[i].eng_req == ENGI_DRUMLAB) drumlab_kit_ensure(&trk[i]);
        for (lane = 0; lane < 12u; lane++)
            p->lab_kind[i][lane] = trk[i].eng_req == ENGI_DRUMLAB ?
                drumlab_kit[i][lane].kind : drumlab_default_kind(lane);
        for (lane = 0; lane < 12u; lane++)
            if (p->lab_kind[i][lane] != drumlab_default_kind(lane)) {
                p->lab_type_present[i] = 1u;
                break;
            }
        p->lab_mask[i] = trk[i].eng_req == ENGI_DRUMLAB ? drumlab_kit_dirty[i] :
                         trk[i].eng_req == ENGI_DRUMAC ? ac_dirty[i] :
                          trk[i].eng_req == ENGI_DRUMIND ? ind_dirty[i] : 0u;
        p->lab_note_on[i] = (trk[i].eng_req == ENGI_DRUMLAB || trk[i].eng_req == ENGI_DRUMAC || trk[i].eng_req == ENGI_DRUMIND) ? drumlab_midi_custom[i] : 0u;
        if (p->lab_note_on[i])
            memcpy(p->lab_note[i], drumlab_midi_note[i], 12u);
        p->dx_note_on[i] = trk[i].eng_req == ENGI_DRUM ? drum_midi_custom[i] : 0u;
        if (p->dx_note_on[i])
            memcpy(p->dx_note[i], drum_midi_note[i], 12u);
        if (trk[i].eng_req == ENGI_DRUM || trk[i].eng_req == ENGI_DRUMLAB ||
            trk[i].eng_req == ENGI_DRUMAC || trk[i].eng_req == ENGI_DRUMIND)
            memcpy(p->pad_pan[i], drum_pad_pan[i], 12u);
        if (trk[i].eng_req == ENGI_DRUM || trk[i].eng_req == ENGI_DRUMLAB ||
            trk[i].eng_req == ENGI_DRUMAC || trk[i].eng_req == ENGI_DRUMIND)
            memcpy(p->pad_pitch[i], drum_pad_pitch[i], 12u);
        if (trk[i].eng_req == ENGI_DRUM || trk[i].eng_req == ENGI_DRUMLAB ||
            trk[i].eng_req == ENGI_DRUMAC || trk[i].eng_req == ENGI_DRUMIND)
            memcpy(p->pad_timing[i], drum_pad_delay[i], 12u);
        memcpy(p->perf_curve[i], drum_perf_curve[i], 12u);
        memcpy(p->perf_sound[i], drum_perf_sound[i], 12u);
        memcpy(p->perf_choke[i], drum_perf_choke[i], 12u);
        memcpy(p->perf_retrigger[i], drum_retrigger[i], 12u);
        if (trk[i].eng_req == ENGI_DRUMLAB || trk[i].eng_req == ENGI_DRUMAC || trk[i].eng_req == ENGI_DRUMIND) {
            drumlab_global_ensure(i);
            memcpy(p->lab_global[i], drumlab_global[i], 8u);
        } else for (uint32_t j = 0; j < 8u; j++) p->lab_global[i][j] = 100u;
        if (!p->lab_mask[i]) continue;
        if (trk[i].eng_req == ENGI_DRUMIND) {
            ind_patch_ensure(&trk[i]);
            for (lane = 0; lane < IND_NPAD; lane++)
                if (p->lab_mask[i] & (1u << lane)) {
                    memcpy(p->lab_patch[i][lane], ind_patch[i][lane], 8u);
                    p->lab_patch[i][lane][8] = ind_override[i][lane];
                    p->lab_patch[i][lane][9] = 0u;
                }
        } else if (trk[i].eng_req == ENGI_DRUMAC) {
            ac_patch_ensure(&trk[i]);
            for (lane = 0; lane < AC_NPAD; lane++)
                if (p->lab_mask[i] & (1u << lane)) {
                    memcpy(p->lab_patch[i][lane], ac_patch[i][lane], 8u);
                    p->lab_patch[i][lane][8] = ac_override[i][lane] & 127u;
                    p->lab_patch[i][lane][9] = ac_override[i][lane] >> 7;
                }
        } else {
            drumlab_kit_ensure(&trk[i]);
            for (lane = 0; lane < 12u; lane++)
                if (p->lab_mask[i] & (1u << lane))
                    memcpy(p->lab_patch[i][lane], &drumlab_kit[i][lane].pitch, 10u);
        }
    }
    memcpy(p->dx_snd12, dx_snd12, sizeof p->dx_snd12);
    memcpy(p->dx_lay12, dx_lay12, sizeof p->dx_lay12);
    p->dx_mute = dx_mute;
    memcpy(p->dx_mot, dx_mot, sizeof p->dx_mot);
    p->dx_tone = dx_tone;
    p->dx_hands = dx_hands;                             /* (0.7.9) */
    memcpy(p->dx_snd, dx_snd, sizeof p->dx_snd);        /* (0.6.48) */
    memcpy(p->dx_lay, dx_lay, sizeof p->dx_lay);        /* (0.6.49) */
    {                                                   /* (0.6.52) FUGUE */
        uint32_t a, h;
        for (a = 0; a < NTRK; a++)
            for (h = 0; h < FG_HEADS; h++) {
                p->fugue[a][h][0] = (uint8_t)(fg_set[a][h].rate | fg_set[a][h].dir << 4);
                p->fugue[a][h][1] = (uint8_t)fg_set[a][h].ivl;
            }
    }
    memcpy(p->pfx_lane, pfx_lane, sizeof p->pfx_lane);
    p->pfx_ltgt = pfx_ltgt;
    memcpy(p->macro, macro_v, sizeof p->macro);
    for (i = 0; i < NTRK; i++)                          /* (0.8.5) VOICE's lyrics */
        memcpy(p->lyr[i], lyr_get(i), LYR_LEN);
    motion_unguard(f);
    memcpy(p->name, proj_name, str_len(proj_name));
    p->sum = proj_sum(p);
}

/* Snapshot exactly the values packed into the successfully saved section.
 * motion_base_value may differ from the live parameter during automation. */
static void random_saved_project(const project_t *p, uint32_t slot)
{
    uint32_t k, i;
    for (k = 0; k < 3u; k++) {
        random_baseline_valid[k] = 0u;
        for (i = 0; i < P_COUNT; i++)
            random_baseline[k][i] = p->t[k].p[i];
        random_baseline_engine[k] = p->t[k].engine;
        random_variation_active[k] = 0u;
        RING_PUBLISH();
        random_baseline_valid[k] = 1u;
    }
    random_reset_pending = 0u;
}
static void random_saved_live(uint32_t slot)
{
    uint32_t k;
    (void)slot;
    for (k = 0; k < 3u; k++) {
        random_baseline_valid[k] = 0u;
        random_variation_active[k] = 0u;
        random_capture_track(k);
    }
    random_reset_pending = 0u;
}

#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
#include "project_refs_live.c" /* clean-break project SAVE/LOAD, physical writes independently gated */
#include "project_refs_init.c" /* one-time sector migration reset, separately disabled */
#endif

/* the music as it is now -> slot, named `name` (0: the current name; "" none); 0 saved, nonzero refused or failed.
 * The current name becomes the saved one */
static int project_save_as(uint32_t slot, const char *name)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_live_save(slot,name);
#endif

    project_t *p = &proj_scratch;
    if (transport_busy()) {                            /* a flash erase silences the audio and stalls the */
        ui_message("STOP TO SAVE");                     /* sequencer (storage_hw.c): only while stopped */
        return 1;
    }
    project_capture(p);
    if (name) {
        memset(p->name, 0, sizeof p->name);
        memcpy(p->name, name, str_len(name) < PROJ_NAME_LEN ? str_len(name) : PROJ_NAME_LEN);
    }
    proj_wire_gen++;
    if (!proj_pack(&proj_wire, p)) { ui_message(proj_full ? "SECTION FULL" : "SAVE FORMAT ERROR"); return 2; }

#if FELUCCA_FLASH
    if (flash_ok) {
        if (st_save(proj_obj(slot), &proj_wire, sizeof proj_wire)) {
            ui_message("SAVE ERROR");
            return 2;
        }
        memcpy(&proj_slot[slot & 3u], &proj_wire, sizeof proj_wire);
        proj_name_get(proj_name, (const uint8_t *)p->name);
        proj_cur = (uint8_t)(slot & 3u);
        live.cur = (int8_t)(slot & 3u);                 /* (0.6.12: the section playing, SAVE > PROJECT shows it) */
        live.dirty &= (uint8_t)~(1u << (slot & 3u));    /* (stored in flash now) */
        random_saved_project(p, slot);
        ui_message("SAVED");
        return 0;
    }
#endif
    memcpy(&proj_slot[slot & 3u], &proj_wire, sizeof proj_wire);
    proj_name_get(proj_name, (const uint8_t *)p->name);
    proj_cur = (uint8_t)(slot & 3u);
    live.cur = (int8_t)(slot & 3u);
    random_saved_project(p, slot);
    ui_message("SAVED (NO FLASH)");
    return 0;
}
/* Clear only the selected section of the current song. Persist an invalid
 * zeroed store so the slot stays empty across reboot and flash reload. */
static int project_clear_slot(uint32_t slot)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_live_clear(slot);
#endif

    if (slot >= 4u) return 1;
    if (transport_busy()) { ui_message("STOP TO CLEAR"); return 1; }
#if FELUCCA_FLASH
    if (flash_ok) {
        memset(&proj_wire, 0, sizeof proj_wire);
        proj_wire_gen++;
        if (st_save(proj_obj(slot), &proj_wire, sizeof proj_wire)) {
            ui_message("CLEAR ERROR");
            return 1;
        }
    }
#endif
    memset(&proj_slot[slot], 0, sizeof proj_slot[slot]);
    /* Removing a stored slot must not affect the current sound's variation. */
    live.dirty &= (uint8_t)~(1u << slot);
    if (proj_cur == slot) proj_cur = PROJ_NO_SLOT;
    ui_message("PROJECT SLOT CLEARED");
    ui.force = 1u;
    return 0;
}
static int project_save(uint32_t slot) { return project_save_as(slot, 0); }
static void project_cur_name(char *b) { str_cpy(b, proj_name, PROJ_NAME_LEN + 1u); }   /* b: 13 bytes */

/* slot's name -> b (PROJ_NAME_LEN + 1 bytes); 0 = an empty slot (b ""). Uses proj_scratch */
static int project_name(uint32_t slot, char *b)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_live_name(slot&3u,b);
#endif

    b[0] = 0;
    if (!proj_import(&proj_scratch, &proj_slot[slot & 3u], sizeof(project_store_t)))
        return 0;
    proj_name_get(b, (const uint8_t *)proj_scratch.name);
    return 1;
}

/* a stored project renamed in place (nothing else of it changes; the music playing is not touched, but the slot
 * it was loaded from / saved to: its name is the new one, the next SAVE's prefill): 0 done, 1 refused (playing,
 * an empty slot), 2 failed (the slot as it was) */
static int project_rename(uint32_t slot, const char *name)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_live_rename(slot&3u,name);
#endif

    project_t *p = &proj_scratch;
    if (transport_busy()) {
        ui_message("STOP TO SAVE");
        return 1;
    }
    if (!proj_import(p, &proj_slot[slot & 3u], sizeof(project_store_t))) {
        ui_message("EMPTY SLOT");
        return 1;
    }
    memset(p->name, 0, sizeof p->name);
    memcpy(p->name, name, str_len(name) < PROJ_NAME_LEN ? str_len(name) : PROJ_NAME_LEN);
    proj_wire_gen++;
    if (!proj_pack(&proj_wire, p)) { ui_message(proj_full ? "SECTION FULL" : "SAVE FORMAT ERROR"); return 2; }
#if FELUCCA_FLASH
    if (flash_ok && st_save(proj_obj(slot), &proj_wire, sizeof proj_wire)) {
        ui_message("SAVE ERROR");
        return 2;
    }
#endif
    memcpy(&proj_slot[slot & 3u], &proj_wire, sizeof proj_wire);
    if (proj_cur == (slot & 3u))
        proj_name_get(proj_name, (const uint8_t *)p->name);
#if FELUCCA_FLASH
    if (flash_ok) { ui_message("RENAMED"); return 0; }
#endif
    ui_message("RENAMED (NO FLASH)");
    return 0;
}

/* the section to RECALL from: the one playing (stored or jumped to), else the slot the music was loaded from or
 * saved to; -1 none (or that slot empty) */
static int project_recall_slot(void)
{
    int s = live.cur >= 0 ? live.cur : proj_cur < 4u ? (int)proj_cur : -1;
    return s >= 0 && project_used((uint32_t)s) ? s : -1;
}

/* EDIT layer RECALL (JIANT): track k's sound as section slot stored it, the safe state to come back to: its engine
 * and sound (the parameters a sound load sets: not LEVEL PAN MUTE, the pattern's, the SLICER: param_kept), its FM6
 * patch; a DRUM track also the section's DRUM-X kit. The steps and the motion stay. 0 done, 1 nothing stored there */
static void sound_put(project_t *p, uint32_t k);
static int project_recall_sound(uint32_t slot, uint32_t k)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_live_recall_sound(slot,k);
#endif

    project_t *p = &proj_scratch;
    if (slot > 3u || !proj_import(p, &proj_slot[slot], sizeof(project_store_t)) || !proj_ok(p) || !proj_engines_ok(p))
        return 1;
    sound_put(p, k);
    if (k < 3u) {
        random_baseline_valid[k] = 0u;
        random_variation_active[k] = 0u;
        random_capture_track(k);
    }
    return 0;
}
/* track k's sound (engine, sound parameters, FM6 patch; DRUM: the DRUM-X kit) from project p; the rest plays on */
static void sound_put(project_t *p, uint32_t k)
{
    track_t *t = &trk[k % NTRK];
    const proj_trk_t *s;
    uint32_t i, e;
#if !MASHINA_SYNTH_ONLY
    proj_phys(p);
    proj_perc(p);
    proj_phys_gone(p);
#endif
    s = &p->t[k % NTRK];
    e = s->engine;
    load_begin(t, LOAD_SOUND);
    panic_req |= (uint8_t)(1u << (k % NTRK));
    fm1_irq_off();
    t->eng_req = (uint8_t)e;
    t->user = 0;
    t->preset = (uint8_t)(ENGINES[e]->npresets ? (s->preset >= PROJ_DEF_KEEP ? 0u : s->preset) % ENGINES[e]->npresets : 0u);
    for (i = 0; i < P_COUNT; i++)
        if (!param_kept(i))
            t->p[i] = (int16_t)param_fit(param_desc_of(e, i), s->p[i]);
    {
        uint8_t v[FP_SIZE + 1u];
        fm6_unpack(p->fm6[k % NTRK], v);
        fm6_set_patch(k % NTRK, v);
        fm6_adopt(k % NTRK);
    }
    if (e == ENGI_DRUM) {
        memcpy(dx_kit, dx_kit_ok(p->dx) ? p->dx : DX_KIT_DEF, sizeof dx_kit);
        memcpy(dx_kit12, p->dx12, sizeof dx_kit12);
        memcpy(dx_snd12, p->dx_snd12, sizeof dx_snd12);
        memcpy(dx_lay12, p->dx_lay12, sizeof dx_lay12);
        memcpy(dx_mot, p->dx_mot, sizeof dx_mot);
        dx_tone = p->dx_tone;
        dx_hands = p->dx_hands & 15u;
        memcpy(dx_snd, p->dx_snd, sizeof dx_snd);
        memcpy(dx_lay, p->dx_lay, sizeof dx_lay);
    }
    if (e == ENGI_DRUMAC || e == ENGI_DRUMIND) {
        uint32_t ti = k % NTRK;
        drumlab_midi_custom[ti] = p->lab_note_on[ti];
        if (drumlab_midi_custom[ti])
            memcpy(drumlab_midi_note[ti], p->lab_note[ti], 12u);
    }
    if (e == ENGI_DRUMLAB) {
        uint32_t lane, ti = k % NTRK;
        memcpy(drumlab_global[ti], p->lab_global[ti], 8u);
        drumlab_global_ready[ti] = 1u;
        drumlab_midi_custom[ti] = p->lab_note_on[ti];
        if (drumlab_midi_custom[ti])
            memcpy(drumlab_midi_note[ti], p->lab_note[ti], 12u);
        drumlab_kit_ready[ti] = 0;
        drumlab_kit_dirty[ti] = p->lab_mask[ti];
        drumlab_kit_ensure(t);
        for (lane = 0; lane < 12u; lane++)
            if (p->lab_mask[ti] & (1u << lane))
                memcpy(&drumlab_kit[ti][lane].pitch, p->lab_patch[ti][lane], 10u);
        for (lane = 0; lane < 12u; lane++)
            drumlab_kit[ti][lane].kind = p->lab_type_present[ti] ?
                p->lab_kind[ti][lane] : drumlab_default_kind(lane);
    }
    if (e == ENGI_DRUMIND) {
        uint32_t ti = k % NTRK, lane;
        ind_patch_reset(t);
        memcpy(drumlab_global[ti], p->lab_global[ti], 8u);
        drumlab_global_ready[ti] = 1u;
        ind_patch_ensure(t);
        for (lane = 0; lane < IND_NPAD; lane++)
            if (p->lab_mask[ti] & (1u << lane)) {
                memcpy(ind_patch[ti][lane], p->lab_patch[ti][lane], 8u);
                ind_override[ti][lane] = p->lab_patch[ti][lane][8];
                ind_dirty[ti] |= (uint16_t)(1u << lane);
            }
    }
    if (e == ENGI_DRUMAC) {
        uint32_t ti = k % NTRK, lane;
        ac_patch_reset(t);
        memcpy(drumlab_global[ti], p->lab_global[ti], 8u);
        drumlab_global_ready[ti] = 1u;
        ac_patch_ensure(t);
        for (lane = 0; lane < AC_NPAD; lane++)
            if (p->lab_mask[ti] & (1u << lane)) {
                memcpy(ac_patch[ti][lane], p->lab_patch[ti][lane], 8u);
                ac_override[ti][lane] = (uint8_t)(p->lab_patch[ti][lane][8] |
                                        (p->lab_patch[ti][lane][9] << 7));
                ac_dirty[ti] |= (uint16_t)(1u << lane);
            }
    }
    if (e == ENGI_DRUM) {
        uint32_t ti = k % NTRK;
        drum_midi_custom[ti] = p->dx_note_on[ti];
        if (drum_midi_custom[ti])
            memcpy(drum_midi_note[ti], p->dx_note[ti], 12u);
    }
    memcpy(drum_pad_pan[k % NTRK], p->pad_pan[k % NTRK], 12u);
    memcpy(drum_pad_pitch[k % NTRK], p->pad_pitch[k % NTRK], 12u);
    memcpy(drum_pad_delay[k % NTRK], p->pad_timing[k % NTRK], 12u);
    memcpy(drum_perf_curve[k % NTRK], p->perf_curve[k % NTRK], 12u);
    memcpy(drum_perf_sound[k % NTRK], p->perf_sound[k % NTRK], 12u);
    memcpy(drum_perf_choke[k % NTRK], p->perf_choke[k % NTRK], 12u);
    memcpy(drum_retrigger[k % NTRK], p->perf_retrigger[k % NTRK], 12u);
    fm1_irq_on();
    if (t == TSEL)
        sync_reload = 1;
    load_end(t);
    ui.force = 1;
}

/* LIVE PROJECT RECALL: validate before stopping any voices. An unoccupied
 * slot intentionally selects silence; malformed nonempty data is rejected.
 * This never changes the current project slot or writes to flash. */
static uint8_t live_recall_muted, live_recall_mutes[NTRK];
static int project_live_sounds(uint32_t slot)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    if(slot>=4u)return 2;
    if(mpr_slot_used(slot)){
        if(mpr_live_load(slot))return 2;
        live_recall_muted=0;
        ui_message("LIVE: SECTION LOADED");
        return 0;
    }
    if(proj_slot[slot].raw[0] || proj_slot[slot].raw[1] ||
       proj_slot[slot].raw[2] || proj_slot[slot].raw[3])return 2;
    /* Empty section is a deliberate mute, not an excuse to play the last
     * project's stale track sounds. Match the existing hard-stop behavior. */
    fm1_irq_off();
    for(uint32_t k=0;k<NTRK;k++){
        track_t *t=&trk[k];
        midi_silence_track(k);
        for(uint32_t v=0;v<NVOICE;v++){
            t->v[v].active=t->v[v].gate=t->v[v].stage=0;
            t->v[v].env=t->v[v].env_out=0;
        }
        if(!live_recall_muted)live_recall_mutes[k]=(uint8_t)t->p[P_MUTE];
        t->p[P_MUTE]=1;
    }
    fm1_irq_on();
    live_recall_muted=1;
    ui_message("LIVE: EMPTY / MUTE");
    return 1;
#endif

    project_t *p = &proj_scratch;
    uint32_t k;
    int empty;
    if (slot >= 4u) return 2;
#if FELUCCA_FLASH
    if (flash_ok && !proj_import(p, &proj_slot[slot], sizeof(project_store_t)))
        proj_fetch(slot);
#endif
    /* A cleared slot has no format header. Any other failed import is an error. */
    empty = proj_slot[slot].raw[0] == 0 && proj_slot[slot].raw[1] == 0 &&
            proj_slot[slot].raw[2] == 0 && proj_slot[slot].raw[3] == 0;
    if (!empty && (!proj_import(p, &proj_slot[slot], sizeof(project_store_t)) ||
                   !proj_ok(p) || !proj_engines_ok(p)))
        return 2;
    if (!empty)
        proj_bound(p);
    /* Hard stop is synchronous, not a Note Off or a queued panic fade. */
    fm1_irq_off();
    for (k = 0; k < NTRK; k++) {
        uint32_t v;
        track_t *t = &trk[k];
        midi_silence_track(k);
        for (v = 0; v < NVOICE; v++) {
            t->v[v].active = t->v[v].gate = t->v[v].stage = 0;
            t->v[v].env = t->v[v].env_out = 0;
        }
        t->xf_on = t->xf = t->xf_len = t->xf_dip = 0;
        t->xin = t->xin_len = t->xp_n = 0;
    }
    fm1_irq_on();
    /* A temporary mute is required for empty slots: new notes must remain
     * silent, but recalling a saved project must restore the live mix. */
    if (empty) {
        for (k = 0; k < NTRK; k++) {
            if (!live_recall_muted)
                live_recall_mutes[k] = (uint8_t)trk[k].p[P_MUTE];
            trk[k].p[P_MUTE] = 1;
        }
        live_recall_muted = 1;
        ui_message("LIVE: EMPTY / MUTE");
    } else {
        if (live_recall_muted)
            for (k = 0; k < NTRK; k++)
                trk[k].p[P_MUTE] = live_recall_mutes[k];
        live_recall_muted = 0;
        for (k = 0; k < NTRK; k++)
            sound_put(p, k);
        ui_message("LIVE: SOUNDS LOADED");
    }
    if (!empty) random_saved_live(slot);
    ui.force = 1;
    return empty ? 1 : 0;
}

/* (0.6.52) a section's FUGUE settings into the heads' (fugue.c fg_set) */
static void fg_load(const project_t *p)
{
    uint32_t a, h;
    for (a = 0; a < NTRK; a++)
        for (h = 0; h < FG_HEADS; h++) {
            uint32_t r = p->fugue[a][h][0] & 15u;
            fg_set[a][h].rate = (uint8_t)(r < FG_NRATE ? r : 0u);
            fg_set[a][h].dir = (uint8_t)((p->fugue[a][h][0] >> 4) & 3u);
            fg_set[a][h].ivl = (int8_t)clamp((int32_t)(int8_t)p->fugue[a][h][1], -14, 14);
        }
}
static uint8_t proj_lfo_keep;                          /* (0.9.18) song_main.c section_load (a song's next section), undo_do: the
                                                         * music going on: the LFOs' FADE not again */
static int project_restore_runtime(const project_t *input)
{
    project_t *p = &proj_scratch;
    uint32_t i, k;
    if (!proj_ok(input) || !proj_engines_ok(input)) return 1;
    if (p != input) memcpy(p, input, sizeof *p);
#if !MASHINA_SYNTH_ONLY
    proj_drums_to_part(p);
    proj_phys(p);
    proj_perc(p);
    proj_phys_gone(p);
#endif
    transport_req = 2;
    panic_req = (1u << NTRK) - 1u;
    fm1_irq_off();                                      /* the audio ISR must not see half a project */
    seq_stop();
    transport_req = 0;
    /* Legacy projects have no RX block: leave the existing global channels alone. */
    for (i = 0; i < 3u; i++) global_eq_gain[i] = p->eq_present ? p->eq_gain[i] : 0;
    global_eq_on = p->eq_present ? p->eq_on : 1;
    if (p->rx_on) memcpy(midi_rx, p->rx, sizeof p->rx);
    memcpy(midi_transpose, p->transpose, sizeof midi_transpose);
    memcpy(midi_fine, p->fine, sizeof midi_fine);
    memcpy(drum_track_delay, p->drum_timing, sizeof drum_track_delay);
    if (p->zone_on) memcpy(midi_zone, p->zone, sizeof midi_zone);
    else midi_zone_reset();
    memcpy(midi_fixed_vel, p->fixed_vel, sizeof midi_fixed_vel);
    cm_count = p->cm_count;
    memcpy(cm_rows, p->cm_rows, sizeof cm_rows);
    chain.ended = 0;                                    /* (a song stopped by this load: the load wins, song_poll keeps out) */
    memcpy(dx_kit, dx_kit_ok(p->dx) ? p->dx : DX_KIT_DEF, sizeof dx_kit);   /* (the section's DRUM-X kit) */
    memcpy(dx_kit12, p->dx12, sizeof dx_kit12);
    memcpy(dx_snd12, p->dx_snd12, sizeof dx_snd12);
    memcpy(dx_lay12, p->dx_lay12, sizeof dx_lay12);
    dx_mute_set(p->dx_mute);
    memcpy(dx_mot, p->dx_mot, sizeof dx_mot);           /* (0.5.1: the kit's X-MOD) */
    dx_tone = p->dx_tone;                               /* (0.6.36: its TONE) */
    dx_hands = p->dx_hands & 15u;                       /* (0.7.9: its HANDS) */
    memcpy(dx_snd, p->dx_snd, sizeof dx_snd);           /* (0.6.48: its SENDs) */
    memcpy(dx_lay, p->dx_lay, sizeof dx_lay);           /* (0.6.49: its LAYERs) */
    fg_load(p);                                         /* (0.6.52: its FUGUE) */
    memcpy(pfx_lane, p->pfx_lane, sizeof pfx_lane);    /* (the section's punch-in lane) */
    pfx_ltgt = p->pfx_ltgt > 2u ? 0u : p->pfx_ltgt;
    for (i = 0; i < 4u; i++)
        macro_v[i] = p->macro[i] & 127u;            /* (the macros: a load sets them; a section jump keeps them) */
    for (k = 0; k < NTRK; k++) {                        /* (0.8.5) VOICE's lyrics (none: an older project) */
        char ly[LYR_LEN];
        memcpy(ly, p->lyr[k], LYR_LEN);
        ly[proj_lyr_len(ly)] = 0;
        lyr_set(k, ly);
    }
                                                        /* (the rows are the song's, not a section's: kept) */
    motion = p->motion;
    memset(motion_active, 0, sizeof motion_active);
    motion_base_valid = 0;
    ui.song_row = 0;
    for (i = 0; i < G_COUNT; i++)
        if (i != G_SLOT && i != G_LOAD && i != G_SAVE)
            song.g[i] = (int16_t)clamp(p->g[i], GP[i].min, GP[i].max);
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        const proj_trk_t *s = &p->t[k];
        uint32_t e = s->engine;                         /* (< NENGINES: proj_engines_ok) */
        t->eng_req = (uint8_t)e;
        t->user = 0;                                    /* (no user preset slot is saved) */
        for (i = 0; i < P_COUNT; i++) {                 /* every value back inside its range (param_fit) */
            const param_desc_t *d = param_desc_of(e, i);
            t->p[i] = (int16_t)param_fit(d, s->p[i]);
        }
        {   /* Legacy HUMAN amounts normalize to one shared value. */
            int16_t m = t->p[P_HVEL];
            if (t->p[P_HTIM] < m) m = t->p[P_HTIM];
            if (t->p[P_HGAT] < m) m = t->p[P_HGAT];
            t->p[P_HVEL] = m;
            t->p[P_HTIM] = t->p[P_HGAT] = 127;
        }
        t->preset = (uint8_t)(ENGINES[e]->npresets ? (s->preset >= PROJ_DEF_KEEP ? 0u : s->preset) % ENGINES[e]->npresets : 0u);
        memcpy(t->step, s->step, sizeof t->step);
        proj_steps(t->step, e);
        {   /* the project's own FM6 patch, never reloaded from SLOT: F n if it is that factory patch, else OWN */
            uint8_t v[FP_SIZE + 1u];
            fm6_unpack(p->fm6[k], v);
            fm6_set_patch(k, v);
            fm6_adopt(k);
        }
    }
    for (k = 0; k < NTRK; k++) {                       /* Stage 20B: independent DRUM-LAB patches */
        uint32_t lane;
        memcpy(drum_pad_pan[k], p->pad_pan[k], 12u);
        memcpy(drum_pad_pitch[k], p->pad_pitch[k], 12u);
        memcpy(drum_pad_delay[k], p->pad_timing[k], 12u);
        memcpy(drum_perf_curve[k], p->perf_curve[k], 12u);
        memcpy(drum_perf_sound[k], p->perf_sound[k], 12u);
        memcpy(drum_perf_choke[k], p->perf_choke[k], 12u);
        memcpy(drum_retrigger[k], p->perf_retrigger[k], 12u);
        memcpy(drumlab_global[k], p->lab_global[k], 8u);
        drumlab_global_ready[k] = 1u;
        drum_midi_custom[k] = p->t[k].engine == ENGI_DRUM ? p->dx_note_on[k] : 0u;
        if (drum_midi_custom[k])
            memcpy(drum_midi_note[k], p->dx_note[k], 12u);
        drumlab_midi_custom[k] = (p->t[k].engine == ENGI_DRUMLAB || p->t[k].engine == ENGI_DRUMAC || p->t[k].engine == ENGI_DRUMIND) ? p->lab_note_on[k] : 0u;
        if (drumlab_midi_custom[k])
            memcpy(drumlab_midi_note[k], p->lab_note[k], 12u);
        drumlab_kit_ready[k] = 0;
        drumlab_kit_dirty[k] = p->t[k].engine == ENGI_DRUMLAB ? p->lab_mask[k] : 0u;
        if (p->t[k].engine == ENGI_DRUMIND) {
            ind_patch_reset(&trk[k]);
            ind_patch_ensure(&trk[k]);
            for (lane = 0; lane < IND_NPAD; lane++)
                if (p->lab_mask[k] & (1u << lane)) {
                    memcpy(ind_patch[k][lane], p->lab_patch[k][lane], 8u);
                    ind_override[k][lane] = p->lab_patch[k][lane][8];
                    ind_dirty[k] |= (uint16_t)(1u << lane);
                }
            continue;
        }
        if (p->t[k].engine == ENGI_DRUMAC) {
            ac_patch_reset(&trk[k]);
            ac_patch_ensure(&trk[k]);
            for (lane = 0; lane < AC_NPAD; lane++)
                if (p->lab_mask[k] & (1u << lane)) {
                    memcpy(ac_patch[k][lane], p->lab_patch[k][lane], 8u);
                    ac_override[k][lane] = (uint8_t)(p->lab_patch[k][lane][8] |
                                           (p->lab_patch[k][lane][9] << 7));
                    ac_dirty[k] |= (uint16_t)(1u << lane);
                }
            continue;
        }
        if (p->t[k].engine != ENGI_DRUMLAB) continue;
        drumlab_kit_ensure(&trk[k]);
        for (lane = 0; lane < 12u; lane++)
            if (p->lab_mask[k] & (1u << lane))
                memcpy(&drumlab_kit[k][lane].pitch, p->lab_patch[k][lane], 10u);
        for (lane = 0; lane < 12u; lane++)
            drumlab_kit[k][lane].kind = p->lab_type_present[k] ?
                p->lab_kind[k][lane] : drumlab_default_kind(lane);
    }
    song.sel = (uint8_t)(p->sel < NTRK ? p->sel : 0u);
    if (!proj_lfo_keep)
        lfo_fade_restart((1u << NTRK) - 1u);            /* (0.9.18) the LFOs' FADE from 0 (MODE FREE: only now) */
    fm1_irq_on();
    proj_name_get(proj_name, (const uint8_t *)p->name);
    proj_cur = PROJ_NO_SLOT;                            /* (project_load: its slot) */
    load_depth++;                                       /* (ui.c) these loads are the project's, not the user's */
    for (k = 0; k < NTRK; k++) {                        /* the power-on sounds: format 1 (tracks 2..4), old drums */
        track_t *t = &trk[k];
        int16_t keep[P_COUNT];
        if (p->t[k].preset == PROJ_DEF_SOUND) {
            apply_preset_to(t, TRK_OLD[k][1]);          /* (0.9.9: 0.9.8's power-on sound, engines.c TRK_OLD) */
            track_defaults_steps(t);
        } else if (p->t[k].preset == PROJ_DEF_KEEP) {   /* the steps, LEVEL PAN MUTE, LEN DIV SWING GATE kept */
            memcpy(keep, t->p, sizeof keep);
            fm1_irq_off();                           /* publish the legacy sound as one bounded parameter batch */
            proj_legacy_drums(t);                     /* (keeps the SLICER: param_kept) */
            t->p[P_REV] = keep[P_REV];                  /* and the drums' reverb send */
            for (i = P_AMODE; i <= P_TRANS; i++)        /* the drum part had no arp or scale */
                t->p[i] = TP[i].def;
            fm1_irq_on();
        }
        pat_sig[k] = ~steps_sig(t);                     /* a project's steps are the user's */
    }
    load_depth--;
    mut_forget();                                       /* (0.9.3) REVERT: NO ANCHOR (UNDO: as it was, undo_do) */
    sync_reload = 1;
    ui.force = 1;
    ui_message("LOADED");
    return 0;
}
/* (0.6.21) UNDO (GLO held + G4): one step back over the last big change (HOME's DICE ALL, a sound diced, a clear, an
 * INIT / RECALL, a pattern or project loaded). undo_mark keeps the music as it is (packed as a project: ~3.8 KB);
 * undo_do brings it back and keeps what it replaced, so a second UNDO goes forward again. The transport plays on */
static project_store_t undo_st[2] __attribute__((section(".lowbuf")));   /* (0.6.78: app.ld LOWBUF) */
/* (JIANT 0.6.40) INIT SYSTEM (SAVE > TOOLS 5, its dialog; UNDO brings the music back) and the power-on (main.c, with
 * RESTORE LAST OFF): the six tracks their power-on sound (0.9.9: TRK_DEF's engine and preset, dry: ui.c power_sound_of); no
 * steps, automation or locks; the mix, the global effects, the tempo and the SLICER at their defaults; the song empty,
 * the macros at 0, the punch-in lane clear, the factory DRUM-X kit (X-MOD, TONE off, nothing muted), every FM6 patch
 * the init voice. What is saved (projects, user presets) and the setup (CLOCK, TUNE, MIDI, ROUTE, the project slot,
 * MENU) stay */
static void system_init(void)
{
    static const uint8_t KEEP[5] = {G_CLOCK, G_TUNE, G_MIDI, G_ROUTE, G_SLOT};
    int16_t kept[5];
    uint32_t i;
    for (i = 0; i < 5u; i++) kept[i] = song.g[KEEP[i]];
    for (i = 0; i < G_COUNT; i++) song.g[i] = GP[i].def;
    for (i = 0; i < 5u; i++) song.g[KEEP[i]] = kept[i];
    /* A new/initialized project must not inherit the previous project's EQ. */
    for (i = 0; i < 3u; i++) global_eq_gain[i] = 0;
    global_eq_on = 1;
#if MASHINA_RENDER_EXPERIMENT
    fx_quality_unpack(0);
#endif
    midi_zone_reset();
    memset(midi_transpose, 0, sizeof midi_transpose);
    memset(midi_fine, 0, sizeof midi_fine);
    memset(midi_fixed_vel, 0, sizeof midi_fixed_vel);
    memset(drum_track_delay, 0, sizeof drum_track_delay);
    memset(drum_pad_delay, 0, sizeof drum_pad_delay);
    chain_defaults(&chain_config);
    memset(song_idx.scene[song_cur], 0, sizeof song_idx.scene[song_cur]);
    memset(pfx_lane, 0, sizeof pfx_lane);
    for (i = 0; i < 4u; i++) macro_v[i] = 0;
    for (i = 0; i < NTRK; i++) lyr_set(i, "");          /* (0.8.5) no lyrics */
    memcpy(dx_kit, DX_KIT_DEF, sizeof dx_kit);
    memset(dx_mot, 0, sizeof dx_mot);
    dx_tone = 0;
    dx_hands = 0;
    memset(dx_snd, 0, sizeof dx_snd);
    memcpy(dx_lay, DX_LAY_DEF, sizeof dx_lay);
    {
        static const uint8_t src[4] = {DV_KICK, DV_SNARE, DV_HATO, DV_TOM};
        for (i = 0; i < 4u; i++) {
            dx_kit12[i] = dx_kit[src[i]];
            dx_snd12[i] = dx_snd[src[i]];
            dx_lay12[i] = dx_lay[src[i]];
        }
    }
    memset(fg_set, 0, sizeof fg_set);                   /* (0.6.52) no FUGUE */
    live_return((1u << NTRK) - 1u);                     /* (0.9.11) no LIVE modifier (ui_live.c) */
    dx_mute_set(0);
    fm6_init();
    for (i = 0; i < NTRK; i++) {
        track_t *t = &trk[i];
        motion_clear(t);
        load_begin(t, LOAD_SOUND | LOAD_PAT);
        track_defaults(t);
        power_sound_of(t, i);                         /* (0.9.9: TRK_DEF's sound, dry; was the engine's defaults) */
        motion_clear(t);
        load_end(t);
        pat_sig[i] = steps_sig(t);
        pat_last[i] = 0;
        latch_drop_req |= (uint8_t)(1u << i);
    }
    proj_name[0] = 0;
    mut_forget();                                       /* (0.9.3: the anchor is the old music's) */
    ui.force = 1;
}
/* (JIANT 0.6.43) MUTATE: each track's SOUND and PATTERN change by themselves every OFF / 1 .. 32 bars, on the bar (the
 * change made in the bar before's last sixteenth, so it lands on the one), by AMOUNT, in the clock with the rest of the
 * gear. ORBIT (the default): around the anchor, the music as it was when MUTATE came on, PLAY started or KEEP (the
 * MUTATE page's OCT+) took it, so it varies for minutes and stays itself; DRIFT: from what it is now, on and on.
 * SOUND: the engine's eight values and the filter, its envelope, DEC, REL and the sends (never LEVEL, PAN, MUTE; FM6's
 * SLOT stays); a list value now and then. PATTERN: notes up / down the scale, accents, a note added off the beat or
 * one taken (never on a beat); DRUM: hits on and off, never the kick. GLO + A4 freezes them all; main loop only */
static project_store_t mut_anchor __attribute__((section(".pool")));
static struct { uint8_t ok, playing, moved, ask, stale; uint32_t en, done, sig[NTRK]; } mut;   /* sig: each track's steps
                                                         * as the anchor or the last mutation left them (0.6.68); (0.9.3)
                                                         * moved: the tracks mutated since the anchor, ask: those turned
                                                         * OFF since (BACK TO BEFORE MUTATE?), stale: the anchor is another
                                                         * music's (a load, NEW PROJECT): REVERT says NO ANCHOR */
static const uint8_t MUT_COMMON[7] = {P_FCUT, P_FRES, P_ED_FLT, P_DEC, P_REL, P_DLY, P_REV};   /* SOUND's, past the eight */
static uint32_t mut_every(const track_t *t, uint32_t id) { return MUT_BARS[(uint32_t)clamp(t->p[id], 0, 6)]; }
static uint32_t mut_enabled(void)
{
    uint32_t k, m = 0;
    for (k = 0; k < NTRK; k++)
        if (k < trk_live && (mut_every(&trk[k], P_MSND) || mut_every(&trk[k], P_MPAT)))
            m |= 1u << k;
    return m;
}
static void mut_keep(void)
{
    project_capture(&proj_scratch);
    mut.ok = (uint8_t)proj_pack(&mut_anchor, &proj_scratch);
    mut.moved = mut.ask = mut.stale = 0;
    for (uint32_t k = 0; k < NTRK; k++)
        mut.sig[k] = steps_sig(&trk[k]);
}
static void mut_forget(void) { mut.stale = 1; mut.moved = mut.ask = 0; }   /* (0.9.3) another music: no going back */
static int32_t mut_rr(int32_t lo, int32_t hi) { return hi <= lo ? lo : lo + (int32_t)(rng() % (uint32_t)(hi - lo + 1)); }
static void mut_value(track_t *t, uint32_t id, const int16_t *base, uint32_t amt)
{
    const param_desc_t *d = track_desc(t, id);
    int32_t v = base[id];
    if (d->max <= d->min)
        return;
    if (d->fmt == F_ENUM)
        v = rng() % 254u < amt ? mut_rr(d->min, d->max) : v;
    else {
        int32_t span = (d->max - d->min) * (int32_t)amt / 256;
        v += mut_rr(-span, span);
    }
    t->p[id] = (int16_t)clamp(v, d->min, d->max);
}
static void mut_sound(track_t *t, const proj_trk_t *a)
{
    const uint8_t *COMMON = MUT_COMMON;
    uint32_t i, amt = (uint32_t)clamp(t->p[P_MAMT], 0, 127), e = trk_eng(t);
    const int16_t *base = a ? a->p : t->p;
    for (i = 0; i < 8u; i++)
        if (!(e == ENGI_FM6 && i == 7u))                /* (FM6's SLOT: its patch stays) */
            mut_value(t, P_E0 + i, base, amt);
    for (i = 0; i < 7u; i++)
        if (!(e == ENGI_ANALOG && (COMMON[i] == P_FCUT || COMMON[i] == P_FRES)))   /* (ANALOG: its own CUT RES) */
            mut_value(t, COMMON[i], base, amt);
}
static void mut_pattern(track_t *t, const proj_trk_t *a, uint32_t amt)
{
    uint32_t i, len = t->p[P_SLEN] > 0 ? (uint32_t)t->p[P_SLEN] : 1u, l;
    int kit = drum_track(t);
    int32_t last = -1;
    for (i = 0, l = 0; i < len && i < NSTEP; i++)       /* (0.6.68) an empty pattern stays empty: nothing out of */
        l += a ? step_on(&a->step[i]) : step_on(&t->step[i]);   /* silence (a cleared track, a blank kit) */
    if (!l)
        return;
    for (i = 0; i < len && i < NSTEP; i++) {
        step_t s = a ? a->step[i] : t->step[i];
        if (kit) {                                      /* hits on and off, the kick never */
            for (l = 1; l < NLANE; l++)
                if (rng() % 640u < amt) {
                    s.hit ^= (uint8_t)(1u << l);
                    s.acc &= s.hit;
                }
            if (s.hit && s.time != ST_NOTE) s.time = ST_NOTE;
            if (!s.hit && !s.n) s.time = ST_REST;
        } else if (s.time == ST_NOTE && s.n) {
            uint32_t j;
            if (i % 4u && rng() % 1024u < amt) {        /* one taken (never on a beat) */
                s.n = 0; s.time = ST_REST;
            } else {
                if (rng() % 256u < amt) {               /* up / down the scale */
                    int32_t d = mut_rr(-2, 2);
                    if (!d) d = 1;
                    for (j = 0; j < s.n && j < 4u; j++)
                        s.note[j] = (uint8_t)clamp(scale_steps(t, s.note[j], d), 0, 127);
                }
                if (rng() % 512u < amt) s.flags ^= SF_ACCENT;
                last = s.note[0];
            }
        } else if (s.time == ST_REST && (i & 1u) && last >= 0 && rng() % 1024u < amt) {   /* one added, off the beat */
            memset(&s, 0, sizeof s);
            s.n = 1; s.time = ST_NOTE; s.vel = 90;
            s.note[0] = (uint8_t)clamp(scale_steps(t, last, mut_rr(-1, 1)), 0, 127);
        }
        t->step[i] = s;
    }
}
static uint32_t mut_progress(uint32_t k)
{
    const track_t *t = &trk[k % NTRK];
    uint32_t s = mut_every(t, P_MSND), q = mut_every(t, P_MPAT), e = s && q ? (s < q ? s : q) : s ? s : q;
    if (!e || k >= trk_live)
        return 0xFFFFu;
    if (!song.playing || mut_freeze)
        return 0;
    return (((bar_n % e) * 4u + beat_n) * 256u) / (e * 4u);
}
/* (0.9.3) MUTATE can go back: what SOUND and PATTERN change on a track (mut_sound's values, the steps) as the anchor holds
 * them; LEVEL PAN MUTE, the pattern's settings and the other tracks stay. SOUND's i-th value of engine e (P_COUNT: one it
 * never changes); the anchor of another engine (a sound loaded since): its steps only */
static uint32_t mut_sid(uint32_t i, uint32_t e)
{
    uint32_t id = i < 8u ? P_E0 + i : MUT_COMMON[(i - 8u) % 7u];
    if ((e == ENGI_FM6 && i == 7u) || (e == ENGI_ANALOG && (id == P_FCUT || id == P_FRES)))
        return P_COUNT;
    return id;
}
static int mut_back_ok(void) { return mut.ok && !mut.stale; }
static int mut_anchor_get(void) { return mut_back_ok() && proj_import(&proj_scratch, &mut_anchor, sizeof mut_anchor); }
static int mut_differs(uint32_t k)                     /* track k against the anchor (in proj_scratch) */
{
    const track_t *t = &trk[k % NTRK];
    const proj_trk_t *a = &proj_scratch.t[k % NTRK];
    uint32_t i, id, d = memcmp(t->step, a->step, sizeof t->step) != 0;
    for (i = 0; i < 15u && a->engine == trk_eng(t); i++)
        if ((id = mut_sid(i, a->engine)) < P_COUNT)
            d |= t->p[id] != a->p[id];
    return (int)d;
}
static int mut_revert(uint32_t mask)                   /* the tracks of mask back to the anchor; 0 done, 1 NO ANCHOR */
{
    uint32_t k, i, id;
    if (!mut_anchor_get())
        return 1;
    fm1_irq_off();                                      /* (one batch, as a mutation's: the ISR sees all or none) */
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        const proj_trk_t *a = &proj_scratch.t[k];
        if (!((mask >> k) & 1u))
            continue;
        for (i = 0; i < 15u && a->engine == trk_eng(t); i++)
            if ((id = mut_sid(i, a->engine)) < P_COUNT)
                t->p[id] = (int16_t)param_fit(param_desc_of(a->engine, id), a->p[id]);
        memcpy(t->step, a->step, sizeof t->step);
    }
    fm1_irq_on();
    for (k = 0; k < NTRK; k++)
        if ((mask >> k) & 1u)
            mut.sig[k] = steps_sig(&trk[k]);            /* (not steps written: no new anchor on the bar) */
    mut.moved &= (uint8_t)~mask;
    mut.ask &= (uint8_t)~mask;
    ui.force = 1;
    return 0;
}
/* REVERT (SEQ + D5: the selected track) and REVERT ALL (GLO + B4: every track that plays), UNDO first (GLO + G4) */
static void mut_revert_ui(int all)
{
    char b[24] = "T1 BACK TO ANCHOR";
    if (!mut_back_ok()) {
        ui_message("NO ANCHOR");
        return;
    }
    if (!chain_busy())
        undo_mark();
    if (mut_revert(all ? (1u << trk_live) - 1u : 1u << song.sel)) {
        ui_message("NO ANCHOR");
        return;
    }
    b[1] = (char)('1' + song.sel);
    ui_message(all ? "ALL BACK TO ANCHOR" : b);
}
/* a track turned OFF after mutating, with something changed: the NOTICE, once (none open over it now: later) */
static void mut_ask_poll(void)
{
    uint32_t k;
    mut.ask &= (uint8_t)(mut.moved & ~mut.en & ((1u << trk_live) - 1u));
    if (!mut.ask || ui.confirm || ui.menu || name_on())
        return;
    k = (uint32_t)__builtin_ctz(mut.ask);
    mut.ask &= (uint8_t)~(1u << k);
    if (!mut_anchor_get())
        return;
    if (mut_differs(k))
        confirm_open(CF_MUT_BACK, k);
    else
        mut.moved &= (uint8_t)~(1u << k);               /* (nothing to go back to: no question) */
}
/* (0.9.14) the FX layer's MUTATE macro (perform.c perf_m[2]): turned up, the music now the anchor and every pattern
 * mutated around it by the amount, on the next beat (stopped: at once), again every bar; off, every track back to the
 * anchor at once. Its steps written as MUTATE writes them: the signatures follow (no new anchor for MUTATE) */
static uint8_t pm_on, pm_amt;
static uint32_t pm_at;
static __attribute__((noinline)) void perf_mut_poll(void)
{
    uint32_t a = perf_m[2], k, nx = bar_n * 4u + beat_n + 1u;
    if (!a || !pm_on) {
        if (pm_on)
            (void)mut_revert((1u << trk_live) - 1u);
        if ((pm_on = (uint8_t)(a != 0u)) != 0u) {
            mut_keep();
            pm_amt = 0;
        }
        if (!a)
            return;
    }
    if (song.playing ? beat_pos < beat_samples() * 3u / 4u || pm_at == nx || (a == pm_amt && beat_n != 3u) : a == pm_amt)
        return;                                         /* (playing: in a beat's last sixteenth, for the next one) */
    pm_at = nx;
    pm_amt = (uint8_t)a;
    if (!mut_anchor_get())
        return;
    for (k = 0; k < trk_live; k++)
        mut_pattern(&trk[k], proj_scratch.t[k].engine == trk_eng(&trk[k]) ? &proj_scratch.t[k] : 0, a * 127u / 100u);
    for (k = 0; k < NTRK; k++)
        mut.sig[k] = steps_sig(&trk[k]);
}
static void mutate_poll(void)
{
    uint32_t en = mut_enabled(), k, nx, anc;
    perf_mut_poll();
    mut.ask |= (uint8_t)(mut.en & ~en & mut.moved);    /* (0.9.3) OFF after mutating: BACK TO BEFORE MUTATE? */
    for (k = 0; k < NTRK; k++)                          /* turned on: an AMOUNT to hear (0: half) */
        if (((en & ~mut.en) >> k) & 1u && !trk[k].p[P_MAMT])
            trk[k].p[P_MAMT] = 64;
    if (en & ~mut.en)
        mut_keep();                                     /* (the anchor: the music now) */
    mut.en = en;
    mut_ask_poll();
    for (k = 0; k < NTRK; k++)
        if (mut_flash[k]) mut_flash[k]--;
    if (!song.playing) {
        mut.playing = 0;
        return;
    }
    if (!mut.playing) {                                 /* PLAY: the anchor as it starts */
        mut.playing = 1;
        mut.done = 0;
        if (en) mut_keep();
    }
    if (!en || mut_freeze)
        return;
    nx = bar_n + 1u;
    if (beat_n != 3u || beat_pos < beat_samples() * 3u / 4u || mut.done == nx)
        return;
    mut.done = nx;
    for (k = 0; k < NTRK; k++)                          /* (0.6.68) steps written or cleared since: the anchor is the
                                                         * music now (a cleared sequence never comes back from it) */
        if (((en >> k) & 1u) && steps_sig(&trk[k]) != mut.sig[k]) {
            mut_keep();
            break;
        }
    anc = mut.ok && proj_import(&proj_scratch, &mut_anchor, sizeof mut_anchor);
    for (k = 0; k < NTRK && anc; k++)                   /* (0.6.96) another engine on an enabled track since the anchor
                                                         * (a sound loaded, a piece thrown): the anchor is the music now */
        if (((en >> k) & 1u) && proj_scratch.t[k].engine != trk_eng(&trk[k])) {
            mut_keep();
            anc = mut.ok && proj_import(&proj_scratch, &mut_anchor, sizeof mut_anchor);
            break;
        }
    for (k = 0; k < NTRK; k++) {
        track_t *t = &trk[k];
        uint32_t s = mut_every(t, P_MSND), q = mut_every(t, P_MPAT), hit = 0;
        const proj_trk_t *a = anc && !t->p[P_MMODE] && proj_scratch.t[k].engine == trk_eng(t) ?
                              &proj_scratch.t[k] : 0;  /* (ORBIT, the same engine: around it; else from now) */
        if (!((en >> k) & 1u))
            continue;
        if (s && nx % s == 0u) { mut_sound(t, a); hit = 1; }
        if (q && nx % q == 0u) { mut_pattern(t, a, (uint32_t)clamp(t->p[P_MAMT], 0, 127)); hit = 1; }
        if (hit) { mut_flash[k] = 12; mut.moved |= (uint8_t)(1u << k); }
    }
    for (k = 0; k < NTRK; k++)
        mut.sig[k] = steps_sig(&trk[k]);
}
static void undo_mark(void)
{
    project_capture(&proj_scratch);
    undo_ok = (uint8_t)(proj_pack(&undo_st[0], &proj_scratch) ? 1u : 0u);
}
static int undo_do(void)                                /* 0: done */
{
    char name[PROJ_NAME_LEN + 1u];
    uint8_t cur = proj_cur, play = song.playing;
    if (!undo_ok)
        return 1;
    project_capture(&proj_scratch);
    if (!proj_pack(&undo_st[1], &proj_scratch) || !proj_import(&proj_scratch, &undo_st[0], sizeof undo_st[0]))
        return 1;
    str_cpy(name, proj_name, sizeof name);
    {
        uint8_t st = mut.stale, mv = mut.moved;         /* (0.9.3) the same music: its anchor still holds */
        int rc;
        proj_lfo_keep = 1;                              /* (0.9.18: it plays on, MODE FREE's LFOs not faded again) */
        rc = project_restore_runtime(&proj_scratch);
        proj_lfo_keep = 0;
        if (rc)
            return 1;
        mut.stale = st;
        mut.moved = mv;
    }
    proj_cur = cur;                                     /* (the project's slot and name stay) */
    str_cpy(proj_name, name, sizeof proj_name);
    undo_st[0] = undo_st[1];                            /* (UNDO again: what it replaced) */
    if (play)
        transport_req = 1;                              /* (the restore stopped it: it plays on) */
    return 0;
}

/* (0.6.65) the sound dice's CANCEL (ui_input.c CF_DICE_SOUND): track k's sound back from the undo mark taken just
 * before the dice; only that track's sound, so the transport and the rest play on. 0 done */
static int undo_sound(uint32_t k)
{
    if (!undo_ok || !proj_import(&proj_scratch, &undo_st[0], sizeof undo_st[0]))
        return 1;
    sound_put(&proj_scratch, k);
    return 0;
}

static void midi_live_split_reset(void); /* implemented by MIDI routing module */
static void project_load(uint32_t slot)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    if(flash_ok && !mpr_slot_used(slot&3u))proj_fetch(slot);
    if(!mpr_live_load(slot&3u)) {
        midi_live_split_reset();
        random_saved_live(slot);
    }
    return;
#endif

#if FELUCCA_FLASH
    if (flash_ok && !proj_import(&proj_scratch, &proj_slot[slot & 3u], sizeof(project_store_t))) proj_fetch(slot);
#endif
    if (!proj_import(&proj_scratch, &proj_slot[slot & 3u], sizeof(project_store_t))) { ui_message("EMPTY SLOT"); return; }
    proj_bound(&proj_scratch);                          /* a retained RAM slot of an older format: as from flash */
    if (!project_restore_runtime(&proj_scratch)) {
        midi_live_split_reset(); /* Project recall restores the saved RX/ROUTE setup. */
        random_saved_live(slot);
        proj_cur = (uint8_t)(slot & 3u);
        live.cur = (int8_t)(slot & 3u);                 /* (0.6.12: the section playing) */
    }
}

/* settings + learned panel table: one flash object. The flash copy wins at
 * boot (the .noinit copies are garbage after a power-off). */
#include "settings_persist.c"
#if MASHINA_LIBRARY_SLOTS == 96u
#include "mashina_factory_performance.h"
_Static_assert(sizeof(persist_t)==MASHINA_FACTORY_SIZE_1,"factory settings ABI");
_Static_assert(MPR_MAX_RECORD==MASHINA_FACTORY_SIZE_0,"factory performance ABI");
#endif
#if FELUCCA_FLASH
static persist_t persist_saved;
static uint8_t persist_pending;                 /* 1 requested, 2 waiting after a flash error */
static uint32_t persist_retry_ms;
#endif

static void song_index_load(void);                /* song_main.c */
static void song_index_boot(void);

static void persist_boot(void)                    /* before settings_init / panel_init */
{
#if FELUCCA_FLASH
    persist_t p;
    uint32_t f = irq_save();
    uint32_t flash_id = FL_FAR(fl_jedec_ram)();
    flash_ok = flash_id == 0x856014u || flash_id == 0xB36014u; /* known 1 MiB parts, else RAM-only */
    irq_restore(f);
    if (!flash_ok) {
        settings_fresh();
        return;
    }
#if FELUCCA_CLEAN_INSTALL_LAYOUT || FELUCCA_INITIALIZED_UPDATE
    /* Before touching old settings, require an entire CRC-valid MPS1 bank
     * marker from the PREVIOUS boot. Old FUN records are NOT a substitute.
     * Before first format this leaves all normal writes locked; after format
     * the owner MUST power-cycle to start normal saving and USB restore. */
#if FELUCCA_LIB96 && FELUCCA_PUBLIC_LAYOUT
    if(clean_layout_boot(&clean_layout_normal_writes)){
        /* No partial or incompatible state is loaded after a failed init.
         * Reboot retries; the normal update service remains accessible. */
        flash_ok=0;
        settings_fresh();
        return;
    }
#else
    {
        mprs_head_t marker;
        clean_layout_normal_writes=(uint8_t)(mprs_valid(0u,0u,&marker) ||
                                             mprs_valid(0u,1u,&marker));
    }
#endif
#endif
    {
#if defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT
        uint32_t ext_len=0;
        _Static_assert(sizeof mb_saved <= EXT_MAX_DATA, "BLE settings extension fits");
        int n=st_load_ext(OBJ_SETTINGS,&p,sizeof p,&mb_saved,sizeof mb_saved,&ext_len);
        if(n<0 || ext_len!=sizeof mb_saved || mb_saved.magic!=MEL_BLE_MAGIC)
            memset(&mb_saved,0,sizeof mb_saved);
        if(n==-2)n=st_load(OBJ_SETTINGS,&p,sizeof p);
#else
        int n = st_load(OBJ_SETTINGS, &p, sizeof p);
#endif
        if (settings_import(&p, n)) {
            persist_saved = p;
            settings_jiant_once(&p);               /* (0.6.81: the saved copy without the mark: saved again later) */
        } else {
#if MASHINA_LIBRARY_SLOTS == 96u && !(defined(MASHINA_CLEAN_PREVIEW) && MASHINA_CLEAN_PREVIEW)
            if(!MASHINA_FACTORY_UNPACK(1,&p) && settings_import(&p,sizeof p)){
                persist_saved=p;settings_jiant_once(&p);
#ifdef FELUCCA_FAVORITES
                favorites.factory[15][17] = 4u; /* factory seed, not user restore */
#endif
            }
            else settings_fresh();
#else
            settings_fresh();
#endif
        }
    }
    song_index_load();                             /* the current song: whose sections fill the slots */
    {   /* projects: fill empty RAM slots from flash, so the slot list is right after power-on */
        uint32_t i;
        for (i = 0; i < 4u; i++)
            if (!project_used(i))
                proj_fetch(i);
    }
    song_index_boot();                             /* the current song's rows */
    up_boot();                                     /* user presets */
#endif
}

static int project_used(uint32_t slot)
{
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    return mpr_slot_used(slot&3u);
#else
    return proj_import(&proj_scratch, &proj_slot[slot & 3u], sizeof(project_store_t));
#endif
}

/* (0.8.5) SAVE > LIBRARY: project n's sections stored (a bit each) and its section A's name (b, PROJ_NAME_LEN + 1),
 * from the flash: the newer valid header of each section's two copies, and the name's 12 bytes of section A's
 * payload (today's 3840-byte store; an older one: no name). Validate the A/B payload CRC and the actual project importer, not just the header. The UI scans one project per frame. The project open: its RAM copy */
static uint32_t lib_scan(uint32_t n, char *b)
{
    uint32_t k, m = 0;
    b[0] = 0;
    if (n == song_cur) {
        for (k = 0; k < 4u; k++)
            m |= (uint32_t)project_used(k) << k;
        if (m & 1u)
            (void)project_name(0, b);
        return m;
    }
#if FELUCCA_FLASH
    if (!flash_ok || n >= NSONG)
        return 0;
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    /* The background SAVE browser scan must not overwrite proj_wire_u:
     * a chunked WebMIDI backup/restore can own that buffer between requests.
     * st_buf is the existing main-loop flash read scratch; MPR1 reads fit. */
    _Static_assert(sizeof st_buf >= MPR_MAX_RECORD, "MPR1 scan scratch size");
    for(k=0;k<4u;k++){
        uint8_t *record=st_buf;
        uint32_t len;
        if(mprs_load(n*4u+k,record))continue;
        if(mpr_get32(record)!=MPR_MAGIC || record[4]!=MPR_VERSION ||
           record[5]!=k)continue;
        len=(uint32_t)record[6]|((uint32_t)record[7]<<8);
        if(len>MPR_MAX_SETTINGS || !mpr_name_valid(record+14) ||
           mpr_get32(record+28)!=mpr_crc(record,len))continue;
        m|=1u<<k;
        if(!k){
            memcpy(b,record+14,PROJ_NAME_LEN);
            b[PROJ_NAME_LEN]=0;
        }
    }
    return m;
#endif
    for (k = 0; k < 4u; k++) {
        uint32_t obj = n ? OBJ_SONG1 + (n - 1u) * 4u + k : OBJ_PROJECT0 + k;
        st_hdr_t h;
        /* Match the same format, checksum and engine validation used when
         * selecting a project. A CRC-valid flash payload with a recognizable
         * magic is not necessarily a loadable project (e.g. old layouts).
         * st_current has already loaded the winning A/B payload in st_buf. */
        if (st_current(obj, &h) < 0 ||
            !proj_import(&proj_scratch, st_buf, (int)h.len))
            continue;
        m |= 1u << k;
        if (!k && h.len == PROJ_STORE_SIZE) {
            uint8_t nm[PROJ_NAME_LEN];
            memcpy(nm, st_buf + PROJ_NAME_OFF, sizeof nm);
            (void)proj_name_get(b, nm);
        }
    }
#endif
    return m;
}
static uint32_t lib_gen(void) { return proj_wire_gen + song_cur * 977u; }   /* (a project written, loaded, renamed; another open) */

#include "song_main.c"                          /* the song: the main loop's part (song_chain.c) */

static int autosave_quiet(void);
/* Hardware boot holds settings writes until the first normal, quiet UI
 * interval. Host/emulator default zero; no record/layout change. */
static uint8_t persist_boot_hold;
static void settings_poll(void)
{
#if FELUCCA_FLASH
    persist_t p;
    if(persist_boot_hold)return;
#if defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT
    if(mb_revision!=mb_committed){
        if(!autosave_quiet())return;
        if(!persist_pending)persist_pending=1;
    }
#endif
    if (!persist_pending || !flash_ok || transport_busy() ||
        (persist_pending == 2u && (uint32_t)(fm1_ms - persist_retry_ms) < 1000u))
        return;
    p = persist_saved;
    settings_export(&p);
    if (!memcmp(&p, &persist_saved, sizeof p)
#if defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT
        && mb_revision==mb_committed
#endif
    ) {
        persist_pending = 0;
        return;                                    /* unchanged: no erase cycle */
    }
#if defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT
    if (st_save_ext(OBJ_SETTINGS,&p,sizeof p,&mb_saved,sizeof mb_saved)==0) {
        mb_committed=mb_revision;
#else
    if (st_save(OBJ_SETTINGS, &p, sizeof p) == 0) {
#endif
        persist_saved = p;
        persist_pending = 0;
    } else {
        persist_pending = 2;
        persist_retry_ms = fm1_ms;
    }
#endif
}

static void settings_save(void)
{
#if FELUCCA_FLASH
    persist_pending = 1;
#endif
    settings_poll();
}

/* The autosave (1.2, Discussion #130): the music as it is (what a project holds: every track's sound, steps, LEN DIV
 * SWING GATE, mix, the song, the automation and locks, the FM6 patches, the name) kept in its own storage object
 * (OBJ_AUTOSAVE, A/B at 0xE5000 / 0xE6000, never one of the four project slots), and put back at power-on
 * (autosave_boot) with MENU > SYSTEM > RESTORE LAST ON (the default). Flash wear: a 4 KiB erase per write, the two
 * sectors taking turns, so a write only when
 *   - something a project holds changed since the last one (autosave_sig: a hash of those values, no copy; not the
 *     selected track, nor the PROJECT page's own controls),
 *   - and it has stayed the same for AS_IDLE_MS (10 s) with the transport stopped, no key or button down, no voice
 *     sounding and no editor transfer (a backup or a sample: autosave_hold); an erase stops the audio for its
 *     ~40 ms, as every save does, so it never happens while anything plays,
 *   - and at least AS_GAP_MS (60 s) after the one before (AS_RETRY_MS after a failed write).
 * So at most one write a minute while editing, none while playing or idle: about 100,000 erase cycles per sector
 * give over 200,000 writes, a write a minute for 8 hours a day for over a year, far more with real pauses.
 * RESTORE LAST OFF writes none (and restores none). Never after a crash, a hang or a failed boot (main.c): the music
 * that was playing then could be what crashed. Checked every AS_POLL_MS; the main loop only (never the audio ISR) */
#define AS_POLL_MS 250u
#define AS_IDLE_MS 10000u
#define AS_GAP_MS 60000u
#define AS_RETRY_MS 30000u
static struct {
    uint32_t saved, seen;                        /* the signature written last (or loaded at power-on), seen last */
    uint32_t t, last, poll;                      /* fm1_ms: seen changed / busy, the last write, the last check */
    uint32_t writes;                             /* (written since power-on: the host tests count them) */
    uint8_t wrote, err;                          /* a write since power-on (last is valid); the last one failed */
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    uint8_t restore_enabled;                     /* detect OFF -> ON without a sound edit */
#endif
} as __attribute__((section(".pool")));

static uint32_t as_mix(uint32_t h, const void *p, uint32_t n)   /* FNV-1a, continued */
{
    const uint8_t *b = p;
    while (n--) {
        h ^= *b++;
        h *= 16777619u;
    }
    return h;
}

/* what an autosave would hold, hashed (no copy, no RAM): project_capture's values */
static uint32_t autosave_sig(void)
{
    uint32_t h = 2166136261u, i, j;
    for (i = 0; i < 6u; i++) {
        uint8_t rx = (uint8_t)midi_rx_channel(i);
        h = as_mix(h, &rx, sizeof rx);
    }
    h = as_mix(h, midi_transpose, sizeof midi_transpose);
    h = as_mix(h, midi_fine, sizeof midi_fine);
    h = as_mix(h, drum_track_delay, sizeof drum_track_delay);
    h = as_mix(h, drum_pad_delay, sizeof drum_pad_delay);
    h = as_mix(h, midi_zone, sizeof midi_zone);
    h = as_mix(h, midi_fixed_vel, sizeof midi_fixed_vel);
    h = as_mix(h, &cm_count, sizeof cm_count);
    h = as_mix(h, cm_rows, sizeof cm_rows);
    /* Project-owned controls must independently mark RESTORE LAST dirty.
     * Keep the existing serialized format and preset references unchanged. */
    h = as_mix(h, global_eq_gain, sizeof global_eq_gain);
    h = as_mix(h, &global_eq_on, sizeof global_eq_on);
#if MASHINA_RENDER_EXPERIMENT
    h=as_mix(h,fx_quality,sizeof fx_quality);
#endif
    h = as_mix(h, drum_midi_custom, sizeof drum_midi_custom);
    h = as_mix(h, drum_midi_note, sizeof drum_midi_note);
    h = as_mix(h, drumlab_midi_custom, sizeof drumlab_midi_custom);
    h = as_mix(h, drumlab_midi_note, sizeof drumlab_midi_note);
    h = as_mix(h, drum_pad_pan, sizeof drum_pad_pan);
    h = as_mix(h, drum_pad_pitch, sizeof drum_pad_pitch);
    h = as_mix(h, drum_perf_curve, sizeof drum_perf_curve);
    h = as_mix(h, drum_perf_sound, sizeof drum_perf_sound);
    h = as_mix(h, drum_perf_choke, sizeof drum_perf_choke);
    h = as_mix(h, drum_retrigger, sizeof drum_retrigger);
    h = as_mix(h, &dx_mute, sizeof dx_mute);
    h = as_mix(h, macro_v, sizeof macro_v);
    h = as_mix(h, pfx_lane, sizeof pfx_lane);
    h = as_mix(h, &pfx_ltgt, sizeof pfx_ltgt);
    for (i = 0; i < NTRK; i++) {
        const track_t *t = &trk[i];
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
        /* MPR1 autosave stores source SLOT identities. Two presets can have
         * identical engine/parameter values but different USER/LIBRARY
         * identities; a project recall must still update RESTORE LAST. */
        h = as_mix(h, &t->user, sizeof t->user);
#endif
        for (j = 0; j < P_COUNT; j++) {
            int16_t v = motion_base_value(t, j);
            h = as_mix(h, &v, sizeof v);
        }
        h = as_mix(h, &t->eng_req, 1);
        h = as_mix(h, &t->preset, 1);
        h = as_mix(h, t->step, sizeof t->step);
        h = as_mix(h, fm6_patch[i], sizeof fm6_patch[i]);
    }
    for (i = 0; i < G_COUNT; i++)
        if (i != G_SLOT && i != G_LOAD && i != G_SAVE) {
            int16_t v = i == G_DJF ? motion_djf_value() : song.g[i];   /* (0.9.1: the knob's, not its records') */
            h = as_mix(h, &v, sizeof v);
        }
    h = as_mix(h, &motion, sizeof motion);
    h = as_mix(h, &chain_config, sizeof chain_config);
    h = as_mix(h, lyr_txt, sizeof lyr_txt);             /* (0.8.5) VOICE's lyrics */
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    /* Include the active project context: RESTORE LAST follows section
     * changes even when the two sections contain identical sound values. */
    h = as_mix(h, &song_cur, sizeof song_cur);
    h = as_mix(h, &proj_cur, sizeof proj_cur);
#endif
    return as_mix(h, proj_name, sizeof proj_name);
}

/* nothing going on that an erase (the audio stopped ~40 ms) would be heard in, or would race */
static int autosave_quiet(void)
{
    uint32_t k, i;
    if (transport_busy() || fm1_in.notes || fm1_in.buttons)
        return 0;
    for (k = 0; k < NTRK; k++)
        for (i = 0; i < NVOICE; i++)
            if (trk[k].v[i].active)
                return 0;
    return 1;
}

static void autosave_hold(void) { as.t = fm1_ms; }   /* the editor's transfers: their staging RAM is proj_wire */

/* main loop, every pass (after settings_poll) */
/* (JIANT 0.6) how full the music is for a section (FUNC): 1.5 s after the last change, once, said at 90 % and when it
 * no longer fits (a section store or a save would say SECTION FULL; what is stored stays). Main loop, autosave_poll */
static struct { uint32_t sig, t; uint8_t due, said; } proj_fill;
static uint32_t proj_fill_pct(void)
{
    project_capture(&proj_scratch);
    return proj_packed_size(&proj_scratch) * 100u / PROJC_PFX_OFF;
}
static void proj_fill_poll(uint32_t sig)
{
    if (sig != proj_fill.sig) {
        proj_fill.sig = sig;
        proj_fill.t = fm1_ms;
        proj_fill.due = 1;
    } else if (proj_fill.due && fm1_ms - proj_fill.t >= 1500u) {
        uint32_t pct = proj_fill_pct();
        proj_fill.due = 0;
        if (pct > 100u && proj_fill.said < 2u)
            ui_message("TOO FULL TO SAVE");
        else if (pct >= 90u && pct <= 100u && !proj_fill.said)
            ui_message("SECTION 90% FULL");
        proj_fill.said = (uint8_t)(pct > 100u ? 2u : pct >= 90u ? (proj_fill.said ? proj_fill.said : 1u) : pct < 85u ? 0u : proj_fill.said);
    }
}
static void autosave_poll(void)
{
    static uint32_t fill_poll;
#if !(defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS)
    if (fm1_ms - fill_poll >= 250u) {                   /* old FUN snapshot fullness metric, not MPR1 */
        fill_poll = fm1_ms;
        proj_fill_poll(autosave_sig());
    }
#else
    (void)fill_poll; /* MPR1 has its own bounded settings payload; legacy metric is invalid. */
#endif
#if FELUCCA_FLASH
    uint32_t sig;
    if (!flash_ok || fm1_ms - as.poll < AS_POLL_MS)
        return;
    as.poll = fm1_ms;
    sig = autosave_sig();
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    /* Enabling RESTORE LAST is itself a request to preserve the current
     * performance. The preference is NOT a sound parameter and therefore
     * does not change autosave_sig(); without this transition check, the
     * current project may never be saved until some other value changes. */
    if ((ui_prefs & PREF_RESTORE_ON) && !as.restore_enabled) {
        as.saved = ~sig;                         /* force exactly one new snapshot */
        as.seen = sig;
        as.t = fm1_ms;                          /* still obey the 10 s quiet period */
    }
    as.restore_enabled = !!(ui_prefs & PREF_RESTORE_ON);
#endif
    if (sig != as.seen || !autosave_quiet()) {
        as.seen = sig;
        as.t = fm1_ms;
        return;
    }
    if (sig == as.saved || !(ui_prefs & PREF_RESTORE_ON) || fm1_ms - as.t < AS_IDLE_MS ||
        (as.wrote && fm1_ms - as.last < (as.err ? AS_RETRY_MS : AS_GAP_MS)))
        return;
    as.last = fm1_ms;
    as.wrote = 1;
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    /* Reference-only autosave: preserve *exactly* the same project settings
     * and six preset IDs as a user-save, never snapshot a sound. An unsaved
     * sound edit is not representable: refuse to replace the last good
     * autosave until the user explicitly saves the modified preset. */
#if FELUCCA_PROJECT_REFS_WRITE
    if (!mpr_capture_unsaved(proj_cur < 4u ? proj_cur : 0u)) {
        as.err = 1u;
        return;
    }
    proj_wire_gen++;
    as.err = st_save(OBJ_AUTOSAVE, proj_wire_u.raw, MPR_MAX_RECORD) != 0;
#else
    return; /* no implicit writes on a project-write-locked build */
#endif
#else
    project_capture(&proj_scratch);
    proj_wire_gen++;
    as.err = !proj_pack(&proj_wire, &proj_scratch) || st_save(OBJ_AUTOSAVE, &proj_wire, sizeof proj_wire) != 0;
#endif
    if (!as.err) {
        as.saved = sig;
        as.writes++;
    }
#endif
}

/* power-on, after the defaults (main.c): the autosave becomes the music when `allowed` (no crash, hang or failed boot
 * before) and RESTORE LAST is ON; an autosave that does not load (none, torn, damaged, another format) is ignored.
 * The music now (restored or not) is what is saved: nothing is written until it changes. 1 = restored */
static int autosave_boot(int allowed)
{
    int rc = 0;
#if FELUCCA_FLASH
    if (flash_ok && allowed && (ui_prefs & PREF_RESTORE_ON)) {
        int n;
        proj_wire_gen++;
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
        /* Incompatible legacy FUN autosaves are ignored intentionally.
         * An MPR1 backup is valid only with its exact fixed-size record;
         * preset references and their current sounds are re-validated
         * before any project settings are applied. */
        n = st_load(OBJ_AUTOSAVE, proj_wire_u.raw, MPR_MAX_RECORD);
        if (n == MPR_MAX_RECORD && !mpr_restore_unsaved(proj_wire_u.raw)) {
            ui_message("RESTORED");
            rc = 1;
        }
#else
        n = st_load(OBJ_AUTOSAVE, &proj_wire, sizeof proj_wire);
        if (n > 0 && proj_import(&proj_scratch, &proj_wire, n)) {
            proj_bound(&proj_scratch);
            if (!project_restore_runtime(&proj_scratch)) {
                ui_message("RESTORED");
                rc = 1;
            }
        }
#endif
    }
#else
    (void)allowed;
#endif
#if MASHINA_LIBRARY_SLOTS == 96u && !(defined(MASHINA_CLEAN_PREVIEW) && MASHINA_CLEAN_PREVIEW)
    if (!rc && !MASHINA_FACTORY_UNPACK(0,proj_wire_u.raw) && !mpr_restore_unsaved(proj_wire_u.raw))
        rc=1;
#endif
    as.saved = as.seen = autosave_sig();
#if defined(FELUCCA_PROJECT_REFS) && FELUCCA_PROJECT_REFS
    as.restore_enabled = !!(ui_prefs & PREF_RESTORE_ON);
    /* If enabled but no usable previous MPR1 autosave exists, write the
     * current valid startup performance after the quiet interval. This
     * does not overwrite a previous usable snapshot after a clean boot. */
    if (as.restore_enabled && !rc && allowed)
        as.saved = ~as.seen;
#endif
    as.t = fm1_ms;
    return rc;
}

#if FELUCCA_FLASH
_Static_assert(sizeof(project_store_t) <= ST_PAYLOAD_MAX, "project does not fit one flash sector");
_Static_assert(sizeof(persist_t) <= ST_PAYLOAD_MAX, "settings do not fit one flash sector");
#endif
#endif /* PROJ_HOST */
