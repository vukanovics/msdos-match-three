# Slime Shift game design

This specification consolidates the approved [Game Design Questions interview](https://chatgpt.com/share/6b1059d5-77e0-83eb-8ffe-2aea408641e2). Slime Shift is a working title. Check availability before selecting a permanent name.

See [DESIGN.md](DESIGN.md) for the engine and [ROADMAP.md](ROADMAP.md) for sequencing.

## Game identity and release scope

Slime Shift is the first game for the reusable DOS engine. The later row-and-column design supersedes the initial classic swap-based proposal (Q3, Q5 and Round 2). Ship a polished loop with animated movement, matches and falling tiles, scoring and progression, menus, sound effects, high scores, keyboard and mouse support, and a physical 486 performance target. Gameplay rules belong to the game.

## Board and legal moves

The initial game uses a 6×6 board, 24×24 pixel tiles and six ordinary slime types identifiable by shape and color. Board logic supports dimensions up to a compile-time maximum. Moving a row or column rotates it circularly by the selected displacement, normalized modulo its length. Match detection uses orthogonally connected groups of at least three slimes of the same type. L-shaped groups count. Board edges terminate adjacency.

Generate a starting board with no existing matches and at least one legal move. A move must create a match to commit. Animate invalid moves back to their origin. Successful moves are permanent. The hint button visually indicates a legal row or column shift. The initial hint policy allows unlimited hints with no score penalty. (Q125–Q131, Q139, Q150–Q151)

## Input and resolution

Drag at pixel resolution and snap to the nearest tile position on release. Once motion reaches four pixels along the dominant axis, lock the drag to that axis until release. Multi-tile displacement is permitted. With the keyboard, arrows select a tile. Hold Space and press an arrow to shift its row or column. Release Space to commit, or press Escape to cancel an active move. (Q132–Q135)

Remove matching groups together, drop surviving tiles downward and refill from the top. Resolve new matches until stable. Block board interaction during resolution, including its animations. After stabilization, check whether any legal moves remain. Reshuffles use a short animation and must produce a board with no existing matches and at least one legal move. Clear all locks during a reshuffle. Preserve ordinary type counts when possible, with a fresh board as fallback. (Q136–Q140, Q174)

## Modes, locks and scoring

| Mode | Rules |
| --- | --- |
| Classic | Difficulty increases through locked slimes and limited reshuffles, with no time pressure. A deadlock consumes a reshuffle if one is available and ends the game otherwise. Board dimensions and core movement rules stay fixed across levels. |
| Endless | No escalating difficulty or game-over condition. Automatically reshuffle deadlocked boards without limit. |

Q149 refines Q140 by applying Classic's allowance to automatic reshuffles. The approved starting allowance is three, with one replenished every five levels and a cap of three stored. These three values are tunable. A locked slime blocks player shifts of its entire row and column. It can fall under gravity and can be removed as part of a normal match. Q148 and Q172–Q174 schedule locks after the ordinary-tile loop from Q141. Other special tiles, including explosives and oversized tiles, remain deferred. Timed and puzzle modes are outside the initial release. (Q140–Q141, Q147–Q149, Q172–Q175)

Score each connected group separately. The initial base formula is 10 × n × (n − 2) for a group of size n ≥ 3. Apply a shared multiplier for the groups in each resolution step, starting at ×1 and increasing by one per cascade. The base formula is tunable. Advance levels by number of slimes removed, independently of score. Preserve the board and show a short level-up animation once the cascade ends. The interview gives no per-level removal thresholds or lock introduction schedule. (Q142–Q146, Q148)

## Art, animation and audio

Create original, expressive slime pixel art, with a cohesive VGA palette and distinct personalities and animation styles. Examples from the interview include cheerful green, sleepy blue, grumpy red, excitable yellow, shy purple and curious pink. These are concept directions for original characters. Use continuous drag motion, grid snapping, invalid-move reversal, match disappearance, falling tiles, idles, level transitions, score popups and a fixed-capacity particle pool. Defer screen shake. Offer normal and fast animation speeds and measure durations in simulation ticks. Slimes can blink, look toward the cursor, squash during a drag and react to nearby matches. Cosmetic randomness uses separate PRNG state to preserve gameplay determinism. (Q152–Q155, Q178–Q180)

Provide distinct sounds for selection, snapping, invalid moves, matches, cascades, level-ups and menu interaction. Select progressively higher-pitched cascade sounds from variants generated offline. Music is optional for the first playable build. Include tracker-based music in the finished game. (Q156–Q158)

## Menus and persistence

Use separate main-menu, gameplay, high-score and game-over scenes. Settings can be a modal in the main menu or gameplay. Pause menus belong to gameplay. Persist master, music and effects volumes, animation speed and mouse sensitivity. Keep the ten best scores separately per mode, with initials and level reached. (Q160–Q162)

Automatically save stable boards. Maintain one slot per mode and confirm before a new game overwrites an unfinished run. Save the board, score, level, progression counters and gameplay PRNG state. Explicitly serialize fields with a format version and checksum. Write and validate a temporary file and retain a backup of the previous save where possible. The interview lists minimum save contents. The complete save schema and recovery rules still need specification. (Q159, Q176–Q177)

## Values and follow-up decisions

The 6×6 board, six ordinary types, 24×24 tiles and four-pixel drag threshold are approved initial design values. The scoring formula, Classic reshuffle allowance and animation pacing are explicit tuning areas. Progression thresholds, exact lock placement and frequency, and final animation timings have no approved values. The match rule, move legality, input behavior, mode rules, save policy and original art direction are gameplay requirements.
