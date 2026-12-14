# Portable generator prototype v1

This is a foreground-only composition experiment, not yet connected to FM1 playback.
The API exposes deterministic per-track generation and a common chord-degree plan.
It uses caller-owned memory, six-byte STUDIO-compatible note values, 480 PPQN,
1–32 bars subject to the 16-bit tick length, /4 and /8 meters and seven diatonic scales.
The prototype implements density, playfulness, gate, velocity/dynamics, chord changes
and seventh-chord probability. It has no genre or runtime evolution.

The initial four drum notes are GM kick, snare, closed and open hats. Pitch range
applies only to melodic roles. This is not the finished hybrid drum engine.
Remaining work: musical quality evaluation; richer harmony, voice leading,
repetition, tension, interaction, swing and humanization; explicit variations,
continuation, locked-part harmonic inference; a full 16-instrument drum vocabulary;
four-track pattern persistence, playback and MIDI exchange. The current chord
choices are deliberately simple and all notes stay within the scale.
No capacity guarantee for real hardware. No new device identity or flash map yet.

### Explicit composition edits
VARIATION regenerates selected unlocked, non-OFF tracks against the current harmonic plan. MUTATE replaces a deterministic percentage of whole bars (rounded to nearest bar, at least one for a nonzero percentage), retaining the remaining bars exactly. CONTINUE appends bars within the 32-bar/tick/note limits, preserves the existing note and harmonic prefix, and leaves locked/OFF tracks silent in the appended region. Operations use the committed generation context, not unsaved knob edits, and preserve the old pattern on capacity/validation failure. Loaded/imported patterns without a known generation context cannot yet use these rule-aware operations. Saved notes remain authoritative: a profile alone does not reproduce a history of mutations or continuations. These are foreground core operations, not realtime evolution. Native controls remain to be wired.

### First dedicated device pages
Full-rate target build and FM6 snapshot test passed at c897f32, as did the portable variation/mutation/continuation tests. Initial four-column UI: SCL cycles 3 global rule pages; ENV cycles 4 track rule pages; LFO opens explicit composition actions; GLO cycles 2 mixer pages; SEQ opens database browser; HOME scans; SAVE loads; GLO+SAVE saves new. SELECT chooses track (or existing object ID on library page); ALGORITHM moves between subpages; REC executes generation/selected composition operation; PLAY toggles playback and shows status. K1–K4 edit the four displayed fields while stopped. The edit/play indicator distinguishes uncommitted rules; variation/mutation/continuation require committed generation context. The eight hex digits display the complete 32-bit seed. Battery and CPU load use inherited indicators. This is a first UI pass, not final firmware: sound editing, arrangement editing, note editing, naming, library/USB integration, and physical layout verification remain pending. No installation enabled.

### Sound editing
The 9cf05b5 native full-rate build passed with 108,436 application bytes and 10,052 main RAM bytes free. EDIT now opens SOUND with 12 pages: engine/factory/voice or pad/model, two engine macro pages (or eight per-pad edits), envelope or drum level/pan, filter, LFO settings, LFO depths, FX sends and four modulation slots. FX opens sends directly. PRESET browses factory sounds for the current engine; SELECT chooses track. Drum kits offer acoustic/hybrid, 909-style and 808-style starting points, and compatible model selection per pad; unsupported AC attack/drive/grain controls are marked N/A instead of silently ignored. Native acoustic pad pan is now applied in the existing side bus. Local keyboard maps the first 16 keys to the exact kit GM notes. Sound edits are stopped/quiet-only for now, with no changes to the generation role. Native factory loader preserves mixer and actual imported FM6 patch, avoids rooting retired engines. Sound preset identity after a loaded custom record, full DX operator editor, live performance editing, MIDI output routing, global FX controls, song/note editing and Web Library integration still pending. Native and DSP tests must pass before device packaging.

### Arrangement and manual notes
ARP opens the note editor: SELECT chooses track, PRESET chooses a note, K1 pitch / K2 start tick / K3 duration / K4 velocity. REC inserts after the selected note, OCT- removes it. Existing notes are never overwritten by a rejected overlapping/capacity edit. GLO+SEQ opens SONG EDIT (or load a stored SONG from the library); SELECT selects row, K1 browses stored pattern IDs, K2 repeats, K3 optional tempo override, K4 transpose. REC inserts a row after selection, OCT- removes it. Page 2 sets song tempo, loop/finite mode and pass count. SAVE creates a fresh stored song; PLAY auditions the draft including unsaved changes, and the draft stays available after stop. The existing row memory is reused; no second arrangement buffer. Native IRQ helper forward declarations fix the sound editor's target-only include-order failure. DSP sound regression at fd37866 passed. Note timing shown in 480-PPQN ticks; direct note and song editing require stopped playback. Physical UI/flash tests and Web Library are still pending.

### Generated MIDI output
GLO mixer page 3 selects INTERNAL, BOTH (internal synth + USB MIDI), or USB MIDI only. The generated pattern/song event image drives the same resolved pitches, velocities and channels used for MIDI file export. No note re-generation, no MIDI echo of incoming performance events during playback, and no TRS/BLE output (existing ports are input). Shared MIDI channels are allowed for nonoverlapping pitches; ambiguous simultaneous identical channel/pitch notes are rejected before pattern playback or at song row preparation. On congested USB queue the transport stops rather than silently dropping an event; queued Note Ons retain ownership until Note Off can be queued. Disconnection stops MIDI-enabled playback; delivery to a disconnected external instrument cannot be guaranteed. Generated MIDI clock and external synchronization are not yet implemented. Output mode is a global session setting, not yet persistent. Native USB/DAW verification remains pending.
