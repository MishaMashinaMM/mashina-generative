# MASHINA GENERATIVE — FM1 procedural composition firmware

Development baseline only. Not an installable GENERATIVE firmware.
Inherited MASHINA source, tools, assets and web code are not yet adapted.
Do not build or flash an inherited package as GENERATIVE.

## Agreed design
- Four freely assignable tracks; ANALOG, FM6, LOFI, and one unified DRUM engine.
- Sound presets and musical roles are separate; any track can be melodic or drums.
- Seeded, constraint-driven generation of bass, lead, pad, chords, arpeggios, counterpoint, texture and drums. OFF excludes a track from generation.
- No genres, no real-time evolution, no runtime randomness in composition playback.
- Static editable note events; generate, regenerate, mutate, vary and continue explicitly; support track locks.
- Global and per-track generation settings, coordinated harmony and rhythm.
- Profiles, presets, patterns, songs and projects; Web Library import/export and backups.
- Standard MIDI file import/export via the Web Library, reflecting the stored composition; internal or external MIDI playback.
- No storage compatibility requirement with other MASHINA firmware.

## Pinned source provenance
- [MASHINA main](https://github.com/MishaMashinaMM/mashina-fm1-fw/tree/4fa924f5e02b22511794c947bdbba99745171598): inherited sound engines, DSP, HAL, build and web infrastructure.
- [MASHINA STUDIO](https://github.com/MishaMashinaMM/mashina-synth/tree/be48559c220c2a59e785be0526dcacd40297b7a7): portable musical event, storage, recording and playback core under studio/ and selected host tests.
- MASHINA DRUMS is a future source for the unified percussion engine. No drum kernel imported yet.

The imported STUDIO core is intentionally unchanged: six-track and fixed 4/4 assumptions must be removed during adaptation. It is not wired into the inherited firmware. Native flash layout and device identity are not approved for GENERATIVE.

## Next milestones
Establish unique device/package/USB identity; prune engines and enforce four tracks; integrate the hybrid drum engine; audit CPU/RAM/flash; adapt the STUDIO musical core and persistent formats; implement/test the deterministic generator; then UI and Web Library. No deployment until device identity and storage isolation are verified.

Developed by Misha Mashina, based on JIANT by Juan Ignacio Antonucci and Felucca by Leo Kuroshita / Hügelton Instruments. GPL-3.0-only; see LICENSE, LICENSING.md and LICENSES/ for inherited credits and third-party notices.

## Web Library development preview
Open [web/generative-library.html](web/generative-library.html) from a local HTTP server (`py tools/serve_installer.py --directory .` from repository root) or HTTPS deployment (serve the repository root so module imports work). The new GN1 library lists, reads and uploads all five stored object types, exports dependency-closed `.generative` bundles, validates CRCs, restores to fresh IDs with reference remapping, and supports offline bundle browsing and MIDI import/export. Use a saved project for matching routing; otherwise the default route is explicitly identified. Backup is of saved database objects, not unsaved panel edits. Restore is additive and each object is transactional; a whole batch is not atomic. MIDI import is currently a single fixed-tempo/meter pattern. Native GN1 full-rate compile and regression tests passed at a91a6b9 (98,424 application bytes free). Device/USB verification, deployment, installation and remaining global settings integration pending.
