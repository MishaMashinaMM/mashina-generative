# MASHINA STUDIO — sequencer design (agreed interaction model)

Status: design and storage-format experiment; not a playable firmware.
Reference: Kawai Q-80 owner's manual, printed pp. 109–116, 122–124:
https://kawaius.com/wp-content/uploads/2019/04/Kawai-Q-80-MIDI-Sequencer-Manual.pdf
Keep channel-independent musical phrases and references, and no overlapping
motifs on one track. Unlike Q-80, use a global motif library, no direct
song-track note recording, and place occurrences at absolute bar positions
without shifting subsequent material. No third object called PATTERN.

## Objects and playback
- MOTIF: stable ID, name, 1–32 bars (initial proposed range), notes only:
  pitch, velocity, start tick, duration. No CC recording/automation/macros.
  Proposed initial timing: 4/4, 480 PPQN (1920 ticks/bar), other meters not
  yet specified. Empty motifs are valid and retain duration.
- SONG: six tracks (T1–T5 ANALOG, T6 percussion), independent ordered
  nonoverlapping motif references (ID + start bar only), BPM and instrument,
  volume, pan, MIDI channel, mute, track transpose (melodic only), FX settings.
  No per-occurrence repeat/transpose/velocity. Song length is max occurrence
  end, automatic; empty song has no playable bars.
- One reference per occurrence; no copies of note events. MIDI file export
  expands references into notes using song track routing and transpose.
  Out-of-range transposed notes require defined handling, not wrap.
- Short PLAY on SONG plays from independently selected K1 starting bar or
  stops. Long PLAY starts/restarts from bar 1. Editing cursor, playback
  start and playhead are independent. Seek into motifs with note chase
  (reconstruct sustained notes and remaining duration). GLO monitor.
- PLAY in MOTIF loops the selected phrase using the selected track.
  Shared voice governor for all live, preview, backing and sequence sound;
  voice admission never determines captured note events.

## SEQ: SONG arrangement
Six rows, eight one-bar columns per viewport initially. Motifs span
adjacent columns by length, including across viewport boundaries;
continuations select the complete occurrence. No same-track overlap.
ALGORITHM selects track; SELECT moves one bar and scrolls pages; PRESET
chooses existing motif, remembers last insertion independently of cursor
and track. Short OCT+ inserts and advances by length; repeated presses
create visible individual references. No overwrite or ripple insert.
OCT- deletes entire selected occurrence, leaves gap. Long OCT- opens
CLEAR PAGE / CLEAR TRACK / CANCEL: page clears all occurrences intersecting
visible time range on selected track, including spill-over (warn);
track clears all occurrences on that track. No original motif deletion.
Long OCT+ toggles audition on; short OCT+ stops it without inserting.
PRESET changes looping audition from beginning; ALGORITHM changes its
monitor instrument. SELECT still moves editing cursor. PLAY exits audition
and starts song. Arrangement changes disabled during audition; audition
disabled during active song playback initially.

## EDIT: MOTIF
Piano roll: at least 16 visible pitches if legible, one-semitone scrolling,
16 time divisions. ALGORITHM pitch, SELECT time, PRESET motif selection.
OCT+ inserts, no automatic horizontal advance (chord entry); OCT- deletes.
Note block width = duration, brightness = velocity, selected note outlined,
footer exact values. K1 duration, K2 velocity, K3 visible grid
(quarter/eighth/sixteenth/thirty-second/triplets), K4 fine timing offset.
Empty cursor edits next insertion defaults, existing note edits that note.
Remember insertion duration and velocity. Time viewport independent of
stored resolution. Continuation markers for notes crossing viewport.
Percussion labels for drum monitoring, note length does not control
one-shot internal sound. Long OCT- CLEAR PAGE (all pitches across visible
time, delete entire intersecting notes) / CLEAR MOTIF (all notes, keep
ID/name/length/references) / CANCEL. Warn about referencing songs.

## Editor implementation (portable C prototype)

