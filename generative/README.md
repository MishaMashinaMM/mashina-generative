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
