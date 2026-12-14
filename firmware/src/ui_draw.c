#if (defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT) || (defined(MASHINA_EMU_BLE) && MASHINA_EMU_BLE)
#define GLO_PAGE(a,b) b
#else
#define GLO_PAGE(a,b) a
#endif
/* SPDX-License-Identifier: GPL-3.0-only
 * Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments
 * Copyright (C) 2026 Juan Ignacio Antonucci (Juan Jiant) */
/* Felucca UI drawing: the header, the four knob cards, the footer (steps + engine / preset / page)
 * and the frame; the panel between the cards and the footer is ui_graph.c. The layout:
 * flat SURF cards and panels on BG,
 * rounded corners, no rules, colours from the theme tokens only (gfx.c T_*). Type: S (12 px) labels,
 * M (15 px) values and the header, L (28 px) big numerals. (JIANT 0.6.56: S Chakra Petch, M IBM Plex Mono, L Michroma 18 px;
 * the JIANT palette's boxes square with HUD corners, gfx.c cv_rrect). A card value too wide for M is set in S;
 * free text (names, messages) is ellipsised at its size. */
static void draw_menu(void);
static int name_on(void);                              /* NAME (ui_name.c) */
static uint64_t lock_held(void);                       /* parameter locks: the steps held on STEP (ui_input.c) */
static void name_draw(void);
static void fill_around(const int16_t (*r)[4], uint32_t n);   /* (0.9.0) BG round a screen's strips */

/* --------------------------------------------------------- drawing --- */
#define COL_W CARD_W                                  /* a card: 57 x 44 at x 3 + 59 c, y 28 */
#define COL_H CARD_H

static int32_t batt_level(void)                         /* thresholds 531 / 561 / 591 on ADC ch3 */
{
    return song.batt_raw >= 591 ? 3 : song.batt_raw >= 561 ? 2 : song.batt_raw >= 531 ? 1 : 0;
}
/* A USB host powers us; there is no separate charger status line.
 * 4 means external power (a steady bolt inside the battery), otherwise its level. */
static int32_t batt_shown(void)
{
    if (usb.config && !usb.suspended)
        return 4;
    return batt_level();
}

/* (0.9.0) a caption drawn over HUD's picture (the strip's words outlined: cv_halo): MID / DIM read poorly there, TEXT */
static uint16_t hud_cap(uint16_t c) { return cv_halo && (c == T_MID || c == T_DIM) ? T_TEXT : c; }
#define HEAD_MID 11                                    /* (0.8.5) the header's middle row: its ink centred on it (the
                                                        * rule at 22) */
/* REC: filled, the selected track armed; outlined, another track armed. (0.8.5, the mock-up's skin) a dot, 9 px, its
 * ink centred on the header's row 11 in a 16 px cell at x (x + 3 .. x + 11) */
static void draw_rec_mark(int32_t x, uint16_t bg)
{
    if (!song.rec)
        return;
    uint16_t keep[25];
    int ring = !((song.rec >> song.sel) & 1u), pic = cv_halo && ring;   /* (0.9.0) HUD's HOME: the ring's hole the picture */
    if (pic)
        cv_keep(x + 5, HEAD_MID - 2, 5, 5, keep, 0);
    cv_rrect(x + 3, HEAD_MID - 4, 9, 9, 4, T_REC, bg);
    if (pic) {
        keep[0] = keep[4] = keep[20] = keep[24] = swap16(T_REC);   /* (the hole's corners: the ring's) */
        cv_keep(x + 5, HEAD_MID - 2, 5, 5, keep, 1);
    } else if (ring)
        cv_rrect(x + 5, HEAD_MID - 2, 5, 5, 2, bg, T_REC);
}

/* the battery: (0.8.5, as the mock-up) an outline 13 x 9 (rows 7..15) and its charge inside, 0..3 thirds of 9 px
 * (the stock thresholds); USB power (4): full, THEME. One third left: the accent; else MID */
static uint32_t batt_icon(int32_t lvl)
{
    static const uint8_t I[5] = {ICON_X_BAT0, ICON_X_BAT1, ICON_X_BAT3, ICON_X_BAT4, ICON_X_BAT_CHG};
    return I[clamp(lvl, 0, 4)];
}
/* (JIANT 0.5) the load: how much of the audio's time the sound takes now (audio.c song.cpu_q8, averaged); 0..5.
 * (0.8.5, the mock-up) five bars 3 x 7 side by side left of the battery, lit THEME from the left, the rest RAISE */
static uint32_t head_load(void)
{
    uint32_t l = (song.cpu_q8 * 5u + 128u) >> 8;
    return song.cpu_q8 && !l ? 1u : l > 5u ? 5u : l;
}
#define HEAD_LOAD_X 200                                /* the load's bars: 200 .. 218 */
static void draw_load(int32_t x)
{
    uint32_t k, n = head_load();
    for (k = 0; k < 5u; k++)
        if (k >= n && cv_halo)                          /* (0.9.0) HUD's HOME: an unlit bar outlined, the beings through it */
            cv_frame(x + (int32_t)k * 4, HEAD_MID - 3, 3, 7, T_DIM);
        else
            cv_rect(x + (int32_t)k * 4, HEAD_MID - 3, 3, 7, k < n ? T_THEME : T_RAISE);
}
static void draw_battery(int32_t bx)
{
    int32_t lvl = batt_shown();
    uint16_t c = lvl == 4 ? T_THEME : lvl == 1 ? T_ACCENT : T_MID;
    cv_frame(bx, HEAD_MID - 4, 13, 9, c);
    if (lvl)
        cv_rect(bx + 2, HEAD_MID - 2, lvl >= 3 ? 9 : lvl * 3, 5, c);
}

/* ---------------------------------------------------- rolling digits --- */
/* A number that changes rolls its changed digits like a slot machine; only the drawing: the value, the gauge,
 * the hot colour and the sound change at once. Up: the old digit leaves upward and the new one comes from below;
 * down: the reverse. ROLL_FRAMES UI frames (ui.frame, ~135 ms) on an integer ease-out (ROLL_EASE: cubic, over
 * half-way in a quarter of the time, no overshoot); the ones digit first, each place one frame later, all ending
 * together on a frame equal to the static render. Clipped to the value strip, which alone is redrawn while it
 * rolls (a card: rows ROLL_Y.., the header: the BPM's columns). Characters other than digits never roll.
 * A change during a roll retargets it: it restarts from the value it was going to. Shown at once (no roll):
 * a change within ROLL_SNAP frames of the last one (a fast turn reads better as plain numbers), another
 * shape (length, sign, a non-digit, a name or an enum, a value set in S), another label or unit, a track /
 * engine / palette change (ui.roll[].sig), ui.force (a page change), a card's first draw; MENU > ANIM OFF (#46). */
#define ROLL_FRAMES 9u
#define ROLL_SNAP 3u                                    /* frames (~45 ms) */
#define ROLL_BPM 4u                                     /* ui.roll[]: the four cards, then the header BPM */
#define ROLL_Y (lz_on() ? 14 : 18)        /* a card's value strip: rows 18..34, its figures (21..31) in the middle, */
#define ROLL_H 17                                       /* the label (MONO's chip: to row 17) above it, the gauge (39) below;
                                                         * (0.8.5) a lens page's card (38 tall): rows 14..30, the figures
                                                         * 17..27, the gauge at 33; 0.8.9 SKIN BOTTOM / HUD's
                                                         * knob row (33 tall): rows 11..27, the figures 14..24, the
                                                         * label 4..10, the gauge 28..29) */
#define CARD_VY (ROLL_Y - 1)                            /* the value's line (M) */
#define CARD_XY 4                                       /* (0.8.5) a lens card's label (AF_X): its line, capitals rows 5..11 */
#define CARD_BG T_RAISE                                /* (0.8.5, the mock-up) a card: RAISE */
static const uint8_t ROLL_EASE[17] = {0, 45, 84, 118, 147, 172, 193, 210, 223, 234, 242, 247, 251, 253, 254, 255, 255};

static int roll_digit(char c) { return c >= '0' && c <= '9'; }
/* +1 / -1: b rolls in from a (same length, digits where a has digits, the rest equal and one of + - .),
 * the sign of b - a; 0: b is shown at once */
static int roll_dir(const char *a, const char *b)
{
    uint32_t i;
    int d = 0, neg = 0;
    for (i = 0; a[i] || b[i]; i++) {
        if (i + 1u >= sizeof ui.roll[0].from || roll_digit(a[i]) != roll_digit(b[i]))
            return 0;
        if (!roll_digit(a[i]) && (a[i] != b[i] || (a[i] != '-' && a[i] != '+' && a[i] != '.')))
            return 0;
        neg |= a[i] == '-';
        if (!d && a[i] != b[i])
            d = b[i] > a[i] ? 1 : -1;
    }
    return neg ? -d : d;
}
/* field k now shows b instead of a: roll (a retarget mid-roll), or snap */
static void roll_note(uint32_t k, const char *a, const char *b, int snap)
{
    uint32_t el = (uint8_t)(ui.frame - ui.roll[k].t0);
    int d = roll_dir(a, b);
    ui.roll[k].t0 = (uint8_t)ui.frame;
    ui.roll[k].from[0] = 0;
    if (snap || !d || el < ROLL_SNAP || ANIM_SNAP())
        return;
    str_cpy(ui.roll[k].from, a, sizeof ui.roll[k].from);
    ui.roll[k].dir = (int8_t)d;
}
/* s (M) at x, y with field k's roll: each character at its pen in s (the digits are tabular and never kerned,
 * so the old value has the same pens); a rolling digit has moved o of the strip's h rows (ROLL_EASE, one frame
 * later per place from the right), clipped to the strip. The roll's last frame clears it: the static text. */
static int32_t roll_text(uint32_t k, int32_t x, int32_t y, const char *s, uint16_t fg)
{
    const aafont_t *f = &AF_M;                         /* (0.8.5: the header's BPM in S; 0.8.9, the skins' mock-up: in M) */
    uint32_t e = (uint8_t)(ui.frame - ui.roll[k].t0) + 1u, i, p = 0;
    const char *a = ui.roll[k].from;
    int32_t cy = k < ROLL_BPM ? ROLL_Y : 0, h = k < ROLL_BPM ? ROLL_H : HEAD_RULE_Y;   /* (above the header's rule) */
    uint16_t bg = k < ROLL_BPM ? CARD_BG : T_BG;
    char t[8], ch[2] = {0, 0};
    if (e >= ROLL_FRAMES)
        ui.roll[k].from[0] = 0;
    if (!a[0])
        return cv_text_on(x, y, f, s, fg, bg);
    str_cpy(t, s, sizeof t);
    for (i = 0; s[i]; i++)
        p += (uint32_t)roll_digit(s[i]);
    cv_cy0 = (int16_t)(cy + cv_oy);                     /* the strip (the static characters lie inside it) */
    cv_cy1 = (int16_t)(cy + cv_oy + h);
    cv_scroll = 1;                                      /* (the lint: rolling digits are cut on purpose) */
    for (i = 0; s[i]; i++) {
        int32_t px, ny = y;
        t[i] = 0;
        px = x + text_w(f, t);                          /* (its pen: no digit kerns) */
        t[i] = s[i];
        p -= (uint32_t)roll_digit(s[i]);
        if (s[i] != a[i]) {                             /* p: the places right of it */
            int32_t o = 0, dir = ui.roll[k].dir;
            if (e > p)                                  /* (e < ROLL_FRAMES: the LUT index stays in 1..16) */
                o = (int32_t)((ROLL_EASE[((e - p) * 32u / (ROLL_FRAMES - p) + 1u) >> 1] * (uint32_t)h + 128u) >> 8);
            ch[0] = a[i];
            cv_text_on(px, y - dir * o, f, ch, fg, bg);
            ny = y + dir * (h - o);
        }
        ch[0] = s[i];
        cv_text_on(px, ny, f, ch, fg, bg);
    }
    cv_cy0 = 0;
    cv_cy1 = (int16_t)cv_h;
    cv_scroll = 0;
    return x + text_w(f, s);
}

/* the header (y 0..24). (0.8.5) The approved mock-up's skin: one quiet line over a LINE rule at row 22,
 *   left    (0.8.9, the skins' mock-up: the 0.6 colours) the selected track's number in an ACCENT box (4..16), the play
 *           state (x 22: stopped a MID square, playing a THEME triangle, counting in the accent) and the BPM large, in M
 *           (THEME; the knob turning it: the accent) from x 35, then BPM LOCK's lock and the REC mark (a dot: filled the
 *           selected track armed, a ring another)
 *   centre  what the page is of, centred on x 120 (MID): "T1 . ANALOG ACID" (the track, its engine and sound), on the
 *           song's pages (SAVE, ARRANGE, TOOLS, GLOBAL) "P1 NAME" (the project), on FX "T1" (the accent)
 *   right   the octave ("OCT +2"), or the song row while a song plays (the disc and its number), ending at 196; the load
 *           (five bars 200..218) and the battery (222..234)
 * A message or a layer's label replaces the centre and the octave, centred on x 120, up to 158 px; while the BPM is
 * being changed (a SELECT turn: bpm_t) or in the GLO layer the BPM stays and the message goes right of it (over the
 * right slot). Every element's ink centred on row 11 (HEAD_MID; ui_test.c test_head_centres): S's capitals rows 7..15 */
#define HEAD_SY (HEAD_MID - AF_S_CAP_H / 2 - AF_S_CAP_Y)
#define HEAD_XY (HEAD_MID - AF_X_CAP_H / 2 - AF_X_CAP_Y)   /* (0.8.5) the centre's words in AF_X: capitals rows 8..14 */
#define HEAD_MY CAP_IN(M, H_HEAD)                      /* (the menu's and the calibration's own headers: M) */
#define HEAD_BMY (HEAD_MID - AF_M_CAP_H / 2 - AF_M_CAP_Y)   /* (0.8.9) the BPM in M: capitals rows 6..16 */
#define HEAD_TK_X 4                                    /* (0.8.9) the track's box: 4 .. 16, rows 5 .. 17 */
#define HEAD_TR_X 22                                   /* the play state's ink: 22 .. 29 */
#define HEAD_BPM_X 35                                  /* the BPM's pen */
#define HEAD_BAT_X 222                                 /* the battery's outline: 222 .. 234 */
#define HEAD_GRP_R 196                                 /* the octave / song row ends here */
#define HEAD_MSG_W 158                                 /* a message centred on x 120: 41..199 */
#define HEAD_GAP 5                                     /* ink to ink: the BPM -> the lock -> the REC mark */
/* the BPM's pen and ink (b), the play state's ink (mx0 .. mx1), the BPM's rolling strip (sx0 .. sx1): placed by as many
 * 0s as the BPM has digits (tabular figures), so nothing moves while the tempo changes */
typedef struct { int32_t bx, b[4], mx0, mx1, sx0, sx1; } head_geo_t;
static void head_geo(head_geo_t *g, const char *bpm)
{
    char z[8] = "0000000";
    z[str_len(bpm) < 7u ? str_len(bpm) : 7u] = 0;
    g->bx = HEAD_BPM_X;
    text_ink(&AF_M, z, g->b);
    g->mx0 = HEAD_TR_X;
    g->mx1 = HEAD_TR_X + 8;
    g->sx0 = g->mx1 + 1;
    g->sx1 = g->bx + g->b[2] + 2;
}
static void head_transport(void)
{
    int32_t r, k;
    uint16_t c = seq_counting() ? T_ACCENT : song.playing ? T_THEME : T_MID;
    if (!song.playing && !seq_counting()) {
        cv_rect(HEAD_TR_X, HEAD_MID - 4, 8, 9, c);
        return;
    }
    for (k = cv_halo; k >= 0; k--)                      /* (0.8.9) a triangle, 8 x 11, pointing right (HUD: its outline) */
        for (r = 0; r < 11; r++)
            cv_rect(HEAD_TR_X + k, HEAD_MID - 5 + r + k, 1 + (5 - (r < 5 ? 5 - r : r - 5)) * 7 / 5, 1, k ? T_BG : c);
}
static void sound_name(const track_t *t, char *b);
/* the centre's words (b holds 40) and their colour */
static uint16_t head_title(char *b)
{
    const page_t *pg = cur_page();
    int glob = !ui.home && !ui.layer && (pg->graph == GR_SLOTS || pg->graph == GR_SONG || pg->graph == GR_TOOLS ||
                                         pg->fam == FAM_GLO || pg->fam == FAM_SAVE);
    if (ui.menu) {                                      /* (0.8.5) the menu: "MENU . DISPLAY", "ABOUT / CREDITS" */
        str_cpy(b, ui.menu == 2 ? "ABOUT / CREDITS" : ui.menu == 3 ? "ABOUT / PROFILE" : "MENU \xB7 ", 40);
        if (ui.menu == 1)
            str_cpy(b + str_len(b), MTAB_NAME[menu_tab()], 16);
        return T_VALUE;
    }
    b[0] = 'T';
    b[1] = (char)('1' + song.sel % NTRK);
    b[2] = 0;
    if (!ui.home && !ui.layer && pg->fam == FAM_FX)
        return T_ACCENT;
    /* USER and PRESETS act on the selected track, not the project.
     * Show the track number and current sound even while choosing a USER slot. */
    if (save_sound_header(pg)) {
        str_cpy(b + 2, " - ", 4);
        sound_name(TSEL, b + 5);
        if (!b[5])
            str_cpy(b + 5, trk_engp(TSEL)->name, 16);
        return T_VALUE;
    }
    if (glob) {
        char nm[16];
        b[0] = 'P';
        fmt_int(b + 1, (int32_t)song_cur + 1);
        if (graph_project_used(0) && graph_project_name(0)[0])   /* (0.8.5) the project's name: its section A's (as the */
            str_cpy(nm, graph_project_name(0), sizeof nm);        /* library's), else the slot's last loaded / saved */
        else
            project_cur_name(nm);
        str_cpy(b + str_len(b), " ", 2);
        str_cpy(b + str_len(b), nm[0] ? nm : "NO NAME", 16);
        return T_VALUE;
    }
    str_cpy(b + 2, " \xB7 ", 4);
    str_cpy(b + str_len(b), trk_engp(TSEL)->name, 12);
    sound_name(TSEL, b + str_len(b) + 1u);
    if (b[str_len(b) + 1u])
        b[str_len(b)] = ' ';
    return T_MID;
}
/* a message / a layer's label at x, or centred on x 120 (x < 0), at most maxw px with its
 * icon (ui.c MSG_NOFILE: the accent's) */
static void head_msg(int32_t x, int32_t maxw)
{
    const char *m = ui.msg_t ? ui.msg : layer_head();
    int icon = m[0] == MSG_NOFILE[0];
    int32_t iw = icon ? text_w(&AF_X, "!") + KH_GAP : 0;
    /* (0.8.9) a message or a layer's name ("[GLO] SET", "[FX] LATCH") in plain words, AF_X as the header's centre
     * (was S with a keycap, Felucca's): a message TEXT, a layer THEME */
    if (x < 0)
        x = 120 - HALF_UP(iw + (text_w(&AF_X, m + icon) < maxw - iw ? text_w(&AF_X, m + icon) : maxw - iw));
    if (icon) {                                       /* (0.8.5: no icons; "!" in the accent) */
        GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
        x = cv_text(x, HEAD_XY, &AF_X, "!", T_ACCENT) + KH_GAP;
    }
    GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
    cv_free_text(x, HEAD_XY, &AF_X, m + icon, ui.msg_t ? T_TEXT : T_THEME, T_BG, maxw - iw);
}
/* the octave, or the song row while a song plays, its right end at HEAD_GRP_R; its left end */
static int32_t head_group(void)
{
    char b[8];
    int32_t x, x0;
    if (chain.running) {
        fmt_int(b, (int32_t)chain.row + 1);
        uint16_t keep[4];
        x0 = x = HEAD_GRP_R - (12 + 3 + text_w(&AF_S, b));
        if (cv_halo)                                    /* (0.9.0) HUD's HOME: its hole the picture */
            cv_keep(x + 5, HEAD_MID - 1, 2, 2, keep, 0);
        cv_rrect(x + 1, HEAD_MID - 5, 10, 10, -5, hud_cap(T_MID), T_BG);   /* SONG: the disc (drawn, 0.8.5) */
        if (cv_halo)
            cv_keep(x + 5, HEAD_MID - 1, 2, 2, keep, 1);
        else
            cv_rect(x + 5, HEAD_MID - 1, 2, 2, T_BG);
        x += 12 + 3;
    } else {
        str_cpy(b, song.octave > 0 ? "+" : "", sizeof b);
        fmt_int(b + str_len(b), song.octave);
        x0 = x = HEAD_GRP_R - (text_w(&AF_S, "OCT") + 4 + text_w(&AF_S, b));
        GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
        x = cv_text(x, HEAD_SY, &AF_S, "OCT", hud_cap(T_MID)) + 4;
    }
    GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
    cv_text(x, HEAD_SY, &AF_S, b, T_VALUE);
    return x0;
}
static void draw_head(void)
{
    char b[16], ttl[40];
    head_geo_t g;
    uint16_t tc = head_title(ttl);
    uint32_t rec = (song.rec >> song.sel) & 1u ? 2u : song.rec != 0u;   /* 2 the selected track armed, 1 another */
    uint32_t sig = (uint32_t)song.playing * 3u + rec * 5u + (uint32_t)(song.octave + 8) * 11u + song.sel * 13131u +
                   (ui.msg_t ? str_hash(7u, ui.msg) : ui.layer * 7919u) + (uint32_t)song.g[G_BPM] * 101u + (ui.bpm_t != 0) * 31u +
                   (uint32_t)seq_counting() * 7u + (ui_prefs & PREF_BPM_LOCK) * 4099u +
                   (uint32_t)batt_shown() * 7777u + (chain.running ? (chain.row + 1u) * 104729u : 0u) +
                   head_load() * 0x9E3779B1u + str_hash(tc, ttl) * 3u;
    int msg = ui.msg_t || ui.layer;
    int centre = !msg || ui.bpm_t || ui.layer == LAYER_GLO;   /* the BPM being changed: it stays, the message right */
    int32_t lx, r = HEAD_LOAD_X - 6;
    if (song.g[G_BPM] != ui.roll_bpm) {
        char a[8];
        fmt_int(a, ui.roll_bpm);
        fmt_int(b, song.g[G_BPM]);
        roll_note(ROLL_BPM, a, b, ui.force);
        ui.roll_bpm = song.g[G_BPM];
    } else if (ui.force) {
        ui.roll[ROLL_BPM].from[0] = 0;
    }
    fmt_int(b, song.g[G_BPM]);
    head_geo(&g, b);
    if (!ui.force && sig == ui.head_sig) {
        if (ui.roll[ROLL_BPM].from[0]) {               /* rolling: the BPM's strip only (the rule under it again) */
            cv_begin((uint32_t)(g.sx1 - g.sx0), H_HEAD, T_BG);
            roll_text(ROLL_BPM, g.bx - g.sx0, HEAD_BMY, b, T_VALUE);
            if (!skin_hud())
                cv_rect(0, HEAD_RULE_Y, g.sx1 - g.sx0, 1, T_LINE);
            cv_blit((uint32_t)g.sx0, Y_HEAD);
        }
        return;
    }
    ui.head_sig = sig;
    lz_begin(240, H_HEAD, 0, Y_HEAD);
    tc = hud_cap(tc);
    if (!ui.menu) {                                     /* (0.8.9) the track's box, as the 0.6 had it */
        char n[2] = {(char)('1' + song.sel % NTRK), 0};
        uint8_t h = cv_halo;
        cv_rrect(HEAD_TK_X, HEAD_MID - 6, 13, 13, 3, T_ACCENT, T_BG);
        cv_halo = 0;
        GFX_HOOK_ALIGN(HEAD_TK_X, HEAD_MID - 6, HEAD_TK_X + 13, HEAD_MID + 7, AL_HV, "header track number in its box");
        cv_text_in(HEAD_TK_X, HEAD_XY, 13, &AF_X, n, T_INK, T_ACCENT);
        cv_halo = h;
    }
    head_transport();
    if (!ui.roll[ROLL_BPM].from[0])
        GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
    roll_text(ROLL_BPM, g.bx, HEAD_BMY, b, T_VALUE);
    lx = g.bx + g.b[2];                                /* the right end of the BPM's ink (and what follows it) */
    if (ui_prefs & PREF_BPM_LOCK) {                    /* BPM LOCK ON (#58): the lock right of the BPM */
        int32_t x = lx + HEAD_GAP;                     /* (0.8.5: drawn) a shackle over a body, 8 x 10 */
        cv_rect(x + 2, HEAD_MID - 5, 4, 1, T_MID);
        cv_rect(x + 1, HEAD_MID - 4, 1, 3, T_MID);
        cv_rect(x + 6, HEAD_MID - 4, 1, 3, T_MID);
        cv_rect(x, HEAD_MID - 1, 8, 6, T_MID);
        lx += HEAD_GAP + 8;
    }
    if (song.rec) {                                    /* REC: its dot (x + 3 .. x + 11 of its cell) */
        draw_rec_mark(lx + HEAD_GAP - 3, T_BG);
        lx += HEAD_GAP + 9;
    }
    if (!msg && (chain.running || song.octave))
        r = head_group() - 6;
    if (!msg) {                                        /* the centre's words on x 120, between the BPM and the right */
        int32_t w = text_w(&AF_X, ttl), x = 120 - HALF_UP(w), l = lx + 8;
        if (x + w > r) x = r - w;
        if (x < l) x = l;
        GFX_HOOK_ALIGN(0, 0, 0, HEAD_RULE_Y, AL_V, "header text on its middle");
        cv_free_text(x, HEAD_XY, &AF_X, ttl, tc, T_BG, r - x);   /* (0.8.5: AF_X, the mock-up's small mono) */
    } else if (centre) {                               /* right of the BPM, over the right slot */
        int32_t x = lx + 9 > 142 ? lx + 9 : 142;
        head_msg(x, 236 - x);
    } else {                                           /* centred on x 120, clear of the BPM and the REC mark */
        head_msg(-1, lx + 8 > 120 - HEAD_MSG_W / 2 ? 2 * (120 - (lx + 8)) : HEAD_MSG_W);
    }
    if (!(msg && centre)) {
        draw_battery(HEAD_BAT_X);
        draw_load(HEAD_LOAD_X);
    }
    if (!skin_hud()) {                                  /* the rule (0.8.9 HUD, 0.9.7 AIR: none, the words float) */
        cv_rect(0, HEAD_RULE_Y, 240, 1, T_LINE);
        GFX_HOOK_RULE(0, HEAD_RULE_Y, 240, 1);
    }
    lz_blit(0, Y_HEAD);
}
/* A divider primitive retained for the host layout lint. */
static void lcd_rule(uint32_t x, uint32_t y, uint32_t w, uint32_t h)
{
    lcd_fill(x, y, w, h, T_RULE);
    GFX_HOOK_RULE(x, y, w, h);
}
/* full redraw: the strips (header, cards, panel, footer) cover the rest; only the BG between them is filled.
 * (0.8.5, the mock-up's skin) the cards RAISE boxes: no dividers between them */
static void draw_frame(void)
{
    uint32_t i, ch = card_h(), gy = graph_y(), gh = graph_h(), cy = card_y(), fy = foot_y();   /* (MENU > LARGE: tall
                                                         * cards, a strip; 0.8.5 a lens page: the mock-up's) */
    if (cy > gy) {                                      /* (0.8.9) BOTTOM, HUD: the panel, then the knobs' row */
        lcd_fill(0, H_HEAD, 240, gy - H_HEAD, T_BG);
        lcd_fill(0, gy + gh, 240, cy - gy - gh, T_BG);
        lcd_fill(0, cy + ch, 240, fy - cy - ch, T_BG);
    } else {
        lcd_fill(0, H_HEAD, 240, cy - H_HEAD, T_BG);
        lcd_fill(0, cy + ch, 240, gy - cy - ch, T_BG);
        lcd_fill(0, gy + gh, 240, fy - gy - gh, T_BG);
    }
    lcd_fill(0, cy, (uint32_t)CARD_X(0), ch, T_BG);
    for (i = 0; i < 4u; i++)                            /* right of each card */
        lcd_fill((uint32_t)(CARD_X(i) + CARD_W), cy, i < 3u ? (uint32_t)(CARD_X(i + 1u) - CARD_X(i) - CARD_W) :
                 240u - (uint32_t)(CARD_X(i) + CARD_W), ch, T_BG);
}

/* MOTION on the cards (#63: values that move on their own): the selected track's motion-driven parameters
 * (motion.c motion_mask: PLAY ON and an event for the id), once per draw_columns; card_mot_next is set just
 * before a draw_column of a track parameter (card_mot_of) and taken by it; card_mot: the cards drawn with it. */
