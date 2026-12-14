# First physical GENERATIVE test (v0.1)

This is a development candidate, not a production release. Back up all existing FM1 content with the previous firmware's tools. Connect only one test device. Keep a known working recovery package and the vendor recovery method ready.

Extract the complete GitHub Actions artifact, open PowerShell in the extracted folder and run `py serve.py`. Open http://127.0.0.1:8000/ in Chrome or Edge. Confirm the backup, install, and do not unplug during the update. If GENERATIVE is already installed, stop playback and hold GLO while pressing OCT+ to arm update for 60 seconds before starting the browser installer. Resume uses the exact same package.

1. Verify startup name, version, USB identity and local/external MIDI sound. Check the four tracks and PLAY.
2. Use SCL and ENV to change generation rules, REC to generate and LFO to select actions. Check repeatability and note editing (ARP).
3. Only after verifying the previous backup: HOME scans storage; GLO+HOME initializes blank storage. If NONBLANK appears, REC opens the warning, release buttons, hold REC+SAVE three seconds. This erases the previous 292 KiB database region; it is not migration. An already valid GDB1 database must not be erased.
4. Save a pattern, profile, sound and project (SEQ type selector, GLO+SAVE). Reboot, HOME scan, SAVE load. Create a song via GLO+SEQ.
5. Open Web Library, enable MIDI, connect, backup, export MIDI, import a small pattern, refresh and load it. Check USB output modes (GLO page 3).
6. Report crashes, CPU load, audible glitches and any UI issues. Do not test physical power interruption during flash writes.

The package and loader tests are software simulations. Real hardware behavior, Bluetooth pairing UI and persistent hardware preferences remain unverified/unimplemented. No automatic restoration on boot.

Installer report: the live verification/writing request counter updates in place. The report retains stage transitions, final request totals, and errors. The activity bar is indeterminate until completion because request counts are not byte counts or reliable flash-write percentages. This is the convention for subsequent installer UIs.
