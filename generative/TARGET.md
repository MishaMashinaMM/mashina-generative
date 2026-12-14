# Target development gate

The opt-in MASHINA_GENERATIVE_PLATFORM configuration reduces the actual track
array to four and the selectable engine list and dispatch table to ANALOG,
FM6, LOFI and hybrid DRUM (internal inherited ID 19). Retired IDs stay reserved
only to minimize invasive source edits; they are not valid user selections.
Unused inherited source and UI/storage paths have not been completely removed.
The old six-track configuration remains available for comparison tests.

The target audit compiles a full reference-layout application with BLE enabled,
plus the separately compiled 808/909 kernels. This is a sizing exercise, not
a valid GENERATIVE flash layout. It uploads only text measurements, not an
application binary, updater or installer. Packaging remains disabled.
Actual procedural transport/generator, native project format and UI are not
yet integrated into this target application, so its measurements are not
final capacity or hardware performance claims.

The first four-track host regression passed after adapting MIDI ownership and zones. Native link at 5d9e306 exceeded the real XIP slot by 148564 bytes. Retired engine callback pointers are now pruned in the restricted configuration, while legacy metadata and helpers remain temporarily available for old UI paths. If strict linking fails, CI attempts an oversized **diagnostic-only** link with a separate temporary script, lists the largest retained symbols, removes the diagnostic ELF and still fails the target gate. The actual linker map and package limits are unchanged.

The retired callback pruning recovered 19128 bytes (strict link still over by 129436 bytes). The diagnostic link measured three 44.1 kHz mu-law samples totaling 110549 bytes, as well as inherited lyric data and old UI/storage paths. An independent audit-only 22.05 kHz sample profile now applies a 63-tap anti-alias filter before decimation, retaining approximately the same sample durations and playback pitch. Full-rate reference assets remain the default for host checks. This compact profile sacrifices upper-treble bandwidth; listening and target timing tests are needed before choosing it for production. The strict XIP limit is unchanged. More obsolete UI/storage and lyric code must be removed regardless of the cymbal profile.

The compact sample regression passed; exact flash saving 55,274 bytes, strict target link still exceeded XIP by 74,160 bytes. Retired VOICE initialization, text pronunciation and lyric generation are now compiled out of the four-track platform, leaving compatibility stubs for unreachable inherited UI calls. To distinguish necessary DSP/HAL resources from legacy UI/storage resources, CI also measures two explicitly non-installable lean configurations (full-rate and compact cymbals). These exclude the old interactive UI, old editor/OTA, reference-library/project layout, autosave/song polling and UI LEDs. They retain the target audio path, four engines, BLE and USB/MIDI infrastructure. These are sizing baselines, not feature-complete builds, not a decision to drop Web Library, OTA, storage or UI functionality. A new GENERATIVE interface and storage protocol must replace the removed roots before any installer is enabled. No real flash map changes or binary publication.

Lean native full-rate baseline at 196382a: 460,228 / 584,336 B application (124,108 B free), static RAM 52,604 / 98,304 B, pool spare 16,448 B, LOWBUF 15,252 / 28,672 B. Compact baseline 404,968 B. Full-rate cymbals are the preferred development target; keep compact as a sizing comparison. The new bounded active workspace stages 256 notes per track in two banks and 2,048 playback events, placed in ordinary static RAM rather than the tight pool. These are provisional RAM limits, not persistent pattern capacity. Lean target builds now include actual foreground generation and block-boundary playback via the existing events_block/voice allocator. Audit-only controls REC generate, PLAY loop/stop; K1 seed, K2 BPM, K3 density, K4 harmony; changes take effect on explicit generation. Live MIDI/key input is excluded during playback to avoid overlapping note ownership in the initial bridge. Panic and sound loads cancel playback. No actual device testing, new storage, finalized UI, or installer yet.
