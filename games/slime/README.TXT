SLIME SHIFT 0.1.0

Run SLIME.EXE from a writable DOS directory with SLIME.DAT beside it.
The supplied CWSDPMI.EXE provides DPMI when no host is already loaded.
Target: 486DX2-66 with 8 MB, VGA and DOS. Tested in DOSBox-X.
A DOS mouse driver enables mouse controls. Sound Blaster 2.0 and compatible
cards use the BLASTER environment setting. An absent card runs silently.

Play
  Rotate a row or column to connect three or more slimes of the same type.
  Corners count. Adjacency stops at the edge of the board.
  Drag any slime and release to snap. Or select with the arrow keys,
  hold Space while shifting with the arrow keys, then release Space.
  Escape cancels a shift. H shows a free hint. P pauses.

Modes
  Classic starts with three reshuffles. Locked slimes block their row and
  column. A deadlock spends a reshuffle or finishes the run if none remain.
  Endless has unlimited reshuffles and no locks.
  Every 50 removed slimes gains a level. Classic adds a lock at even levels
  when it can preserve a legal move and recovers a reshuffle at levels 5,
  10, 15 and so on, up to a maximum of three.

Progress and settings
  The game saves automatically once the board settles. Returning to the
  menu during a cascade resumes from the last completed stable board.
  Each mode has one save slot and keeps its own top ten.
  Use up/down to select a setting and left/right to adjust it.

Options
  SLIME --silent    Skip the Sound Blaster hardware
  SLIME --profile   Write SLIME.LOG on exit. F1 toggles the overlay.
  SLIME --no-vsync  Skip the VGA retrace wait for benchmarking
