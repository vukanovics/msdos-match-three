# Implementation roadmap

This roadmap consolidates the approved [Game Design Questions interview](https://chatgpt.com/share/6b1059d5-77e0-83eb-8ffe-2aea408641e2), particularly Q181–Q192. See [DESIGN.md](DESIGN.md) for engine contracts and [GAME_DESIGN.md](GAME_DESIGN.md) for the game.

## Before M0

Reconcile the existing MS-DOS match-three repository with the specification. The interview did not inspect that repository. Keep the repository and assess each component on its merits. Reuse proven VGA and hardware initialization code where it fits the architecture. Start the game early enough to exercise public engine APIs in vertical slices. A rendering slice is complete when the game can load and show a slime through the public API. (Q181–Q182)

Write automated tests first where behavior can be specified independently, especially board logic, clipping, resource handles, asset conversion and serialization. Hardware exploration can precede formal testing. Establish performance baselines early and optimize against measurements, with early optimization where hardware constraints require it. (Q183, Q185)

Version the README and build instructions, the three specifications, significant architectural decisions in `docs/adr/` and public-header contracts covering restrictions and ownership. Follow the approved specification during implementation. Raise contradictions or impractical requirements and propose amendments for review. (Q184, Q192)

## Milestones and acceptance

| Milestone | Scope | Acceptance |
| --- | --- | --- |
| M0 — Development infrastructure | Reproducible DJGPP toolchain, Makefile, native test runner, emulator automation and build configurations | One command builds the DOS executable. A separate command runs automated tests. |
| M1 — Engine foundation | Hardware initialization and restoration, startup allocations, logging, errors and engine lifecycle | Start and exit cleanly, including after deliberately induced initialization failures. |
| M2 — VGA renderer | Mode X, double buffering, palette, drawing primitives, planar sprites, clipping, flipping and screenshot tests | Supported render paths produce expected pixels across alignment and clipping cases. Establish a representative rendering baseline. |
| M3 — Asset pipeline | Python converter, archive, generated IDs, bitmap fonts, generational handles, arenas and VGA residency | A DOS consumer loads and renders converted assets through the public API. |
| M4 — Interactive engine | Fixed-timestep simulation, keyboard, mouse, software cursor and deferred scene transitions | A demonstration switches scenes, processes input and animates sprites independently of render speed. |
| M5 — Playable prototype | Board generation, shifts, matching, gravity, cascades, legal-move detection and reshuffling | A complete Endless loop with placeholder art is playable with mouse and keyboard. |
| M6 — Audio | Sound Blaster initialization, DMA, software mixing, channels and effects | Overlapping effects preserve gameplay operation. The game runs without sound hardware. |
| M7 — Feature-complete game | Classic, locks, scoring, progression, hints, menus, settings, saves and high scores | Both modes are fully playable, including save, resume and Classic game over. |
| M8 — Art and polish | Original slimes, reactions, particles, final UI, effects and tracker music | All intended presentation is in place and placeholder assets have been replaced. |
| M9 — Optimization and release | Profiling, compatibility, memory, regression testing, packaging and documentation | The release meets the measured targets and makes compatibility claims backed by the test evidence. |

Use the milestone order as the default. Independent work can overlap, such as native board tests during renderer development. Every milestone requires passing automated tests to advance. Document known failures explicitly. The approved source gives no exception procedure for known failures that affect a milestone gate. (Q186–Q187)

## Test strategy (Q92–Q103, Q183, Q187)

- Run platform-independent tests on native GCC and use the shared minimal harness under DJGPP as needed. Cover board rules and seeded replay, serialization, resource generations and lifetimes, clipping, and converted assets.
- Use DOSBox-X for automated functional and rendering tests. Run small DOS programs and compare captured VGA output against expected images or pixel values. Include all rendering primitives, all four horizontal sprite alignments, screen and custom clip boundaries, transparency, flips and RAM/VGA path equivalence.
- Use 86Box for hardware-oriented compatibility and performance investigation. Emulator results do not establish physical performance.
- Test partial startup failure cleanup, scene transition and quit ordering, and missing mouse or audio hardware. Exercise input queue overflow, catch-up behavior, resource exhaustion and mixer coexistence against the relevant engine contracts.

## Performance and compatibility checks

Benchmark synthetic rendering workloads representative of the game immediately after M2. Repeat after M5, M6 and M8. Compare rendering and simulation with audio enabled as soon as the mixer is integrated. (Q188)

| Check | Approved criterion or outstanding evidence |
| --- | --- |
| Reference system | Physical 486DX2-66, 8 MB installed including DOS and DPMI overhead |
| Simulation | Fixed 60 Hz |
| Normal gameplay rendering | Target 60 FPS, equivalent to 16.67 ms per frame. Measure actual VGA refresh and frame throughput. |
| Heap use | Zero runtime heap allocations after startup |
| DJGPP runtime | Verify C17 and GNU17 compiler modes, C runtime features and DOS/DPMI compatibility. |
| VGA and audio | Verify VGA and Sound Blaster timing, DMA and mixer performance together. Test continuity during scene loading as a best-effort behavior. |
| Compatibility claim | Require physical testing to claim verified 486 compatibility. Emulator-only releases may explicitly describe the scope of their testing. |

The illustrative 16.67 ms budget allocates 2 ms for simulation, 9 ms for rendering, 2 ms for audio mixing, 1 ms for engine overhead and 2.67 ms for retrace waiting or headroom. These are planning figures pending measurements. Verify zero heap allocations after startup, peak system and VGA memory use, the preserved BIOS tick rate, and the hardware restoration paths. Any mismatch between actual VGA cadence and the 60 FPS target requires measurements and, if the conflict affects the specification, a proposed amendment. (Q171, Q189–Q192)

Consider independent engine distribution after Slime Shift is finished and a second small game in another genre validates reuse (Q191). Q15 allows repository extraction when the second game begins. The interview leaves the extraction date open. API stabilization also follows validation by the second game (Q119). The interview suggests a brick-breaker as an example. (Q191)