static uint32_t card_mot_mask[(P_COUNT + 31u) / 32u];
static uint8_t card_mot_next, card_mot;
static void card_mot_of(const int16_t *vp)
{
    uintptr_t id = ((uintptr_t)vp - (uintptr_t)TSEL->p) / sizeof *vp;   /* (not the track's: huge) */
    card_mot_next = (uint8_t)(id < P_COUNT && ((card_mot_mask[id / 32u] >> (id % 32u)) & 1u));
}

/* MENU > LARGE, a tall card (ui.c LK_TALL; 57 x LG_CARD_H): which knob it is (a "K1" pill in M, the keycap's colours,
 * the accent while it turns, DIM when the knob does nothing here) and the icon at the right of it; the label in M
 * centred (S when M is too wide); the value centred in L, its figures twice the height of M (M, then S, when L is too
 * wide or the sparse L face lacks a glyph: gen_aa_font.py L_CHARS); the unit (S) centred under it; the gauge. The
 * value snaps (no rolling digits). MONO, the knob just turned: the label inverted as on the small cards. */
#ifndef LARGE_HOOK
#define LARGE_HOOK(s, why) ((void)0)                    /* host: a tall card's value and its face (0 L, 1 M: a glyph not
                                                         * in L, 2 M: L too wide, 3 S) */
#endif
#define LG_MY 4                                         /* the K pill: rows 4..21 */
#define LG_MH 18
#define LG_LY 24                                        /* the label's line: M capitals rows 28..38 */
#define LG_VB 49                                        /* the value's band: L capitals rows 49..69 */
#define LG_UY 73                                        /* the unit's line (S capitals rows 76..84) */
#define LG_GY 92                                        /* the gauge, 3 px */
/* a card's gauge and value: (0.8.5, the mock-up) the gauge THEME, the value TEXT; only the knob just turned (T_ACCENT)
 * stands out. (0.9.5, as the 0.6.36 had it) JIANT (thermal): each card's colour its value as heat, violet low .. cream
 * high, the gauge in it and the value lifted a fifth toward the text (so the cold end reads); a bipolar parameter (its
 * range across 0) by its distance from the centre, cold in the middle */
static uint8_t card_bip;                                /* the card being drawn: a bipolar parameter (ratio_of) */
static uint16_t gauge_col(int32_t ratio)
{
    return heat_on(ratio) ? card_heat(ratio, card_bip) : T_THEME;
}
static uint16_t value_col(uint16_t vc, int32_t ratio)
{
    (void)ratio;
    return vc == T_DIM ? T_DIM : T_VALUE; /* orange editable values, grayscale gauges */
}
static uint8_t card_free_next;                          /* (0.8.5) the next draw_column's value is a name: free text */
static uint8_t card_arm_next;                           /* (0.8.5) the next draw_column is an action armed (OCT+ does it):
                                                         * the card TINT, its label THEME, as the mock-up's */
static void draw_column_tall(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc, int32_t ratio,
                             uint32_t icon, int hot, int mot, int32_t kid)
{
    uint16_t lc = hot ? T_ACCENT : mot ? T_THEME : T_MID;
    const aafont_t *lf = &AF_M, *vf = &AF_L;
    int32_t ly = LG_LY, vy, lw = 0, mw;
    char k[3] = {'K', (char)('1' + c), 0};
    uint32_t ic = mot ? ICON_X_MOTION : icon, isz = 16u;
    /* Industrial edit prototype: flat, unframed parameter columns.
     * Preserve the existing four-knob mapping, value fitting, units and gauges. */
    cv_begin(COL_W, LG_CARD_H, T_BG);
    cv_rrect(0, 0, COL_W, LG_CARD_H, 0, T_SURF, T_BG);
    if (hot)
        cv_rect(0, 0, COL_W, 2, T_ACCENT);
    {   /* the knob: "K1" .. "K4" on a pill */
        uint16_t fill = hot ? T_ACCENT : label[0] || val[0] ? T_KEY : T_DIM;
        mw = ink_w(&AF_M, k) + 10;
        cv_rrect(5, LG_MY, mw, LG_MH, 5, fill, T_SURF);
        GFX_HOOK_ALIGN(5, LG_MY, 5 + mw, LG_MY + LG_MH, AL_HV, "large card knob pill");
        cv_text_in(5, LG_MY + CAP_IN(M, LG_MH), mw, &AF_M, k, T_INK, fill);
    }
    if (!label[0] && !val[0]) {                         /* a knob that does nothing on this page */
        cv_blit((uint32_t)CARD_X(c), card_y());
        return;
    }
    (void)ic; (void)isz;
    if (mot && label[0]) {                              /* (0.8.5: no icons) MOTION: a dot on the pill's line */
        GFX_HOOK_ALIGN(0, LG_MY, 0, LG_MY + LG_MH, AL_V, "large card icon on its pill's line");
        cv_rrect(COL_W - 5 - 12, LG_MY + HALF_UP(LG_MH - 8), 8, 8, -4, hot ? T_ACCENT : T_THEME, T_SURF);
    }
    if (label[0]) {
        if ((lw = ink_w(lf, label)) > COL_W - 6) {      /* M too wide: S, on the same capitals' middle */
            lf = &AF_S;
            ly = LG_LY + AF_M_CAP_Y + HALF_UP(AF_M_CAP_H - AF_S_CAP_H) - AF_S_CAP_Y;
            lw = ink_w(lf, label);
        }
        if (hot && T_ACCENT == T_MID) {                 /* MONO: the label inverted, the chip 2 px round its ink */
            int32_t cy = ly + (lf == &AF_M ? AF_M_CAP_Y : AF_S_CAP_Y), chh = lf == &AF_M ? AF_M_CAP_H : AF_S_CAP_H;
            int32_t x0 = HALF_UP(COL_W - lw) - 2;
            cv_rrect(x0, cy - 3, lw + 4, chh + 6, 3, T_ACCENT, T_SURF);
            GFX_HOOK_ALIGN(x0, cy - 3, x0 + lw + 4, cy + chh + 3, AL_HV, "large card label chip (MONO hot)");
            cv_text_in(0, ly, COL_W, lf, label, T_INK, T_ACCENT);
        } else {
            GFX_HOOK_ALIGN(0, 0, COL_W, 0, AL_H, "large card label centred");
            cv_text_in(0, ly, COL_W, lf, label, lc, T_SURF);
        }
    }
    if (kid >= 0) {                                     /* "[OCT+]": the keycap, centred */
        GFX_HOOK_ALIGN(0, LG_VB, COL_W, LG_VB + AF_L_CAP_H, AL_HV, "large card keycap centred");
        cv_keycap(HALF_UP(COL_W - kc_w((uint32_t)kid)), LG_VB + HALF_UP(AF_L_CAP_H - KC_H), (uint32_t)kid,
                  vc == T_ACCENT || vc == T_DIM ? vc : T_KEY, T_INK, T_SURF);
    } else if (val[0]) {
        int why = !large_face_has(val) ? 1 : ink_w(vf, val) > COL_W - 6 ? 2 : 0;
        if (why)
            vf = &AF_M;
        if (vf == &AF_M && ink_w(vf, val) > COL_W - 6)
            vf = &AF_S, why = 3;
        LARGE_HOOK(val, why);
        vy = vf == &AF_L ? LG_VB - AF_L_CAP_Y : vf == &AF_M ? LG_VB + HALF_UP(AF_L_CAP_H - AF_M_CAP_H) - AF_M_CAP_Y
                                                          : LG_VB + HALF_UP(AF_L_CAP_H - AF_S_CAP_H) - AF_S_CAP_Y;
        if (vf == &AF_S && ink_w(vf, val) > COL_W - 4) {   /* (a value always fits: the lint reports one cut) */
            cv_text_fit(2, vy, vf, val, vc, T_SURF, COL_W - 4);
        } else {
            GFX_HOOK_ALIGN(0, LG_VB, COL_W, LG_VB + AF_L_CAP_H, AL_HV, "large card value centred");
            cv_text_in(0, vy, COL_W, vf, val, vc, T_SURF);
        }
    }
    if (unit[0]) {
        GFX_HOOK_ALIGN(0, 0, COL_W, 0, AL_H, "large card unit centred");
        cv_text_in(0, LG_UY, COL_W, &AF_S, unit, T_MID, T_SURF);
    }
    if (ratio >= 0) {
        int32_t gw = COL_W - 10, fx = ratio * gw / 1000;
        cv_rrect(5, LG_GY, gw, 3, 1, T_BG, T_SURF);
        cv_rrect(5, LG_GY, fx < 3 ? 3 : fx, 3, 1, hot ? T_ACCENT : vc == T_DIM ? T_DIM : gauge_col(ratio), T_BG);
    }
    cv_blit((uint32_t)CARD_X(c), card_y());
}

/* one card = one knob: [icon] LABEL / value unit / gauge on a SURF card, redrawn only when it changed.
 * The value is M, or S when M is too wide (engine names, long ENUMs); the unit S after it. The gauge is
 * a 3 px rounded bar: BG track, THEME fill. The knob just turned (hot): icon, label, value and gauge in
 * the accent. ratio: 0..1000 for the gauge, -1 = no gauge. icon: ICON_* (icons.c), ICON_AUTO = by label;
 * a label too long to share the card with its icon goes without it. A parameter MOTION drives (card_mot_next):
 * the motion icon in place of its own, in the theme colour; a long label moves it left, up to the card's edge;
 * a label with no room for it at all (or FELUCCA_ICONS=0): the label in the theme colour.
 * vc: the value's colour (T_THEME, T_DIM inactive, T_ACCENT the knob just turned) */
/* (0.8.5) a held layer's cards as drawn (ui_layer.c: its KNOBS level draws them as gauges) */
/* (0.8.9, the skins' mock-up: the 0.6 cards' marks) a 7 x 7 mark before a card's label, by the label (a row a byte, bit 6
 * the left column); none for the others (or a label too long to sit after one) */
static const uint8_t CARD_ICO[14][7] = {
    {0x70, 0x08, 0x04, 0x04, 0x02, 0x02, 0x01}, {0x08, 0x14, 0x14, 0x62, 0x02, 0x01, 0x01},   /* cut res */
    {0x08, 0x14, 0x23, 0x20, 0x40, 0x40, 0x40}, {0x70, 0x08, 0x04, 0x04, 0x02, 0x01, 0x01},   /* atk rel */
    {0x04, 0x0C, 0x14, 0x24, 0x44, 0x04, 0x04}, {0x41, 0x22, 0x14, 0x08, 0x14, 0x22, 0x41},   /* wave detune */
    {0x22, 0x22, 0x72, 0x27, 0x22, 0x22, 0x22}, {0x20, 0x2A, 0x6B, 0x7F, 0x5D, 0x09, 0x08},   /* mix noise */
    {0x7F, 0x41, 0x5D, 0x5D, 0x41, 0x7F, 0x00}, {0x0C, 0x0A, 0x09, 0x08, 0x38, 0x78, 0x30},   /* step note */
    {0x7F, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08}, {0x08, 0x1C, 0x3E, 0x08, 0x08, 0x08, 0x08},   /* type accent */
    {0x77, 0x41, 0x41, 0x00, 0x41, 0x41, 0x77}, {0x08, 0x08, 0x08, 0x49, 0x2A, 0x1C, 0x08}};  /* size depth */
static const struct { char l[7]; uint8_t i; } CARD_ICO_OF[] = {
    {"CUT", 0}, {"FREQ", 0}, {"RES", 1}, {"PEAK", 1}, {"Q", 1}, {"ATK", 2}, {"REL", 3}, {"DEC", 3}, {"DECAY", 3},
    {"WAVE", 4}, {"WAVE2", 4}, {"SHAPE", 4}, {"DETUNE", 5}, {"MIX", 6}, {"LEVEL", 6}, {"NOISE", 7}, {"CRUSH", 7},
    {"STEP", 8}, {"LEN", 8}, {"NOTE", 9}, {"PITCH", 9}, {"TUNE", 9}, {"ROOT", 9}, {"TYPE", 10}, {"MODE", 10},
    {"TIME", 10}, {"ACCENT", 11}, {"FLAG", 11}, {"SIZE", 12}, {"DEPTH", 13}, {"AMT", 13}};
static int32_t card_ico(const char *label)            /* its mark, -1 none */
{
    uint32_t k;
    for (k = 0; k < NELEM(CARD_ICO_OF); k++)
        if (str_eq(CARD_ICO_OF[k].l, label))
            return CARD_ICO_OF[k].i;
    return -1;
}
static void card_ico_draw(int32_t x, int32_t y, uint32_t i, uint16_t c)
{
    uint32_t r, b;
    for (r = 0; r < 7u; r++)
        for (b = 0; b < 7u; b++)
            if ((CARD_ICO[i][r] >> (6u - b)) & 1u)
                cv_pset(x + (int32_t)b, y + (int32_t)r, c);
}
static struct { int16_t r; uint8_t b; char l[12], v[16]; } ly_card[4];   /* (b: bipolar) */
/* (0.9.1) GLO > MIXER KNOB 4, the DJ FILTER (fx.c djf_block): its value as "OFF", or the cutoff ("800", "1.2k", "12k")
 * with its side for unit ("LP" / "HP"); its card draws the response (djf_curve) where the gauge would be */
#define DJF_NOCURVE 0x7FFF
static int16_t card_curve_next __attribute__((section(".bss.djf")));   /* the next draw_column's card: the curve of G_DJF
                                                         * value card_curve_next - 256 (0: none; its own section: fx.c djf) */
static void djf_format(int32_t v, char *val, const char **unit)
{
    int32_t c = djf_cut(v), i = c >> 8, h;
    if (!v) {
        str_cpy(val, "OFF", 8);
        *unit = "";
        return;
    }
    h = CUTOFF_HZ[i] + (i < 127 ? ((CUTOFF_HZ[i + 1] - CUTOFF_HZ[i]) * (c & 255)) >> 8 : 0);
    if (h < 1000)
        fmt_int(val, h);
    else if (h < 10000)
        fmt_fix(val, h / 100, 1);
    else
        fmt_int(val, h / 1000);
    if (h >= 1000)
        str_cpy(val + str_len(val), "k", 2);
    *unit = v < 0 ? "LP" : "HP";
}
/* the response of G_DJF value v drawn w px wide from (x, y): rows rows (5 or 6), 0 dB on the second (the bump above it),
 * 12 dB / oct (2 px an octave of CUTOFF_HZ's scale) down to the last row; flat at 0 dB when off. The unity line under it
 * in tc; outlined (BOTTOM, HUD: cv_halo) on BG round the band */
static void djf_curve(int32_t x, int32_t y, int32_t w, int32_t rows, int32_t v, uint16_t vc, uint16_t tc)
{
    int32_t c = v ? djf_cut(v) : 0, py = y + 1, i;
    int32_t bump = v && djf_k(c, v > 0) < (DJF_KMAX + DJF_KMIN) / 2;   /* (Q past ~0.9: the peak a row up) */
    if (cv_halo)
        cv_rect(x - 1, y - 1, w + 2, rows + 2, T_BG);
    cv_rect(x, y + 1, w, 1, tc);
    for (i = 0; i < w; i++) {
        int32_t f = i * (127 << 8) / (w - 1), d = (v < 0 ? f - c : c - f) / 256, cy;   /* (octaves below / above: 14 idx) */
        cy = !v || d < -3 ? y + 1 : d > 0 ? y + 1 + clamp(d / 7, 0, rows - 2) : y + 1 - (bump && d >= -3);
        if (i)
            cv_rect(x + i, cy < py ? cy : py, 1, (cy < py ? py - cy : cy - py) + 1, vc);
        else
            cv_rect(x, cy, 1, 1, vc);
        py = cy;
    }
}
/* All engine EDIT pages: four encoders in a 2x2 grid.
 * ENV, LFO, FX and other specialized pages retain their existing geometry. */
static int save_atmos_ui(void)
{
    return !ui.home && !ui.menu && !ui.layer && !name_on() &&
           PAGES[ui.page].fam == FAM_SAVE;
}
static int glo_parameter_grid(void)
{
    if (ui.home || ui.menu || ui.layer || name_on())
        return 0;
    const char *t = PAGES[ui.page].title;
    if (str_eq(t, "SENDS"))
        return PAGES[ui.page].fam == FAM_TRK && PAGES[ui.page].scope == SC_TRACK;
    if (PAGES[ui.page].fam != FAM_GLO)
        return 0;
    return str_eq(t, "EQ") ||
#if MASHINA_RENDER_EXPERIMENT
           str_eq(t,"FX QUALITY") ||
#endif
           str_eq(t, "GLOBAL") || str_eq(t, "SYSTEM");
}
static int engine_edit_grid(void)
{
    /* The lens may use a page override while rendering a non-ATMOS engine.
     * Identify the actual EDIT section, not the transient page descriptor. */
    return !ui.menu && !ui.layer && !name_on() &&
           (ui.home ||
            PAGES[ui.page].fam == FAM_EDIT ||
            PAGES[ui.page].fam == FAM_ENV ||
            PAGES[ui.page].fam == FAM_LFO ||
            PAGES[ui.page].fam == FAM_FX ||
            PAGES[ui.page].fam == FAM_SCL ||
            PAGES[ui.page].fam == FAM_ARP ||
            glo_parameter_grid());
}
/* The large 2x2 EDIT grid used to blit all four 115x94 cells every
 * frame, even for a single knob increment. Those unnecessary LCD writes
 * appear as blinking on physical FM1 hardware. Cache the full visual
 * signature of each cell and redraw only when its appearance changes.
 * ui.force still invalidates all cells for page changes, track switches,
 * wake-up, skin changes and explicit full refreshes. */
static uint32_t grid_cell_sig[4] __attribute__((section(".pool")));
#if MASHINA_SYNTH_ONLY
/* Vertical-column renderer ported from MASHINA SYNTH; restricted to GLO EQ.
 * Same per-column cache, rotated labels, bipolar center and binary toggle. */
#include "eq_vertical_ui.h"
/* Rotate the existing monochrome pixel face counterclockwise, not
 * individual upright letters. Use 2x when the whole label fits. */
static void eq_label_vertical(const char *label,int32_t x,int32_t top,int32_t height,uint16_t color)
{
    const aafont_t *f=&AF_X;
    int32_t b[4]; text_ink(f,label,b);
    if(b[2]<=b[0]) return;
    int32_t length=b[2]-b[0],scale=length*2<=height?2:1;
    int32_t bottom=top+(height+length*scale)/2-1,pen=0;
    for(;*label;++label) {
        aag_t g=ag(f,glyph(f,(uint8_t)*label));
        const uint8_t *d=f->data+g.off;
        int32_t gx=((pen+8)>>4)+g.bx-b[0];
        for(unsigned row=0;row<g.bh;++row)
            for(unsigned col=0;col<g.bw;++col) {
                unsigned k=row*g.bw+col;
                int32_t y=bottom-(gx+(int32_t)col)*scale-scale+1;
                if((d[k>>3]>>(7u-(k&7u)))&1u) {
                    if(y>=top&&y+scale<=top+height)
                        cv_rect(x+((int32_t)g.by+(int32_t)row-b[1])*scale,y,scale,scale,color);
                }
            }
        pen+=g.adv;
    }
}
static void draw_eq_vertical_cell(uint32_t c,const char *label,const char *val,const char *unit,
                                  uint16_t vc,int32_t ratio,int hot,int named,int explicit_selector)
{
    if(c>=4u) return;
    unsigned kind=card_bip?MS_BAR_BIPOLAR:named?MS_BAR_SELECTOR:MS_BAR_UNIPOLAR;
    /* OFF is one position in multi-choice SYNTH selectors, not a binary
     * toggle. Retain the old toggle rendering for inherited controls. */
    if(!explicit_selector&&(str_eq(val,"ON")||str_eq(val,"OFF"))) {
        kind=MS_BAR_TOGGLE; ratio=str_eq(val,"ON")?1000:0;
    } else if(ratio<0) kind=MS_BAR_TEXT;
    uint32_t sig=str_hash(str_hash(str_hash(2166136261u,label),val),unit);
    sig=(sig^vc)*16777619u; sig=(sig^(uint32_t)ratio)*16777619u;
    sig=(sig^(uint32_t)hot^(kind<<4))*16777619u;
    sig=(sig^ui.page^((uint32_t)ui.home<<16)^((uint32_t)song.sel<<20)^((uint32_t)TSEL->eng_req<<24))*16777619u;
    sig=(sig^ux.gen)*16777619u;
    sig^=((uint32_t)T_BG<<16)^T_SURF;
    if(!ui.force&&grid_cell_sig[c]==sig) return;
    grid_cell_sig[c]=sig;
    int32_t x=MS_BAR_X(c),w=MS_BAR_W,h=MS_BAR_H;
    char knob[3]={'K',(char)('1'+c),0};
    const aafont_t *vf=&AF_M;
    uint16_t ink=vc==T_DIM?T_DIM:T_VALUE;
    cv_begin(w,h,T_BG);
    cv_rect(0,0,w,h,T_SURF);
    if(hot) cv_frame(0,0,w,h,T_VALUE);
    else cv_rect(0,h-1,w,1,T_LINE);
    if(!label[0]&&!val[0]) {
        cv_text_in(2,MS_BAR_KNOB_Y,w-4,&AF_S,knob,T_DIM,T_SURF);
        cv_blit((uint32_t)x,MS_BAR_Y); return;
    }
    if(ink_w(vf,val)>w-6) vf=&AF_S;
    if(ink_w(vf,val)<=w-6) cv_text_in(3,5,w-6,vf,val,ink,T_SURF);
    else cv_text_fit(3,6,&AF_S,val,ink,T_SURF,w-6);
    if(unit[0]&&!str_eq(unit,label)) cv_text_in(3,23,w-6,&AF_X,unit,T_MID,T_SURF);
    eq_label_vertical(label,5,MS_BAR_TOP,MS_BAR_LEN,hot?T_VALUE:T_TEXT);
    if(kind!=MS_BAR_TEXT) {
        ms_bar_geometry g=ms_bar_geometry_of(kind,ratio);
        cv_rect(MS_BAR_LEFT,MS_BAR_TOP,MS_BAR_WIDTH,MS_BAR_LEN,T_BG);
        cv_frame(MS_BAR_LEFT,MS_BAR_TOP,MS_BAR_WIDTH,MS_BAR_LEN,T_LINE);
        if(kind==MS_BAR_TOGGLE) {
            cv_rect(MS_BAR_LEFT+2,MS_BAR_TOP+2,MS_BAR_WIDTH-4,MS_BAR_LEN/2-3,ratio?ink:T_DIM);
            cv_rect(MS_BAR_LEFT+2,MS_BAR_TOP+MS_BAR_LEN/2+1,MS_BAR_WIDTH-4,MS_BAR_LEN/2-3,ratio?T_DIM:ink);
            cv_text_in(MS_BAR_LEFT,MS_BAR_TOP+MS_BAR_LEN/4-4,MS_BAR_WIDTH,&AF_X,"ON",ratio?T_BG:T_TEXT,ratio?ink:T_DIM);
            cv_text_in(MS_BAR_LEFT,MS_BAR_TOP+3*MS_BAR_LEN/4-4,MS_BAR_WIDTH,&AF_X,"OFF",ratio?T_TEXT:T_BG,ratio?T_DIM:ink);
        } else {
            if(g.height) cv_rect(MS_BAR_LEFT+2,g.y,MS_BAR_WIDTH-4,g.height,ink);
            if(kind==MS_BAR_BIPOLAR) cv_rect(MS_BAR_LEFT,MS_BAR_TOP+MS_BAR_LEN/2,MS_BAR_WIDTH,1,T_TEXT);
        }
    }
    cv_text_in(2,MS_BAR_KNOB_Y,w-4,&AF_S,knob,hot?T_VALUE:T_MID,T_SURF);
    cv_blit((uint32_t)x,MS_BAR_Y);
}

#endif
static void draw_engine_grid_cell(uint32_t c, const char *label, const char *val,
                                 uint16_t vc, int32_t ratio, int hot)
{
    uint32_t sig;
    if (c >= 4u) return;
    sig = str_hash(str_hash(2166136261u, label), val);
    sig ^= (uint32_t)vc * 0x9e3779b9u;
    sig = (sig ^ (uint32_t)ratio) * 16777619u;
    sig = (sig ^ (uint32_t)hot) * 16777619u;
    sig = (sig ^ ui.page ^ ((uint32_t)ui.home << 16) ^
           ((uint32_t)song.sel << 20) ^ ((uint32_t)TSEL->eng_req << 24)) * 16777619u;
    sig = (sig ^ ux.gen) * 16777619u;
    sig ^= ((uint32_t)T_BG << 16) ^ T_SURF;
    sig ^= ((uint32_t)T_TEXT << 16) ^ T_VALUE;
    sig ^= ((uint32_t)T_MID << 16) ^ T_LINE;
    if (!ui.force && grid_cell_sig[c] == sig) return;
    grid_cell_sig[c] = sig;
    int32_t x = 3 + (int32_t)(c & 1u) * 119, y = 27 + (int32_t)(c >> 1u) * 96;
    int32_t w = 115, h = 94, vwidth;
    char k[3] = {'K', (char)('1' + c), 0};
    const aafont_t *vf = &AF_L, *lf = &AF_M;
    cv_begin(w, h, T_BG);
    cv_rect(0, 0, w, h, T_SURF);
    /* Active K1-K4: complete orange outline, not a top-only indicator.
     * Draw the outline inside the cell so it never overlaps adjacent cells. */
    if (hot) {
        cv_rrect(0, 0, w, h, 5, T_VALUE, T_SURF);
        cv_rrect(2, 2, w - 4, h - 4, 4, T_SURF, T_VALUE);
    } else {
        cv_rect(0, h - 1, w, 1, T_LINE);
    }
    cv_text_in(4, 7, 25, &AF_S, k, hot ? T_VALUE : T_MID, T_SURF);
    if (ink_w(lf, label) > w - 36) lf = &AF_S;
    cv_text_in(31, 7, w - 35, lf, label, T_TEXT, T_SURF);
    /* Numeric-only values get the larger dedicated 25px Oxanium face. */
    {
        const char *p = val;
        int numeric = *p != 0;
        for (; *p; ++p)
            if (!(*p >= '0' && *p <= '9') && *p != '.' && *p != '-' && *p != '+')
                numeric = 0;
        if (numeric && ink_w(&AF_N, val) <= w - 8)
            vf = &AF_N;
    }
    /* Enlarged enum strings (e.g. PULSE) use 21px Oxanium; keep a
     * measured-width fallback for long names and numeric extremes. */
    if (vf != &AF_N && large_face_has(val) && ink_w(&AF_V, val) <= w - 8)
        vf = &AF_V;
    vwidth = ink_w(vf, val);
    if (vf != &AF_N && vf != &AF_V && (!large_face_has(val) || vwidth > w - 8)) vf = &AF_M;
    if (ink_w(vf, val) > w - 8) vf = &AF_M;
    if (ink_w(vf, val) > w - 8) vf = &AF_S;
    cv_text_in(4, vf == &AF_N ? 28 : vf == &AF_V ? 35 : 38, w - 8, vf, val, vc == T_DIM ? T_DIM : T_VALUE, T_SURF);
    if (ratio >= 0) {
        int32_t n = clamp(ratio, 0, 1000) * (w - 12) / 1000;
        cv_rect(6, 82, w - 12, 4, RGB(58, 58, 58));
        if (n) cv_rect(6, 82, n, 4, T_VALUE);
    }
    cv_blit((uint32_t)x, (uint32_t)y);
}

