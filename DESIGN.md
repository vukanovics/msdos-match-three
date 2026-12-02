# DOS 2D engine design

This specification consolidates the approved [Game Design Questions interview](https://chatgpt.com/share/6b1059d5-77e0-83eb-8ffe-2aea408641e2). See [GAME_DESIGN.md](GAME_DESIGN.md) for Slime Shift and [ROADMAP.md](ROADMAP.md) for delivery and verification.

## Scope and target (Q1–Q18, Q189–Q191)

Build a reusable, general-purpose 2D engine and ship a polished first game. The engine and game start in one repository, with a strict dependency from game to engine. Deploy to MS-DOS only. Keep platform-independent logic testable on development hosts without building a separate host engine. Modern tools and source asset formats are welcome. Runtime compatibility with the target hardware governs delivery. Keep genre-specific entities, boards, tiles, game rules and 3D outside the engine.

Target a 486DX2-66, 8 MB installed RAM including DOS and DPMI overhead, standard VGA and 60 rendered FPS in normal Slime Shift play. Budget the executable, DOS/DPMI, assets, framebuffers and audio early. The early 386DX-33/4 MB and 30 FPS proposal (Q2, Q8, Round 2) gives way to the later 486 target and explicit i486 build (Q16, Q106, Q189). The 386 is outside the approved release target.

The engine is a statically linked C library with one global instance. Q11 initially recommends game-owned control flow. Round 3, Q18 and the subsequent callback and quit contracts use an engine-owned main loop. Use the later model as the implementation baseline and record the earlier ownership conflict. Global game initialization returns success or failure. Global update, render and shutdown have distinct callbacks.

## API, execution and scenes (Q19–Q31, Q54, Q82–Q91, Q103, Q120–Q124, Q163–Q171)

- Use subsystem prefixes such as `engine_`, `scene_`, `gfx_`, `audio_`, `input_` and `asset_`. Keep internal structures and functions private. Use Boolean results for simple operations and explicit error codes for operations with multiple failure reasons. Report recoverable capacity exhaustion explicitly without growing pools. Programming contract violations trigger controlled fatal errors with source location and diagnostics, including in release. Debug builds also run expensive internal assertions.
- Use distinct small C structure types for opaque resource and channel handles, backed by a 32-bit value with 16 slot bits and 16 generation bits. Increment the generation on slot reuse to reject stale handles until wrap. Public integers cover coordinates, dimensions and counters. Use 16.16 fixed point for fractional engine values. Games may use floating point internally. Screen origin is top-left with +X right and +Y down. Coordinates are signed and rectangles are half-open.
- Run one main thread. Keep hardware interrupt handlers minimal, with synchronization owned by the engine. Perform mixing and input interpretation in the main context wherever practical. ISRs never allocate, log or call game code.
- Register scenes only at startup, each with stable ID, callbacks and game-state storage. Exactly one scene is active. A scene supplies load, update, render and unload callbacks. Reset scene-local game state on every load. Persistent game state belongs to global storage. Modals and pause menus live within the active scene.
- Run engine work, global game callbacks, then active-scene callbacks in that order. Update once per simulation tick and render once per presented frame. Drawing is restricted to render callbacks, with debug enforcement specified by Q54. Treat Q89's all-build contract validation as the general policy and document the enforcement cost and release treatment of phase checks before implementation.
- Process scene changes only after callbacks return, at a safe point. Copy transition arguments into a small fixed-capacity buffer at request time. Accept the first pending transition and explicitly reject further requests until it completes. Unload the outgoing scene before loading the incoming one. Invalidate scene resources, stop playback that references them and reset the scene arena. If destination loading fails, terminate with a descriptive error and restore hardware. Global assets and global audio may survive transitions.
- Defer quit until the current callback returns, then unload the scene, shut down the game and restore hardware. Centralize cleanup for partial initialization and controlled fatal errors. Restoration after unrecoverable crashes cannot be guaranteed.
- Keep the engine clock running during pause. The game chooses which state stops advancing. Scene loading suspends simulation time. Reset the accumulator after loading. During expensive loading operations, service the audio mixer between operations where practical and verify how well music continues.

## Rendering and palette (Q9, Q22–Q23, Q32–Q40, Q50–Q57, Q165)

Use 320×240, 256-color, four-plane Mode X. Support system RAM and VGA destinations through a common surface abstraction, with direct rendering to the off-screen VGA page preferred. Fully redraw every frame initially. Double buffer and flip at vertical retrace by default. Each page uses 75 KiB across four planes, leaving 106 KiB of 256 KiB for graphics assets. Verify actual memory layout and timing on hardware.

Expose immediate-mode drawing through opaque handles. Draw in call order, leaving sort policy to games. Hide page indices, VGA registers, memory addresses and planes from game code. Supply clear, pixel, horizontal/vertical and arbitrary lines, filled and outlined rectangles, sprites and bitmap text. Defer circles, ellipses and polygons. Arbitrary textured geometry and alpha blending are outside scope.

Support arbitrary sprite positions, transparency, horizontal and vertical flips, and palette recoloring. Generate scaled or rotated variants offline. Clip to screen bounds and to caller-defined smaller regions. Convert sprites to native planar layout offline and initially select the appropriate planes at runtime. Evaluate prealigned variants selectively after benchmarking. Frequently drawn VGA-resident sprites can use latch-based copies. The game can supply a residency priority, while the engine decides placement and falls back automatically to RAM when VGA is full. Both paths must produce identical pixels.

Games own palettes. The engine supplies manipulation for effects such as fades, cycling and flashes. Scenes can set a palette or retain the existing palette across a transition. Reserve a configurable index range for global assets and validate compatible shared values offline. Indices 0–31 shared and 32–255 scene-specific are illustrative. Index 0 is transparent in sprites and remains usable for opaque drawing. Use converted variable-width bitmap fonts with single-line drawing and text measurement. Games handle complex layout and wrapping. A built-in VGA font is optional for debugging. The debug overlay requires a small built-in bitmap font.

## Resources, storage and helpers (Q14, Q19–Q21, Q30, Q41–Q49, Q58–Q59, Q113–Q118, Q163–Q165)

- Allocate all heap-backed storage at startup. Use fixed-capacity pools and two linear arenas, global and scene-local. The game configures capacities with engine defaults for arena bytes, resource slots and mixer channels. Freeze capacities after initialization. Release assets collectively at their lifetime boundary.
- Load global assets only during game initialization. Load scene assets only during scene initialization, into preallocated storage. This narrows Q20's general runtime loading to scene setup. Reuse existing global handles on scene requests for the same asset and reuse current-scene handles for duplicate requests. Game save and settings file I/O is allowed during ordinary execution, using preallocated buffers. Serialization and data formats belong to the game.
- Use an offline Python command-line converter. Produce one uncompressed indexed archive per game and a generated C header of asset IDs instead of runtime string lookup. Index entries carry ID, offset, size and type. Accept explicit palettes or generate them from source images. Validate palette compatibility across assets drawn together. Keep archive compression deferred and transparent to the public API if added.
- Supply rectangle intersection, point containment and vector helpers. Games own collision response, physics and entity representation. Supply lightweight sprite frame sequences, configurable frame durations and looping, advanced explicitly by game code during simulation. Defer reusable UI until game experience justifies it.
- Supply a documented portable integer PRNG with explicit seed and state. Provide a simple INI-style parser using caller-owned storage for settings and overrides.

## Sound, input and timing (Q13, Q60–Q83, Q168–Q171)

**Audio.** Start at Sound Blaster 2.0 compatibility, unsigned 8-bit mono PCM at 22,050 Hz and auto-initialized DMA. Sound Blaster 16 uses a compatible mode. Defer native 16-bit and optional AdLib/OPL2. Read and validate `BLASTER`, allow startup overrides and avoid aggressive probing. Convert and resample audio offline. Use a fixed-capacity software mixer, default eight channels, configurable at startup. Allow play, stop, loop, per-channel volume and master volume via opaque channel handles. Defer playback position and pitch controls. Stereo panning and effects are outside baseline scope. Use a silent fallback with comparable public API behavior. Tracker music follows basic playback. Scene-local playback stops before resource release.

**Channel exhaustion.** Replace an eligible lower-priority sound and choose the oldest when eligible candidates have equal priority. A higher-priority playing sound is protected. Q66 does not settle eligibility when the incoming and playing sounds have equal priority, or the ordering of candidates at differing eligible priorities. Preserve those as API questions.

**Input.** Use a custom keyboard IRQ1 handler and the DOS mouse driver. Expose physical pressed, held and released state plus an ordered fixed-capacity event queue. Games map actions and implement repeat in simulation ticks. Support absolute mouse positions normalized to 320×240 and relative motion. Report mouse availability and leave requirements to the game. Defer joysticks. Draw the game-supplied software cursor last before present, with configurable hotspot and visibility. Deliver each transition once across catch-up ticks. On overflow, drop oldest events, record diagnostics and preserve physical state independently.

**Timing.** Use a PIT interrupt at about 1,000 Hz and preserve the BIOS tick cadence by accumulating PIT cycles. Use fixed-timestep simulation independent of rendering. Engine rate is startup-configurable and defaults to 60 Hz. Slime Shift and the release budget use 60 Hz. Use fixed-point render interpolation. Bound catch-up to a configurable maximum of five updates by default, discard excess accumulated time and count drops. Allow vsync to be disabled for debugging and benchmarking. Actual VGA refresh cadence requires measurement.

## Builds, diagnostics and distribution (Q92–Q112, Q119)

Use GNU Make, native development support and a version-pinned Containerfile compatible with Docker and Podman. The reported DJGPP GCC 14.2.0 toolchain should use C17 where supported and GNU17 where hardware extensions require it. Verify actual compiler mode, runtime library features and DOS/DPMI execution. Target `-march=i486`. Allow assembly for necessary hardware access or measured speedups. Minimize runtime dependencies and require each to fit CPU, RAM and allocation constraints. Offline tools may use third-party libraries.

Ship a self-contained DOS-style ZIP directory with 8.3 filenames. The interview's illustrative payload is `GAME.EXE` (statically linked), `GAME.DAT`, `CWSDPMI.EXE`, `README.TXT` and `LICENSE.TXT`. Allow an existing compatible DPMI host. The game creates persistent data as required. Use MIT for the engine. Game code and art may have separate licenses. Use 0.x semantic versioning and stabilize the engine API after a second game demonstrates reuse.

Use configurable severity-based DOS file logging with preallocated formatting buffers. Instrument rendered FPS, simulation ticks per second, update/render/mix/retrace times, sprite draws by path, system RAM and VGA use, dropped ticks, audio underruns, pool utilization and high-water marks. Provide an optional post-game debug overlay for FPS, frame timing, memory and underruns. The software cursor remains the final draw before presentation.

| Build | Contract checks | Expensive assertions | Logging | Counters | Optimization | Symbols |
| --- | --- | --- | --- | --- | --- | --- |
| Debug | Yes | Yes | Verbose | Yes | Low | Yes |
| Profiling | Yes | No | Limited | Yes | Full | Yes |
| Release | Yes | No | Errors | Disabled | Full | Stripped in distribution |

Use a minimal custom GCC/DJGPP test harness with assertions, test registration and machine-readable output. Support simulated time, scripted inputs and seeded replay. See [ROADMAP.md](ROADMAP.md) for emulator roles, pixel equivalence tests and physical verification.
