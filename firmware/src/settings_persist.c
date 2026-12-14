/* SPDX-License-Identifier: GPL-3.0-only
 * Portions Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* Shared PER6 layout (unchanged PER5 prefix, 66-byte MIDI LEARN extension): each feature updates only its own fields, preserving
 * the other feature's saved preferences when either is built independently.
 * PER1/PER2 are upstream; PER3 added bold; PER4 added favorites; PER5 adds six receive channels; PER6 adds 22 MIDI LEARN assignments.
 * palette: UI_PAL_TAG + index; Live normalizes every imported/exported value to JIANT (74).
 * bold: no longer used (one font weight); kept as it was saved, unless it holds the HOLD setting (panel.c).
 * zoom: no longer used (the large readout); kept as it was saved, unless it holds the LEDS setting (panel.c).
 * favorites.factory[15][23]: JIANT_PAL_SEEN (JIANT 0.6.81). [15][20]: SKIN (JIANT 0.8.9; 0 = COLORS; 0.9.7: 3 AIR, new settings'; 0.9.17: 1, the retired BOTTOM, = AIR). [15][19]: SCOPE (0.9.7; 0 = OFF). favorites.factory[15][28..31]: CLICK / CLICK LEVEL / COUNT-IN (1.1), STYLE, MENU's flags, [31] the layers seen (0.9.5: unused, kept as saved) (bytes no
 * engine uses; 0 in older settings = every one's default); [15][27]: SCREEN OFF (1.1.5; 0 = 30 MIN, the default).
 * [15][0..12] (0.9.5): how many times each teaching hint has been given (ui.c hint_given; 0 in older settings = not yet).
 * MENU's flags (ui.c PREF_*) are append-only bits whose 0 is the default: BPM LOCK (16) is clear in every older setting
 * = unlocked. Live enforces ANIMATION OFF (2) and LARGE ON (32) on import/export; all other flag bits remain as saved. */
#include "midi_rx.h"
#include "audio_output.h"

typedef struct {
    uint32_t magic, palette, lowcut, zoom;
    panel_t panel;
    uint32_t bold;
    struct { uint8_t factory[16][32]; uint32_t user, filter; } favorites;
    uint8_t midi_rx[6], rx_reserved[2];         /* PER5 extension; the PER4 prefix is unchanged */
    uint8_t ml_extra[66];                       /* PER6: learned CC entries 11..32, three bytes each */
    uint8_t ml_reserved[2];                      /* explicit alignment, zero on export */
} persist_t;
#define PERSIST_V5_SIZE (sizeof(persist_t) - 68u)
#define PERSIST_V4_SIZE (PERSIST_V5_SIZE - 8u)
#define PERSIST_MAGIC_V4 0x50455234u
#define PERSIST_MAGIC_V5 0x50455235u
#define PERSIST_MAGIC 0x50455236u
#define JIANT_PAL_SEEN 0x4Au                    /* favorites.factory[15][23]: the palette set to JIANT once */