static void draw_column(uint32_t c, const char *label, const char *val, const char *unit, uint16_t vc,
                        int32_t ratio, uint32_t icon)
{
    card_bip = (uint8_t)(ratio >= 0 && ratio == ratio_last.r && ratio_last.bip);   /* (its ratio from RATIO: bipolar?) */
    ratio_last.bip = 0;
    if (ui.layer && c < 4u) {
        ly_card[c].r = (int16_t)ratio;
        ly_card[c].b = card_bip;
        str_cpy(ly_card[c].l, label, sizeof ly_card[c].l);
        str_cpy(ly_card[c].v, val, sizeof ly_card[c].v);
        str_cpy(ly_card[c].v + str_len(ly_card[c].v), unit, sizeof ly_card[c].v - str_len(ly_card[c].v));
    }
    char key[56];
    int hot = c == ui.hot_col && ui.hot_t, named = fmt_named, mot = card_mot_next && label[0], strip, snap;
    int arm = card_arm_next, free = card_free_next;
    int32_t curve = card_curve_next ? card_curve_next - 256 : DJF_NOCURVE;
    card_curve_next = 0;
    uint32_t kind = large_kind();                       /* MENU > LARGE: tall (draw_column_tall), or the label in M */
    uint8_t sig;
    uint16_t lc = hot ? T_ACCENT : arm || mot ? T_THEME : T_MID, cb = arm ? T_TINT : CARD_BG, gk = 0;
    int32_t x, lx = 5, uw, room = COL_W - 8, ch = (int32_t)card_h(), ry = ROLL_Y;
    const aafont_t *vf = &AF_M;
    uint32_t n, kn, hk;
    int32_t kid = kc_tag(val, &kn);
    /* (0.8.9, the skins: the 0.6 colours) a lens card's value and gauge in its knob's colour (the knob turned: its card
     * framed in it, COLORS; its label TEXT, BOTTOM / HUD); the label TEXT on COLORS' cards, MID in the knob row. (0.9.5)
     * JIANT: the knob's colour its value's heat (knob_col), the value lifted a fifth toward the text, as the 0.6's */
    if (lz_on() && kind != LK_TALL) {
        if (kid < 0 && (vc == T_THEME || vc == T_ACCENT)) {
            gk = knob_col(c, ratio, card_bip);          /* (the gauge's, the frame's) */
            vc = T_VALUE; /* intensity remains on the grayscale gauge */
        }
        lc = arm || mot ? T_THEME : T_TEXT;
    }
    if (kid < 0 && !arm && val[0])
        vc = value_col(vc, ratio);
    if (engine_edit_grid()) {
        fmt_named = 0;
        card_mot_next = 0;
        card_arm_next = card_free_next = 0;
        card_curve_next = 0;
#if MASHINA_SYNTH_ONLY
        if(PAGES[ui.page].fam==FAM_GLO && str_eq(PAGES[ui.page].title,"EQ"))
            draw_eq_vertical_cell(c,label,val,unit,vc,ratio,hot,named,0);
        else
#endif
            draw_engine_grid_cell(c, label, val, vc, ratio, hot);
        return;
    }
    fmt_named = 0;                                      /* (params.c: a name, for this card only) */
    card_mot_next = 0;                                  /* (the same: MOTION, this card only) */
    card_arm_next = card_free_next = 0;
    card_mot = (uint8_t)((card_mot & ~(1u << c)) | (uint32_t)mot << c);
    if (str_eq(unit, label))
        unit = "";                                      /* "BPM 124 BPM", "USB OFF USB": the label says it */
    (void)icon;                                         /* (0.8.5, the mock-up: no icons on the cards) */
    str_cpy(key, label, 12);                            /* cache key: texts + colour + gauge */
    str_cpy(key + str_len(key), "|", 2);
    str_cpy(key + str_len(key), val, 14);
    str_cpy(key + str_len(key), "|", 2);
    str_cpy(key + str_len(key), unit, 8);
    n = str_len(key);
    /* every RGB565 bit: status colours can change with identical text */
    key[n] = (char)('A' + (vc & 15u));
    key[n + 1] = (char)('A' + ((vc >> 4) & 15u));
    key[n + 2] = (char)('A' + ((vc >> 8) & 15u));
    key[n + 3] = (char)('A' + (vc >> 12));
    key[n + 4] = (char)(' ' + (ratio < 0 ? 0 : 1 + clamp(ratio, 0, 1000) * (COL_W - 10) / 1000));   /* (the gauge's px) */
    key[n + 5] = (char)('!' + arm + 2 * (int)lz_on());
    key[n + 6] = (char)('0' + hot + 2 * mot + 4 * (int)kind);
    {   /* (0.6.10) the gauge's colour too */
        uint16_t gc = ratio < 0 ? 0u : gk ? gk : gauge_col(ratio);
        key[n + 7] = (char)('A' + (gc & 15u));
        key[n + 8] = (char)('A' + ((gc >> 4) & 15u));
        key[n + 9] = (char)('A' + ((gc >> 8) & 15u));
        key[n + 10] = (char)('A' + (gc >> 12));
    }
    key[n + 11] = (char)('A' + 7u);
    key[n + 12] = (char)(curve == DJF_NOCURVE ? '#' : 0x80 | ((curve + 64) & 127));   /* (0.9.1) the DJ FILTER's curve */
    key[n + 13] = 0;
    uw = unit[0] ? text_w(&AF_S, unit) + 3 : 0;
    if (text_w(vf, val) + uw > room)
        vf = &AF_S;
    sig = (uint8_t)str_hash(str_hash(song.sel + TSEL->eng_req * 4u + ux.gen * 64u + lz_on() * 16u, label), unit);
    snap = ui.force || sig != ui.roll[c].sig;           /* what the value is of: label, unit, track, engine, palette */
    if (kind == LK_TALL)
        ui.roll[c].from[0] = 0;                         /* (a tall card: no rolling digits) */
    strip = !snap && str_eq(key, ui.col[c]);
    if (strip && !ui.roll[c].from[0])
        return;
    if (strip) {                                        /* rolling: the value strip only */
        cv_begin(COL_W, ROLL_H, cb);
        cv_oy = -ry;
        if (lz_on() && hot && vc != T_DIM) {    /* (0.8.9 COLORS: the hot card's frame, its sides) */
            uint16_t fc = ux_mix(cb, gk ? gk : T_K(c), 70);
            cv_rect(0, ry, 1, ROLL_H, fc);
            cv_rect(COL_W - 1, ry, 1, ROLL_H, fc);
        }
    } else {
        char ov[16];                                    /* the value drawn before (in the cache key) */
        const char *k = ui.col[c];
        uint32_t i = 0;
        while (*k && *k != '|')
            k++;
        while (*k && k[1] && k[1] != '|' && i + 1u < sizeof ov)
            ov[i++] = *++k;
        ov[i] = 0;
        ui.roll[c].sig = sig;
        if (!str_eq(ov, val))
            roll_note(c, ov, val, snap || named || vf != &AF_M || kid >= 0 || kind == LK_TALL);
        else if (snap)
            ui.roll[c].from[0] = 0;
        str_cpy(ui.col[c], key, sizeof ui.col[c]);
        if (kind == LK_TALL) {
            draw_column_tall(c, label, val, unit, vc, ratio, icon, hot, mot, kid);
            return;
        }
        cv_begin(COL_W, (uint32_t)ch, T_BG);
        if (!lz_on())
            cv_rect(0, 0, COL_W, ch, cb);           /* (0.8.5, the mock-up: a square box) */
        else if (hot && vc != T_DIM) {              /* (0.8.9) COLORS: a rounded card, the knob turned framed in its colour */
            uint16_t fc = ux_mix(cb, gk ? gk : T_K(c), 70);
            cv_rrect(0, 0, COL_W, ch, 5, fc, T_BG);
            cv_rrect(1, 1, COL_W - 2, ch - 2, 4, cb, fc);
        } else
            cv_rrect(0, 0, COL_W, ch, 5, cb, T_BG);
    }
    if (label[0] || val[0]) {
        cv_scroll = (uint8_t)strip;                     /* (0.9.0) rolling: the label again where it reaches into the value's
                                                         * strip (MONO's chip, LARGE's M labels), clipped to it */
        if (label[0]) {
            /* the label (S, MID) at the top left, its capitals rows 4..12; MENU > LARGE on a list / graph page, a lens
             * page or a layer (LK_LABEL): in M where it fits the card (capitals rows 4..14), else in S. A parameter
             * MOTION drives, an armed action: THEME */
            const aafont_t *lf = kind == LK_LABEL && 5 + text_w(&AF_M, label) <= COL_W - 2 ? &AF_M : lz_on() ? &AF_X : &AF_S;
            int32_t ly = lf == &AF_M ? 0 : lf == &AF_X ? CARD_XY : 1;   /* (0.8.5 a lens card: AF_X, capitals rows 5..11;
                                                             * 0.8.9 the knob row: 4..10) */
            int32_t cy = ly + (lf == &AF_M ? AF_M_CAP_Y : lf == &AF_X ? AF_X_CAP_Y : AF_S_CAP_Y);
            int32_t chh = lf == &AF_M ? AF_M_CAP_H - 1 : lf == &AF_X ? AF_X_CAP_H : AF_S_CAP_H;   /* (0.8.9 M: Inter Tight's
                                                         * figures reach a row higher: the chip a row shorter) */
            if (hot && T_ACCENT == T_MID) {             /* MONO: no colour tells the hot knob: its label inverted, */
                int32_t b[4], w;                        /* the chip 2 px round its ink */
                text_ink(lf, label, b);
                w = b[2] - b[0] + 4;
                if (w > COL_W + 1 - lx - b[0]) w = COL_W + 1 - lx - b[0];
                cv_rrect(lx + b[0] - 2, cy - 2, w, chh + 4, 2, T_ACCENT, cb);
                GFX_HOOK_ALIGN(lx + b[0] - 2, cy - 2, lx + b[0] - 2 + w, cy + chh + 2, AL_HV, "card label chip (MONO hot)");
                cv_text_fit(lx, ly, lf, label, T_INK, T_ACCENT, COL_W - 2 - 5);
            } else {
                int32_t ic = lf == &AF_X && lz_on() && kind != LK_TALL && !ui.menu ? card_ico(label) : -1;   /* (0.9.18: the
                                                         * MENU's settings no mark: LEVEL's was the only one) */
                if (ic >= 0 && 10 + text_w(lf, label) <= COL_W - 2 - 5) {   /* (0.8.9) its mark, then the label */
                    for (hk = 0; cv_halo && hk < HALO_N; hk++)   /* (0.9.0: outlined as the words, 2 px) */
                        card_ico_draw(lx + HALO_X[hk], cy + HALO_Y[hk], (uint32_t)ic, T_BG);
                    card_ico_draw(lx, cy, (uint32_t)ic, lc);
                    cv_text_fit(lx + 10, ly, lf, label, lc, cb, COL_W - 2 - 15);
                } else
                    cv_text_fit(lx, ly, lf, label, lc, cb, COL_W - 2 - 5);
            }
        }
        cv_scroll = 0;
        if (kid >= 0)                                   /* "[OCT+]": the keycap (accent: it would act; DIM: it would not) */
            x = cv_keycap(5, ry + 2, (uint32_t)kid, vc == T_ACCENT || vc == T_DIM ? vc : T_KEY, T_INK, cb);
        else if (vf == &AF_M) {
            if (!ui.roll[c].from[0] && val[0])
                GFX_HOOK_ALIGN(0, ry, COL_W, ry + ROLL_H, AL_V, "card value in its roll window");
            x = roll_text(c, 5, ry - 1, val, vc);
        } else if (free)                                /* (a name: ellipsised where it must be) */
            x = cv_free_text(5, ry + 2, vf, val, vc, cb, room - uw);
        else
            x = cv_text_fit(5, ry + 2, vf, val, vc, cb, room - uw);
        if (unit[0]) {
            GFX_HOOK_ALIGN(0, 0, 0, vf == &AF_M ? ry - 1 + AF_M.asc : ry + 2 + AF_S.asc, AL_B, "card unit on its value's baseline");
            uint16_t uc = T_MID;
            cv_text_on(x + 3, ry + 2, &AF_S, unit, uc, cb);   /* on the value's baseline (S) */
        }
        if (!strip && curve != DJF_NOCURVE && kind != LK_TALL) {   /* (0.9.1) the DJ FILTER: its response under the value's strip */
            uint16_t gc = hot && !lz_on() ? T_ACCENT : vc == T_DIM ? T_DIM : lz_on() ? (gk ? gk : vc) : gauge_col(ratio);
            uint16_t tc = T_LINE;
            djf_curve(5, ch - 8, COL_W - 10, 6, curve,
                      curve ? gc : T_MID, tc);
        } else if (!strip && ratio >= 0) {              /* the gauge: a 2 px LINE track, the value THEME on it */
            int32_t gw = COL_W - 10, fx = ratio * gw / 1000;
            uint16_t gc = hot && !lz_on() ? T_ACCENT : vc == T_DIM ? T_DIM : lz_on() ? (gk ? gk : vc) : gauge_col(ratio);
            if (lz_on() && kind != LK_TALL) {   /* COLORS: 3 px, rounded, as the 0.6's */
                cv_rrect(5, ch - 6, gw, 3, 1, T_LINE, cb);
                cv_rrect(5, ch - 6, fx < 3 ? 3 : fx, 3, 1, gc, T_LINE);
            } else {
                cv_rect(5, ch - 5, gw, 2, T_LINE);
                cv_rect(5, ch - 5, fx < 2 ? 2 : fx, 2, gc);
            }
        }
    }
    cv_oy = 0;
    cv_blit((uint32_t)CARD_X(c), card_y() + (strip ? (uint32_t)ry : 0u));
}

/* an action's column (act_cols): picked, the OCT+ keycap (accent while it would do something); else "--" */
static void draw_act_column(uint32_t c, const char *label, uint16_t vc, uint32_t icon)   /* icon: ICON_AUTO = by label */
{
    int picked = act_col() == c + 1u;
    card_arm_next = (uint8_t)picked;                    /* (0.8.5, the mock-up: the armed card TINT, OCT+ its value) */
    draw_column(c, label, picked ? "OCT+" : "", "", picked ? (act_ready() ? T_TEXT : T_DIM) : vc, -1, icon);
}

/* action pages: the footer's first row says what OCT+ and OCT- do ("OCT+ LOAD   OCT- BACK") */
static void foot_hint(char *a, char *b)
{
    uint32_t c = act_col();
    str_cpy(a, "OCT+ ", 8);
    str_cpy(a + 5, c ? act_name(c - 1u) : "--", 8);
    str_cpy(b, ui.act && cur_page()->graph != GR_PATS ? "OCT- CANCEL" : "OCT- BACK", 16);
}

/* the sound's name on the track: a user preset or the engine's preset (b holds 16) */
static void sound_name(const track_t *t, char *b)
{
    const engine_t *e = trk_engp(t);
    b[0] = 0;
    if (user_of(t) < UP_SLOTS)
        up_name(user_of(t), b);
#if FELUCCA_LIB32
    else if (t->user > UP_SLOTS && t->user <= UP_SLOTS + LIB_FACTORY_SLOTS)
        library_track_name(t, b);
#endif
    else if (e->npresets)
        str_cpy(b, e->presets[t->preset % e->npresets].name, 16);
}

/* (0.9.2, rule 6) the tabs on top, as the approved mock-up (navegacion.html): the section's groups (the menu's tabs, a
 * layer's MAP KNOBS STATE, a dialog's three), the one shown lit, under each name a dot a page (the page shown: its dot
 * marked). n rounded tabs (r 4) in a row, x 4 .. 236, 2 apart (three: 76 wide at x 4 + 78 l, as 0.8.5's), y 26,
 * 13 tall; the group shown THEME with INK text, the others RAISE with MID; the name (its short form where it does not
 * fit) centred, capitals rows 29..35; the dots on row 37, 2 x 1, 4 apart (INK on the lit tab, the others a mix; DIM on the
 * rest). Drawn when what it shows changes */
#define LT_W 76
#define LT_X(l) (4 + (int32_t)(l) * 78)
#define TAB_X(i, n) (4 + (int32_t)(i) * 234 / (int32_t)(n))   /* tab i of n (COLORS): from here, TAB_X(i + 1) - 2 wide */
static void tabs_paint(uint32_t n, uint32_t lv, const char *const *nm, const char *const *tab, const uint8_t *cnt, uint32_t at)
{
    uint32_t l, d;
    lz_begin(240, LT_H, 0, LT_Y);
    for (l = 0; l < n; l++) {
        int32_t x = TAB_X(l, n), w = TAB_X(l + 1u, n) - 2 - x,
                nd = cnt ? cnt[l] : 0, dx = x + HALF_UP(w - (nd * 4 - 2));
        const char *s = nm[l];
        if (tab && tab[l] && text_w(&AF_X, s) > w - 4)
            s = tab[l];
        {
            uint16_t bg = l == lv ? T_THEME : T_RAISE;
            cv_rrect(x, 0, w, LT_H, 4, bg, T_BG);
            GFX_HOOK_ALIGN(x, 0, x + w, LT_H, AL_HV, "group tab name centred in its tab");
            cv_text_in(x, CAP_IN(X, LT_H), w, &AF_X, s, l == lv ? T_INK : T_MID, bg);
            for (d = 0; d < (uint32_t)nd; d++)
                cv_rect(dx + (int32_t)d * 4, LT_H - 2, 2, 1, l != lv ? T_DIM : d == at ? T_INK : ux_mix(T_THEME, T_INK, 40));
        }
    }
    lz_blit(0, LT_Y);
}
/* what the tabs show (lz_on): the groups' names (short forms), each one's pages, the one lit, its page; how many */
static uint32_t tabs_now(const char **nm, const char **tab, uint8_t *cnt, uint32_t *lv, uint32_t *at)
{
    uint32_t f = lz_fam(), n, k, i, m;
    uint8_t gi[8];
    if (f == LZ_MENU) {                                 /* the menu: its five tabs, a dot a page (0.9.18; was a row) */
        for (k = 0; k < MTAB_COUNT; k++) {
            nm[k] = MTAB_NAME[k];
            tab[k] = 0;
            cnt[k] = (uint8_t)mtab_pages(k);
        }
        *lv = menu_tab();
        *at = menu_page() - mtab_page(*lv);
        return MTAB_COUNT;
    }
    if (f == LZ_LAYER) {                                /* a layer: its views (ALGORITHM), no dots */
        static const char *const LLV[3] = {"MAP", "KNOBS", "STATE"};
        for (k = 0; k < 3u; k++) {
            nm[k] = LLV[k];
            tab[k] = 0;
            cnt[k] = 0;
        }
        *lv = ui.lylv % 3u;
        *at = 0;
        return 3;
    }
    n = nav_groups(cnt, gi, lv, at, &i, &m);
    for (k = 0; k < n; k++) {
        nm[k] = nav_group_name(gi[k]);
        tab[k] = nav_group_tab(gi[k]);
    }
    return n;
}
static void draw_tabs(void)
{
    /* Quick layers have no top navigation strip. Their active view is in
     * the footer, and the freed pixels belong to cards/keyboard content. */
    if (ui.layer) return;
    static uint32_t drawn;
    const char *nm[8], *tab[8];
    uint8_t cnt[8];
    uint32_t lv, at, n = tabs_now(nm, tab, cnt, &lv, &at), k,
             sig = (lv + 1u) * 2654435761u + at * 40503u + ux.gen * 977u + lz_fam() * 131u + 1u +
                   n * 7919u;
    for (k = 0; k < n; k++)
        sig = (sig ^ str_hash(cnt[k], nm[k])) * 16777619u;
    if (!ui.force && sig == drawn)
        return;
    drawn = sig;
    tabs_paint(n, lv, nm, tab, cnt, at);
}
/* (0.9.2, rule 6) the footer's breadcrumb, as the mock-up's: small, DIM, from x 6, its parts apart by " . ": SECTION .
 * GROUP . page ("FX . DELAY . DLY 2"; the menu "MENU . SCREEN . SCREEN 2", a layer "FX . MAP"), the group THEME, the page
 * TEXT (`last`: a flash TEXT; the DRUM grid with ACC held: ACCENT, "ACCENT"); its place n/N in the chain at the right */
static const char *const FAM_CRUMB[FAM_COUNT] = {"HOME", "ENV", "LFO", "FX", "SCL", "EDIT", "GLO", "SAVE", "ARP", "SEQ",
                                                 "GLO"};
static __attribute__((noinline)) void foot_crumbs(char *b, uint32_t n)   /* b holds n (48) */
{
    char ti[24];
    uint32_t f;
    if (!lz_on() && ui.home) {
        str_cpy(b, "HOME", n);
        return;
    }
    if (lock_held()) {                                  /* (0.9.12) a step held: the page its knobs lock (SELECT walks */
        uint8_t v[16];                                  /* it, ui_input.c lock_select): LOCK . KIT 2, LOCK . EDIT 1 . OSC */
        uint32_t at, m = lock_chain(v, &at);
        str_cpy(b, "LOCK \xB7 ", n);                   /* (out of the walk: ENV, LFO, FX's page; HOME's four) */
        str_cpy(b + 7, at < m ? nv_name(SEC_EDIT, v[at], ui.plk_src - 1u) : ui.plk_src ? PAGES[ui.plk_src - 1u].title : "HOME",
                n - 7u);
        return;
    }
    if (!lz_on()) {
        page_title(ti);
        str_cpy(b, FAM_CRUMB[cur_page()->fam % FAM_COUNT], n);
        str_cpy(b + str_len(b), " \xB7 ", 4);
        str_cpy(b + str_len(b), ti, 20);
        return;
    }
    f = lz_fam();
    if (f == LZ_MENU) {                                 /* (0.9.18: the page, was the row; a page named as its tab,
                                                         * "SCREEN" or "SCREEN 2", not after it again: MENU . SCREEN 2) */
        const char *tn = MTAB_NAME[menu_tab()], *pn = MPAGE[menu_page()].name;
        uint32_t i = 0;
        str_cpy(b, "MENU \xB7 ", n);
        while (tn[i] && tn[i] == pn[i])
            i++;
        if (tn[i] || (pn[i] && pn[i] != ' ')) {
            str_cpy(b + str_len(b), tn, 12);
            str_cpy(b + str_len(b), " \xB7 ", 4);
        }
        str_cpy(b + str_len(b), pn, 12);
        return;
    }
    if (f == LZ_LAYER) {
        static const char *const LN[LAYER_N] = {"", "FX", "GLO", "SCL", "EDIT", "SEQ", "REC", "SAVE", "LFO"};
        static const char *const LLV[3] = {"MAP", "KNOBS", "STATE"};
        str_cpy(b, LN[ui.layer % LAYER_N], n);
        str_cpy(b + str_len(b), " \xB7 ", 4);
        str_cpy(b + str_len(b), LLV[ui.lylv % 3u], 8);
        return;
    }
    {
        uint8_t cnt[8], gi[8];
        uint32_t g, p, i, m;
        (void)nav_groups(cnt, gi, &g, &p, &i, &m);
        str_cpy(b, SEC_NAME[nav_sec()], n);
        str_cpy(b + str_len(b), " \xB7 ", 4);
        str_cpy(b + str_len(b), nav_group_name(gi[g]), 12);
        str_cpy(b + str_len(b), " \xB7 ", 4);
        if (grid_on() && black_held(GK_ACC))
            str_cpy(ti, "ACCENT", sizeof ti);
        else
            str_cpy(ti, nav_page_name(), sizeof ti);
        str_cpy(b + str_len(b), ti, n - str_len(b));
    }
}
#define CRUMB_Y 4                                       /* (0.8.5) a lens footer's breadcrumb (AF_X): capitals rows 5..11 */
/* the page's place in its chain at the footer's right, "6/16" (the menu: its page; a layer: its view) */
static int32_t crumb_count(char *b)
{
    uint32_t k, n;
    b[0] = 0;
    if (!lz_on())
        return 0;
    if (lz_fam() == LZ_MENU) {
        k = menu_page();                                /* (0.9.18: the page among the nine, was the row) */
        n = MP_COUNT;
    } else if (lz_fam() == LZ_LAYER) {
        k = ui.lylv % 3u;
        n = 3;
    } else if (lock_held()) {                           /* (0.9.12) the locks' page in their walk */
        uint8_t v[16];
        n = lock_chain(v, &k);
    } else {
        uint8_t cnt[8], gi[8];
        uint32_t g, p;
        (void)nav_groups(cnt, gi, &g, &p, &k, &n);
    }
    if (n < 2u || k >= n)
        return 0;
    fmt_int(b, (int32_t)k + 1);
    str_cpy(b + str_len(b), "/", 2);
    fmt_int(b + str_len(b), (int32_t)n);
    return text_w(&AF_X, b);
}
static __attribute__((noinline)) void draw_crumbs(int32_t y, uint16_t fg, uint16_t last)
{
    char cnt[8];
    int32_t cw = crumb_count(cnt), mx = cw ? 234 - cw - 8 : 234;
    char b[48];
    uint32_t i, k = 0;
    int32_t x;
    const aafont_t *f = lz_on() ? &AF_X : &AF_S;        /* (0.8.5: a lens page, the mock-up's small mono) */
    foot_crumbs(b, sizeof b);
    for (i = 0; b[i]; i++)                              /* (the last part: after the last dot) */
        if ((uint8_t)b[i] == 0xB7u)
            k = i + 2u;
    if (k > str_len(b))
        k = 0;
    if (f == &AF_X)
        GFX_HOOK_ALIGN(0, y + AF_X_CAP_Y, 0, y + AF_X_CAP_Y + AF_X_CAP_H, AL_V, "footer breadcrumb on its line");
    else
        GFX_HOOK_ALIGN(0, y + AF_S_CAP_Y, 0, y + AF_S_CAP_Y + AF_S_CAP_H, AL_V, "footer breadcrumb on its line");
    if (cw)
        cv_text_r(234, y, f, cnt, T_VALUE, T_BG);   /* (0.8.9, the skins' mock-up: the count TEXT) */
    if (f == &AF_X && k) {                              /* (0.8.9) "LENTE" DIM, the level THEME, the set TEXT (as `last` if
                                                         * that is not DIM) */
        uint32_t j = 0;
        char c;
        for (i = 0; b[i] && i + 2u < k && !j; i++)      /* (the end of the first part) */
            if ((uint8_t)b[i] == 0xB7u)
                j = i + 2u;
        if (j && j < k) {
            uint32_t d = j;                             /* (the level's end: the second dot) */
            while ((uint8_t)b[d] != 0xB7u)
                d++;
            c = b[j];
            b[j] = 0;
            x = cv_text_on(6, y, f, b, T_VALUE, T_BG);
            b[j] = c;
            c = b[d];                                   /* (the level, then the dot before the set) */
            b[d] = 0;
            x = cv_text_on(x, y, f, b + j, T_VALUE, T_BG);
            b[d] = c;
            c = b[d + 2u];
            b[d + 2u] = 0;
            x = cv_text_on(x, y, f, b + d, T_VALUE, T_BG);
            b[d + 2u] = c;
            cv_free_text(x, y, f, b + d + 2u, T_VALUE, T_BG, mx - x);
            return;
        }
        if (last == fg)                                 /* (two parts, "FX . BUSES": the level THEME) */
            last = T_THEME;
    }
    if (last == fg || !k) {
        cv_free_text(6, y, f, b, T_VALUE, T_BG, mx - 6);
        return;
    }
    {
        char c = b[k];
        b[k] = 0;
        x = cv_text_on(6, y, f, b, T_VALUE, T_BG);
        b[k] = c;
        cv_free_text(x, y, f, b + k, T_VALUE, T_BG, mx - x);
    }
}
/* Single-line EDIT navigation, sized to its text rather than a tall footer. */
static void draw_engine_edit_footer(void)
{
    char page[20], pos[20];
    const char *group;
    int32_t n, x;
    page_title(page);
    if (ui.home)
        group = "CONTROLS";
    else if (PAGES[ui.page].fam == FAM_SCL || PAGES[ui.page].fam == FAM_ARP)
        group = "KEYS";
    else if (PAGES[ui.page].fam == FAM_ENV)
        group = "ENVELOPE";
    else if (PAGES[ui.page].fam == FAM_LFO)
        group = "MODULATION";
    else if (PAGES[ui.page].fam == FAM_FX)
        group = "EFFECTS";
    else
        group = str_eq(page, "FOCUS") ? "FOCUS" :
                str_eq(page, "EDIT 1") || str_eq(page, "EDIT 2") ||
                str_eq(page, "EDIT 3") ? "SOUND" : "TONE";
    str_cpy(pos, page, sizeof pos);
    /* Group position already appears as the numeral in DELAY 2/3:
     * show DELAY 2, and reserve the far right for the full chain index. */
    {
        uint32_t len = str_len(pos), i = len;
        while (i && pos[i - 1] >= '0' && pos[i - 1] <= '9') --i;
        if (i < len && i && pos[i - 1] == '/') pos[i - 1] = 0;
    }
    lz_begin(240, 18, 0, 222);
    cv_rect(0, 0, 240, 18, T_BG);
    {
        const char *section = ui.home ? "HOME" :
                              PAGES[ui.page].fam == FAM_SCL ? "SCL" :
                              PAGES[ui.page].fam == FAM_ARP ? "ARP" :
                              PAGES[ui.page].fam == FAM_ENV ? "ENV" :
                              PAGES[ui.page].fam == FAM_LFO ? "LFO" :
                              PAGES[ui.page].fam == FAM_FX ? "FX" : "EDIT";
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, section, T_INK, T_VALUE);
    }
    n = ink_w(&AF_S, group) + 12;
    if (n < 48) n = 48;
    if (n > 106) n = 106;
    /* Match the dark-gray unfilled portion of the parameter range bars. */
    cv_rect(48, 1, n, 16, RGB(58, 58, 58));
    cv_text_in(54, 1, n - 12, &AF_S, group, T_TEXT, RGB(58, 58, 58));
    x = 52 + n;
    {
        char count[8];
        int32_t cw = crumb_count(count);
        int32_t count_w = cw ? ink_w(&AF_S, count) : 0;
        int32_t right = cw ? 235 - count_w - 8 : 238;
        /* Draw at the actual left edge: cv_text_in centres within its box. */
        if (right > x && ink_w(&AF_S, pos) <= right - x)
            cv_text(x, 1, &AF_S, pos, T_VALUE);
        else if (right > x)
            cv_text_in(x, 1, right - x, &AF_S, pos, T_VALUE, T_BG);
        /* Same font and y coordinate as the other footer text. */
        if (cw)
            cv_text_r(235, 1, &AF_S, count, T_VALUE, T_BG);
    }
    lz_blit(0, 222);
}
static int glo_mix_table_ui(void)
{
    return !ui.home && !ui.menu && !ui.layer &&
           cur_page()->graph == GR_TRK && cur_page()->scope == SC_TRK &&
           (str_eq(cur_page()->title, "MIXER") ||
            str_eq(cur_page()->title, "ZONES") ||
            str_eq(cur_page()->title, "TUNING"));
}

