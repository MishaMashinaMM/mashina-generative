# STUDIO persistent storage — first audit and reference model

## Physical geometry (existing firmware sources)
Sources: firmware/hal/fm1_flash.h FL_DATA/FL_OTA/FL_GLOB/FL_AUTO/FL_VBANK,
firmware/src/storage.c legacy map, firmware/app.ld and tools/fm1pkg_make.py.
The main NOR data region is [0x97000,0xE0000): 73 x 4096-byte sectors =
299008 bytes (292 KiB). It currently holds legacy project, preset, song
and other data; it is NOT empty on installed devices. STUDIO must own a
distinct format and require explicit backup/format at installation.
Keep OTA staging 0xE0000–0xE4FFF, autosave/voice-bank margin 0xE5000–
0xE7FFF, stock VM backup from 0xE8000, globals 0xFC000–0xFEFFF and
other reserved ranges out of the new storage allocator. Do not assume
unused application flash is persistent storage. Native probe compiled
397480/551568 application bytes; 59104/98304 main RAM, 43200 pool spare,
20992 LOWBUF spare; these figures exclude restoration of essential
features. RAM regions have separate purposes and are not additive
guaranteed free heap.

## Preferred candidate: rolling sector copy-on-write reserve

User decision: maximize musical data capacity, reduce or eliminate the full
second bank. Retain the dual-bank model below as a comparison, not the
selected direction.

73 sectors total: two alternating root/metadata sectors (8 KiB), 71
interchangeable data sectors (284 KiB). Up to 64 mapped logical sectors
(256 KiB), leaving seven physical sectors (28 KiB) for new versions.
The seven spare sectors rotate; they are not a fixed second bank.
Reserve 8 KiB of logical capacity for evolving allocator/directory/settings
overhead, yielding 248 KiB planning content budget (253952 bytes).

Root stores generation, logical-to-physical mapping with per-sector CRCs,
and a pending motif-deletion ID. Root CRC and last-written commit marker.
Write and verify replacement sectors first, then commit alternate root.
No active mapped sector erased before root commits. Reclaim unreferenced
sectors only after commit; orphan writes are safe to reuse after restart.
At full allocation, at most seven replacement sectors per transaction;
larger edits must be refused or redesigned into bounded transactions.
No claim of arbitrary-sized atomic rewrites. Use packed variable-sized
records, not one sector per motif. The first packed-object C implementation is described below; bounded compaction and optional indexing now exist; HAL integration
and final allocator optimization remain open.

Cascade deletion may span every sector. Commit a pending deletion ID
in root, immediately hide that motif and all its occurrences in every
reader (library, length/usage calculations, playback, export, backups).
Clean physical references and motif record incrementally in <=7-sector
transactions; after verifying no stale references remain, clear pending
ID. Prohibit ID reuse, additional deletes or incompatible writes until
cleanup completes. Recovery resumes cleanup; the motif is logically gone
from the first committed barrier. This avoids requiring the entire
database to fit a transaction. Probe exercises reference filtering and
cleanup only, not full object directory integration.

Root sectors may become wear hotspots; investigate append-only root
slots or rotating roots before production. Old root is not a full
historical backup once unreferenced data sectors are reused. Model
protects interrupted saves, not arbitrary media failures. Real flash
geometry, write safety, partial erase behavior, full-pool operation,
read scheduling and timing still require device verification.

### Revised planning capacities

Same metadata estimates as below (32 B/motif, 512 B/song, 4 B/ref):
| motifs | songs | references | notes @ 4 B | @ 5 B | @ 6 B |
|---:|---:|---:|---:|---:|---:|
|512|12|4608|53248|42598|35498|
|1000|16|6144|47296|37836|31530|
|1000|24|9216|43200|34560|28800|

Host test: python3 studio/storage_cow_probe.py. Exercises full logical
pool, generation wrap, changes to up to seven logical sectors, oversize
rejection, interruption checkpoints, retry, root corruption immediately
after commit, and cascade across all 64 logical sectors. Does not write
device flash. 248 KiB is an estimate, not a measured packed-object capacity.

## Portable C core: first implementation

