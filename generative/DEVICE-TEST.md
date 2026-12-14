# First physical GENERATIVE test (v0.1)

This is a development candidate, not a production release. Back up all existing FM1 content with the previous firmware's tools. Connect only one test device. Keep a known working recovery package and the vendor recovery method ready.

Extract the complete GitHub Actions artifact, open PowerShell in the extracted folder and run `py -m http.server 8000`. Open http://localhost:8000/ in Chrome or Edge. Confirm the backup, install, and do not unplug during the update. Stop playback and finish Web Library transfers before installation. Current GENERATIVE builds accept the standard M-UPGRADE handshake without local authorization, like other MASHINA firmwares. Only when updating from an earlier GENERATIVE preview that still requires local authorization, hold GLO and press OCT+ once before starting the browser installer. Subsequent updates need no shortcut. Resume uses the exact same package.

1. Verify startup name, version, USB identity and local/external MIDI sound. Check the four tracks and PLAY.
2. Use SCL and ENV to change generation rules, REC to generate and LFO to select actions. Check repeatability and note editing (ARP).
3. Only after verifying the previous backup: HOME scans storage; GLO+HOME initializes blank storage. If NONBLANK appears, REC opens the warning, release buttons, hold REC+SAVE three seconds. This erases the previous 292 KiB database region; it is not migration. An already valid GDB1 database must not be erased.
4. Save a pattern, profile, sound and project (SEQ type selector, GLO+SAVE). Reboot, HOME scan, SAVE load. Create a song via GLO+SEQ.
5. Open Web Library, enable MIDI, connect, backup, export MIDI, import a small pattern, refresh and load it. Check USB output modes (GLO page 3).
6. Report crashes, CPU load, audible glitches and any UI issues. Do not test physical power interruption during flash writes.

The package and loader tests are software simulations. Real hardware behavior, Bluetooth pairing UI and persistent hardware preferences remain unverified/unimplemented. No automatic restoration on boot.

Installer report: the live verification/writing request counter updates in place. The report retains stage transitions, final request totals, and errors. The activity bar is indeterminate until completion because request counts are not byte counts or reliable flash-write percentages. This is the convention for subsequent installer UIs.

### First physical feedback fixes
All panel buttons and keys use dim idle illumination; the selected page, held buttons/keys and active playback are bright. All pages show the selected T1–T4 in the title row; note editor footer also identifies the track. Accent color is crimson #ED4358. On EDIT 1/12 changing engine, factory kit or pad model cuts active voices of that track before applying the new sound, including one-shot tails, without waiting for release. Drum timbre edits also cut the edited track to ensure coherent kit changes. Melodic parameter edits no longer wait for complete silence. AC is available for kick, snare and three toms only; other supported pads switch between 808/909, with cowbell/shaker/clave currently 808-only. The dedicated host runtime regression exercises repeated kit/engine/model changes while notes are active. Real LED brightness, display fit, audio and timing require retest on device.

### On-screen navigation help
Every normal page now has a persistent small-font navigation footer: SELECT shows TRACK, ID (library), or ROW (song); ALGORITHM shows PAGE when there are subpages; PRESETS shows FACTORY (sound) or NOTE (note editor), otherwise --. Each parameter card shows its K number with EDIT when adjustable and -- for unused/read-only fields. During playback the editable fields are marked HOLD and the footer indicates controls are locked until playback stops. Note/row numbers remain visible alongside the navigation help. Verify readability on the physical 240×240 LCD; bar height is reduced to make room without reducing parameter value font size.

### Text and accent hierarchy
Normal titles, track indicators, parameter names and values, transport status and note/row numbers are white. Small encoder hints and ordinary control instructions are muted gray (#A0A0A0). Crimson (#ED4358) remains the gauge fill and is reserved in text for contextual extra actions and warnings. No change to the control assignments.