static void draw_foot(void)
{
    /* Long-press quick layers use the same 18px footer as normal JLD pages.
     * ALGORITHM still cycles MAP / KNOBS / STATE; nothing changes in input. */
    if (ui.layer) {
        static const char *const LN[LAYER_N] = {"", "FX", "GLO", "SCL", "EDIT", "SEQ", "REC", "SAVE", "LFO"};
        static const char *const VN[3] = {"MAP", "KNOBS", "STATE"};
        static const char *const PN[3] = {"1/3", "2/3", "3/3"};
        uint32_t v = ui.lylv % 3u;
        cv_begin(240, 18, T_BG);
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, LN[ui.layer % LAYER_N], T_INK, T_VALUE);
        cv_rect(48, 1, 65, 16, RGB(58,58,58));
        cv_text_in(51, 1, 59, &AF_S, "HOLD", T_TEXT, RGB(58,58,58));
        cv_text(117, 1, &AF_S, VN[v], T_VALUE);
        cv_text_r(237, 1, &AF_S, PN[v], T_VALUE, T_BG);
        cv_blit(0, 222);
        return;
    }
#if FELUCCA_NO_SEQUENCER
    /* HOME is a two-page live-performance section. Its footer must use the
     * actual HOME control set, never the last visited PAGES[ui.page] title. */
    if (ui.home && !ui.menu && !ui.layer && !gen_on()) {
        uint32_t macro_page = home_set();
        cv_begin(240, 18, T_BG);
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, "HOME", T_INK, T_VALUE);
        cv_rect(48, 1, 92, 16, RGB(58,58,58));
        cv_text_in(54, 1, 80, &AF_S, macro_page ? "MACROS" : "CONTROLS",
                   T_TEXT, RGB(58,58,58));
        cv_text_r(237, 1, &AF_S, macro_page ? "2/2" : "1/2", T_VALUE, T_BG);
        cv_blit(0, 222);
        return;
    }
#endif
    if (save_atmos_ui()) {
        const char *name = PAGES[ui.page].title;
        const char *group = str_eq(name, "USER") || str_eq(name, "PRESETS") ? "SOUND" :
                            str_eq(name, "ARRANGE") || (str_eq(name, "PROJECT") && save_level() == SV_PROJ) ? "PROJECT" : "LIBRARY";
        const char *label = str_eq(name, "PROJECT") ?
                            (save_level() == SV_PROJ ? "SECTIONS" : "PROJECTS") : name;
        const char *page = str_eq(name, "USER") ? "1/6" :
                           str_eq(name, "PRESETS") ? "2/6" :
                           str_eq(label, "SECTIONS") ? "3/6" :
                           str_eq(name, "ARRANGE") ? "4/6" :
                           str_eq(label, "PROJECTS") ? "5/6" : "6/6";
        cv_begin(240, 18, T_BG);
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, "SAVE", T_INK, T_VALUE);
        cv_rect(48, 1, 65, 16, RGB(58,58,58));
        cv_text_in(51, 1, 59, &AF_S, group, T_TEXT, RGB(58,58,58));
        cv_text(117, 1, &AF_S, label, T_VALUE);
        cv_text_r(237, 1, &AF_S, page, T_VALUE, T_BG);
        cv_blit(0, 222);
        return;
    }
    if (glo_parameter_grid()) {
        const char *name = PAGES[ui.page].title;
        const char *group = str_eq(name, "GLOBAL") ? "GLOBAL" :
                            str_eq(name, "SYSTEM") ? "SYSTEM" : "MIX";
#if MASHINA_RENDER_EXPERIMENT
        const char *page = str_eq(name,"SENDS") ? GLO_PAGE("4/8","4/9") :
                           str_eq(name,"EQ") ? GLO_PAGE("5/8","5/9") :
                           str_eq(name,"FX QUALITY") ? GLO_PAGE("6/8","6/9") :
                           str_eq(name,"GLOBAL") ? GLO_PAGE("7/8","7/9") : GLO_PAGE("8/8","8/9");
#else
        const char *page = str_eq(name, "SENDS") ? GLO_PAGE("4/7","4/8") :
                           str_eq(name, "EQ") ? GLO_PAGE("5/7","5/8") :
                           str_eq(name, "GLOBAL") ? GLO_PAGE("6/7","6/8") : GLO_PAGE("7/7","7/8");
#endif
        cv_begin(240, 18, T_BG);
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, "GLO", T_INK, T_VALUE);
        cv_rect(48, 1, 65, 16, RGB(58,58,58));
        cv_text_in(51, 1, 59, &AF_S, group, T_TEXT, RGB(58,58,58));
        cv_text(117, 1, &AF_S, name, T_VALUE);
        cv_text_r(237, 1, &AF_S, page, T_VALUE, T_BG);
        cv_blit(0, 222);
        return;
    }
    if (glo_mix_table_ui()) {
        const char *name = cur_page()->title;
#if MASHINA_RENDER_EXPERIMENT
        const char *page = str_eq(name,"ZONES") ? GLO_PAGE("2/8","2/9") :
                           str_eq(name,"TUNING") ? GLO_PAGE("3/8","3/9") : GLO_PAGE("1/8","1/9");
#else
        const char *page = str_eq(name, "ZONES") ? GLO_PAGE("2/7","2/8") :
                           str_eq(name, "TUNING") ? GLO_PAGE("3/7","3/8") : GLO_PAGE("1/7","1/8");
#endif
        cv_begin(240, 18, T_BG);
        cv_rect(3, 1, 43, 16, T_VALUE);
        cv_text_in(5, 1, 39, &AF_S, "GLO", T_INK, T_VALUE);
        cv_rect(48, 1, 65, 16, RGB(58,58,58));
        cv_text_in(51, 1, 59, &AF_S, "MIX", T_TEXT, RGB(58,58,58));
        cv_text(117, 1, &AF_S, name, T_VALUE);
        cv_text_r(237, 1, &AF_S, page, T_VALUE, T_BG);
        cv_blit(0, 222);
        return;
    }
    if (engine_edit_grid()) {
        draw_engine_edit_footer();
        return;
    }
    char s[48], ti[20];
    const track_t *t = TSEL;
    uint32_t sig;
    int lz = (int)lz_on(), accw = grid_on() && black_held(GK_ACC);
    int32_t ry = lz ? CRUMB_Y + LZ_FOOT_Y - (int32_t)foot_y() : 19;   /* the breadcrumb's line (a lens page: the footer is it) */
    foot_crumbs(s, sizeof s);
    if (ui.home)
        str_cpy(ti, "HOME", sizeof ti);
    else
        page_title(ti);
    {   /* step markers: the playhead only when it is in the shown bank, the cursor only in SEQ */
        uint32_t ph = song.playing && seq_src(t, t->seq_idx) / 16u == ui.bank ? seq_src(t, t->seq_idx) : 0xFFu;
        sig = str_hash(0x9E3779B9u, s) + str_hash(7u, ti) + (lz ? 0u : ph * 97u + (song.seq_mode ? ui.cursor : 0xFFu) * 3001u +
              steps_hash(t) + ui.bank * 7u + (uint32_t)t->p[P_SLEN] * 13u) + (uint32_t)lz * 104729u;
    }
    if (act_cols() && !lz) {                           /* the hint, and whether OCT+ would act */
        char ha[16], hb[16];
        foot_hint(ha, hb);
        sig += str_hash(str_hash(act_ready() ? 7u : 3u, ha), hb);
    }
    sig += (uint32_t)accw * 977u;
    if (!ui.force && sig == ui.foot_sig)
        return;
    ui.foot_sig = sig;
    lz_begin(240, foot_h(), 0, foot_y());
    if (lz) {
        ;                                             /* (0.8.5) a lens page: the breadcrumb alone, as the mock-up */
    } else if (act_cols()) {                          /* row 1: the OCT+ / OCT- hint in place of the steps */
        char ha[16], hb[16];
        khint_t kh[2];
        foot_hint(ha, hb);                            /* "OCT+ LOAD", "OCT- BACK": keycaps and their words */
        kh[0] = (khint_t){KC_OCTUP, ha + 5};
        kh[1] = (khint_t){KC_OCTDN, hb + 5};
        cv_key_row(8, 232, 2, kh, 2, act_ready() ? 3u : 2u, T_BG);
    } else {
        uint32_t i;
        if ((ui.bank + 1u) * 16u <= (uint32_t)t->p[P_SLEN])
            GFX_HOOK_ALIGN(CARD_X(0) + 5, 0, CARD_X(3) + 5 + 48, 0, AL_H | AL_CELLS | AL_N(16), "footer step bars under the cards");
        for (i = 0; i < 16u; i++) {                   /* row 1: the cursor's bank, 16 bars, four under each card */
            uint32_t si = ui.bank * 16u + i;
            int32_t sx = CARD_X(i / 4u) + 5 + (int32_t)(i % 4u) * 13;
            const step_t *st = &seq_steps(t)[si];
            if (si >= (uint32_t)t->p[P_SLEN])
                continue;
            if (step_on(st))                          /* a note: a bar (accented: the accent) */
                cv_rect(sx, 1, 9, 11, (st->flags & SF_ACCENT) ? T_ACCENT : T_THEME);
            else                                      /* empty: a stub (a tie: brighter) */
                cv_rect(sx, 9, 9, 3, st->time == ST_TIE ? T_MID : T_RAISE);
            if (song.seq_mode && si == ui.cursor)
                cv_rect(sx, 14, 9, 2, T_ACCENT);        /* the step edited */
            else if (song.playing && si == seq_src(t, t->seq_idx))
                cv_rect(sx, 14, 9, 2, T_TEXT);          /* the step sounding */
        }
    }
    draw_crumbs(ry, hud_cap(T_DIM), accw ? T_ACCENT : hud_cap(T_DIM));   /* (0.9.0 HUD's HOME: TEXT, over the beings) */   /* (0.8.5) row 2: the breadcrumb (the track's engine and sound:
                                                         * the header's centre) */
    lz_blit(0, foot_y());
}
/* the EDIT layer's cards (ui_layer.c): ENG (the engine), No. (its sounds: KNOB 2's list), FAV, an empty card */
static void engine_columns(void)
{
    uint32_t total, cur = eng_list_pos(&total), e = trk_eng(TSEL);
    char val[8], u[8];
    fmt_int(val, (int32_t)cur + 1);
    str_cpy(u, "/", 8);
    fmt_int(u + 1, (int32_t)total);
    draw_column(0, "ENG", e == ENGI_DRUMLAB ? "D-LAB" : ENGINES[e]->name, "", VAL(0u), (int32_t)eng_rank(e) * 1000 / (NENG_SHOWN > 1 ? NENG_SHOWN - 1 : 1),
                engine_icon(ENGINES[e]->name));
    draw_column(1, "No.", val, u, VAL(1u), total > 1u ? (int32_t)(cur * 1000u / (total - 1u)) : 0, ICON_NONE);
    draw_column(2, "FAV", preset_favorite() ? "ON" : "OFF", "", VAL(2u), -1, ICON_X_STAR);
    draw_column(3, "", "", "", T_THEME, -1, ICON_NONE);
}
static void draw_columns(void)
{
    uint32_t c;
    char val[12];
    const char *unit;
    (void)motion_mask(song.sel, card_mot_mask);       /* (PLAY OFF: no scan) */
    if (home_macros()) {                                /* (0.8.5) HOME's MACROS / ROUTES: M1..M4, 0..100 % */
        static const char *const M[4] = {"M1", "M2", "M3", "M4"};
        for (c = 0; c < 4u; c++) {
            fmt_int(val, macro_v[c] * 100 / 127);
            draw_column(c, M[c], val, "%", VAL(c), macro_v[c] * 1000 / 127, ICON_MIX);
        }
        return;
    }
    if (ui.home) {
        for (c = 0; c < 4u; c++) {
            int16_t *vp;
            const param_desc_t *d = home_param(c, &vp);
            param_format(d, *vp, val, &unit);
            card_mot_of(vp);
            draw_column(c, d->label, val, unit, VAL(c), RATIO(d, enum_rank(d, *vp)), param_icon(d, *vp));
        }
        return;
    }
    if (cur_page()->graph == GR_LIVE) {                /* (0.9.11) GLO > LIVE (ui_live.c) */
        live_cards();
        return;
    }
    if (cur_page()->graph == GR_FOCUS) {               /* (0.8.5) EDIT > FOCUS: PARAM, its value, SRC, AMT */
        uint32_t k = focus_k();
        int32_t j = focus_slot(k);
        int16_t *vp = &TSEL->p[P_E0 + k];
        const param_desc_t *d = track_desc(TSEL, P_E0 + k);
        param_format(d, *vp, val, &unit);
        draw_column(0, "PARAM", d->label, "", VAL(0u), (int32_t)k * 1000 / 7, ICON_NONE);
        card_mot_of(vp);
        draw_column(1, d->label, val, unit, VAL(1u), RATIO(d, enum_rank(d, *vp)), ICON_NONE);
        draw_column(2, "SRC", j < 0 ? "OFF" : N_MSRC[clamp(TSEL->p[P_M1SRC + 3u * (uint32_t)j], 0, MS_N - 1)], "",
                    j < 0 ? T_DIM : VAL(2u), -1, ICON_NONE);
        if (j < 0)
            draw_column(3, "AMT", "--", "", T_DIM, -1, ICON_NONE);
        else {
            const param_desc_t *da = track_desc(TSEL, P_M1AMT + 3u * (uint32_t)j);
            int16_t a = TSEL->p[P_M1AMT + 3u * (uint32_t)j];
            param_format(da, a, val, &unit);
            draw_column(3, "AMT", val, unit, a ? VAL(3u) : T_DIM, RATIO(da, a), ICON_NONE);
        }
        return;
    }
    if (cur_page()->graph == GR_STAGE) {               /* (0.8.5) ENV > STAGE: the stage, its value, LOOP */
        uint32_t id = P_ATK + (ui.stage & 3u);
        int16_t *vp = &TSEL->p[id];
        draw_column(0, "STAGE", TP[id].label, "", VAL(0u), (int32_t)(ui.stage & 3u) * 1000 / 3, ICON_NONE);
        param_format(&TP[id], *vp, val, &unit);
        card_mot_of(vp);
        draw_column(1, TP[id].label, val, unit, VAL(1u), RATIO(&TP[id], *vp), ICON_NONE);
        param_format(&TP[P_ELOOP], TSEL->p[P_ELOOP], val, &unit);
        draw_column(2, TP[P_ELOOP].label, val, unit, VAL(2u), RATIO(&TP[P_ELOOP], TSEL->p[P_ELOOP]), ICON_NONE);
        draw_column(3, "", "", "", T_DIM, -1, ICON_NONE);
        return;
    }
    if (cur_page()->graph == GR_DXSND) {               /* EDIT > SOUND (ui_dx.c) */
        if (trk_eng(TSEL) == ENGI_DRUMLAB) lab_cards(cur_page());
        else if (trk_eng(TSEL) == ENGI_DRUMAC) ac_cards(cur_page());
        else if (trk_eng(TSEL) == ENGI_DRUMIND) ind_cards(cur_page());
        else dx_cards(cur_page());
        return;
    }
    if (DX_KIT3(cur_page())) {                         /* (0.6.54) EDIT > KIT 3 */
        dx_kit3_cards();
        return;
    }
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_SONG) {
        uint32_t row = ui.song_row < CHAIN_ROWS ? ui.song_row : CHAIN_ROWS - 1u;
        int used = row < chain_config.count;
        if (ui.song_row >= song_end_row()) {            /* (0.6.22) the song's END: STOP / x2 .. x8 / LOOP */
            uint32_t e = SONG_END(&chain_config);
            draw_column(0, "ROW", "END", "", VAL(0u), -1, ICON_X_SONG);
            if (e == SONG_FOREVER) str_cpy(val, "LOOP", sizeof val);
            else if (e >= 2u) { val[0] = 'x'; fmt_int(val + 1, (int32_t)e); }
            else str_cpy(val, "STOP", sizeof val);
            draw_column(1, "END", val, "", VAL(1u), -1, ICON_LOOP);
            draw_column(2, "", "", "", T_THEME, -1, ICON_NONE);
            draw_column(3, "", "", "", T_THEME, -1, ICON_NONE);
            return;
        }
        if (row == chain_config.count) str_cpy(val, "ADD", sizeof val);
        else {                                          /* (0.8.5, the mock-up: "2/6") */
            fmt_int(val, (int32_t)row + 1);
            str_cpy(val + str_len(val), "/", 2);
            fmt_int(val + str_len(val), (int32_t)chain_config.count);
        }
        draw_column(0, "ROW", val, "", VAL(0u), -1, ICON_X_SONG);
        if (used) { val[0] = (char)('A' + chain_config.row[row].slot); val[1] = 0; }
        else str_cpy(val, "--", sizeof val);
        draw_column(1, "SECT", val, "", used ? VAL(1u) : T_DIM, -1, ICON_X_PATTERN);
        if (used) fmt_int(val, chain_config.row[row].bars);
        else str_cpy(val, "--", sizeof val);
        draw_column(2, "BARS", val, "", used ? VAL(2u) : T_DIM, -1, ICON_AUTO);
        draw_column(3, "SCENE", used && song_idx.scene[song_cur][row].on ? "ON" : "--", "",
                    used && song_idx.scene[song_cur][row].on ? VAL(3u) : T_DIM, -1, ICON_MIX);   /* (JIANT) */
        return;
    }
#endif
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_SHAPE) {               /* (0.6.85) STRETCH REPEAT NUDGE; (0.6.92) ROTATE, done on the turn */
        int32_t k = shp_k(), r = (int32_t)shp_rep(), ofs = TSEL->p[P_SOFS];
        val[0] = k > 0 ? 'x' : '/';
        fmt_int(val + 1, k > 0 ? k : -k);
        draw_column(0, "STRETCH", val, "", k != 1 ? VAL(0u) : T_DIM, (int32_t)shp_i * 1000 / 14, ICON_X_REPEAT);
        if (r == 1) str_cpy(val, "OFF", sizeof val);
        else if (r) { val[0] = 'x'; fmt_int(val + 1, r); }
        else str_cpy(val, "TO 64", sizeof val);
        draw_column(1, "REPEAT", val, "", r != 1 ? VAL(1u) : T_DIM, (int32_t)shp_r * 1000 / 8, ICON_X_PATTERN);
        draw_column(2, "NUDGE", "< >", "", VAL(2u), -1, ICON_ORDER);
        val[0] = ofs > 0 ? '+' : 0;
        fmt_int(val + (ofs > 0), ofs);
        card_mot_of(&TSEL->p[P_SOFS]);
        draw_column(3, "ROTATE", val, "ST", ofs ? VAL(3u) : T_DIM, (ofs + 32) * 1000 / 64, ICON_ORDER);
        return;
    }
    if (cur_page()->graph == GR_FUGUE) {               /* (0.6.52) HEAD RATE DIR INTERVAL */
        const fg_set_t *f = &fg_set[song.sel % NTRK][fg_ui % FG_HEADS];
        fmt_int(val, (int32_t)(fg_ui % FG_HEADS) + 2);
        draw_column(0, "HEAD", val, "", VAL(0u), (int32_t)(fg_ui % FG_HEADS) * 500, ICON_X_PATTERN);
        draw_column(1, "RATE", N_FGRATE[f->rate % FG_NRATE], "", f->rate ? VAL(1u) : T_DIM, (int32_t)f->rate * 1000 / 9,
                    ICON_RATE);
        draw_column(2, "DIR", N_FGDIR[f->dir & 3u], "", f->rate ? VAL(2u) : T_DIM, (int32_t)(f->dir & 3u) * 333, ICON_ORDER);
        val[0] = f->ivl > 0 ? '+' : 0;
        fmt_int(val + (f->ivl > 0), f->ivl);
        draw_column(3, "INTVL", val, "DEG", f->rate ? VAL(3u) : T_DIM, (int32_t)(f->ivl + 14) * 1000 / 28, ICON_PITCH);
        return;
    }
#endif
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_COMP) {                /* (0.6.39) STEP TYPE and the TYPE's two values */
        const step_t *cs = &TSEL->step[ui.cursor];
        uint32_t v = comp_view(), ca = comp_arg(cs), k = comp_slot();
        static const char *const ORD[4] = {"UP", "DOWN", "UP-DN", "RND"};
        fmt_int(val, (int32_t)ui.cursor + 1);
        draw_column(0, "STEP", val, "", VAL(0u), -1, ICON_AUTO);
        draw_column(1, v == COMP_ARPN || v == COMP_ARPQ ? "ARP" : "TYPE", COMP_NAMES[v], "", v ? VAL(1u) : T_DIM, -1,
                    v == COMP_CHANCE ? ICON_PROB : v == COMP_RATCH ? ICON_X_REPEAT : ICON_ARP);
        if (v == COMP_CHANCE) {
            fmt_int(val, (int32_t)step_chance(cs));
            draw_column(2, "CHANCE", val, "%", VAL(2u), -1, ICON_PROB);
        } else if (v == COMP_RATCH) {                  /* (0.9.18) x1 .. x8, FLAT FADE RISE */
            static const char *const SH[3] = {"FLAT", "FADE", "RISE"};
            uint32_t r = rat_ui(cs, k);
            val[0] = 'x'; fmt_int(val + 1, r ? 2 + (int32_t)((r - 1u) % 7u) : 1);
            draw_column(2, "RATCH", val, r ? SH[(r - 1u) / 7u % 3u] : "", r ? VAL(2u) : T_DIM, -1, ICON_X_REPEAT);
        } else if (v == COMP_TRIG) {
            const uint8_t *c = CP_TRIGS[ca % CP_NTRIG];
            if (!c[0]) str_cpy(val, c[1] == 1u ? "FIRST" : "!1ST", sizeof val);
            else { val[0] = (char)('0' + c[0]); val[1] = ':'; val[2] = (char)('0' + c[1]); val[3] = 0; }
            draw_column(2, "COND", val, "", VAL(2u), -1, ICON_PROB);
        } else if (v == COMP_WALK || v == COMP_OCT) {  /* (0.6.98) MODE and RANGE in one: the range as the unit (OCT:
                                                     * 0.9.18, CLIMB's octaves) */
            static const char *const WM[4] = {"UP", "DOWN", "UP-DN", "RND"};
            char u[8];
            str_cpy(val, WM[CP_WMODE(ca)], sizeof val);
            fmt_int(u, v == COMP_OCT ? (int32_t)CP_WRNG(ca) + 1 : (int32_t)CP_WDEGS[CP_WRNG(ca)]);
            str_cpy(u + str_len(u), v == COMP_OCT ? " OCT" : " DEG", 5);
            draw_column(2, "MODE", val, u, VAL(2u), -1, ICON_ORDER);
        } else if (v == COMP_ARPN || v == COMP_ARPQ) {  /* (0.6.92) an ARP: ORDER and RANGE in one (the range as the label) */
            char lb[10];
            fmt_int(lb, (int32_t)CP_RNG(ca) + 1);
            str_cpy(lb + str_len(lb), " OCT", 5);       /* (an ARP of one note: itself and that many above) */
            draw_column(2, lb, ORD[CP_ORD(ca)], "", VAL(2u), -1, ICON_ORDER);
        } else if (v != COMP_OFF) {                    /* (0.6.42) the others' one value */
            static const char *const OCTN[6] = {"+1", "-1", "+1/2", "-1/2", "ALT", "RND"};
            int32_t a = (int32_t)ca;
            const char *lb = "", *un = "";
            val[0] = 0;
            switch (v) {
            case COMP_RAND: lb = "RANGE"; fmt_int(val, a); un = "DEG"; break;
            case COMP_OCT: lb = "MODE"; str_cpy(val, OCTN[a % 6], sizeof val); un = "OCT"; break;
            case COMP_TONAL: lb = "SHIFT"; a -= 7; val[0] = a < 0 ? '-' : '+'; fmt_int(val + 1, a < 0 ? -a : a); un = "DEG"; break;
            case COMP_BEND: lb = "BEND"; a -= 12; val[0] = a < 0 ? '-' : '+'; fmt_int(val + 1, a < 0 ? -a : a); un = "ST"; break;
            case COMP_PULSE: lb = "EVERY"; fmt_int(val, 1 + a % 4); un = a ? "STEPS" : "STEP"; break;
            case COMP_JUMP: lb = "TO STEP"; fmt_int(val, (int32_t)CP_JTO(a) + 1); break;
            default: break;
            }
            if (lb[0]) draw_column(2, lb, val, un, VAL(2u), -1, ICON_X_REPEAT);
            else draw_column(2, "", "", "", T_THEME, -1, ICON_NONE);
        } else
            draw_column(2, "", "", "", T_THEME, -1, ICON_NONE);
        if (v == COMP_WALK || v == COMP_OCT) {         /* (0.6.98) RATE: a move every so many loops */
            uint32_t r = CP_WRATES[CP_WRATE(ca) % CP_NWRATE];
            fmt_int(val, (int32_t)r);
            draw_column(3, "EVERY", val, r == 1u ? "LOOP" : "LOOPS", VAL(3u), -1, ICON_RATE);
        } else if (v == COMP_ARPN) {                   /* (0.9.18) RATE, a note value; the laps it plays on */
            static const char *const RN[4] = {"1/4", "1/8", "1/16", "1/32"};
            uint32_t ev = ST_EVERY(cs) % EV_N;
            str_cpy(val, RN[ARP_DIVI[CP_RATE(ca)] % 4u], sizeof val);   /* (N_DIV: 0 1/4 .. 3 1/32) */
            draw_column(3, "RATE", val, ev ? EV_NAMES[ev] : "", VAL(3u), -1, ICON_RATE);
        } else if (v == COMP_ARPQ && k == 0u) {        /* (0.9.17) LAP: the note it plays this pass of the pattern */
            uint32_t lap = song.playing ? TSEL->loops : 0u, c = COMP_CP[v];
            if (CP_ORD(ca) == 3u)                      /* (RND: a new one each lap, not known before) */
                str_cpy(val, "RND", sizeof val);
            else if (drum_track(TSEL)) {
                uint8_t kn[4 + NLANE];
                str_cpy(val, cp_kit_arp(TSEL, cs, c, ca, lap, kn) ? drum_lane_abbr(TSEL, drum_lane(kn[0])) : "-",
                        sizeof val);
            } else
                note_name(val, cp_arp_note(TSEL, cs, c, ca, lap));
            draw_column(3, "LAP", val, "", VAL(3u), -1, ICON_RATE);
        } else if (v == COMP_RATCH) {                  /* (0.6.82) the hits' spacing; (0.9.18) and the pitch step */
            static const char *const PN[4] = {"", "+1 DEG", "-1 DEG", "+OCT"};
            uint32_t pit = rat_pit_of(cs, k);
            if (CT_DIV(cs)) rat_rate_name(TSEL, CT_DIVS[CT_DIV(cs) % CT_NDIV], val); else str_cpy(val, "FIT", sizeof val);
            draw_column(3, "RATE", val, PN[pit & 3u], CT_DIV(cs) || pit ? VAL(3u) : T_DIM, -1, ICON_RATE);
        } else {                                       /* (0.6.92) EVERY: the loops the step's components play on */
            uint32_t ev = ST_EVERY(cs) % EV_N;
            draw_column(3, "EVERY", EV_NAMES[ev], "", ev ? VAL(3u) : T_DIM, -1, ICON_PROB);
        }
        return;
    }
    if (cur_page()->graph == GR_CHANCE) {              /* STEP CHANCE RATCH: the cursor step's, of all of it */
        const step_t *cs = &TSEL->step[ui.cursor];
        int rplays = cs->time == ST_NOTE && (cs->n || cs->hit);   /* RATCH does nothing on a REST, a TIE, empty: DIM */
        fmt_int(val, (int32_t)ui.cursor + 1);
        draw_column(0, "STEP", val, "", VAL(0u), -1, ICON_AUTO);
        fmt_int(val, (int32_t)step_chance(&TSEL->step[ui.cursor]));
        draw_column(1, "CHANCE", val, "%", VAL(1u), -1, ICON_PROB);   /* the die */
        val[0] = 'x';                                  /* x1 .. x4 */
        val[1] = (char)('0' + step_ratchet(&TSEL->step[ui.cursor]));
        val[2] = 0;
        draw_column(2, "RATCH", val, "", rplays ? VAL(2u) : T_DIM, -1, ICON_X_REPEAT);
        draw_column(3, "", "", "", T_THEME, -1, ICON_NONE);
        return;
    }
    if (cur_page()->graph == GR_EVENTS) {              /* AUTO LIST (ui_events.c): ROW STEP PARAM VALUE */
        const track_t *t = TSEL;
        uint8_t idx[MOTION_MAX];
        uint32_t n = ev_rows(idx), r = ev_row(n), step, id;
        int16_t v;
        char nm[12];
        const param_desc_t *d;
        if (r < n) {
            const motion_event_t *e = &motion.event[idx[r]];
            fmt_int(val, (int32_t)r + 1);
            str_cpy(val + str_len(val), "/", 4);
            fmt_int(val + str_len(val), (int32_t)n);
            step = MOTION_STEP(e);
            id = MOTION_ID(e);
            v = MOTION_VAL(e);
        } else {
            ev_fix();
            str_cpy(val, "ADD", sizeof val);
            step = ui.ev_step;
            id = ui.ev_id;
            v = id < P_COUNT ? motion_base_value(t, id) : 0;
        }
        draw_column(0, "ROW", val, "", VAL(0u), -1, ICON_AUTO);
        fmt_int(val, (int32_t)step + 1);
        draw_column(1, "STEP", val, "", r < n || step < (uint32_t)t->p[P_SLEN] ? VAL(1u) : T_DIM, -1, ICON_AUTO);
        if ((id >= P_COUNT && id != MOT_DJF) || !ev_id_ok(t, id)) {
            draw_column(2, "PARAM", "--", "", T_DIM, -1, ICON_AUTO);
            draw_column(3, "VALUE", "--", "", T_DIM, -1, ICON_AUTO);
            return;
        }
        ev_name(t, id, nm);
        draw_column(2, "PARAM", nm, "", VAL(2u), -1, ICON_AUTO);
        d = track_desc(t, id);
        param_format(d, v, val, &unit);
        draw_column(3, r == n ? "VALUE" : (motion.event[idx[r]].param & MOTION_LOCK) ? "LOCK" : "AUTO", val, unit,
                    r < n ? VAL(3u) : T_DIM, RATIO(d, enum_rank(d, v)), param_icon(d, v));
        return;
    }
