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
