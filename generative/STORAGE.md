# GENERATIVE musical storage prototype

The native full-rate generator/transport audit at d876c09 passed:
466,792 / 584,336 application bytes (117,544 free); main RAM 77,660 / 98,304;
pool spare 16,448. These are link measurements, not device CPU tests.

The portable database uses the tested STUDIO rolling COW sector store
and packed extents, with independent GDB1 root magic and typed pattern,
profile and song records. 73 physical sectors, 64 logical sectors, two
roots, seven spare data sectors, 256 KiB logical capacity including
object overhead. The candidate device region 0x97000..0xDFFFF is NOT
approved for writes: overlaps legacy projects/presets and needs an
explicit clean-install layout with backup, identity and ownership guards.
Application flash headroom is not part of this database. No hardware
writes, automatic formatting, or allocator binding yet.

Songs reference whole four-track patterns by ID with per-row repeat,
optional BPM override and transpose. ONCE/REPEAT via passes, LOOP via
loop flag. Song playback integration is pending; no realtime evolution.
This first codec limits a song to 1024 rows and 127 repeats per row;
active patterns to 256 notes per track, consistent with current workspace.
No fixed object count quota. Initial deletion rejects referenced patterns
rather than silently orphaning references; future UI can offer explicit
removal from all songs. Profiles are independent from stored note events.
Project/preset/kit objects, flash ownership, index, compaction, wear,
actual read/write timing, Web Library transfers and recovery UX remain
pending. Host fault tests simulate partial erase/program interruptions;
do not imply measured NOR durability on FM1.

## Song playback staging
The portable song player uses two caller-owned event images and a reusable decode buffer, with next-row foreground prefetch. Repeated patterns reuse the active image. Song BPM applies unless a row overrides it; transpose applies only to melodic tracks; drum notes retain exact GM assignments. No flash reads, regeneration or allocation in the audio consumer. Missing prefetch stops cleanly with an underrun error. The caller must serialize publication and prevent edits while playback is active. Initial tests exercise finite repeats, looping, tempo transitions, mute, transpose and read-free playback. The second event buffer and storage workspace are not yet linked into the device: RAM overlay/streaming and concurrency audit are required. Measured simulated capacity at 3ece9ce: 862 patterns of 64 short grid-aligned notes, no other objects, 262048 bytes used. All 21 interrupted-save cases recovered. This is a fixture result, not a guaranteed capacity for projects containing presets, kits, profiles and songs.

The portable song-player tests passed, including no audio-callback storage reads. The browser module wire.mjs now decodes GP1/GS1 directly and resolves static pattern/song MIDI timelines, following the C transport's BPM override, mute, transpose and drum-track rules. Finite song repeats export as saved; infinite LOOP exports one traversal by default, with an explicit finite pass count available. The export has a bounded note/tick budget to avoid unbounded browser allocations. Track routes must ultimately come from the active project (default routes are only test defaults). A C-generated fixture is used for JS parity. USB transfer UI, project routing persistence and MIDI import remain separate work.

## MIDI import prototype
Type 0/1 SMF note events can now be imported into GP1, with channel/track groups mapped to four destination tracks (explicit mapping required for more than four source groups). The browser encoder chooses the same adaptive per-track note representation as C. Exact 480-PPQN timing is preserved; nonrepresentable timing and fractional BPM require explicit rounding permission. Unsupported controllers, pitch bend, program changes and other non-note data require explicit lossy-import permission; warnings describe omitted data. No implicit track dropping. Tempo/meter changes, SMPTE timing, ambiguous overlaps, hanging notes and patterns exceeding native capacity are rejected. A single-pattern import pads trailing rests to a whole bar, explicitly reported. MIDI-to-song splitting and device transfer/UI remain pending. Regression round-trips a C-generated GP1 through both SMF types and back to identical GP1 bytes.

## Read-only native binding
A lean audit build now excludes inherited boot persistence entirely and denies every HAL flash erase/program via FL_RANGE_OK. The database probe uses only the known 1 MiB JEDEC IDs and bounds all reads to the candidate region; GDB1 roots must validate before any records are accessed. No automatic formatting, no legacy data import, no device-write test. HOME explicitly scans; SELECT browses actual pattern IDs with wrapping; SAVE loads the selected pattern into the inactive note bank (despite the button label, this audit operation never saves). PLAY uses the same committed transport image. A failed load leaves the previous pattern untouched. Loaded static patterns do not claim to retain a generation profile. The wire scratch occupies LOWBUF and the sector store main RAM. Full-rate target memory and host read-only regression must pass before expanding storage access. The screen is diagnostic only, not final UI.