studio/edit.h owns volatile caller-buffered MOTIF and SONG edit sessions,
storage generation guard, explicit saves and SAVE AS NEW to unused ID.
MOTIF: 16 visible pitches and time cells, one-semitone scrolling, variable
grid, cursor hit selection (attack in cell preferred, sustaining note
otherwise; alternate overlapping-note cycle API), exact durations/velocity,
K4 relative tick edits, chord insertion without time advance, delete,
confirmed clear page across ALL pitches or whole motif. Notes retain
off-grid timing. SONG: six tracks, 8 one-bar cells; ordered occurrence
records with cached motif length; insert advances cursor, no overlap,
delete leaves gaps, clear page/track removes complete intersecting blocks.
Separate K1 playback start and edit cursor; automatic length, clamp start
if song shrinks. PRESET browses existing IDs only; preserve pending motif
and name across arrangement navigation. Edits blocked during audition or
song playback in this baseline; navigation remains available.
ALGORITHM/SELECT/PRESET and K1–K4 control functions implemented, song
K2–K4 unassigned. K1 motif duration detents = quarter of current grid
(minimum duration one tick); K4 moves by one tick. Browse clamped at ends.
Short/long PLAY and OCT+ produce transport intents; actual live transport
adapter (including unsaved edited-song playback and audition switching)
is not yet connected. Dirty-switch returns BUSY; UI must offer
SAVE/DISCARD/CANCEL. Clear confirmation supplied by UI. New-object creation,
automatic free ID selection, naming and full library modal still open.

studio/edit_draw.h produces 240x240 rectangle and small-text primitives:
piano-key shading, velocity brightness, note spans and continuation
markers, selected note/cell outlines, exact note values, drum labels
(initial common notes only); arrangement spanning blocks, all six rows,
start marker, playhead, pending ID/name/length and cursor. Provisional
teal palette; no final accent selected. Renderer uses supplied callbacks,
not direct FM1 LCD/framebuffer. Device adapter must use clipped strips
and invalidation/differential redraw to avoid flicker. Header/footer
integration, battery and full drum labels still open. No installer or
emulator deployed by this prototype.

Host regression tests/studio_edit_probe.c: note edits, chord entry,
cross-page clearing, save-as-new preservation, overlap rejection,
automatic advancement and length, independent start, audition intents,
clear confirmation, and render coordinate bounds. First successful run
49111114977. Target compile entry points in tests/studio_core_native.c.
Actual display legibility and encoder responsiveness require device
tests; host rectangle tests do not establish visual quality.

## REC
Record built-in keyboard and external USB/TRS/Bluetooth MIDI concurrently;
live input only, never sequenced or backing notes. Capture raw pitch and
velocity and note duration independently of sound engine admission.
Track transpose affects monitored/exported notes, not raw motif data.
OCT+/- change keyboard octave. PRESET selects motif, ALGORITHM monitor
track, REC arms, PLAY starts/stops. Unarmed PLAY previews. K1 length,
K2 quantize (off or grid including triplets; note starts only), K3 count-in
off/1–4 bars, K4 mode. SINGLE additive one pass; OVERDUB additive looping
(default); REPLACE looping fresh take per pass, previous takes not heard.
Count-in first pass only. Preserve original on replace; stop offers current
or last complete take, retry/cancel; scratch budget must be audited.
Undo last overdub pass via proposed long REC, conditional on memory.
Track overlapping input note ownership/source, close held notes safely at
stop/loop boundaries, retain valid timing, reject overflow visibly.
REC diagnostics voices, CPU, steals (reset per session).
BACKING page: K1 song, K2 first bar, K3 last bar inclusive, K4 on/off.
Use backing song's BPM and sound settings; silence its recording-track
arrangement; selected track monitors recorded motif and live performance.
Independent backing and recording loop lengths on common clock. Long REC
from SONG sets backing song, selected track/bar and current motif length.
Never modify backing arrangement automatically.

