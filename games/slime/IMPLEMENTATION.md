# Implementation notes

## Engine lifecycle

The engine owns the callback loop, following the later interview decision.
The existing bytecode prototype has its own entry point. Slime Shift links to
the callback runtime, which reuses the repository's Mode X setup and PIT clock.
The engine checks draw phases and resource handles in every build.

The one global sprite archive starts with a versioned signature and VGA palette,
followed by indexed planar sprite entries. RAM supports all alignments, flips,
clipping and optional palette remapping. VGA placement uses priority hints.
The VGA latch path handles aligned sprites and falls back to RAM for other draws.

The mixer prefers a free voice. If full, it replaces the oldest voice among
the lowest strictly lower priority. Equal-priority effects keep playing.
Music uses a two-channel tracker pattern with offline-rendered instruments.

## Game and save format

A level requires 50 removals. Classic attempts one lock every two levels and
places it only if a legal move remains. Gameplay randomness uses seeded
xorshift32 and sprite effects use separate state.

Records have a magic, format version, type, payload length and FNV-1a checksum.
Numeric fields are little-endian. A run payload contains the slot mode,
36 cells with lock bits, score, removed total, PRNG state, level and remaining
reshuffles. The game validates the new temporary record before promoting it to
the primary filename and keeps the prior valid primary as a backup. Loading
uses the backup if the primary is missing or fails its envelope checks. A
completed Classic run writes a tombstone so normal resume respects game over.

## Roadmap status

The native tests exercise seeded board generation, L-shaped groups, wrap
movement, gravity, locks, reshuffles and persistence. The DOSBox-X fixture
checks real VGA pixels for the four X alignments, clipping, flips, primitives,
text and both sprite paths. It also checks deferred transitions, copied
arguments, and mixer startup with and without Sound Blaster 2.0 emulation.

The callback runtime delivers the features Slime Shift uses. The broader engine
roadmap still calls for scene-local arenas and resource lifetime tracking,
RAM drawing surfaces, an INI parser, configurable logging and expanded replay
and diagnostics. The clock uses the existing polled PIT counter rather than
a new 1 kHz timer ISR. The current build uses the installed DJGPP 14.2.0
toolchain and has not been verified in a version-pinned container. Physical
486 performance, memory, BIOS timing and Sound Blaster behavior remain to be
measured before claiming hardware compatibility.