#endif
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_PUNCH) {               /* (0.6.99) the punch-in lane: LEN, RES, its state, CLEAR */
        uint32_t n = 0, i;
        for (i = 0; i < 64u; i++) n += pfx_lane_at(i) != 0u;
        fmt_int(val, song.g[G_PFXLEN]);
        draw_column(0, "LEN", val, "ST", VAL(0u), RATIO(&GP[G_PFXLEN], song.g[G_PFXLEN]), ICON_AUTO);
        draw_column(1, "RES", N_PFXRES[(uint32_t)clamp(song.g[G_PFXRES], 0, 2)], "", VAL(1u), -1, ICON_RATE);
        fmt_int(val, (int32_t)n);
        draw_column(2, pfx_rec_ok() ? "REC" : song.playing ? "PLAY" : "STEPS", pfx_rec_ok() ? "ON" : song.playing ? "ON" : val, "",
                    pfx_rec_ok() ? T_ACCENT : T_MID, -1, pfx_rec_ok() ? ICON_X_REC : ICON_NONE);
        draw_act_column(3, "CLEAR", n ? T_MID : T_DIM, ICON_X_MOTION_DEL);
        return;
    }
#endif
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_MOTION) {
        draw_column(0, "PLAY", motion_enabled(TSEL) ? "ON" : "OFF", "", VAL(0u), -1, motion_icon());
        fmt_int(val, (int32_t)(motion_count(TSEL) - motion_lock_count(TSEL)));
        draw_column(1, "EVENT", val, "", T_MID, -1, ICON_NONE);
        fmt_int(val, (int32_t)motion_lock_count(TSEL));   /* parameter locks (SEQ > STEP: a step held, a knob) */
        draw_column(2, "LOCK", val, "", T_MID, -1, ICON_NONE);
        draw_act_column(3, "CLEAR", T_MID, ICON_X_MOTION_DEL);
        return;
    }
#endif
    if (cur_page()->graph == GR_TOOLS) {
#if FELUCCA_NO_SEQUENCER
        static const char *const labels[] = {"SOUND", "SLOT", "PROJECT", "CPU"};
        static const uint8_t actions[] = {2u, 4u, 5u, 6u};
        for (c = 0; c < 4u; c++) {
            int picked = ui.act == actions[c];
            card_arm_next = (uint8_t)picked;
            draw_column(c, labels[c], picked ? "OCT+" : "", "",
                        picked ? (act_ready() ? T_TEXT : T_DIM) : VAL(c), -1, ICON_AUTO);
        }
#else
        static const char *const labels[] = {"PAT", "SOUND", "ROW", "SONG"};
        static const uint8_t icons[] = {ICON_AUTO, ICON_AUTO, ICON_X_SONG, ICON_X_SONG};
        for (c = 0; c < 4u; c++) draw_act_column(c, labels[c], VAL(c), icons[c]);
#endif
        return;
    }
    if (cur_page()->scope == SC_TRK) {                 /* LEVEL PAN REV of the selected track, the DJ FILTER */
        const track_t *t = TSEL;
        uint32_t lvl = trk_level(song.sel);
        param_format(&TP[P_LEVEL], (int32_t)lvl, val, &unit);   /* (0: OFF) */
        card_mot_of(&TSEL->p[P_LEVEL]);
        draw_column(0, "LEVEL", val, unit, lvl && !t->p[P_MUTE] ? VAL(0u) : T_DIM, (int32_t)lvl * 1000 / 127, ICON_AUTO);
        param_format(&TP[P_PAN], t->p[P_PAN], val, &unit);
        card_mot_of(&TSEL->p[P_PAN]);
        draw_column(1, "PAN", val, unit, VAL(1u), RATIO(&TP[P_PAN], t->p[P_PAN]), param_icon(&TP[P_PAN], t->p[P_PAN]));
        param_format(&TP[P_REV], t->p[P_REV], val, &unit);
        card_mot_of(&TSEL->p[P_REV]);
        draw_column(2, "REV", val, unit, VAL(2u), RATIO(&TP[P_REV], t->p[P_REV]), ICON_AUTO);
        djf_format(song.g[G_DJF], val, &unit);          /* (0.9.1) KNOB 4: the master DJ FILTER (was the track's MUTE) */
        card_mot_next = (uint8_t)motion_djf_any();
        card_curve_next = (int16_t)(song.g[G_DJF] + 256);
        draw_column(3, "", "", "", T_DIM, -1, ICON_AUTO);
        return;
    }
    if (cur_page()->graph == GR_BROWSE) {
        uint32_t total, cur = preset_pos(&total);
        char count[8];
        if (cur < total) fmt_int(val, (int32_t)preset_number(cur));
        else str_cpy(val, total ? "--" : "NONE", sizeof val);
        /* Keep the full position/total in the value itself. The previous
         * code dropped /total at position 100 because it was split into
         * a separate unit, even though the small font fits the full text. */
        if (total) {
            fmt_int(count, (int32_t)(UP_SLOTS + LIB_FACTORY_SLOTS));
            if (str_len(val) + 1u + str_len(count) < sizeof val) {
                str_cpy(val + str_len(val), "/", sizeof val - str_len(val));
                str_cpy(val + str_len(val), count, sizeof val - str_len(val));
            }
        }
        draw_column(0, "No.", val, "", VAL(0u), -1, ICON_NONE);
        draw_column(1, "ENG", TSEL->eng_req == ENGI_DRUMLAB ? "D-LAB" : ENGINES[TSEL->eng_req]->name, "", VAL(1u), -1, engine_icon(ENGINES[TSEL->eng_req]->name));
        draw_column(2, "FAV", preset_favorite() ? "ON" : "OFF", "", VAL(2u), -1, ICON_X_STAR);
        draw_column(3, "BANK", N_BROWSE_BANK[browse_bank], "", VAL(3u), -1, ICON_X_FOLDER);
        return;
    }
#if !FELUCCA_NO_SEQUENCER
    if (cur_page()->graph == GR_PATS) {                  /* PAT, then LOAD (a GO button) */
        uint32_t n = pat_count(), k = pat_pick();
        char tag[4], nm[13];
        pat_label(k, tag, nm);
        draw_column(0, "PAT", tag, "", VAL(0u), (int32_t)k * 1000 / (int32_t)(n > 1u ? n - 1u : 1u), ICON_X_PATTERN);
        draw_act_column(1, "LOAD", T_THEME, ICON_AUTO);
        draw_column(2, "", "", "", T_THEME, -1, ICON_AUTO);
        draw_column(3, "", "", "", T_THEME, -1, ICON_AUTO);
        return;
    }
#endif
    if (cur_page()->graph == GR_SLOTS) {                 /* (0.6.12) PROJECT, SECT A-D, then LOAD and SAVE */
        uint32_t k = (uint32_t)song.g[G_SLOT] - 1u;
        int used = graph_project_used(k);
        if (save_level() == SV_PROJ) {                   /* (0.8.5) SAVE > PROJECT's SECTIONS: SECT, its NAME */
            const char *nm;
            val[0] = (char)('A' + (k & 3u)); val[1] = 0;
            draw_column(0, "SECT", val, "", VAL(0u), (int32_t)(k & 3u) * 1000 / 3, ICON_AUTO);
            nm = used ? graph_project_name(k) : "";
            card_free_next = 1;
            draw_column(1, "NAME", !used ? "--" : nm[0] ? nm : "USED", "", used ? T_THEME : T_DIM, -1, ICON_NONE);
        } else {
            fmt_int(val, (int32_t)song_cur + 1);
            draw_column(0, "PROJECT", val, "", VAL(0u), (int32_t)song_cur * 1000 / (int32_t)(NSONG - 1u), ICON_X_SONG);
            val[0] = (char)('A' + (k & 3u)); val[1] = 0;
            draw_column(1, "SECT", val, "", VAL(1u), (int32_t)(k & 3u) * 1000 / 3, ICON_AUTO);
        }
        draw_act_column(2, "LOAD", used ? T_THEME : T_DIM, ICON_AUTO);
        draw_act_column(3, "SAVE", T_THEME, ICON_AUTO);
        return;
    }
    if (cur_page()->graph == GR_USER) {                  /* SLOT, then three GO buttons */
        int used = up_used(ui.uslot);
        up_slot_label(val, ui.uslot);
        draw_column(0, "SLOT", val, "", VAL(0u), (int32_t)ui.uslot * 1000 / (int32_t)(UP_SLOTS - 1u), ICON_AUTO);
        draw_act_column(1, "LOAD", used ? T_THEME : T_DIM, ICON_AUTO);
        draw_act_column(2, "ERASE", used ? T_THEME : T_DIM, ICON_AUTO);
        draw_act_column(3, "SAVE", T_THEME, ICON_AUTO);
        return;
    }
    if (cur_page()->graph == GR_SLPIT) {                 /* (JIANT 0.6.3) STEP, its PIT, LEN, QNT */
        uint32_t id = G_SLP0 + (sl_ui_step & 15u);
        fmt_int(val, (int32_t)sl_ui_step + 1);
        draw_column(0, "STEP", val, "/16", sl_ui_step < (uint32_t)song.g[G_SLPLEN] ? VAL(0u) : T_DIM,
                    (int32_t)sl_ui_step * 1000 / 15, ICON_AUTO);
        param_format(&GP[id], song.g[id], val, &unit);
        draw_column(1, "PITCH", val, unit, song.g[id] ? VAL(1u) : T_DIM, RATIO(&GP[id], song.g[id]), ICON_AUTO);
        param_format(&GP[G_SLPLEN], song.g[G_SLPLEN], val, &unit);
        draw_column(2, "LEN", val, unit, VAL(2u), RATIO(&GP[G_SLPLEN], song.g[G_SLPLEN]), ICON_AUTO);
        param_format(&GP[G_SLPQ], song.g[G_SLPQ], val, &unit);
        draw_column(3, "QUANT", val, unit, VAL(3u), -1, ICON_AUTO);
        return;
    }
    if (cur_page()->graph == GR_MSEQ) {                  /* (JIANT) STEP, its LVL, LEN, SLEW */
        const track_t *t = TSEL;
        uint32_t id = P_MS0 + (ms_ui_step & 15u);
        fmt_int(val, (int32_t)ms_ui_step + 1);
        draw_column(0, "STEP", val, "/16", ms_ui_step < (uint32_t)t->p[P_MSLEN] ? VAL(0u) : T_DIM,
                    (int32_t)ms_ui_step * 1000 / 15, ICON_AUTO);
        param_format(&TP[id], t->p[id], val, &unit);
        draw_column(1, "LEVEL", val, unit, VAL(1u), RATIO(&TP[id], t->p[id]), ICON_LEVEL);
        param_format(&TP[P_MSLEN], t->p[P_MSLEN], val, &unit);
        draw_column(2, "LEN", val, unit, VAL(2u), RATIO(&TP[P_MSLEN], t->p[P_MSLEN]), ICON_AUTO);
        param_format(&TP[P_MSSLW], t->p[P_MSSLW], val, &unit);
        draw_column(3, "SLEW", val, unit, t->p[P_MSSLW] ? VAL(3u) : T_DIM, RATIO(&TP[P_MSSLW], t->p[P_MSSLW]), ICON_GLIDE);
        return;
    }
    if (fop_page(cur_page()->graph)) {                   /* (0.6.10) FM6: OP, then three of its bytes (ui_fm6op.c) */
        for (c = 0; c < 4u; c++) {
            const char *lb, *u;
            int32_t r;
            uint32_t ic;
            int on;
            if (!fop_ok()) {                             /* (the engine changed before ui_draw left the page) */
                draw_column(c, "", "", "", T_THEME, -1, ICON_NONE);
                continue;
            }
            on = fop_card(c, &lb, val, &u, &r, &ic);
            draw_column(c, lb, val, u, on ? VAL(c) : T_DIM, r, ic);
        }
        return;
    }
    if (cur_page()->graph == GR_MOD) {                   /* SLOT, then that slot's SRC DST AMT */
        const track_t *t = TSEL;
        uint32_t id = P_M1SRC + 3u * mod_ui_slot;
        int32_t s = t->p[id], d = t->p[id + 1u], a = t->p[id + 2u];
        fmt_int(val, (int32_t)mod_ui_slot + 1);
        draw_column(0, "SLOT", val, "/4", VAL(0u), (int32_t)mod_ui_slot * 1000 / 3, mod_src_icon(MS_OFF));   /* (the mod icon) */
        draw_column(1, "SRC", N_MSRC[clamp(s, 0, MS_N - 1)], "", s ? VAL(1u) : T_DIM, -1, mod_src_icon(s));
        draw_column(2, "DEST", mod_dst_name(t, d), "", d ? VAL(2u) : T_DIM, -1, mod_dst_icon(t, d));
        param_format(&TP[id + 2u], a, val, &unit);
        draw_column(3, "AMT", val, unit, a ? VAL(3u) : T_DIM, RATIO(&TP[id + 2u], a), mod_src_icon(MS_OFF));
        return;
    }
    if (cur_page()->graph == GR_ROLL && lock_held()) {   /* a step held: what KNOB 1..4 lock (ui_input.c lock_turn) */
        uint64_t held = lock_held();
        uint32_t st = 0;
        while (!((held >> st) & 1u))
            st++;                                       /* (the first step held: its values) */
        for (c = 0; c < 4u; c++) {
            uint32_t id = lock_id(c);
            const param_desc_t *d;
            int16_t v;
            int on;
            if (id == 0xFFu) {
                draw_column(c, "", "", "", T_THEME, -1, ICON_AUTO);
                continue;
            }
            d = track_desc(TSEL, id);
            on = motion_lock_get(TSEL, st, id, &v);
            if (!on)
                v = motion_base_value(TSEL, id);      /* not locked: the sound's own, DIM */
            param_format(d, v, val, &unit);
            draw_column(c, d->label, val, unit, on ? VAL(c) : T_DIM, RATIO(d, enum_rank(d, v)), param_icon(d, v));
        }
        return;
    }
    if (cur_page()->scope == SC_STEP && drum_track(TSEL)) {   /* the grid: STEP LANE HIT ACC */
        const step_t *st = &seq_steps(TSEL)[ui.cursor];
        uint32_t b = 1u << ui.lane, on = (step_lanes(st) & b) != 0u, ac = (step_accents(st) & b) != 0u;
        char sn[8], sl[8];
        fmt_int(sn, (int32_t)ui.cursor + 1);
        str_cpy(sl, "/", 8);
        fmt_int(sl + 1, TSEL->p[P_SLEN]);
        draw_column(0, "STEP", sn, sl, VAL(0u), -1, ICON_AUTO);
        draw_column(1, "LANE", drum_lane_name(TSEL, ui.lane), "", VAL(1u), -1, ICON_AUTO);
        draw_column(2, "HIT", GRID_HIT[grid_hit_of(st, ui.lane)], "", on ? VAL(2u) : T_DIM, -1, ICON_AUTO);   /* (0.8.5: its mode) */
        draw_column(3, "ACC", ac ? "ON" : "--", "", ac ? VAL(3u) : T_DIM, -1, ICON_AUTO);
        return;
    }
    if (cur_page()->scope == SC_STEP && cur_page()->id[0] == 4u) {   /* (0.6.81) SEQ > NOTE: FOCUS PITCH MOVE; (0.6.92) MICRO
                                                         * (the step off the grid, 0.6.88's TIMING; on a kit: STEP and MICRO) */
        const step_t *st = &seq_steps(TSEL)[ui.cursor];
        uint32_t kit = drum_track(TSEL), on = st->time == ST_NOTE && (kit ? st->hit != 0u : st->n != 0u);
        uint32_t f = on && !kit && ui.pr_focus <= st->n ? ui.pr_focus : 0u;
        int32_t m = ST_MICRO(st);
        char fo[8], pn[8], sn[8], mo[10];
        if (!f) str_cpy(fo, on && !kit && st->n > 1u ? "CHORD" : "ALL", 8);
        else { str_cpy(fo, "NOTE ", 8); fmt_int(fo + 5, (int32_t)f); }
        if (on && !kit) note_name(pn, st->note[f ? f - 1u : 0u]); else str_cpy(pn, "--", 8);
        fmt_int(sn, (int32_t)ui.cursor + 1);
        if (!m) str_cpy(mo, on ? "GRID" : "--", sizeof mo);
        else { mo[0] = m < 0 ? '-' : '+'; fmt_int(mo + 1, m < 0 ? -m : m); str_cpy(mo + str_len(mo), "/64", 4); }   /* (0.9.1) */
        if (kit) draw_column(0, "STEP", sn, "", VAL(0u), -1, ICON_AUTO);
        else draw_column(0, "FOCUS", fo, "", on ? VAL(0u) : T_DIM, -1, ICON_AUTO);
        draw_column(1, "PITCH", pn, "", on && !kit ? VAL(1u) : T_DIM, -1, ICON_AUTO);
        draw_column(2, "MOVE", kit ? "--" : sn, kit ? "" : "<>", on && !kit ? VAL(2u) : T_DIM, -1, ICON_AUTO);
        draw_column(3, "MICRO", mo, "", on && m ? VAL(3u) : T_DIM, on ? (m - MICRO_MIN) * 1000 / (MICRO_MAX - MICRO_MIN) : -1,
                    ICON_ORDER);
        return;
    }
    if (cur_page()->scope == SC_STEP) {
        static const char *const TIME_N[3] = {"NOTE", "TIE", "REST"};
        const step_t *st = &seq_steps(TSEL)[ui.cursor];
        char u[8];
        uint32_t cnt = st->n, first = st->note[0], l;
        for (l = NLANE; l-- > 0;)                         /* (lane hits count as their notes) */
            if ((st->hit >> l) & 1u) {
                cnt++;
                if (!st->n)
                    first = DRUM_LANE_NOTE[l];
            }
        if (cnt) {
            note_name(val, first);
            u[0] = 0;
            if (cnt > 1) {
                str_cpy(u, "+", 8);
                fmt_int(u + 1, (int32_t)cnt - 1);
            }
        } else {
            str_cpy(val, "--", 12);
            u[0] = 0;
        }
        {
            static const char *const FLAG_N[4] = {"-", "ACC", "SLD", "A+S"};
            char sn[8], sl[8], tv[8];
            uint32_t nl = st->time == ST_NOTE && st->n ? note_len(TSEL, ui.cursor, (uint32_t)clamp(TSEL->p[P_SLEN], 1, NSTEP)) : 1u;
            fmt_int(sn, (int32_t)ui.cursor + 1);
            str_cpy(sl, "/", 8);
            fmt_int(sl + 1, TSEL->p[P_SLEN]);
            if (nl > 1u) fmt_int(tv, (int32_t)nl);            /* (0.8.4) a NOTE's length: 3 ST (NOTE: one step) */
            else str_cpy(tv, TIME_N[st->time % 3u], sizeof tv);
            draw_column(0, "STEP", sn, sl, VAL(0u), -1, ICON_AUTO);
            draw_column(1, "NOTE", val, u, step_on(st) ? VAL(1u) : T_DIM, -1, ICON_AUTO);
            draw_column(2, "TIME", tv, nl > 1u ? "ST" : "", VAL(2u), -1, ICON_AUTO);
            draw_column(3, "FLAG", FLAG_N[(st->flags & SF_ACCENT ? 1u : 0u) | (st->flags & SF_SLIDE ? 2u : 0u)], "",
                        VAL(3u), -1, ICON_AUTO);
        }
        return;
    }
    for (c = 0; c < 4u; c++) {
        int16_t *vp;
        const param_desc_t *d = page_desc(cur_page(), c, &vp);
        if (!d || !d->label || d->label[0] == '-') {
            draw_column(c, "", "", "", T_THEME, -1, ICON_AUTO);
            continue;
        }
        if (cur_page()->id[c] == G_MIDI && cur_page()->scope == SC_GLOBAL) {
            str_cpy(val, !usb.up ? "OFF" : usb.config ? "MIDI" : usb.setups ? "ENUM" : usb.sof_seen ? "BUS" : "WAIT", 12);
            unit = "USB";
            draw_column(c, "USB", val, unit, T_THEME, -1, ICON_AUTO);
            continue;
        }
        if ((act_cols() >> c) & 1u) {
            draw_act_column(c, d->label, T_THEME, ICON_AUTO);
            continue;
        }
        if (cur_page()->scope == SC_ENGINE && (trk_eng(TSEL) == ENGI_DRUMLAB || trk_eng(TSEL) == ENGI_DRUMAC || trk_eng(TSEL) == ENGI_DRUMIND) &&
            cur_page()->id[c] >= P_E0 && cur_page()->id[c] < P_E0 + 8u) {
            uint32_t field = cur_page()->id[c] - P_E0;
            drumlab_global_ensure(song.sel);
            uint32_t acoustic = trk_eng(TSEL) == ENGI_DRUMAC || trk_eng(TSEL) == ENGI_DRUMIND;
            int32_t value = drumlab_global[song.sel][field];
            fmt_int(val, value);
            draw_column(c, acoustic ? ac_global_name(field) : d->label,
                        val, "%", VAL(c),
                        acoustic ? value * 5 : value * 10, ICON_LEVEL);
            continue;
        }
        if (cur_page()->id[c] == G_INFO && cur_page()->scope == SC_GLOBAL) {
            fmt_int(val, (int32_t)(song.cpu_q8 * 100u / 256u));
            unit = "%";
        } else {
            param_format(d, *vp, val, &unit);
            if (sys_load && cur_page()->scope == SC_GLOBAL &&   /* (0.6.29) LOAD LITE / ECO swaps it while it sounds */
                ((cur_page()->id[c] == G_RTYPE && REV_LITE[sys_load % 3u][*vp <= 4 ? *vp : 0] != *vp) ||
                 ((cur_page()->id[c] == G_DPIT || cur_page()->id[c] == G_DSPRY) && *vp)))
                unit = N_LOAD[LOAD_ECO - sys_load % 3u];
            if (sys_load == LOAD_ECO && cur_page()->scope == SC_TRACK && cur_page()->id[c] == P_CHOR && *vp)
                unit = "ECO";                           /* (0.6.30) no chorus: the send goes nowhere */
        }
        card_mot_of(vp);                                /* (a global: never) */
        char lab_level_label[12];
        const char *label = d->label;
        uint32_t id = cur_page()->id[c];
        if (cur_page()->scope == SC_TRACK && (trk_eng(TSEL) == ENGI_DRUMLAB || trk_eng(TSEL) == ENGI_DRUMAC || trk_eng(TSEL) == ENGI_DRUMIND) &&
            ((id >= P_LN0 && id <= P_LN7) || (id >= P_LN8 && id <= P_LN11))) {
            uint32_t lane = id <= P_LN7 ? id - P_LN0 : id - P_LN8 + 8u;
            if (trk_eng(TSEL) == ENGI_DRUMIND) {
                label = ind_level_name(lane);
            } else if (trk_eng(TSEL) == ENGI_DRUMAC) {
                label = ac_level_name(lane);
            } else {
                dlab_patch_t *patch = drumlab_patch_of(TSEL, 36u + lane);
                drumlab_pad_label(lane, patch ? patch->kind : DLAB_KICK, lab_level_label);
                label = lab_level_label;
            }
        }
        draw_column(c, label, val, unit, vp == &lphase_ui && TSEL->p[P_LPHASE] < 0 ? T_DIM : VAL(c), d->fmt == F_ENUM && d->max < 2 ? -1 : RATIO(d, enum_rank(d, *vp)),
                    param_icon(d, *vp));
    }
}


/* MASHINA power-on identity. Keep the actual release version on the
 * splash (v0.9, v11.2, etc.), even when an emulator build attaches a
 * development suffix such as "-atmos" to FELUCCA_VERSION. */
#define SPL_HOLD 1700u
/* MASHINA's abstract mechanism mark: eight orange gear teeth and
 * asymmetric machined segments around a hollow bearing. No crossed spokes.
 * Entirely rendered in the existing orange / grayscale UI palette. The
 * 76px glyph is self-contained, static and requires no external assets. */