## Recording core implementation (prototype)

studio/record.h implements caller-owned dual take buffers, SINGLE,
OVERDUB and looping REPLACE. Additive modes monitor original/snapshot
material, snapshot completed work at the next loop; REPLACE swaps
buffer pointers and never plays previous takes. Saved original is
untouched until explicit SAVE, which still validates song overlaps.
Review can select current or last completed REPLACE take (even empty);
cancel discards volatile work. Cancelling count-in does not offer an
empty take. UI should default to last completed take if REPLACE stopped
just after a boundary, and confirm intentional empty replacements.

Starts quantized to nearest supported grid; near motif end clamp to
last grid onset, do not wrap. Duration measured from raw note-on/off
and clipped only to motif end, minimum one tick. Held notes crossing
loop boundary close at that boundary, no synthetic attack in next
pass; release markers stay until matching live note-off. Match by
source endpoint, MIDI channel, pitch, FIFO for repeated identical keys.
Disconnect closes only that endpoint's held notes. 64 concurrent held
input entries and caller-selected note capacity in prototype; explicit
FULL stops recording and preserves reviewable partial work. No note
admission or synth voice callback affects capture.

Backing uses prepared half-open song range, selected track excluded,
same BPM and rational session clock; separate loop lengths and
session-timestamped events, non-overlapping backing/preview note
tokens. Backing begins after the first count-in (metronome/UI adapter
not implemented). End of range releases notes, never triggers a note
at excluded end. Seek uses fresh-attack chase. Additive preview reads
completed note snapshot; live monitoring remains external to recorder.
One-pass SINGLE stops backing at take end.

Host CI 49108797303 passed all three modes, count-in cancellation,
source isolation, quantization, held note boundary, FIFO, take review,
backing and exact fractional clock. Initial state measured 6528 B on
64-bit host including backing player; two 2048-note buffers 24576 B
additional. 2048 is a fixture, not a production note limit. Hardware
RAM placement, recorder/editor scratch reuse, synth/MIDI adapter,
metronome, diagnostics, user interface, actual flash read deadlines and
overdub undo remain open. No flash writes during capture. Native
compile-only entry points are not linked into the firmware. Do not
treat host tests as hardware verification.

## Libraries and SAVE
EDIT library: ID/name/bars/notes/uses (occurrences across songs).
K1 jump groups, K2 first-letter filter, K3 length, K4 all/used/unused;
PRESET browses existing filtered IDs. SEQ library: ID/name/bars/BPM.
Context SAVE: SAVE, SAVE AS NEW, RENAME, CREATE NEW, DELETE, CANCEL;
dirty switch SAVE/DISCARD/CANCEL. New objects next free ID, no renumbering
live objects; copy song references, copy motif notes when duplicating.
Deleting song retains motifs. Deleting motif even when used is allowed:
default CANCEL modal shows songs and references affected; confirmed
delete atomically removes motif and all references, leaves gaps,
recalculates song lengths and counters and updates remembered selection.
Clear and resize leave identity intact; shorten leaves gaps (trim notes
beyond end), extend only after checking all saved and dirty references
for collision. Edits affect all occurrences. TRANSPOSE edit + SAVE AS NEW
for independent variants. No fixed reservation per motif/song.

## Library, REC and management panels (portable prototype)

studio/library.h scans the saved catalog with eight visible sorted rows,
existing IDs only, page jumps, first-letter filter and motif length/
used/unused filters. Usage is count of actual saved occurrences, and
delete warnings count both distinct affected songs and occurrences.
No arbitrary catalog size cap. Next free ID uses a rolling 256-ID bitmap;
does not reuse IDs during pending deletion. Storage stats include logical
used/free/largest extent, visible motifs, songs, notes and references.
Catalog refresh scans flash while stopped; used/unused queries may be
expensive for large libraries and need caching/index optimization before
device integration. Unsaved changes do not appear in saved usage counts.