/* Normalize in place; 1 = current, 2 = migrated, 0 = invalid. */
static int settings_import(persist_t *p, int n)
{
    int current = n == (int)sizeof *p && p->magic == PERSIST_MAGIC;
#if MASHINA_SYNTH_ONLY
    const int old5=0, old4=0, old3=0, old2=0, old1=0;
#else
    int old5 = n == (int)PERSIST_V5_SIZE && p->magic == PERSIST_MAGIC_V5;
    int old4 = n == (int)PERSIST_V4_SIZE && p->magic == PERSIST_MAGIC_V4;
    int old3 = n == (int)(PERSIST_V4_SIZE - sizeof p->favorites) && p->magic == 0x50455233u;
    int old2 = n == (int)(PERSIST_V4_SIZE - sizeof p->favorites - sizeof p->bold) && p->magic == 0x50455232u;
    int old1 = n == (int)(8u + sizeof(panel_t)) && p->magic == 0x50455231u;
#endif
    if (!(current || old5 || old4 || old3 || old2 || old1)) return 0;
    if (old1) {
        panel_t old;
        memcpy(&old, (uint8_t *)p + 8, sizeof old);
        p->panel = old;
        p->lowcut = p->zoom = 0;
    }
    if (old1 || old2) p->bold = 0;
    if (!(current || old5 || old4)) memset(&p->favorites, 0, sizeof p->favorites);
    for (uint32_t i = 0; i < 6u; i++) {
        if (!(current || old5) || p->midi_rx[i] < 1u || p->midi_rx[i] > 16u)
            p->midi_rx[i] = (uint8_t)(i + 1u);
        midi_rx[i] = p->midi_rx[i];
    }
    memset(p->rx_reserved, 0, sizeof p->rx_reserved);
#ifdef FELUCCA_MIDI_LEARN
    /* Old settings kept ten entries in reserved favorites row.
     * PER6 adds the other 22; a PER5 import must not read beyond its length. */
    memcpy(ml_table, &p->favorites.factory[ENGI_RESERVED_1][2], 3u * ML_OLD_N);
    if (current)
        memcpy(ml_table + 3u * ML_OLD_N, p->ml_extra, sizeof p->ml_extra);
    else
        memset(ml_table + 3u * ML_OLD_N, 0, sizeof p->ml_extra);
#endif
    if (!current) memset(p->ml_extra, 0, sizeof p->ml_extra);
    memset(p->ml_reserved, 0, sizeof p->ml_reserved);
    p->favorites.factory[15][20] = 3u;           /* Live: SKIN AIR, including legacy and restored settings. */
    if (p->favorites.factory[15][19] > 1u)         /* SCOPE (0.9.7, ui.c ui_scope): unknown = OFF (0, older settings too) */
        p->favorites.factory[15][19] = 0;
    p->favorites.factory[15][29] = 0;           /* Live: STYLE FLAT, including LINE, PIXEL and unknown legacy values. */
    {   /* CLICK, CLICK LEVEL, COUNT-IN (ui.c ui_rec_prefs): two bits each, 3 is no value: the default (0) */
        uint32_t b = p->favorites.factory[15][28], f;
        for (f = 0; f < 3u; f++)
            if (((b >> (2u * f)) & 3u) == 3u)
                b &= ~(3u << (2u * f));
        p->favorites.factory[15][28] = (uint8_t)b;
    }
    if (p->favorites.factory[15][21] > 3u)         /* USB STEMS / IN+OUT / STEMS+IN (0.7.1, 0.7.5, 0.8.0, ui.c usb_out): unknown = stereo */
        p->favorites.factory[15][21] = 0;
    if (p->favorites.factory[15][22] > 4u)         /* USB LEVEL past FIXED (0.7.0, ui.c usb_lvl): unknown = FULL */
        p->favorites.factory[15][22] = 0;
    if (p->favorites.factory[15][26] > 2u)         /* LOAD (JIANT 0.6.30, ui.c ui_load): unknown = FULL */
        p->favorites.factory[15][26] = 0;
    if (p->favorites.factory[15][24] > 3u)         /* MIDI OUT (JIANT 0.6.72, ui.c midi_out_mode): unknown = KEYS */
        p->favorites.factory[15][24] = 0;
    if (p->favorites.factory[15][17] > 127u)       /* (0.9.12) MENU > SYSTEM > CPU, CPU CLOCK (cpu_safe.c cpu_cfg): unknown =
                                                     * 2 CORES, 360 MHZ (0, older settings too) */
        p->favorites.factory[15][17] = 0;
    if (p->favorites.factory[15][27] > 7u)         /* SCREEN OFF (1.1.5, ui.c SCR_CODE): unknown = 0 (NEVER since 1.1.5.1) */
        p->favorites.factory[15][27] = 0;
    /* Retired LIST-category byte: only an explicit new tag means MONO.
     * Old settings and backups default to stereo without changing record size. */
    audio_out_mono = p->favorites.factory[15][18] == 0xA1u;
    p->favorites.factory[15][18] = audio_out_mono ? 0xA1u : 0u;
    p->favorites.factory[15][30] |= 34u; /* Live: ANIMATION OFF (2), LARGE ON (32). */
    p->magic = PERSIST_MAGIC;
    p->palette = palette_to_stored(UI_JIANT_INDEX);
    settings.magic = SETTINGS_MAGIC;
    settings.palette = palette_from_stored(p->palette);
    settings.lowcut = p->lowcut;
    settings.zoom = p->zoom;
    settings_hold = (uint8_t)hold_from_stored(p->bold);
    settings_leds = (uint8_t)leds_from_stored(p->zoom);
#ifdef FELUCCA_FAVORITES
    memcpy(&favorites, &p->favorites, sizeof favorites);
    favorites.filter = favorites.filter == 1u;
#if defined(SMP_SET_PERC) && !MASHINA_SYNTH_ONLY
    if ((favorites.factory[ENGI_SAMPLE][0] >> SMP_SET_PERC) & 1u) {   /* SAMPLE's PERC (preset 4, retired): DRUM's */
        favorites.factory[ENGI_DRUM][0] |= 1u;                         /* kit (core.h drum_from_perc) */
        favorites.factory[ENGI_SAMPLE][0] &= (uint8_t)~(1u << SMP_SET_PERC);
    }
#endif
#endif
    if (p->panel.magic == PANEL_MAGIC) panel = p->panel;
    return current ? 1 : 2;
}