static void splash_cog(void)
{
    int32_t x, y;
    cv_begin(76, 76, T_BG);
    for (y = -37; y <= 37; y++)
        for (x = -37; x <= 37; x++) {
            int32_t ax = x < 0 ? -x : x, ay = y < 0 ? -y : y;
            int32_t r2 = x * x + y * y;
            int32_t delta = ax > ay ? ax - ay : ay - ax;
            int32_t tooth = ax <= 7 || ay <= 7 || delta <= 6;
            uint16_t col = T_BG;

            /* Strong orange rim and eight broad teeth: the recognisable cog. */
            if (r2 >= 25 * 25 && r2 <= 30 * 30)
                col = T_VALUE;
            if (tooth && r2 >= 28 * 28 && r2 <= 36 * 36)
                col = T_VALUE;

            /* Deep recess, with isolated curved machinery plates. Deliberate
             * breaks between plates remove any plus/cross silhouette. */
            if (r2 >= 16 * 16 && r2 <= 23 * 23) {
                if (x < -4 && y < -3)
                    col = T_TEXT;               /* brushed-metal upper arc */
                else if (x < -4 && y > 5)
                    col = T_MID;                /* softer lower arc */
                else if (x > 6 && y < -4)
                    col = T_MID;                /* upper-right instrument dial */
                else if (x > 4 && y > 5)
                    col = T_TEXT;               /* asymmetrical lower plate */
            }
            /* Second smaller broken ring, offset from the outer segments. */
            if (r2 >= 13 * 13 && r2 <= 15 * 15 &&
                ((x < -5 && y > -2) || (x > 5 && y < 0)))
                col = T_MID;

            /* Three gray rivets following the upper-right circular plate. */
            if ((x - 8) * (x - 8) + (y + 20) * (y + 20) <= 4 ||
                (x - 16) * (x - 16) + (y + 15) * (y + 15) <= 4 ||
                (x - 21) * (x - 21) + (y + 7) * (y + 7) <= 4)
                col = T_TEXT;
            /* Three diagonal vent cuts make the lower-right segment feel
             * mechanical rather than emblematic or heraldic. */
            if (x >= 8 && x <= 22 && y >= 9 && y <= 24 &&
                (x + y == 29 || x + y == 33 || x + y == 37))
                col = T_BG;

            /* Central orange bearing is a ring with a hollow black core. */
            if (r2 <= 11 * 11)
                col = T_BG;
            if (r2 >= 7 * 7 && r2 <= 11 * 11)
                col = T_VALUE;
            if (col != T_BG)
                cv_pset(x + 38, y + 38, col);
        }
    cv_blit(82, 64);
}
static void draw_splash(void)
{
    const char *src = FELUCCA_VERSION;
    char version[24];
    uint32_t i = 0;
    while (src[i] && src[i] != '-' && i + 1u < sizeof version) {
        version[i] = src[i];
        i++;
    }
    version[i] = 0;
    lcd_fill(0, 0, 240, 240, T_BG);
    draw_text_box(0, 24, 240, &AF_L, "MASHINA", T_VALUE, 1);
    splash_cog();
#if MASHINA_GENERATIVE_PLATFORM
    draw_text_box(0, 146, 240, &AF_M, "GENERATIVE", T_TEXT, 1);
#else
    draw_text_box(0, 146, 240, &AF_M, "FM1 PERFORMANCE FW", T_TEXT, 1);
#endif
    draw_text_box(0, 178, 240, &AF_X, "based on Jiant by Juan Jiant", T_MID, 1);
    draw_text_box(0, 193, 240, &AF_X, "Misha Mashina", T_MID, 1);
    draw_text_box(0, 220, 240, &AF_X, version, T_DIM, 1);
    lcd_sync();
}

/* UPDATE MODE countdown (main.c: OCT- + OCT+ held): over everything, the menu and the dialogs too */
static void draw_uboot(void)
{
    static uint8_t shown;
    char d[4] = {(char)('0' + ui.uboot % 10u), 0, 0, 0};
    if (!ui.force && shown == ui.uboot)
        return;
    shown = ui.uboot;
    lcd_fill(0, H_HEAD, 240, 240 - H_HEAD, T_BG);
    ui.head_sig = ~0u;
    draw_text_box(0, 76, 240, &AF_M, "UPDATE MODE IN", T_TEXT, 1);
    draw_text_box(0, 102, 240, &AF_L, d, T_THEME, 1);
    {   /* the two keycaps held, and what letting go does */
        int32_t w = kc_w(KC_OCTDN) + 3 + kh_ink(KC_OCTUP, "LET GO TO CANCEL"), x = HALF_UP(240 - w);
        cv_begin(240, KC_H + 2, T_BG);
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H | AL_N(3), "update-mode keys centred");
        x = cv_keycap(x, 1, KC_OCTDN, T_KEY, T_INK, T_BG) + 3;
        cv_key_hint(x, 1, KC_OCTUP, "LET GO TO CANCEL", 1, T_BG);
        cv_blit(0, 149);
        lcd_sync();
    }
    ui.force = 0;
}

/* the count-in (seq.c, MENU > COUNT-IN; 1.1, Discussion #131): over the page until the sequencer starts. Its bar's four
 * beats counted down, 4 3 2 1, in four cells (the beat now filled THEME, those gone dim), with 2 BARS which bar it is;
 * PLAY stops it. Drawn again on each beat (seq.c's state; the header stays live) */
#define CI_Y 88                                       /* the cells: 4 x 48 px, 8 px apart, 72 tall */
#define CI_H 72
static void draw_countin(void)
{
    static uint32_t shown;
    uint32_t total = cin_total, e = total - cin_left, j, sig = total * 64u + e + 1u;
    char sub[16];
    int full = ui.force || shown / 64u != total;       /* (0.9.0) a beat: its cells and the bar only (was the whole screen) */
    if (!ui.force && shown == sig)
        return;
    shown = sig;
    if (full) {                                       /* (round what it draws, not under it too) */
        const int16_t R[5][4] = {{0, 44, 240, AF_M.h}, {0, 66, 240, AF_S.h}, {12, CI_Y, 216, CI_H},
                                 {0, CI_Y + CI_H + 14, 240, AF_S.h}, {0, 206, 240, KC_H + 2}};
        fill_around(R, 5);
        ui.head_sig = ~0u;
        draw_text_box(0, 44, 240, &AF_M, "COUNT-IN", T_TEXT, 1);
    }
    if (total > 4u) {
        str_cpy(sub, "BAR 1 OF 2", sizeof sub);
        sub[4] = (char)('1' + e / 4u % 9u);
        sub[9] = (char)('0' + total / 4u % 10u);
    } else
        str_cpy(sub, "1 BAR", sizeof sub);
    draw_text_box(0, 66, 240, &AF_S, sub, T_MID, 1);
    cv_begin(216, CI_H, T_BG);
    for (j = 0; j < 4u; j++) {
        int32_t x = (int32_t)j * 56;
        char d[2] = {(char)('4' - j), 0};
        int now = j == e % 4u, gone = j < e % 4u;
        uint16_t fill = now ? T_THEME : T_SURF;
        cv_rrect(x, 0, 48, CI_H, 8, fill, T_BG);
        GFX_HOOK_ALIGN(x, 0, x + 48, CI_H, AL_HV, "count-in beat centred in its cell");
        cv_text_in(x, CAP_IN(L, CI_H), 48, &AF_L, d, now ? T_INK : gone ? T_DIM : T_TEXT, fill);
    }
    cv_blit(12, CI_Y);
    if (!full) {
        ui.force = 0;
        return;
    }
    draw_text_box(0, CI_Y + CI_H + 14, 240, &AF_S, "RECORDING STARTS AFTER 1", T_MID, 1);
    {   /* PLAY stops it */
        int32_t x = HALF_UP(240 - kh_ink(KC_PLAY, "STOP"));
        cv_begin(240, KC_H + 2, T_BG);
        GFX_HOOK_ALIGN(0, 0, 240, 0, AL_H | AL_N(2), "count-in key centred");
        cv_key_hint(x, 1, KC_PLAY, "STOP", 1, T_BG);
        cv_blit(0, 206);
        lcd_sync();
    }
    ui.force = 0;
}

/* the OCT- / OCT+ dialog: what it does (ui.confirm, ui.confirm_trk) on two lines, on a surface */
#define DLG_X 16
#define DLG_Y 62
#define DLG_W 208
#define DLG_H 116
static void confirm_text(char *a, char *b)
{
    uint32_t k = ui.confirm_trk;
    b[0] = 0;
    switch (ui.confirm) {
    case CF_CLEAR_TRK:
        str_cpy(a, "CLEAR TRACK 1?", 24);
        a[12] = (char)('1' + k % NTRK);
        break;
    case CF_OVR_PROJ:
        str_cpy(a, "OVERWRITE PROJECT A?", 24);
        a[18] = (char)('A' + (k & 3u));
        if (!project_name(k & 3u, b) || !b[0])          /* the project's name, else what SONG plays from it */
            str_cpy(b, "SONG PATTERN CHANGES", 24);
        break;
    case CF_DEL_ROW:
        str_cpy(a, "DELETE SONG ROW?", 24);
        break;
    case CF_CLEAR_SLOT:
        str_cpy(a, "CLEAR PROJECT SLOT A?", 24);
        a[19] = (char)('A' + (k & 3u));
        str_cpy(b, "SAVED SOUND WILL BE LOST", 32);
        break;
    case CF_CLEAR_SONG:
        str_cpy(a, "CLEAR SONG ORDER?", 24);
        break;
    case CF_INIT_SOUND:
        str_cpy(a, drum_track(TSEL) ? "INIT SOUND + KIT?" : "INITIALIZE SOUND?", 24);
        break;
    case CF_CLEAR_ALL:
        str_cpy(a, "CLEAR ALL SEQUENCES?", 24);
        break;
    case CF_CPU_TEST:                                /* (0.6.83) SAVE > TOOLS 6 */
        str_cpy(a, "BUILD CPU TEST SONG?", 24);
        str_cpy(b, "UNDO AFTER: GLO + G4", 24);
        break;
    case CF_LIVE_COMMIT:                             /* (0.9.11) GLO > LIVE (k: the tracks; their numbers lit there) */
        str_cpy(a, "WRITE LIVE CHANGES?", 24);
        str_cpy(b, "UNDO AFTER: GLO + G4", 24);
        break;
    case CF_MUT_BACK:                                /* (0.9.3) MUTATE turned OFF on track k (project.c mut_ask_poll) */
        str_cpy(a, "BACK TO BEFORE MUTATE?", 24);
        str_cpy(b, "T1: SOUND AND PATTERN", 24);
        b[1] = (char)('1' + k % NTRK);
        break;
    case CF_INIT_SYS:                                /* (0.6.40) SAVE > TOOLS 5 */
        str_cpy(a, "NEW PROJECT?", 24);
        str_cpy(b, "UNDO AFTER: GLO + G4", 24);
        break;
    case CF_DICE_SOUND:                              /* (0.6.65) EDIT + SELECT: heard already */
    case CF_DICE_SEQ:                                /* (0.6.67) SEQ / LFO / FX + SELECT */
    case CF_DICE_LFO:
    case CF_DICE_FX:
        str_cpy(a, ui.confirm == CF_DICE_SEQ ? "KEEP DICED SEQ?" : ui.confirm == CF_DICE_LFO ? "KEEP DICED LFO?" :
                   ui.confirm == CF_DICE_FX ? "KEEP DICED FX?" : drum_track(TSEL) ? "KEEP DICED KIT?" : "KEEP DICED SOUND?", 24);
        str_cpy(b, "SELECT: DICE AGAIN", 24);
        break;
    case CF_DICE_ALL:                                /* (0.6.21) HOME + SELECT */
        str_cpy(a, "DICE EVERYTHING?", 24);
        str_cpy(b, "UNDO AFTER: GLO + G4", 24);
        break;
    case CF_RECALL_SOUND:
        str_cpy(a, drum_track(TSEL) ? "RECALL SOUND + KIT?" : "RECALL SAVED SOUND?", 24);
        break;
    case CF_CLEAR_MOTION:
        str_cpy(a, "CLEAR T1 AUTOMATION?", 24); a[7] = (char)('1' + k % NTRK);
        break;
    case CF_CLEAR_PFX:
        str_cpy(a, "CLEAR THE PUNCH LANE?", 24);
        break;
    case CF_OVR_USER:
        str_cpy(a, "OVERWRITE ", 24);
        up_slot_label(a + str_len(a), k);
        str_cpy(a + str_len(a), "?", 2);
        up_name(k, b);                               /* the sound stored there */
        break;
    case CF_ERASE_USER:
        str_cpy(a, "ERASE ", 24);
        up_slot_label(a + str_len(a), k);
        str_cpy(a + str_len(a), "?", 2);
        up_name(k, b);
        break;
    case CF_LOAD_PAT: {
        char tag[4];
        str_cpy(a, "REPLACE T1 SEQUENCE?", 24);
        a[9] = (char)('1' + k % NTRK);
        pat_label(pat_pick(), tag, b);               /* with the pattern picked */
        break;
    }
    default:
        str_cpy(a, "CLEAR T1 SEQUENCE?", 24);     /* the header (T1..T4) is hidden */
        a[7] = (char)('1' + k % NTRK);
        break;
    }
}
static void gen_cards(void);                            /* (0.8.5) gen.c: GEN in HOME's lens, its cards */
/* (0.8.5) the dialogs as the approved mock-up (NOTICE . DICE . NAME): their tabs under the header, the breadcrumb at the
 * foot. NOTICE (the OCT- / OCT+ questions): a RAISE card under a THEME rule, "?" in the accent, the question, the detail,
 * two buttons (OCT- NO, OCT+ YES in the accent, underlined). DICE (KEEP DICED ...?): the part's cards, BEFORE and NOW
 * side by side (dice_panel, ui_input.c), the question in a strip with its two buttons. No icons */
static void dice_panel(void);                            /* (ui_input.c: what the dice had, what it has) */
/* (0.9.0) BG under the header everywhere but in the n rectangles {x, y, w, h} the screen is about to draw (a dialog's, NAME's
 * strips): a band at a time between their edges, the gaps across it (was all of it filled, then drawn over: ~1.7 screens) */
static void fill_around(const int16_t (*r)[4], uint32_t n)
{
    int32_t ys[2 + 2 * 8], ny = 0, i, j, k;
    ys[ny++] = H_HEAD;
    ys[ny++] = 240;
    for (i = 0; i < (int32_t)n && i < 8; i++) {
        ys[ny++] = r[i][1];
        ys[ny++] = r[i][1] + r[i][3];
    }
    for (i = 1; i < ny; i++)                            /* (sorted: a few) */
        for (j = i; j > 0 && ys[j - 1] > ys[j]; j--)
            k = ys[j], ys[j] = ys[j - 1], ys[j - 1] = k;
    for (i = 0; i + 1 < ny; i++) {
        int32_t y0 = ys[i] < H_HEAD ? H_HEAD : ys[i], y1 = ys[i + 1] > 240 ? 240 : ys[i + 1], x = 0;
        if (y1 <= y0)
            continue;
        for (;;) {                                      /* from x: the next rectangle covering the band, the gap before it */
            int32_t nx = 240, ne = 240;
            for (j = 0; j < (int32_t)n; j++)
                if (r[j][1] <= y0 && r[j][1] + r[j][3] >= y1 && r[j][0] + r[j][2] > x && r[j][0] < nx)
                    nx = r[j][0] < x ? x : r[j][0], ne = r[j][0] + r[j][2];
            if (nx > x)
                lcd_fill((uint32_t)x, (uint32_t)y0, (uint32_t)(nx - x), (uint32_t)(y1 - y0), T_BG);
            if (nx >= 240)
                break;
            x = ne;
        }
    }
}
#define DLG_TAB_H LT_H                                  /* the dialogs' tabs (tabs_paint) */
static void dlg_tabs(uint32_t lv)
{
    static const char *const DN[3] = {"NOTICE", "DICE", "NAME"};
    tabs_paint(3, lv, DN, 0, 0, 0);                     /* (0.8.9: in the skin's tabs) */
}
static void dlg_crumb(const char *a, const char *b)     /* "SAVE . NOTICE . CONFIRM": the section, the dialog's kind THEME,
                                                         * what it asks TEXT (0.9.2: was "LENTE") */
{
    int32_t x;
    cv_begin(240, LZ_FOOT_H, T_BG);
    x = cv_text(6, CRUMB_Y, &AF_X, SEC_NAME[nav_sec()], T_DIM);
    x = cv_text(x, CRUMB_Y, &AF_X, " \xB7 ", T_DIM);
    x = cv_text(x, CRUMB_Y, &AF_X, a, T_THEME);
    x = cv_text(x, CRUMB_Y, &AF_X, " \xB7 ", T_DIM);
    cv_text(x, CRUMB_Y, &AF_X, b, T_TEXT);
    cv_blit(0, LZ_FOOT_Y);
}
/* (0.8.9) a dialog's card: COLORS rounded, its top THEME; BOTTOM / HUD none (a THEME line over it) */
static uint16_t dlg_card(int32_t x, int32_t y, int32_t w, int32_t h, uint16_t under)
{
    /* White one-pixel outline, black interior, 5px outer radius. */
    cv_rrect(x, y, w, h, 5, RGB(255,255,255), under);
    cv_rrect(x+1, y+1, w-2, h-2, 4, RGB(0,0,0), RGB(255,255,255));
    return RGB(0,0,0);
}
static void dlg_button(int32_t x, int32_t y, int32_t w, const char *k, const char *a, int yes, uint16_t under)
{
    uint16_t bg = ux.skin ? under : T_SURF;
    if (!ux.skin)
        cv_rrect(x, y, w, 34, 4, T_SURF, under);
    cv_text_on(x + 6, y + 5 - AF_X_CAP_Y, &AF_X, k, T_DIM, bg);
    cv_text_on(x + 6, y + 16 - AF_M_CAP_Y, &AF_M, a, yes ? T_ACCENT : T_TEXT, bg);
    cv_rect(x + 6, y + 30, w - 12, yes ? 2 : 1, yes ? T_ACCENT : T_LINE);
}
static void draw_confirm(void)
{
    char a[24], b[32];
    const aafont_t *tf = &AF_M;
    int dk = ui.confirm >= CF_DICE_SOUND && ui.confirm <= CF_DICE_FX;
    confirm_text(a, b);
    if (dk)
        lcd_fill(0, H_HEAD, 240, 240 - H_HEAD, T_BG);   /* (DICE: BEFORE / NOW fill the screen, its box) */
    /* (0.9.5) NOTICE: its tabs, its card and the breadcrumb alone, the page live round them (ui_draw_page, dlg_holes; 0.9.0
     * .. 0.9.4: BG round them, the page gone) */
    ui.head_sig = ~0u;
    dlg_tabs(dk ? 1u : 0u);
    if (dk) {                                         /* DICE: the part, BEFORE / NOW, the question in a strip */
        static const char *const PART[4] = {"SOUND", "SEQ", "LFO", "FX"};
        uint32_t pk = (uint32_t)(ui.confirm - CF_DICE_SOUND) & 3u;
        dice_panel();
        uint16_t cb, kb;
        cv_begin(240, 30, T_BG);
        cb = dlg_card(4, 0, 232, 30, T_BG);
        kb = ux.skin ? cb : T_SURF;
        cv_text_on(10, 7 - AF_S_CAP_Y, &AF_S, a, T_TEXT, cb);
        cv_text_on(10, 20 - AF_X_CAP_Y, &AF_X, b, T_DIM, cb);
        if (!ux.skin) {
            cv_rrect(148, 4, 40, 23, 3, T_SURF, cb);
            cv_rrect(192, 4, 40, 23, 3, T_SURF, cb);
        }
        cv_text_in(148, 7 - AF_X_CAP_Y, 40, &AF_X, "OCT-", T_DIM, kb);
        cv_text_in(148, 17 - AF_X_CAP_Y, 40, &AF_X, "CANCEL", T_MID, kb);
        cv_text_in(192, 7 - AF_X_CAP_Y, 40, &AF_X, "OCT+", T_DIM, kb);
        cv_text_in(192, 17 - AF_X_CAP_Y, 40, &AF_X, "OK", T_ACCENT, kb);
        cv_blit(0, 194);
        dlg_crumb("DICE", drum_track(TSEL) && pk == 0u ? "KIT" : PART[pk]);
        return;
    }
    cv_begin(212, 140, T_BG);                         /* NOTICE: the card */
    {
    uint16_t cb = dlg_card(0, 0, 212, 140, T_BG);
    cv_text_on(12, 12 - AF_M_CAP_Y, &AF_M, "?", T_ACCENT, cb);
    if (text_w(tf, a) > 196)
        tf = &AF_S;
    GFX_HOOK_ALIGN(0, 0, 212, 0, AL_H, "dialog question centred");
    cv_text_in(0, 36, 212, tf, a, T_TEXT, cb);
    if (b[0]) {
        char f[32];
        text_fit(f, sizeof f, b, &AF_S, 196);          /* a name: free text */
        GFX_HOOK_ALIGN(0, 0, 212, 0, AL_H, "dialog detail centred");
        cv_text_flags(ink_in(&AF_S, f, 212), 60, &AF_S, f, T_MID, cb, 8u | (f[str_len(f) - 1u] == ELLIPSIS));
    }
    dlg_button(12, 92, 90, "OCT -", ui.confirm == CF_DICE_ALL ? "CANCEL" : ui.confirm == CF_MUT_BACK ? "KEEP" : "NO", 0, cb);
    dlg_button(110, 92, 90, "OCT +", ui.confirm == CF_MUT_BACK ? "BACK" : "YES", 1, cb);
    }
    cv_blit(14, 66);
    dlg_crumb("NOTICE", "CONFIRM");
}

/* Live forces STYLE FLAT and SKIN AIR. Apply gfx.c's copies and redraw changed tokens. */
static void style_apply(void)
{
    ui_style = ST_FLAT;                                /* Live: saved or runtime STYLE cannot select LINE. */
    ui_skin = SKIN_AIR;
    if (ux.style != ui_style || ux.skin != ui_skin) {
        ux.style = ui_style;
        ux.skin = ui_skin;
        palette_set(settings.palette);
        ui.force = 1;
    }
}

/* (0.8.5) the end of a lens screen drawn outside the page path (GEN): the second message, the timers, the footer and the
 * tabs */
static void lz_frame_end(void)
{
    if (ui.msg_t && !--ui.msg_t && ui.msg2[0]) {
        str_cpy(ui.msg, ui.msg2, sizeof ui.msg);
        ui.msg2[0] = 0;
        ui.msg_t = 60;
    }
    if (ui.bpm_t)
        ui.bpm_t--;
    if (ui.hot_t)
        ui.hot_t--;
    /* GEN/HOME now uses the shared 2x2 layout: never briefly paint
     * the legacy page flash or navigation tabs over its footer. */
    if (pf_on && !engine_edit_grid() && !glo_mix_table_ui() && !save_atmos_ui())
        page_flash_draw();
    if (!pf_on || engine_edit_grid() || glo_mix_table_ui() || save_atmos_ui())
        draw_foot();
    if (!engine_edit_grid() && !glo_mix_table_ui())
        draw_tabs();
    ui.force = 0;
}
static void ui_draw_page(uint32_t counting);
#if defined(MASHINA_GENERATIVE_LEAN_AUDIT) && MASHINA_GENERATIVE_LEAN_AUDIT && defined(MASHINA_GENERATIVE_RUNTIME) && MASHINA_GENERATIVE_RUNTIME
#include "generative_view_draw.h"
#endif
static void ui_draw(void)
{
#if defined(MASHINA_GENERATIVE_LEAN_AUDIT) && MASHINA_GENERATIVE_LEAN_AUDIT
#if defined(MASHINA_GENERATIVE_RUNTIME) && MASHINA_GENERATIVE_RUNTIME
    static uint8_t old_page=255,old_sub,old_track,old_batt=255,old_load=255,old_run=255,old_dirty=255;
    static gui_field old[4];
    static int old_error=999,old_db=999;
    static unsigned old_cursor=65535u;
#if GR_NATIVE_SONG
    if(gui_clean){
        if(!gui_clean_shown){
            lcd_fill(0,0,240,240,T_BG);
            draw_text_line(0,24,240,&AF_M,"ERASE OLD STORAGE?",T_THEME,T_BG,1);
            draw_text_line(0,62,240,&AF_M,"73 SECTORS / 292 KiB",T_TEXT,T_BG,1);
            draw_text_line(0,89,240,&AF_S,"OLD DATA WILL BE LOST",T_TEXT,T_BG,1);
            draw_text_line(0,109,240,&AF_S,"BACK UP BEFORE CONTINUING",T_TEXT,T_BG,1);
            draw_text_line(0,145,240,&AF_S,"RELEASE ALL BUTTONS",T_THEME,T_BG,1);
            draw_text_line(0,165,240,&AF_M,"REC + SAVE 3 SEC",T_THEME,T_BG,1);
            draw_text_line(0,212,240,&AF_S,"OTHER KEY / KNOB CANCELS",T_MID,T_BG,1);
            lcd_sync();gui_clean_shown=1;old_page=255;
        }
        return;
    }
#endif
    unsigned t=gui_track(),pg=gui_sub[gui_page],dirty=gui_dirty();
    int change=gui_refresh||old_page!=gui_page||old_sub!=pg||old_track!=t;gui_refresh=0;
    int db=0;
#if FELUCCA_FLASH
    db=grdb_status;
#endif
    if(change){
        lcd_fill(0,0,240,240,T_BG);
        old_page=gui_page;old_sub=(uint8_t)pg;old_track=(uint8_t)t;
        char title[32];const char *name=gui_page==GUI_NOTE?gui_note_titles[pg]:gui_page_name[gui_page];unsigned n=0;
        while(name[n]&&n<22){title[n]=name[n];n++;}
        unsigned sub=pg+1u,total=gui_pages[gui_page];
        title[n++]=' ';if(sub>=10)title[n++]=(char)('0'+sub/10);title[n++]=(char)('0'+sub%10);
        title[n++]='/';if(total>=10)title[n++]=(char)('0'+total/10);title[n++]=(char)('0'+total%10);title[n]=0;
        draw_text_line(4,27,192,&AF_M,title,T_TEXT,T_BG,0);
        char track[3]={'T',(char)('1'+t),0};
        draw_text_line(198,27,38,&AF_M,track,T_TEXT,T_BG,1);
    }
    int controls_change=change||old_run!=gr_running;
    unsigned bat=batt_shown(),load=head_load();
    if(change||old_batt!=bat||old_load!=load||old_run!=gr_running||old_dirty!=dirty){
        cv_begin(240,22,T_BG);
        cv_text(4,3,&AF_S,"MASHINA GENERATIVE",T_TEXT);
        cv_text(147,3,&AF_S,gr_running?"PLAY":dirty?"EDIT":"READY",T_TEXT);
        draw_load(200);draw_battery(222);cv_blit(0,0);lcd_sync();
        old_batt=(uint8_t)bat;old_load=(uint8_t)load;old_run=gr_running;old_dirty=(uint8_t)dirty;
    }
    if(gui_page==GUI_NOTE&&pg!=3){gui_draw_visual(t,pg,controls_change);old_error=999;old_cursor=65535u;return;}
#if GR_NATIVE_SONG
    if(gui_page==GUI_DB&&grdb_type==GB_PATTERN){gui_draw_pattern_list(controls_change);old_error=999;old_cursor=65535u;return;}
#endif
    for(unsigned k=0;k<4;k++){
        gui_field v=gui_get(k);
        if(!controls_change&&v.label==old[k].label&&v.name==old[k].name&&v.value==old[k].value&&v.min==old[k].min&&v.max==old[k].max)continue;
        old[k]=v;
        char b[20];const char *value=v.name;
        if(!value){
            if(v.hex){static const char hx[]="0123456789ABCDEF";for(unsigned i=0;i<8;i++)b[i]=hx[(v.value>>(28-4*i))&15u];b[8]=0;}
            else if(gui_page==GUI_MIX&&pg==1&&k==0)fmt_int(b,(int32_t)v.value-36);
            else if(gui_page==GUI_MIX&&pg>=3)fmt_int(b,(int32_t)v.value-128);
            else if(gui_page==GUI_MIX&&!pg&&k==2)fmt_int(b,(int32_t)v.value-64);
            else if(gui_page==GUI_SONG&&!pg&&k==3)fmt_int(b,(int32_t)v.value-36);
#if GR_NATIVE_SONG
            else if(gui_page==GUI_SOUND){
                unsigned e=gui_sound_engine(t);
                if((e==GJ_DRUM&&pg>=1&&pg<=3)||(!pg&&k<2))fmt_int(b,(int32_t)v.value);
                else fmt_int(b,(int32_t)v.value-128);
            }
#endif
            else fmt_int(b,(int32_t)v.value);
            value=b;
        }
        cv_begin(56,135,T_BG);
        cv_rect(0,0,56,135,T_SURF);
        cv_text(ink_in(&AF_S,v.label,56),6,&AF_S,v.label,T_TEXT);
        const aafont_t *vf=text_w(&AF_M,value)>52?&AF_S:&AF_M;
        cv_text(ink_in(vf,value,56),25,vf,value,T_TEXT);
        if(v.max>v.min){
            unsigned fill=v.hex?(v.value>>24)*67u/255u:(v.value-v.min)*67u/(v.max-v.min);
            cv_rect(10,48,36,67,T_RAISE);if(fill)cv_rect(10,115-fill,36,fill,T_THEME);
        }
        char key[9]={'K',(char)('1'+k),' ',0};
        int editable=gui_knob_editable(k,v);
        const char *suffix=editable?(gr_running?"HOLD":"EDIT"):"--";
        unsigned z=0;do{key[3+z]=suffix[z];}while(suffix[z++]);
        if(text_w(&AF_S,key)>54)key[2]=0;
        cv_text(ink_in(&AF_S,key,56),120,&AF_S,key,T_MID);
        cv_blit(2+60*k,51);lcd_sync();
    }
    unsigned cursor=gui_page==GUI_NOTE?gui_note_clamp(t):0;
#if GR_NATIVE_SONG
    if(gui_page==GUI_SONG)cursor=gui_row_clamp()+(grdb_song_dirty?2048u:0);
#endif
    if(controls_change||old_error!=gr_error||old_db!=db||old_dirty!=dirty||old_cursor!=cursor){
        old_cursor=cursor;
        char footer[32]="";
        const char *msg=gr_midi_fault&&gr_error?"MIDI QUEUE / LINK ERROR":gr_error==GG_FULL?"PATTERN FULL":gr_error?"CHECK RULES / LOCKS / MIDI":gui_page==GUI_DB?
            db==-30?"NONBLANK / REC: CLEAN INIT":db?"HOME: SCAN / GLO+HOME: INIT":"SELECT ID / SAVE LOAD":
            gui_page==GUI_ACTION?"REC: EXECUTE / PLAY: AUDITION":gui_page==GUI_SOUND?"EDIT SOUND / PRESET SELECT":"REC: GENERATE / PLAY: LOOP";
        if(gui_page==GUI_NOTE){
            char n[12];fmt_int(n,(int32_t)gui_note_clamp(t)+1);
            memcpy(footer,"NOTE ",5);unsigned j=5;for(unsigned i=0;n[i]&&j<18;i++)footer[j++]=n[i];footer[j]=0;
            if(!gr_error)msg="REC: INSERT / OCT-: DELETE";
        }
#if GR_NATIVE_SONG
        if(gui_page==GUI_SONG){
            char n[12];fmt_int(n,(int32_t)gui_row_clamp()+1);
            memcpy(footer,"ROW ",4);unsigned j=4;for(unsigned i=0;n[i]&&j<18;i++)footer[j++]=n[i];
            const char *tail=grdb_song_dirty?" *":"";
            while(*tail&&j<31)footer[j++]=*tail++;footer[j]=0;
            if(!gr_error)msg=db?"SONG ERROR / CHECK STORAGE":pg?"SAVE: NEW / PLAY":"REC: INSERT / OCT-: DELETE";
        }
#endif
        /* Three compact rows below the cards. Split each row into fixed
         * columns so navigation hints don't collide with note/row status. */
        draw_text_line(3,188,111,&AF_S,gr_running?"SELECT: LOCK":gui_select_hint(),T_MID,T_BG,0);
        draw_text_line(115,188,122,&AF_S,gui_algo_hint(),T_MID,T_BG,2);
        const char *preset=gui_presets_hint();
        if(gr_running&&(gui_page==GUI_SOUND||gui_page==GUI_NOTE))preset="PRESETS: LOCK";
        draw_text_line(3,205,145,&AF_S,preset,T_MID,T_BG,0);
        draw_text_line(149,205,88,&AF_S,footer,T_TEXT,T_BG,2);
        if(gr_running&&!gr_error)msg="PLAY: STOP / EDIT LOCKED";
        /* Ordinary instructions are secondary; extra actions and warnings
         * receive the accent, without colouring normal parameter values. */
        int extra=gr_error||gui_page==GUI_NOTE||gui_page==GUI_ACTION||gui_page==GUI_SONG||
            (gui_page==GUI_DB&&db);
        draw_text_line(0,223,240,&AF_S,msg,extra?T_THEME:T_MID,T_BG,1);
        old_error=gr_error;old_db=db;
    }
#else
    static uint8_t shown;if(!shown){shown=1;lcd_fill(0,0,240,240,T_BG);draw_text_line(0,80,240,&AF_M,"GENERATIVE AUDIT",T_THEME,T_BG,1);}
#endif
#else
    static uint8_t counting, panic_drawn;
    style_apply();
    ui.frame++;
    if (counting != (uint8_t)seq_counting()) {          /* a count-in began or ended: the page drawn again after it */
        counting = (uint8_t)seq_counting();
        ui.force = 1;
    }
    if (!scr_frame())                                   /* MENU > SCREEN OFF: dark (or waking), nothing drawn */
        return;
    if (panic_mode_screen) {
        /* Draw once, then leave the exact pixels in place until GLO is released. */
        if (!panic_drawn) {
            lcd_fill(0, 0, 240, 240, 0x0000);
            draw_text_line(0, 110, 240, &AF_L, "PANIC MODE", 0xFFFF, 0x0000, 1);
            panic_drawn = 1;
        }
        scr_shown();
        return;
    }
    if (panic_drawn) {
        panic_drawn = 0;
        ui.force = 1;
        lcd_fill(0, 0, 240, 240, T_BG);
    }
    ui_draw_page(counting);
    scr_shown();
#endif
}
static void hint_tick(void);                            /* (ui_layer.c) */
static uint8_t dlg_behind;                              /* (0.9.5) the page being drawn round a NOTICE */
/* (0.9.5) a NOTICE (the OCT- / OCT+ questions) over the page: its tabs, its card, its breadcrumb the screen's holes (gfx.c
 * scr_holes), the page drawn round them as ever (DICE's BEFORE / NOW are the whole screen; over the menu, NAME, UPDATE MODE:
 * as before) */