studio/manage.h owns one active volatile editor and dirty-switch modal,
explicit SAVE / SAVE AS NEW / RENAME / CREATE NEW / DELETE / CANCEL.
New object remains volatile until saved; new song default routing 1–5/10,
120 BPM, volume 100 and centered pan; new motif one bar. Naming stages
up to 16 printable characters; RENAME marks editor dirty (SAVE commits),
SAVE AS NEW allocates next free ID and commits a copy. Dirty switch
SAVE/DISCARD/CANCEL; delete only clean saved object, with affected counts
and durable pending cascade; clear page/all or track includes spillover.
Destructive and dirty modals default CANCEL; SELECT/K1 chooses, OCT+
confirms selected option, OCT- cancels. Pending cascade resumes one
transaction per cleanup step, no new edits until finished. User-visible
error handling, screen navigation and generation refresh remain adapter
work. Caller must resolve dirty editors before recording.

studio/rec_ui.h provides REC/BACKING parameters, arming, preview/stop
intents, recording start/stop and take review. Long REC from saved SONG
sets the selected track/bar and selected motif length (clamped to actual
song end). Backing end shown inclusive, internally exclusive. Default
review last complete REPLACE take if current empty; intentional empty
replacement requires confirmation. ACCEPT transfers selected notes into
dirty MOTIF editor, no flash write; explicit SAVE commits. RETRY and
CANCEL preserve original. Diagnostic fields are supplied by future
audio adapter, not measured by this controller. Count-in display shows
beats; audible metronome, MIDI adapter and actual preview remain open.
REPLACE and additive modes use caller-owned buffers as before.

studio/panel_draw.h implements 240x240 library lists, REC/BACKING cards,
SAVE menu, name/dirty/delete/clear modals, take review and STORAGE panel.
Host tests/studio_panel_probe.c validate management and render bounds;
first passing run 49111890933, native compile-only audit 49111890944.
No FM1 event scanner, LCD driver, browser emulator, flash HAL or
installable firmware connected yet. Integration of shared workspaces,
one active editor/transport, dirty modal routes, instrument settings,
battery/header/footer and redraw scheduling is the next stage.

## Unified application and standalone emulator (development preview)

studio/app.h connects one active editor, catalog, save/modal manager,
recording review, basic song mixer and transport. The work union stores
1024 decoded notes or 1024 occurrences; the auxiliary union stores the
second take / encoded payload / audition notes. These are prototype
workspace limits, not persisted library quotas. The playback engine
now reads arrangement references from the volatile editor or saved
song and previews sorted RAM notes directly, without writing flash.
Transport locks mutations; UI navigation during active transport is
currently restricted to protect shared workspaces. Full live navigation,
instrument/FX pages, MIDI routing settings, and device adapters remain
integration work. REC shares the note workspace after dirty guard;
accepting a take returns to dirty MOTIF, SAVE is explicit.

studio/emulator.c binds the C application to simulated NOR and imported
canvas/audio events. tools/build_studio_emulator.py compiles freestanding
WASM and embeds it into a self-contained index.html. CI workflow
studio-emulator.yml runs actual WASM integration and Chromium acceptance
before uploading mashina-studio-emulator (extract ZIP, open index.html).
No Pages deployment: existing SYNTH site remains untouched. Browser
audio uses simplified Web Audio voices, not the native ANALOG/drum DSP;
keyboard and Web MIDI events feed raw recorder, while sound monitoring
is separate. Browser-local simulated NOR persistence, not native
portable exchange or complete STUDIO backup. First boot seeds four
motifs and a song. Reset demo requires confirmation. Web MIDI support
depends on browser permissions and secure-context support. Browser
timing, display and polyphony are not hardware measurements.

Build locally: python3 tools/build_studio_emulator.py (clang/wasm-ld)
then node tests/studio_emulator_probe.mjs. Browser regression:
npm install --no-save --package-lock=false playwright@1.51.1;
npx playwright install chromium; node tests/studio_browser_probe.mjs.
FM1 native compilation is still separate compile-only audit, no
app linkage, flash binding or installer.

