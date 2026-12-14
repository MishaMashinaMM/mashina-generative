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