static int dlg_notice(void)
{
    return dlg_on() && !(ui.confirm >= CF_DICE_SOUND && ui.confirm <= CF_DICE_FX) && !ui.uboot && !ui.menu && !name_on();
}
static void ui_draw_body(uint32_t counting);
static void ui_draw_page(uint32_t counting)
{
    if (dlg_notice()) {
        const int16_t R[3][4] = {{0, LT_Y, 240, (int16_t)DLG_TAB_H}, {14, 66, 212, 140}, {0, LZ_FOOT_Y, 240, LZ_FOOT_H}};
        uint8_t f = ui.force;
        hint_tick();
        scr_holes(R, 3);
        dlg_behind = 1;
        ui_draw_body(counting);
        dlg_behind = 0;
        scr_holes(R, 0);
        if (f) {                                        /* (the page first: the box drawn over it, the lint's order too) */
            draw_confirm();
            ui.head_sig = ~0u;
        }
        return;
    }
    hint_tick();
    ui_draw_body(counting);
}
/* GLO > MIXER: six-row live mixer table, screen y=40..197.
 * Columns: TRK (mute indicator), VOICE, MIDI RX, VOL, PAN (motion indicator).
 * Status line at y=198..221: ROUTE and global DJ FILTER.
 */
/* REC: scrollable project CC macros, four visible at a time. Captured CC,
 * channel and destination are read-only; the four knobs edit the other fields. */
#if FELUCCA_NO_SEQUENCER
static void draw_cc_macro_cell(uint32_t i, uint32_t row, uint32_t col)
{
    static const int16_t x[8] = {4, 27, 50, 112, 146, 194, 220, 240};
    const uint8_t *r = cm_rows[i];
    uint32_t ti = r[1] >> 4, id = r[3], engine = r[2];
    uint16_t bg = i == cm_pick && i < cm_count ? T_VALUE : (row & 1u ? RGB(23,23,23) : RGB(36,36,36));
    uint16_t ink = col < 3u ? T_TEXT : i == cm_pick ? T_INK : T_VALUE;
    char b[16];
    const char *value = b;
    b[0] = 0;
    cv_begin(x[col + 1u] - x[col], 23, bg);
    if (i < cm_count) {
        switch (col) {
        case 0u: fmt_int(b, r[0]); break;
        case 1u: fmt_int(b, (r[1] & 15u) + 1u); break;
        case 2u:
            b[0] = 'T'; b[1] = (char)('1' + ti); b[2] = ':'; b[3] = 0;
            if (ti < NTRK && id < P_COUNT && engine < NENGINES) {
                const char *label = param_desc_of(engine, id)->label;
                str_cpy(b + 3, label ? label : "?", 7);
            } else str_cpy(b + 3, "?", 7);
            break;
        case 3u: value = r[4] & CM_TGL ? "TGL" : "RNG"; break;
        case 4u:
            fmt_int(b, r[5]);
            str_cpy(b + str_len(b), "-", sizeof b - str_len(b));
            fmt_int(b + str_len(b), r[6]);
            break;
        case 5u: value = r[4] & CM_REV ? "Y" : "N"; break;
        default:
            value = !(r[4] & CM_ON) ? "N" :
                ti < NTRK && eng_idx(trk[ti].eng_req) != engine ? "S" : "Y";
            break;
        }
        cv_text(0, CAP_IN(S, 20), &AF_S, value, ink);
    }
    cv_blit(x[col], 59 + (int32_t)row * 23);
}

static void draw_cc_macro_row(uint32_t i, uint32_t row)
{
    if (i < 32u) for (uint32_t col = 0; col < 7u; col++) draw_cc_macro_cell(i, row, col);
}

static void draw_cc_macro_position(void)
{
    char b[16];
    uint32_t pages = (cm_count + 5u) / 6u;
    uint32_t page = cm_pick / 6u + 1u;
    if (!pages) pages = 1u;
    cv_begin(240, 18, T_BG);
    cv_rect(3, 1, 43, 16, T_VALUE);
    cv_text_in(5, 1, 39, &AF_S, "REC", T_INK, T_VALUE);
    cv_rect(48, 1, 90, 16, RGB(58,58,58));
    cv_text_in(51, 1, 84, &AF_S, "CC MACROS", T_TEXT, RGB(58,58,58));
    str_cpy(b, "MACRO ", sizeof b);
    fmt_int(b + 6, cm_count ? (int32_t)cm_pick + 1 : 0);
    cv_text(145, 1, &AF_S, b, T_VALUE);
    fmt_int(b, page);
    { uint32_t n = str_len(b); b[n++] = '/'; b[n] = 0; }
    fmt_int(b + str_len(b), pages);
    cv_text_r(237, 1, &AF_S, b, T_VALUE, T_BG);
    cv_blit(0, 222);
}

static void draw_cc_macros(void)
{
    static const int16_t x[7] = {4, 27, 50, 112, 146, 194, 220};
    static const char *const headings[7] = {"CC", "CH", "SRC", "TYP", "VAL", "REV", "ON"};
    uint32_t first = (cm_pick / 6u) * 6u;
    lcd_fill(0, 0, 240, 240, T_BG);
    cv_begin(240, 40, T_BG);
    cv_text(6, CAP_IN(M, 24), &AF_M, "MIDI CC MACROS", T_TEXT);
    if (cm_delete) cv_text(6, 30 + CAP_IN(S, 10), &AF_S, "DELETE? OCT+ YES  OCT- NO", T_ACCENT);
    else if (cm_wait == 1u) cv_text(6, 30 + CAP_IN(S, 10), &AF_S, "SEND CC FROM CONTROLLER", T_ACCENT);
    else cv_text(6, 30 + CAP_IN(S, 10), &AF_S, "SELECT ROW / ALGO ON-OFF", T_ACCENT);
    cv_blit(0, 0);
    cv_begin(240, 16, T_BG);
    for (uint32_t c = 0; c < 7u; c++) cv_text(x[c], CAP_IN(S, 14), &AF_S, headings[c], T_DIM);
    cv_blit(0, 43);
    for (uint32_t row = 0; row < 6u; row++) draw_cc_macro_row(first + row, row);
    if (!cm_count) {
        cv_begin(240, 34, T_BG);
        cv_text(6, CAP_IN(S, 20), &AF_S, "NO MACROS - OCT+ TO ADD", T_DIM);
        cv_blit(0, 59);
    }
    cv_begin(240, 22, T_BG);
    cv_text(6, CAP_IN(S, 14), &AF_S, "OCT+ ADD   OCT- DELETE", T_DIM);
    cv_blit(0, 199);
    draw_cc_macro_position();
    ui.force = 0;
}
#endif

/* MIDI ownership indicator: solid #FF9900 while held; otherwise a
 * thin, subdued gray ring with a black center, including selected rows. */
static void mixer_midi_activity_dot(int32_t cx, int32_t cy, uint32_t active)
{
    int32_t x, y;
    for (y = -5; y <= 5; y++)
        for (x = -5; x <= 5; x++) {
            int32_t r2 = x * x + y * y;
            if (r2 <= 25)
                cv_pset(cx + x, cy + y, active ? T_TEXT :
                        r2 >= 17 ? RGB(70, 70, 70) : RGB(0, 0, 0));
        }
}