Files: store.h (transactional logical sectors, explicit read/erase/program
callbacks), objects.h (variable-sized packed records and free extents),
music.h (adaptive note encoding, song metadata, validation and deletion),
play.h (six independent streaming tracks and rational transport clock).

Host C test: tests/studio_core_probe.c, compiled with ASan and UBSan.
First successful run (49107360281) measured 1000 two-bar motifs of 32
short grid-aligned notes each, 16 songs with 64 refs per track (6144
references), in 46 mapped sectors (184 KiB). 12-byte extent headers,
20-byte motif headers and provisional 68-byte song headers (name, BPM,
six tracks' counts, MIDI channels, transpose, mute, preset, volume, pan).
This is not the final patch/FX representation. 4-byte notes in fixture;
arbitrary performance may use 5 or 6 bytes. 4464 bytes store state and
2456 bytes player state on 64-bit host, excluding stack, caller encode
buffer, editor/REC state and I/O queues. 256 independent note-off slots;
not a synth polyphony promise. Overflow stops playback explicitly.

Tests verify six-track playback, starts within a motif (note chase
with fresh attack), MIDI channel and transpose, note-off before note-on,
exact clock over 1000 1-ms advances, automatic length, overlap rejection,
motif extension rejection, restart during cascade cleanup and safe ID
reuse. 21 injected partial erase/program failures in a single-object
save each recover and permit retry. No actual FM1 writes.

Deletion barrier hides ID immediately; cleanup now zeroes up to 64
reference IDs per durable transaction within a single logical sector,
then frees motif and clears barrier. Zero-ID tombstones excluded by
validation and playback; sm_compact_song reclaims them with canonical
counts and unchanged positions. Free spans coalesce on allocation.
so_compact_step moves one adjacent object into preceding free space,
atomically preserving ID/payload and shifting the hole to its end.
Caller supplies bounded record scratch. Large moves can still fail
because of scratch or transaction size. No automatic compaction
scheduler yet; only compact while stopped. so_measure provides actual
logical used/free/largest extent and object counts. At
full pool, seven physical spare sectors bound atomic replacement size.
C store open checks root and sector CRCs, rejects unknown layout, never
autoformats. No real flash HAL bindings. Do not connect to FM1 until
root wear, fault injection, device read latency and write guards audited.
Optional caller-owned sorted index uses 6 B per entry, 16-bit aligned
offsets, binary lookup; partial index falls back to scan and never caps
object count. Invalidate after any commit or reopen; rebuild outside
audio timing path. Each motif iterator now buffers up to 128 bytes.
Host CI 49108217912: motif 040 lookup 40 -> 1 backend read; 200-note
fixture decoded in 8 reads; compaction passed 21 injected partial
erase/program fault positions, 40 moves, largest extent 225632 ->
228080 B. Store/player 4472/3248 B on 64-bit host (excluding optional
index, scratch for object moves, stack and recording state). Actual
device latency not measured. No direct flash reads in audio ISR;
target integration must serialize reads/writes and handle deadlines.
Playback stops on generation change.
No recording engine, UI, external MIDI output or synth sink binding yet.

The native compile workflow additionally builds a separate JieLi
sequencer-core object, intentionally not linked into the playable image.
Final flash audit should maximize usable persistent storage, including
possible application-slot reclamation only after packaging/OTA audit.
GLO STORAGE page to show used/free bytes, motifs, songs and note count.

## Earlier dual-bank comparison (NOT approved flash write map)
- A: [0x97000,0xBB000), 144 KiB.
- B: [0xBB000,0xDF000), 144 KiB.
- Spare: [0xDF000,0xE0000), 4 KiB (reserved, no use yet).
- Budget 136 KiB logical content within either bank, allowing 8 KiB
  per-bank margin for evolving format, settings, bookkeeping and recovery.
  Metadata assumptions below are estimates, not fixed preallocated quotas.
- Commit whole database snapshot to inactive bank, CRC covering generation,
  length and payload, verify complete data, commit marker written last.
  On boot choose valid newest generation using wrap-aware comparison.
  Keep old bank intact until next transaction; do not erase active bank.
  Cascading motif deletion and song cleanup committed in same generation.
  Stream snapshot generation with bounded scratch, not 144 KiB in RAM.
  Never do erase/program during recording or playback. Edits stay volatile
  until successful save. Reject out-of-space before writes. Warn on
  unrecognized existing format; never silently format or migrate.
- Hardware HAL has 4 KiB erase and <=256 B program pages. Reference model
  does not test electrical failures, NOR busy time, endurance, arbitrary
  partial sector erase, or bootloader/update interactions. Full-snapshot
  save is deliberately conservative but potentially slow and write-heavy;
  evaluate sector-level journal/compaction or incremental copy-on-write
  before production. Do not enable persistence until protection and
  installation policy are validated. Do not promise 292 KiB usable.

## Note and occurrence encoding
Initial 4/4, 480 PPQN, 1–32 bars; max motif length 61440 ticks.
Fixed note: absolute start u16 + duration u16 + MIDI pitch u8 + velocity
u8 = 6 bytes. Sorted alternative: delta start varuint + duration varuint +
pitch/velocity = often 4–5 bytes; select shorter encoding per motif, so
never above 6 B/note overall. No CC events, no note-off duplicates.
Duration bounded by motif end in this model (recording boundary policy
still to be finalized). Exact MIDI timing retained. Empty motifs valid.
One occurrence = zero-based start bar u16 + motif ID u16 = 4 bytes;
track implicit from list. ID zero invalid. No repeat modifier, no
per-reference transpose/velocity. 16-bit fields are encoding limits, not
promised UI capacities. References validated for existence and overlap.
No fixed slot reservation; directory overhead grows with object count.
Stable IDs for live objects; recycle only after all references deleted
and transaction committed, never renumber other objects.

## Earlier dual-bank capacity examples
136 KiB planning budget = 139264 bytes. Model 32 bytes metadata per motif,
512 bytes per song including compact instrument/mixer data, and 4 bytes
per occurrence. These metadata sizes require confirmation against final
patch representation; global settings and format overhead in margin.
Examples use 6 tracks x 64 references per song, not a per-song limit.
| motifs | songs | references | notes @ 4 B | @ 5 B | @ 6 B |
|---:|---:|---:|---:|---:|---:|
|256|8|3072|28672|22937|19114|
|512|12|4608|24576|19660|16384|
|512|16|6144|22528|18022|15018|
|1000|16|6144|18624|14899|12416|

512 motifs, 12 songs and 4608 occurrences fit at an average 32 notes
per motif even at 6 bytes/note, under these assumptions. 16 songs at the
same reference density trade some note capacity. A single 32-note motif
at 16 occurrences takes 192 + 64 = 256 bytes worst-case note/ref data,
versus 3072 bytes for 512 duplicated fixed-width notes (metadata excluded).
Actual capacity depends on note count/density, song count, patch data and
reference count; these are estimates, not firmware guarantees.

## RAM and playback strategy
Do not load the whole database in RAM. Immutable active snapshot in NOR,
small directory/index and bounded read-ahead buffers for up to six song
tracks. Recording/editor uses decoded notes for current motif; REPLACE
needs original (can remain on flash), last completed and current take;
undo needs separate delta or checkpoint. A 2048-note decoded 6-byte
buffer is 12 KiB, two takes 24 KiB; actual C layout and additional indexes,
live-note tables, scheduling queues and Bluetooth costs need measurement.
Do not set a 2048-note hard cap until RAM budget is tested. Never put
flash erase/program in audio ISR. Flash reads and storage scheduling
need device timing tests with BLE, USB and shared audio governor. Avoid
destructive changes to references while playback reads old snapshot.
MIDI export should expand occurrences on demand, not allocate a linear
copy of a whole song in RAM.

## Host prototype
Run python3 studio/storage_probe.py. Tests randomized note round trips,
adaptive encoding bound, canonical variable integer validation,
arrangement conflicts and cascading deletion, CRC corruption, generation
wrap and simulated interruption after each erase/page-program operation
and each final marker byte. Snapshot payload in this probe is illustrative
serialization; complete on-disk object schema, firmware codec, directory,
write HAL, fault injection on real hardware and installer not implemented.
