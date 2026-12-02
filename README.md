# Slime Shift

[**Play Slime Shift in your browser**](https://vukanovics.github.io/msdos-match-three/)
Slime Shift is a DOS puzzle game on the repository's Mode X engine. Shift a row
or column to connect groups of three or more slimes.

```sh
make              # Build the DOS executable and assets
make test         # Run native board and persistence tests
make test-dos     # Verify VGA pixels and audio in DOSBox-X
make package      # Build build/slime-dist/SLIME.ZIP
make web          # Build the playable browser version in build/web
```

Building uses DJGPP GCC 14.2.0, GNU Make, CMake and Python 3. Packaging also
uses zip. Extract the ZIP to a writable DOS directory and run `SLIME.EXE`.
[Controls and game options](games/slime/README.TXT) ship in the ZIP.

See [implementation notes](games/slime/IMPLEMENTATION.md) for tested behavior
and remaining engine and release milestones.

## Earlier Match Three prototype


*Heavily* vibe-coded. Created to test out different AI models.
I didn't read most of this code.