static void draw_mixer_table(void)
{
    const int zones = str_eq(cur_page()->title, "ZONES");
    const int tuning = str_eq(cur_page()->title, "TUNING");
    /* Numeric column centers, shared by headers and values. Reserve a
     * separate, bounded voice-name field even for the longest names. */
    static const int16_t mx[4] = {128, 159, 190, 221};
    static const int16_t zx[4] = {125, 158, 190, 222};
    static const int16_t tx[4] = {125, 158, 190, 222};
    const int32_t voice_w = tuning || zones ? 79 : 86;
    /* cv_begin is capped at CV_MAX = 240*150 pixels. The old 158px
     * canvas silently clipped the bottom of T6. Split the six rows
     * into a 134px upper panel and a 24px final row, with no extra RAM. */
    cv_begin(240, 134, T_BG);
    {   /* column headings */
        cv_text(4, CAP_IN(S, 14), &AF_S, "TRK", T_TEXT);
        cv_text(28, CAP_IN(S, 14), &AF_S, "VOICE", T_TEXT);
        if (zones) {
            static const char *const labels[] = {"MIN", "MAX", "VMN", "VMX"};
            for (uint32_t k = 0; k < 4u; k++)
                cv_text_in(zx[k], CAP_IN(S, 14), 0, &AF_S, labels[k], T_TEXT, T_BG);
        } else if (tuning) {
            static const char *const labels[] = {"TRN", "FINE", "DLY", "VEL"};
            for (uint32_t k = 0; k < 4u; k++)
                cv_text_in(tx[k], CAP_IN(S, 14), 0, &AF_S, labels[k], T_TEXT, T_BG);
        } else {
            const int live_rx = midi_live_rx[0] || midi_live_rx[1] || midi_live_rx[2];
            cv_text_in(mx[0], CAP_IN(S, 14), 0, &AF_S, live_rx ? "LIVE" : "MIDI", live_rx ? T_ACCENT : T_TEXT, T_BG);
            cv_text_in(mx[1], CAP_IN(S, 14), 0, &AF_S, "VOL", T_TEXT, T_BG);
            cv_text_in(mx[2], CAP_IN(S, 14), 0, &AF_S, "PAN", T_TEXT, T_BG);
            cv_text_in(mx[3], CAP_IN(S, 14), 0, &AF_S, "ACT", T_TEXT, T_BG);
        }
    }
    for (uint32_t i = 0; i < 6u; i++) {
        int32_t ry = 14 + (int32_t)i * 24;
        if (i == 5u) {
            cv_blit(0, 40);                    /* header and T1..T5: screen y 40..173 */
            /* Retain the 14px local top margin so CAP_IN text baselines
             * match T1..T5; send only the final 24px screen row. */
            cv_begin(240, 38, T_BG);
            ry = 14;
        }
        /* The selected track must be unmistakable in a monochrome live mixer:
         * solid white row and black ink. Mute/asleep stay dim within that row. */
        const uint32_t selected = i == song.sel;
        const uint16_t row_bg = selected ? T_VALUE : (i & 1u ? RGB(23,23,23) : RGB(36,36,36));
        uint16_t tc = selected ? T_TEXT :
                      (trk[i].p[P_MUTE] || i >= trk_live ? T_DIM : T_TEXT);
        uint16_t nc = selected ? T_TEXT : (i >= trk_live ? T_DIM : T_TEXT);
        cv_rect(0, ry, 240, 24, row_bg);
        char b[16];
        char vname[16];
        /* voice name (replicate trk_short_name) */
        const track_t *t = &trk[i];
        const engine_t *e = trk_engp(t);
        if (user_of(t) < UP_SLOTS)
            up_name(user_of(t), vname);
#if FELUCCA_LIB32
        else if (t->user > UP_SLOTS && t->user <= UP_SLOTS + LIB_FACTORY_SLOTS)
            library_track_name(t, vname);
#endif
        else if (e->npresets)
            str_cpy(vname, e->presets[t->preset % e->npresets].name, 13);
        else
            str_cpy(vname, e->name, 13);
        /* track number */
        b[0] = (char)('1' + i); b[1] = 0;
        cv_text(4, ry + CAP_IN(M, 20), &AF_M, b, nc);
        if (trk[i].p[P_MUTE]) {
            cv_text(18, ry + CAP_IN(S, 20), &AF_S, "M", nc);
        }
        /* voice (clipped to column) */
        cv_free_text(28, ry + CAP_IN(S, 20), &AF_S, vname, tc, row_bg, voice_w);
        if (zones) {
            /* Same 6-row geometry as MIXER; each of K1-K4 maps to
             * one inclusive boundary in the selected track's row. */
            for (uint32_t k = 0; k < Z_FIELDS; k++) {
                char m[8];
                /* Note boundaries use the firmware's own octave names
                 * (MIDI 48 = C3, 60 = C4); velocities stay numeric. */
                if (k <= Z_NOTE_MAX) note_name(m, midi_zone[i][k]);
                else fmt_int(m, midi_zone[i][k]);
                cv_text_in(zx[k], ry + CAP_IN(M, 20), 0, &AF_M, m, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
            }
        } else if (tuning) {
            char a[8], b[8];
            int32_t tr = midi_transpose[i], fine = midi_fine[i];
            if (tr > 0) { a[0] = '+'; fmt_int(a + 1, tr); }
            else fmt_int(a, tr);
            if (fine > 0) { b[0] = '+'; fmt_int(b + 1, fine); }
            else fmt_int(b, fine);
            cv_text_in(tx[0], ry + CAP_IN(M, 20), 0, &AF_M, a, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
            cv_text_in(tx[1], ry + CAP_IN(M, 20), 0, &AF_M, b, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
            fmt_int(a, drum_track_delay[i]);
            cv_text_in(tx[2], ry + CAP_IN(M, 20), 0, &AF_M, a, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
            if (midi_fixed_vel[i]) fmt_int(a, midi_fixed_vel[i]);
            else str_cpy(a, "OFF", sizeof a);
            cv_text_in(tx[3], ry + CAP_IN(M, 20), 0, &AF_M, a, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
        } else {
        /* midi rx */
        { char m[8]; m[0]=0; /* format */
          /* simple itoa */
          uint32_t ch = midi_live_channel(i);
          m[0] = (char)('0' + (ch / 10u));
          if (ch >= 10u) { m[1] = (char)('0' + (ch % 10u)); m[2]=0; } else { m[0]=(char)('0'+ch); m[1]=0; }
          cv_text_in(mx[0], ry + CAP_IN(M, 20), 0, &AF_M, m, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
        }
        /* volume */
        { char m[8]; uint32_t v = (uint32_t)trk[i].p[P_LEVEL];
          /* itoa */
          int k=0; char tmp[8];
          if (v==0) tmp[k++]='0'; else { uint32_t x=v; char r[8]; int ri=0; while(x){r[ri++]='0'+x%10;x/=10;} while(ri) tmp[k++]=r[--ri]; } tmp[k]=0;
          str_cpy(m,tmp,8); cv_text_in(mx[1], ry + CAP_IN(M, 20), 0, &AF_M, m, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
        }
        /* pan */
        { char m[8]; int32_t p = trk[i].p[P_PAN];
          int k=0; char tmp[8];
          if (p < 0) tmp[k++]='-';
          uint32_t ap = p<0 ? (uint32_t)(-p) : (uint32_t)p;
          if (ap==0) tmp[k++]='0'; else { char r[8]; int ri=0; uint32_t x=ap; while(x){r[ri++]='0'+x%10;x/=10;} while(ri) tmp[k++]=r[--ri]; } tmp[k]=0;
          if (p > 0) { /* add + prefix */
             char mm[8]; mm[0]='+'; str_cpy(mm+1,tmp,7); str_cpy(m,mm,8);
          } else str_cpy(m,tmp,8);
          cv_text_in(mx[2], ry + CAP_IN(M, 20), 0, &AF_M, m, selected ? T_INK : i >= trk_live ? T_DIM : T_VALUE, row_bg);
        }
        /* pan motion indicator: a small filled square in the PAN cell's upper-right corner */
        {
            uint32_t mm[(P_COUNT + 31u) / 32u];
            (void)motion_mask(i, mm);
            if ((mm[P_PAN / 32u] >> (P_PAN % 32u)) & 1u)
                cv_rect(206, ry + 1, 2, 2, selected ? T_INK : T_ACCENT);
        }
        /* Track activity follows existing MIDI ownership and FM1 keybed routing.
         * Draw within the unused former TRN column. */
        mixer_midi_activity_dot(mx[3], ry + 12, midi_track_held(i) && i < trk_live);
        } /* MIXER cells */
    }
    cv_blit_from(0, 160, 14);             /* canvas y14..37 -> screen y174..197 */
    if (zones || tuning) {
        cv_begin(240, 24, T_BG);
        if (zones) {
            cv_text(4, CAP_IN(S, 14), &AF_S, "K1 MIN  K2 MAX", T_DIM);
            cv_text(127, CAP_IN(S, 14), &AF_S, "K3 VMN K4 VMX", T_DIM);
        } else {
            cv_text(4, CAP_IN(S, 14), &AF_S, "K1 TRN", T_DIM);
            cv_text(63, CAP_IN(S, 14), &AF_S, "K2 FINE", T_DIM);
            cv_text(125, CAP_IN(S, 14), &AF_S, "K3 DLY", T_DIM);
            cv_text(185, CAP_IN(S, 14), &AF_S, "K4 VEL", T_DIM);
        }
        cv_blit(0, 198);
        return;
    }
    {   /* global status line, screen y 198..221 */
        char rb[8], db[8];
        const char *rs = (song.g[G_ROUTE] == 0u) ? "1-4" : (song.g[G_ROUTE] == 1u) ? "SEL" : "1-6";
        str_cpy(rb, rs, sizeof rb);
        int32_t d = (int32_t)song.g[G_DJF];
        /* signed itoa */
        int k = 0;
        if (d < 0) db[k++] = '-';
        uint32_t a = d < 0 ? (uint32_t)(-d) : (uint32_t)d;
        if (a == 0) db[k++] = '0';
        else { char r[8]; int ri = 0; uint32_t x = a; while (x) { r[ri++] = (char)('0' + x % 10u); x /= 10u; } while (ri) db[k++] = r[--ri]; }
        db[k] = 0;
        cv_begin(240, 24, T_BG);
        cv_text(4, CAP_IN(S, 14), &AF_S, "ROUTE", T_DIM);
        cv_text(48, CAP_IN(S, 14), &AF_S, rb, T_VALUE);
        cv_text(132, CAP_IN(S, 14), &AF_S, "DJ FILTER", T_DIM);
        cv_text(204, CAP_IN(S, 14), &AF_S, db, T_VALUE);
        cv_blit(0, 198);
    }
}

#if FELUCCA_NO_SEQUENCER
/* Like JIANT's cached parameter cards, refresh only the table rows whose
 * displayed contents changed. The page/track/bank switch still draws once. */
static const char *const LIVE_AC_PAD_NAMES[12] = {
    "KICK", "SNARE", "CRASH", "C-HAT", "O-HAT", "FLOOR",
    "LOW TOM", "MID TOM", "HIGH TOM", "CLAP", "R-BELL", "R-SPL"
};
static uint32_t drum_live_row_signature(uint32_t perf, uint32_t lane)
{
    uint32_t ti = song.sel;
    const track_t *t = &trk[ti];
    uint32_t drum = t->eng_req == ENGI_DRUM, lab = t->eng_req == ENGI_DRUMLAB;
    uint32_t ac = t->eng_req == ENGI_DRUMAC, ind = t->eng_req == ENGI_DRUMIND;
    uint32_t sig = 2166136261u;
    if (lab) drumlab_kit_ensure(&trk[ti]);
    sig = (sig ^ (lane == ui.drum_map_pad)) * 16777619u;
    if (drum || lab || ac || ind) {
        uint32_t note = drum ? (drum_midi_custom[ti] ? drum_midi_note[ti][lane] : DRUM_NOTE12[lane])
                             : (drumlab_midi_custom[ti] ? drumlab_midi_note[ti][lane] : (ac ? AC_NOTES[lane] : 36u + lane));
        sig = (sig ^ (lab ? drumlab_kit[ti][lane].kind : 0u)) * 16777619u;
        sig = (sig ^ (perf ? drum_perf_curve[ti][lane] : note)) * 16777619u;
        sig = (sig ^ (perf ? drum_perf_sound[ti][lane] : (uint8_t)drum_pad_pan[ti][lane])) * 16777619u;
        sig = (sig ^ (perf ? drum_perf_choke[ti][lane] : (uint8_t)drum_pad_pitch[ti][lane])) * 16777619u;
        if (!perf) sig = (sig ^ drum_pad_delay[ti][lane]) * 16777619u;
        if (perf) sig = (sig ^ drum_retrigger[ti][lane]) * 16777619u;
    }
    return sig;
}

/* One row is 23 pixels high (the same text baseline as the original 158px
 * table canvas). Its own background clears old longer values in that row,
 * without blanking the other five rows, header or footer. */
static void draw_drum_live_footer(uint32_t perf)
{
    char b[12];
    uint32_t pad = ui.drum_map_pad + 1u;
    cv_begin(240, 18, T_BG);
    cv_rect(0, 0, 240, 18, T_BG);
    cv_rect(3, 1, 43, 16, T_VALUE);
    cv_text_in(5, 1, 39, &AF_S, perf ? "PLAY" : "SEQ", T_INK, T_VALUE);
    cv_rect(48, 1, perf ? 105 : 91, 16, RGB(58,58,58));
    cv_text_in(51, 1, perf ? 99 : 85, &AF_S, perf ? "PERFORMANCE" : "MIDI MAP", T_TEXT, RGB(58,58,58));
    b[0] = 'P'; b[1] = 'A'; b[2] = 'D'; b[3] = ' '; b[4] = 0;
    fmt_int(b + 4, (int32_t)pad);
    cv_text(160, 1, &AF_S, b, T_VALUE);
    str_cpy(b, ui.drum_map_pad < 6u ? "1/2" : "2/2", sizeof b);
    cv_text_r(237, 1, &AF_S, b, T_VALUE, T_BG);
    cv_blit(0, 222);
}

static void draw_drum_live_row(uint32_t perf, uint32_t lane)
{
    uint32_t ti = song.sel, first = ui.drum_map_pad < 6u ? 0u : 6u;
    const track_t *t = &trk[ti];
    uint32_t drum = t->eng_req == ENGI_DRUM, lab = t->eng_req == ENGI_DRUMLAB;
    uint32_t ac = t->eng_req == ENGI_DRUMAC, ind = t->eng_req == ENGI_DRUMIND;
    uint32_t selected = lane == ui.drum_map_pad;
    uint16_t col = selected ? T_INK : T_VALUE;
    uint16_t pad_col = T_TEXT;
    static const char *const curves[] = {"LIN", "SOFT", "HARD", "FIX"};
    char b[24];
    const aafont_t *face = &AF_Q;
    cv_begin(240, 23, selected ? T_VALUE : (lane & 1u ? RGB(23,23,23) : RGB(36,36,36)));
    cv_rect(0, 0, 240, 23, selected ? T_VALUE : (lane & 1u ? RGB(23,23,23) : RGB(36,36,36)));
    if (drum || lab || ac || ind) {
        if (lab) {
            drumlab_pad_label(lane, drumlab_kit[ti][lane].kind, b);
        } else if (ac) str_cpy(b, LIVE_AC_PAD_NAMES[lane], sizeof b);
        else if (ind) str_cpy(b, IND_NAMES[lane], sizeof b);
        else str_cpy(b, drum_lane_abbr(t, lane), sizeof b);
        cv_text_in(6, CAP_IN(M, 20), 51, ink_w(face, b) < 52 ? face : &AF_M, b, pad_col, selected ? T_VALUE : (lane & 1u ? RGB(23,23,23) : RGB(36,36,36)));
        if (perf) {
            cv_text(61, CAP_IN(M, 20), ink_w(face, curves[drum_perf_curve[ti][lane] & 3u]) < 55 ? face : &AF_M, curves[drum_perf_curve[ti][lane] & 3u], col);
            fmt_int(b, drum_perf_sound[ti][lane]);
            cv_text(119, CAP_IN(M, 20), ink_w(face, b) < 38 ? face : &AF_M, b, col);
            if (!drum_perf_choke[ti][lane]) str_cpy(b, "--", sizeof b);
            else { b[0] = 'G'; b[1] = (char)('0' + drum_perf_choke[ti][lane]); b[2] = 0; }
            cv_text(159, CAP_IN(M, 20), ink_w(face, b) < 32 ? face : &AF_M, b, col);
            cv_text(194, CAP_IN(M, 20), ink_w(face, "OVR") < 45 ? face : &AF_M, drum_retrigger[ti][lane] ? "RST" : "OVR", col);
        } else {
            uint32_t note = drum ? (drum_midi_custom[ti] ? drum_midi_note[ti][lane] : DRUM_NOTE12[lane])
                                 : (drumlab_midi_custom[ti] ? drumlab_midi_note[ti][lane] : (ac ? AC_NOTES[lane] : 36u + lane));
            fmt_int(b, (int32_t)note);
            cv_text(60, CAP_IN(M, 20), ink_w(face, b) < 42 ? face : &AF_M, b, col);
            {
                int32_t pan = drum_pad_pan[ti][lane];
                if (pan == 0) str_cpy(b, "C", sizeof b);
                else { b[0] = pan < 0 ? 'L' : 'R'; fmt_int(b + 1, pan < 0 ? -pan : pan); }
                cv_text(102, CAP_IN(M, 20), ink_w(face, b) < 43 ? face : &AF_M, b, col);
            }
            {
                int32_t pitch = drum_pad_pitch[ti][lane];
                if (pitch > 0) { b[0] = '+'; fmt_int(b + 1, pitch); }
                else fmt_int(b, pitch);
                cv_text(147, CAP_IN(M, 20), ink_w(face, b) < 47 ? face : &AF_M, b, col);
            }
            {
                fmt_int(b, drum_pad_delay[ti][lane]);
                cv_text(203, CAP_IN(M, 20), &AF_M, b, col);
            }
        }
    }
    cv_blit(0, 56 + (int32_t)(lane - first) * 23);
}

/* Live-only SEQ screen. Six pads are visible at once; the list belongs to
 * the selected track, not to a shared kit or MIDI channel. */
static void draw_drum_midi_map(void)
{
    const uint32_t ti = song.sel, first = ui.drum_map_pad < 6u ? 0u : 6u;
    const track_t *t = &trk[ti];
    uint32_t drum = t->eng_req == ENGI_DRUM, lab = t->eng_req == ENGI_DRUMLAB;
    uint32_t ac = t->eng_req == ENGI_DRUMAC, ind = t->eng_req == ENGI_DRUMIND;
    char b[24];
    if (lab) drumlab_kit_ensure(&trk[ti]);
    lcd_fill(0, 0, 240, 240, T_BG);
    cv_begin(240, 40, T_BG);
    cv_text(6, CAP_IN(M, 24), &AF_M, "DRUM MIDI MAP", T_TEXT);
    b[0] = 'T'; b[1] = (char)('1' + ti); b[2] = ' '; b[3] = 0;
    str_cpy(b + 3, drum ? "DRUM-X" : lab ? "DRUM-LAB" : ac ? "DRUM-AC" : ind ? "DRUM-IND" : "NO DRUM", sizeof b - 3u);
    cv_text(6, 30 + CAP_IN(S, 10), &AF_S, b, T_VALUE);
    cv_text_in(163, 30 + CAP_IN(S, 10), 74, &AF_S,
               (drum ? drum_midi_custom[ti] : drumlab_midi_custom[ti]) ?
               "CUSTOM" : "DEFAULT", T_ACCENT, T_BG);
    cv_blit(0, 0);

    cv_begin(240, 16, T_BG);
    cv_text(6, CAP_IN(S, 14), &AF_S, "PAD", T_DIM);
    cv_text(60, CAP_IN(S, 14), &AF_S, "NOTE", T_DIM);
    cv_text(102, CAP_IN(S, 14), &AF_S, "PAN", T_DIM);
    cv_text(147, CAP_IN(S, 14), &AF_S, "PITCH", T_DIM);
    cv_text(203, CAP_IN(S, 14), &AF_S, "DLY", T_DIM);
    cv_blit(0, 40);
    if (drum || lab || ac || ind) for (uint32_t lane = first; lane < first + 6u; lane++)
        draw_drum_live_row(0u, lane);

    cv_begin(240, 28, T_BG);
    cv_text(6, CAP_IN(S, 14), &AF_S, "ALGO: TRACK", T_DIM);
    cv_text(143, CAP_IN(S, 14), &AF_S, "SELECT: PAD", T_DIM);
    cv_blit(0, 194);
    draw_drum_live_footer(0u);
    ui.force = 0;
}

/* Small centered modal over SEQ > MIDI MAP. Never alter the actual map
 * before OCT+; track number is captured when long-SEL fired. */
static void draw_drum_map_reset_prompt(void)
{
    char trk[18] = "TRACK 1 / RESET";
    trk[6] = (char)('1' + ui.drum_map_reset_trk);
    cv_begin(212, 126, T_BG);
    dlg_card(0, 0, 212, 126, T_BG);
    cv_text_in(7, 12, 198, &AF_M, "RESET MIDI MAP?", T_TEXT, RGB(0,0,0));
    cv_text_in(7, 38, 198, &AF_S, trk, T_ACCENT, RGB(0,0,0));
    cv_text_in(7, 58, 198, &AF_S, "RESTORE ALL OCTAVES", T_TEXT, RGB(0,0,0));
    cv_text_in(8, 91, 95, &AF_S, "OCT- CANCEL", T_DIM, RGB(0,0,0));
    cv_text_in(108, 91, 95, &AF_S, "OCT+ RESET", T_ACCENT, RGB(0,0,0));
    cv_blit(14, 65);
}
static void draw_drum_perf(void)
{
    const uint32_t ti = song.sel, first = ui.drum_map_pad < 6u ? 0u : 6u;
    const track_t *t = &trk[ti];
    uint32_t drum = t->eng_req == ENGI_DRUM, lab = t->eng_req == ENGI_DRUMLAB;
    uint32_t ac = t->eng_req == ENGI_DRUMAC, ind = t->eng_req == ENGI_DRUMIND;
    char b[24];
    if (lab) drumlab_kit_ensure(&trk[ti]);
    lcd_fill(0, 0, 240, 240, T_BG);
    cv_begin(240, 40, T_BG);
    cv_text(6, CAP_IN(M, 24), &AF_M, "DRUM PERFORMANCE", T_TEXT);
    b[0] = 'T'; b[1] = (char)('1' + ti); b[2] = ' '; b[3] = 0;
    str_cpy(b + 3, drum ? "DRUM-X" : lab ? "DRUM-LAB" : ac ? "DRUM-AC" : ind ? "DRUM-IND" : "NO DRUM", sizeof b - 3u);
    cv_text(6, 30 + CAP_IN(S, 10), &AF_S, b, T_VALUE);
    cv_blit(0, 0);
    cv_begin(240, 16, T_BG);
    cv_text(6, CAP_IN(S, 14), &AF_S, "PAD", T_DIM);
    cv_text(61, CAP_IN(S, 14), &AF_S, "CURVE", T_DIM);
    cv_text(119, CAP_IN(S, 14), &AF_S, "V>S", T_DIM);
    cv_text(159, CAP_IN(S, 14), &AF_S, "CH", T_DIM);
    cv_text(194, CAP_IN(S, 14), &AF_S, "RETR", T_DIM);
    cv_blit(0, 40);
    if (drum || lab || ac || ind) for (uint32_t lane = first; lane < first + 6u; lane++)
        draw_drum_live_row(1u, lane);
    cv_begin(240, 28, T_BG);
    cv_text(6, CAP_IN(S, 14), &AF_S, "ALGO: TRACK", T_DIM);
    cv_text(143, CAP_IN(S, 14), &AF_S, "SELECT: PAD", T_DIM);
    cv_blit(0, 194);
    draw_drum_live_footer(1u);
    ui.force = 0;
}
#endif

#if MASHINA_WEIGHTED_POLY && FELUCCA_NO_SEQUENCER
/* Four visible tracks; all six remain included in the governor totals.
 * Reuse the built-in one-second PROFILE window, including the measured
 * core1 job and core0 wait. Core0 busy = audio render time minus wait.
 * This is audio render work, not whole-chip/foreground utilization. */
#define MON_TRACKS NPART
static uint8_t monitor_prof_saved, monitor_prof_seq, monitor_prof_ready;
#if MASHINA_RENDER_EXPERIMENT
/* A knob action updates only the changed row and footer, never clears
 * the whole display. Keep feedback visible even if a change is refused. */
enum { MON_MODE_FULL=1, MON_MODE_HALF, MON_MODE_BUSY, MON_MODE_UNSUPPORTED };
static uint8_t monitor_mode_notice, monitor_mode_track, monitor_track;
static uint32_t monitor_mode_ms;
#endif
static void monitor_profile_enter(void)
{
    fm1_irq_off();
    monitor_prof_saved=prf_on;
    monitor_prof_seq=prf_seq;
    monitor_prof_ready=0;
#if MASHINA_RENDER_EXPERIMENT
    monitor_mode_notice=0;monitor_track=(uint8_t)clamp(song.sel,0,(int32_t)trk_live-1);
#endif
    if(!prf_on){memset(&prf_cur,0,sizeof prf_cur);prf.halves=0;
#if MASHINA_RENDER_EXPERIMENT
        memset(prf_fx_sum,0,sizeof prf_fx_sum);
#endif
    }
    prf_on=1;
    fm1_irq_on();
}
static void monitor_profile_leave(void)
{
    fm1_irq_off();
    prf_on=monitor_prof_saved;
    fm1_irq_on();
}
static uint32_t monitor_pct(uint32_t ticks)
{
    uint32_t n=PRF_BLK;
    if (ticks>n*9u) return 999u;
    return (ticks*100u+n/2u)/n;
}
/* Divide denominator first: one second is ~24 million timer ticks,
 * multiplying arbitrary cumulative ticks by 100 could overflow. */
static uint32_t monitor_window_pct(uint32_t ticks,uint32_t blocks)
{
    uint32_t unit=blocks*PRF_BLK/100u;
    if(!unit)return 0;
    return (ticks+unit/2u)/unit;
}
static void monitor_num(int32_t x,int32_t y,uint32_t n,uint16_t color,uint16_t bg)
{
    char b[12];fmt_int(b,(int32_t)n);
    cv_text_r(x,y,&AF_S,b,color,bg);
}
static void monitor_pair(char *b,uint32_t x,uint32_t y)
{
    fmt_int(b,(int32_t)x);
    str_cpy(b+str_len(b),"/",2);
    fmt_int(b+str_len(b),(int32_t)y);
}
static void draw_perf_monitor(int full)
{
    static uint32_t last_ms, old_row[MON_TRACKS];
    uint32_t now=fm1_ms;
    if (!full && now-last_ms<250u) {ui.force=0;return;}
    last_ms=now;
    uint32_t ticks[MON_TRACKS], count[MON_TRACKS]={0}, held[MON_TRACKS]={0};
    uint32_t cpu,peak,budget,cap;
    uint32_t tight,dual,configured,mode,automatic,fx;
    uint32_t blocks=0,fxsum=0,winpeak=0;
    voice_work_t work;
    /* Snapshot the existing counters under the audio IRQ guard.
     * Format and transfer pixels only after releasing it. */
    fm1_irq_off();
    for(uint32_t t=0;t<NPART;t++){
        for(uint32_t v=0;v<NVOICE;v++){
            const voice_t *p=&trk[t].v[v];
            if(!p->active || p->stage==4u)continue;
            ++count[t];held[t]+=!!p->gate;
        }
        ticks[t]=(t>=trk_live || (!count[t] && mix_msil))?0u:mc_tk[t];
    }
    work=voice_work(0);
    fx=prf.rest_ph>=6u?0u:mc_fx_tk;
    cpu=song.cpu_q8*100u/256u;peak=load_diag.peak;
    budget=voice_work_limit();cap=voice_cap();tight=load_tight;dual=mc_two();
    configured=cpu_get(0);mode=LOAD_EFF();automatic=!sys_load && gov_lite;
    if(prf_seq!=monitor_prof_seq){monitor_prof_ready=1;monitor_prof_seq=prf_seq;}
    if(monitor_prof_ready && (prf_have&1u)){
        const prf_win_t *w=&prf_win[0]; /* live firmware: transport stopped */
        blocks=w->blocks;fxsum=w->sum[PRF_FX];winpeak=w->max[PRF_HALF];
    }
    fm1_irq_on();
    if(full){
        lcd_fill(0,0,240,240,T_BG);
        cv_begin(240,20,T_BG);
        cv_text(5,3,&AF_M,"PERFORMANCE",T_VALUE);
        cv_text_r(235,4,&AF_S,"T1-T6",T_DIM,T_BG);
        cv_blit(0,0);
        cv_begin(240,17,T_BG);
        cv_text(4,2,&AF_S,"TR",T_DIM);
#if MASHINA_RENDER_EXPERIMENT
        cv_text(20,2,&AF_S,"PRESET",T_DIM);
        cv_text(88,2,&AF_S,"ENGINE",T_DIM);
        cv_text(150,2,&AF_S,"MODE",T_DIM);
        cv_text(189,2,&AF_S,"H/V",T_DIM);
        cv_text_r(238,2,&AF_S,"CPU",T_DIM,T_BG);
#else
        cv_text(23,2,&AF_S,"PRESET",T_DIM);
        cv_text(103,2,&AF_S,"ENGINE",T_DIM);
        cv_text(168,2,&AF_S,"H/V",T_DIM);
        cv_text_r(235,2,&AF_S,"CPU%",T_DIM,T_BG);
#endif
        cv_blit(0,39);
    }
    cv_begin(240,19,T_BG);
    char b[28];
    str_cpy(b,"ACT ",sizeof b);fmt_int(b+4,dual?2:1);
    str_cpy(b+str_len(b),"C SET ",7);fmt_int(b+str_len(b),configured?2:1);
    str_cpy(b+str_len(b),"C",2);
    cv_text(5,2,&AF_S,b,dual?T_VALUE:T_ACCENT);
    cv_text_in(115,2,78,&AF_S,automatic?"AUTO LITE":mode==LOAD_ECO?"ECO":mode==LOAD_LITE?"LITE":"FULL",T_TEXT,T_BG);
    if(tight)cv_text_r(235,2,&AF_S,"TIGHT",T_ACCENT,T_BG);
    cv_blit(0,20);
    for(uint32_t t=0;t<MON_TRACKS;t++){
        char name[16];
        const track_t *tr=&trk[t];
        const char *engine=ENGINES[tr->engine]->name;
        uint32_t pct=monitor_pct(ticks[t]);
        uint32_t sig=2166136261u;
        sound_name(tr,name);
        for(uint32_t i=0;name[i];i++)sig=(sig^(uint8_t)name[i])*16777619u;
        sig=(sig^tr->engine)*16777619u;
        sig=(sig^pct)*16777619u;sig=(sig^count[t])*16777619u;
        sig=(sig^held[t])*16777619u;sig=(sig^(t<trk_live))*16777619u;
#if MASHINA_RENDER_EXPERIMENT
        sig=(sig^render_half(tr))*16777619u;
        sig=(sig^(t==monitor_track))*16777619u;
#endif
        if(!full && old_row[t]==sig)continue;
        old_row[t]=sig;
        uint16_t bg=t&1u?RGB(23,23,23):RGB(36,36,36);
        cv_begin(240,23,bg);
        fmt_int(b,(int32_t)t+1);
        cv_text(4,CAP_IN(S,23),&AF_S,b,t<trk_live?T_VALUE:T_DIM);
#if MASHINA_RENDER_EXPERIMENT
        if(t==monitor_track)cv_rect(0,0,2,23,T_ACCENT);
#endif
#if MASHINA_RENDER_EXPERIMENT
        cv_text_in(20,CAP_IN(S,23),65,&AF_S,name,T_TEXT,bg);
        cv_text_in(88,CAP_IN(S,23),59,&AF_S,engine,T_DIM,bg);
        cv_text_in(150,CAP_IN(S,23),36,&AF_S,t>=trk_live?"OFF":render_half(tr)?"22K":"FULL",t>=trk_live?T_DIM:render_half(tr)?T_ACCENT:T_TEXT,bg);
        monitor_pair(b,held[t],count[t]);
        cv_text_in(189,CAP_IN(S,23),29,&AF_S,b,T_TEXT,bg);
#else
        cv_text_in(23,CAP_IN(S,23),77,&AF_S,name,T_TEXT,bg);
        cv_text_in(103,CAP_IN(S,23),62,&AF_S,engine,T_DIM,bg);
        monitor_pair(b,held[t],count[t]);
        cv_text_in(168,CAP_IN(S,23),39,&AF_S,b,T_TEXT,bg);
#endif
#if FELUCCA_DUAL_CORE
        monitor_num(235,CAP_IN(S,23),pct,pct>=30?T_ACCENT:T_TEXT,bg);
#else
        cv_text_r(235,CAP_IN(S,23),&AF_S,"--",T_DIM,bg);
#endif
        cv_blit(0,56+23*(int32_t)t);
    }
    /* Six 23px rows end at y194. Retain musical indicators, not the
     * development-only per-core, hidden-track and per-FX diagnostics. */
    cv_begin(240,46,T_BG);
    cv_text(5,2,&AF_S,"CPU",T_DIM);monitor_num(53,2,cpu,T_VALUE,T_BG);
    cv_text(60,2,&AF_S,"PEAK",T_DIM);monitor_num(116,2,blocks?monitor_pct(winpeak/(HALF_FRAMES/CTL)):peak,T_TEXT,T_BG);
    cv_text(124,2,&AF_S,"FX",T_DIM);
#if FELUCCA_DUAL_CORE
    monitor_num(169,2,blocks?monitor_window_pct(fxsum,blocks):monitor_pct(fx),T_VALUE,T_BG);
#else
    cv_text_r(169,2,&AF_S,"--",T_DIM,T_BG);
#endif
    cv_text_r(235,2,&AF_S,"%",T_DIM,T_BG);
    cv_text(5,15,&AF_S,"VOX",T_DIM);monitor_pair(b,work.count,cap);
    cv_text_in(34,15,65,&AF_S,b,T_VALUE,T_BG);
    cv_text(108,15,&AF_S,"WORK",T_DIM);monitor_pair(b,work.live,budget);
    cv_text_r(235,15,&AF_S,b,work.live>=budget?T_ACCENT:T_VALUE,T_BG);
#if MASHINA_RENDER_EXPERIMENT
    if(monitor_mode_notice && now-monitor_mode_ms<2200u){
        str_cpy(b,"T",sizeof b);fmt_int(b+1,monitor_mode_track+1);
        str_cpy(b+str_len(b),monitor_mode_notice==MON_MODE_BUSY?": RELEASE ALL NOTES":
            monitor_mode_notice==MON_MODE_UNSUPPORTED?": FULL ONLY":
            monitor_mode_notice==MON_MODE_HALF?": HALF RATE":": FULL",sizeof b-str_len(b));
        cv_text(5,30,&AF_S,b,monitor_mode_notice>=MON_MODE_BUSY?T_ACCENT:T_VALUE);
    }else{
        cv_text(5,30,&AF_S,"K1: FULL / 22K",T_VALUE);
        cv_text_r(235,30,&AF_S,"ALGO: TRACK",T_DIM,T_BG);
    }
#else
    cv_text(5,30,&AF_S,"PLAY: EXIT",T_DIM);
#endif
    cv_blit(0,194);
    ui.force=0;
}
#endif

static void ui_draw_body(uint32_t counting)
{
#if FELUCCA_NO_SEQUENCER
    static uint32_t live_rows[6];
    static uint8_t live_kind, live_track, live_bank, live_pad;
    static uint8_t live_custom = 0xFFu, live_reset_open;
    static uint8_t cc_old[6][CM_ROW_SIZE], cc_status[6];
    static uint8_t cc_open, cc_pick_old, cc_count_old, cc_delete_old, cc_wait_old, cc_first_old;
#endif
    if (ui.hint_pg && ui.hint_pg != (ui.home ? 255u : ui.page + 1u)) {   /* (0.9.0) a layer's hint: its own page's only */
        ui.hint_pg = 0;
        ui.msg_t = 0;
        ui.msg2[0] = 0;
    }
    if (ui.uboot) {
        draw_uboot();
        draw_head();
        return;
    }
#if FELUCCA_NO_SEQUENCER
#if MASHINA_WEIGHTED_POLY
    {
        static uint8_t monitor_open;
        if (ui.perf_monitor && !ui.menu) {
            if(!monitor_open)monitor_profile_enter();
            draw_perf_monitor(!monitor_open || ui.force);
            monitor_open=1;
            return;
        }
        if(monitor_open){monitor_profile_leave();monitor_open=0;ui.force=1;}
    }
#endif
    if (cm_ui_open && !ui.menu) {
        uint32_t first = (cm_pick / 6u) * 6u, changed = 0u;
        uint32_t masks[6] = {0u};
        int full = !cc_open || first != cc_first_old || cm_count != cc_count_old ||
                   cm_delete != cc_delete_old || cm_wait != cc_wait_old;
        for (uint32_t row = 0; row < 6u; row++) {
            uint32_t i = first + row;
            if (i >= 32u) continue;
            const uint8_t *r = cm_rows[i], *old = cc_old[row];
            uint32_t ti = r[1] >> 4;
            uint8_t status = !(r[4] & CM_ON) ? 0u :
                ti < NTRK && eng_idx(trk[ti].eng_req) != r[2] ? 2u : 1u;
            if (r[0] != old[0]) masks[row] |= 1u << 0;
            if (r[1] != old[1]) masks[row] |= (1u << 1) | (1u << 2);
            if (r[2] != old[2] || r[3] != old[3]) masks[row] |= 1u << 2;
            if ((r[4] ^ old[4]) & CM_TGL) masks[row] |= 1u << 3;
            if (r[5] != old[5] || r[6] != old[6]) masks[row] |= 1u << 4;
            if ((r[4] ^ old[4]) & CM_REV) masks[row] |= 1u << 5;
            if (status != cc_status[row]) masks[row] |= 1u << 6;
            if (cc_open && cm_pick != cc_pick_old &&
                (i == cm_pick || i == cc_pick_old)) masks[row] = 0x7fu;
            changed |= masks[row];
            memcpy(cc_old[row], r, CM_ROW_SIZE);
            cc_status[row] = status;
        }
        if (full || (ui.force && !changed && cm_pick == cc_pick_old)) draw_cc_macros();
        else {
            for (uint32_t row = 0; row < 6u; row++)
                for (uint32_t col = 0; col < 7u; col++)
                    if (masks[row] & (1u << col)) draw_cc_macro_cell(first + row, row, col);
            if (cm_pick != cc_pick_old) draw_cc_macro_position();
            ui.force = 0;
        }
        cc_open = 1u;
        cc_first_old = (uint8_t)first;
        cc_pick_old = cm_pick;
        cc_count_old = cm_count;
        cc_delete_old = cm_delete;
        cc_wait_old = cm_wait;
        return;
    }
    cc_open = 0u;
    if (ui.drum_perf_open || ui.drum_map_open) {
        uint8_t kind = ui.drum_perf_open ? 2u : 1u;
        uint8_t bank = ui.drum_map_pad < 6u ? 0u : 6u;
        uint32_t next[6], changed = 0u;
        uint8_t custom = trk[song.sel].eng_req == ENGI_DRUM ?
                         drum_midi_custom[song.sel] : drumlab_midi_custom[song.sel];
        int full = live_kind != kind || live_track != song.sel ||
                   live_bank != bank || live_custom != custom ||
                   live_reset_open != ui.drum_map_reset_confirm;
        for (uint32_t i = 0; i < 6u; i++) {
            next[i] = drum_live_row_signature(kind == 2u, bank + i);
            if (next[i] != live_rows[i]) changed |= 1u << i;
        }
        /* A force with unchanged values means an external screen refresh,
         * not a knob edit. Repaint fully for wake/restore in that case. */
        if (full || (ui.force && !changed)) {
            if (kind == 2u) draw_drum_perf();
            else draw_drum_midi_map();
        } else {
            for (uint32_t i = 0; i < 6u; i++)
                if (changed & (1u << i))
                    draw_drum_live_row(kind == 2u, bank + i);
            if (live_pad != ui.drum_map_pad)
                draw_drum_live_footer(kind == 2u);
            ui.force = 0;
        }
        for (uint32_t i = 0; i < 6u; i++) live_rows[i] = next[i];
        live_kind = kind;
        live_track = (uint8_t)song.sel;
        live_bank = bank;
        live_pad = ui.drum_map_pad;
        live_custom = custom;
        live_reset_open = ui.drum_map_reset_confirm;
        if (ui.drum_map_open && ui.drum_map_reset_confirm)
            draw_drum_map_reset_prompt();
        return;
    }
    live_kind = 0u;
    live_reset_open = 0u;
#endif
    if (ui.menu) {
        draw_menu();
        ui.force = 0;
        return;
    }
    if (counting && !dlg_on() && !name_on()) {          /* the count-in: over the page (and a layer) */
        draw_countin();
        draw_head();
        return;
    }
    if (dlg_on() && !dlg_behind) {                      /* the OCT- / OCT+ dialog (NOTICE: over the page, ui_draw_page) */
        if (ui.force) {
            draw_confirm();
            ui.force = 0;
        }
        draw_head();                                    /* recording remains visible over confirmations */
        return;
    }
    if (name_on()) {                                    /* NAME: a user preset's or a project's (ui_name.c) */
        name_draw();
        return;
    }
    if (ui.layer || mac_latch) {                        /* a layer's map over the page (ui_layer.c); (JIANT 0.4) the MACRO
                                                         * layer latched: its cards (no layer open) */
        uint8_t hm = !ui.layer;
        static uint8_t hm_was;
        if (hm != hm_was)
            ui.force = 1, hm_was = hm;
        if (hm)
            ui.layer = LAYER_MACRO;
        if (ui.force)
            draw_frame();
        draw_head();
        draw_layer();
        if (hm)
            ui.layer = 0;
        if (ui.msg_t && !--ui.msg_t && ui.msg2[0]) {
            str_cpy(ui.msg, ui.msg2, sizeof ui.msg);
            ui.msg2[0] = 0;
            ui.msg_t = 60;
        }
        if (ui.hot_t)
            ui.hot_t--;
        if (ui.bpm_t)
            ui.bpm_t--;
        ui.force = 0;
        return;
    }
#if (defined(MASHINA_BLE_EXPERIMENT) && MASHINA_BLE_EXPERIMENT) || (defined(MASHINA_EMU_BLE) && MASHINA_EMU_BLE)
    if(ble_page()){ble_page_draw();return;}
#endif
    if (ui.confirm == CF_DICE_ALL) {                    /* (0.8.5) GEN: HOME's lens, its last level (0.9.2: under
                                                         * a layer's map, a page as the others) */
        if (ui.force)
            draw_frame();
        draw_head();
        gen_cards();
        /* The legacy GEN graph occupies the lower half of the screen.
         * Do not paint it over K3/K4 in the new full-height 2x2 layout. */
        if (!engine_edit_grid())
            draw_graph();
        else
            draw_foot();
        lz_frame_end();
        return;
    }
    if (!ui.home && !page_visible(ui.page)) {          /* return from a hidden page to EDIT 1 */
        ui.page = (uint8_t)page_first(FAM_EDIT);
        page_entered();
    }
    cursor_fix();
    {   /* (0.9.0) the knob row whole again when the home set or lens level changes */
        static uint32_t view __attribute__((section(".pool")));
        uint32_t v = home_set() * 2u + (uint32_t)lz_level() * 4u;
        if (v != view)
            ui.knob_ms = fm1_ms, view = v;
    }
    if (glo_mix_table_ui()) {   /* Only MIXER, ZONES and TUNING use the six-track table. */
        if (ui.force)
            draw_frame();
        draw_head();
        draw_mixer_table();
    } else {
        if (ui.force)
            draw_frame();
        draw_head();
        if (engine_edit_grid() && ui.force)
            lcd_fill(0, 24, 240, 198, T_BG);
        draw_columns();
        if (!engine_edit_grid())
            draw_graph();
    }
    if (ui.msg_t && !--ui.msg_t && ui.msg2[0]) {     /* the second message (ui_notices) */
        str_cpy(ui.msg, ui.msg2, sizeof ui.msg);
        ui.msg2[0] = 0;
        ui.msg_t = 60;
    }
    if (ui.bpm_t)
        ui.bpm_t--;
    if (ui.hot_t)
        ui.hot_t--;
    felucca_dbg.stage = 6;
    /* GLO track tables own their compact footer. Never paint the legacy
     * page-flash footer or lens navigation tabs over these screens. */
    if (pf_on && !engine_edit_grid() && !glo_mix_table_ui() && !save_atmos_ui())
        page_flash_draw();
    if (!pf_on || engine_edit_grid() || glo_mix_table_ui() || save_atmos_ui())
        draw_foot();
    if (lz_on() && !engine_edit_grid() && !glo_mix_table_ui() && !save_atmos_ui())
        draw_tabs();
    ui.force = 0;
}
