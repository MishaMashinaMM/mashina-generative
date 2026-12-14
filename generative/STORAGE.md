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