/* Historical boot hook. Import already enforces JIANT; preserve the obsolete marker byte,
 * so an already normalized record does not acquire a boot-only change or cause a flash write. */
static void settings_jiant_once(persist_t *p)
{
    p->palette = palette_to_stored(UI_JIANT_INDEX);
    settings.palette = UI_JIANT_INDEX;
}

/* At power-on with no settings saved: independent RX defaults and the fixed display profile. */
static void settings_fresh(void)
{
    audio_out_mono = 0;
    for (uint32_t i = 0; i < 6u; i++) midi_rx[i] = (uint8_t)(i + 1u);
#ifdef FELUCCA_MIDI_LEARN
    memset(ml_table, 0, sizeof ml_table);
#endif
#ifdef FELUCCA_FAVORITES
    favorites.factory[15][17] = 4u; /* CPU_320: fresh installations use rated clock */
    favorites.factory[15][20] = SKIN_AIR;
    favorites.factory[15][29] = 0;
    favorites.factory[15][30] |= 34u;
#endif
}

/* Start with the last imported/saved object, including fields owned by a
 * feature absent from this build. No save-on-boot or extra flash writes. */
static void settings_export(persist_t *p)
{
    p->magic = PERSIST_MAGIC;
    for (uint32_t i = 0; i < 6u; i++) p->midi_rx[i] = (uint8_t)midi_rx_channel(i);
    memset(p->rx_reserved, 0, sizeof p->rx_reserved);
#ifdef FELUCCA_MIDI_LEARN
    memcpy(p->ml_extra, ml_table + 3u * ML_OLD_N, sizeof p->ml_extra);
#endif
    memset(p->ml_reserved, 0, sizeof p->ml_reserved);
    p->palette = palette_to_stored(UI_JIANT_INDEX);
    p->lowcut = settings.lowcut;
    p->zoom = settings.zoom = leds_to_stored(settings.zoom, settings_leds);
    p->panel = panel;
    p->bold = hold_to_stored(p->bold, settings_hold);
#ifdef FELUCCA_FAVORITES
    favorites.factory[15][20] = SKIN_AIR;
    favorites.factory[15][29] = 0;
    favorites.factory[15][30] |= 34u;
    memcpy(&p->favorites, &favorites, sizeof favorites);
#endif
#ifdef FELUCCA_MIDI_LEARN
    /* Write the legacy ten *after* copying favorites so they are not overwritten. */
    memcpy(&p->favorites.factory[ENGI_RESERVED_1][2], ml_table, 3u * ML_OLD_N);
#endif
    p->favorites.factory[15][30] |= 34u; /* Live display policy, including builds without favorites. */
    p->favorites.factory[15][29] = 0;
    p->favorites.factory[15][20] = 3u;
    p->favorites.factory[15][18] = audio_out_mono ? 0xA1u : 0u;
}