## Native song bridge and memory reduction
Read-only full-rate native audit at 5de531e passed: 455,324 B application, 129,012 B free; 81,212 / 98,304 main RAM, 20,320 B pool spare, 21,432 / 28,672 LOWBUF. Transport events are now exactly 4 bytes instead of 6, with lossless tick/track/pitch/velocity packing (4 KiB saved for a maximum 2,048-event image). Native song staging reuses the existing event image and inactive generation note bank; one additional 8 KiB event image is allocated in the pool, 1,024 rows in main RAM, and the LOWBUF wire buffer expanded to 8,220 B. Original active pattern notes are retained and the event image is rebuilt on song stop or failed preparation. Foreground prefetch snapshots and publishes with short IRQ guards, without flash reads inside the audio consumer; a missed deadline stops safely. Diagnostic controls: HOME scans GDB1, SEQ switches pattern/song browsing, SELECT chooses existing ID, SAVE prepares a read-only object, PLAY starts/stops. After a song ends or is stopped, load it again before replay; this is an audit interface. All flash writes remain denied. Native linkage and device timing still need validation; the original full-rate cymbals remain selected.

## Guarded native save-as-new audit
Full-rate native song bridge linked at 8cc719e with 126,800 B application flash free, 12,724 B main RAM free, 12,128 B pool spare and 5,200 B LOWBUF spare. New audit save-as-new is admitted only on a CRC-verified, already existing GDB1 database. No format command and no installation packaging. HOME explicitly verifies/open; GLO+SAVE saves the active pattern as a fresh ID, never overwrites existing patterns. Existing SAVE alone loads. All erase/program requests must pass the narrow transaction callback plus a RAM flag set exclusively for the IRQ-disabled HAL operation, with the physical data range checked again inside the HAL. Legacy writes and all writes to other regions remain denied. Live input is suppressed while writing; COW interruption recovery is inherited from tested store. Hardware write behavior is not validated, and no actual FM1 writes have been performed. A deliberate clean-install ownership/format path, full object editing, and device testing remain required.

## Explicit blank initialization
Native guarded-save compile at 6fefbb0 passed with 122,100 bytes free in application flash and original full-rate cymbals. GLO+HOME on the audit screen now requests initialization, which checks the entire 299,008-byte candidate region for erased bytes (not just empty-looking roots), then programs only the first GDB1 root header and final commit marker. No sector erase is allowed during initialization. Existing valid databases, legacy data, read errors and interrupted partial initialization are refused; failed first initialization needs external recovery, never automatic erasure. Normal writes remain restricted to a verified existing store. Host tests inject failures at each of the three initial program operations, check no erase occurs, and verify refusal on nonblank media including the last byte of the region. This is a deliberately conservative blank-media path, not a migration installer: a separate explicitly confirmed backup/clean-install procedure for existing firmware data and unique firmware identity are still necessary. No hardware storage operations have been performed.

## Sound and project records
Blank initialization and full-rate native builds passed at aadf66d. GT1 independent sound records and GJ1 projects embed four sound snapshots, channel/level/pan/mute/transpose, and optional pattern/song/profile IDs. Separate sound preset changes do not affect project snapshots. FM6 single-voice data and 16-pad drum kits are stored explicitly. Referenced musical objects cannot be deleted until the project references are removed. Native parameter validation, applying sounds and routes, global FX/settings and portable dependency bundles remain pending. This is portable database code, not device-tested storage or a finished project export.

Native sound/project adapter: GT1 and GJ1 host storage regressions passed at 15fc482. Stopped native capture/load now validates exact parameter schema, native ranges and FM6 voice bytes, applies full drum kit, and preserves explicit mixer/routing. The audit browser cycles PATTERN/SONG/PROFILE/SOUND/PROJECT; GLO+SAVE saves fresh records except songs (editor pending), SAVE loads; sound applies to the selected track. Project load stages the referenced pattern and profile, checks every sound and requires voices to be quiet before committing; it remembers the song reference rather than starting playback. Pattern and song transport apply active track mute/transpose, with drum pitches untransposed. Projects reference already saved objects; unsaved changes are not automatically committed, and project-level FX/tuning and full dependency export are still pending. The temporary UI uses generic names and still needs a real project/track selector. No hardware tests or installer. Native builds and DSP snapshot regression must pass.

At 363c10e the native full-rate build linked successfully (115,840 application bytes free, 10,164 main RAM bytes free). The DSP snapshot test failed because the host fixture had not initialized the FM6 voice before capturing a factory OWN slot; the fixture now calls fm6_init like native startup and logs any remaining range mismatch. Validation remains strict. Retest pending.