## Browser sound-engine integration

The standalone emulator now embeds two WASM modules: portable STUDIO
application and inherited audio DSP. tools/build_studio_emulator.py
generates the required DSP tables in a disposable checkout and applies
studio_analog_probe.py. The DSP translation unit reuses the hostsim
engine/voice/mixer implementation with the lean ANALOG renderer,
procedural drum adapter, 32-voice experimental host allowance, exact
filter cache and 22.05-to-44.1 kHz output interpolation. No original
SYNTH firmware files are mutated by the build. studio/dsp_bridge.inc
exposes preset/parameter/mixer/note/PCM operations. Pitch ownership
counts avoid releasing another logical note's held pitch prematurely;
inherited same-pitch retrigger/admission behavior still applies.

SEL has eight provisional ANALOG presets and fixed drum kit, volume,
pan and mute. ROUTING exposes channel and transpose (drums fixed zero).
Song settings are persisted through existing song track records; motif
monitor settings are volatile. Browser-only sound controls directly
adjust oscillator, filter, ADSR, LFO and FX parameters. These overrides
are provisional/volatile; full saved instrument patches, 128 curated
presets, physical ENV/LFO/FX pages, and portable preset transfer remain
open. Browser audio is main-thread ScriptProcessor for the standalone
file preview; exact-rate 44.1 kHz required, 64-frame render clock,
not a native CPU or latency benchmark. AudioWorklet and device clock/
input integration remain future tasks. External MIDI input is browser
Web MIDI; physical output/routing adapter not connected.

First successful actual DSP emulator CI 49113455802: WASM integration
and Chromium editing/recording/persistence/mobile tests. Subsequent
tests verify PCM energy, 24 mixed voices and preset/routing controls.
The prior section's simplified browser oscillator description applies
only to the earlier preview. No Pages deployment, no hardware installer.

## Web Library and portable data (agreed)
- Import/export individual and selected collections of motifs, songs and
  instrument presets; global settings; complete device backup/restore.
  Versioned portable formats (.motif, .song, .preset, .studio proposed),
  independent of physical flash and allocator format. Validate schema,
  ranges and capacity before mutating device. No silent overwrite or
  incompatible-format conversion. Whole backup restore needs a recoverable
  import protocol; do not promise arbitrary whole-database atomic write.
- Native song/collection export self-contained: six arrangements, all unique
  referenced motifs once, six instrument settings, mixer/FX/tempo/MIDI
  routing. On import reuse truly identical motifs, allocate new IDs for
  conflicting different content, remap all references; preserve source
  timing and names. Define content equality explicitly (length and canonical
  note data, plus name handling); preserve distinct user intent when needed.
- Individual motif MIDI export: Type 0, BPM default 120, channel 1,
  transpose 0; preserve velocities/durations and full motif length including
  end silence using End-of-Track timing. Song MIDI export: Type 1, tempo
  track plus six tracks, expand references on demand, apply track channels
  and transpose; preserve song length. No proprietary sound data in SMF.
  Out-of-range transposed notes omitted, matching current playback.
  Generate SMF in browser, no firmware MIDI-file encoder.
- MIDI import explicitly deferred. Native import remains essential.
- Multi-select, rename, drag/drop, offline collections and automatic
  backup on connection, subject to browser storage/device permissions.
- GLO STORAGE: used/free bytes, counts of motifs, songs, notes. Maximize
  data region after final flash/OTA audit; no arbitrary object quotas.

## Unresolved implementation details
Screen readability, exact meter options, maximum object counts and per-motif
scratch capacity, note-chase/retrigger rules at loop boundaries, storage
wear/compaction and power-loss recovery, rate-dependent audio/timing audit,
hardware testing, and exact MIDI export/backup transport. Do not represent
host tests as FM1 performance. No compatibility with other MASHINA
storage formats is intended; first-install and backup policy required.
