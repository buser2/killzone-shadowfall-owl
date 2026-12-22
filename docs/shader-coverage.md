# Shader coverage runs (OWL 1.3, plan row 0b)

Goal: grow the shipped shader list without waiting for players: start every chapter by itself, fly a free
camera through the level with god mode on, then export what the game's cache learned and merge it.
All of it runs on a **test copy** of the port (never a player's or Jan's folder); nothing is pushed or uploaded.

## Pieces

| Piece | What it does |
|---|---|
| `tools/shader_coverage.ps1` | Chapter runs. For each `chapter:section`: restores the copy's saves, sets `cheat_chapters=1`, `cheat_god=1`, windowed, starts the game, brings its window forward before every scripted press (scripted pad input is ignored while the window is in the background), walks title > campaign > Select chapter > chapter, waits for the level, then stays (`-Seconds`) or flies a route (`-Fly`), copies game.log, counts new shader keys, stops the game. A game that dies is started again (`-Retries`, default 2). At the end saves and settings.ini are put back and `recorded.gz` is written. |
| `GOW3_FLY_ROUTE=<file>` | The game flies the free camera by itself (F9 on, route, F9 off). Lines: `seconds right up forward yaw_rate pitch_rate [speed]`. `GOW3_FLY_DELAY` (default 8) seconds after the first camera update. game.log: `Fly route: started` / `finished`. Needs no window focus. |
| `GOW3_FLY_RECORD=<file>` | Writes whatever flies the free camera (keyboard, mouse, pad, a route) in the same format, a segment per quarter second. Fly a level once by hand: F9, WASD/QE/mouse (Shift fast, Ctrl slow), F9. The route replays relative to where the camera started, so record and replay from the same chapter start. |
| `tools/fly_route.py`, `tools/fly-routes/` | Makes a square-spiral route (`survey.route`: 115 s, 3 units/s, stays near the start; `spiral.route`: 10 min, 8 units/s, leaves a small level fast) and a 27 s test route. A blind spiral only covers what is near the start: real per-level routes come from `GOW3_FLY_RECORD`. |
| `scripts/shader_cache_export.py` | The new recipes of a test copy's cache as a list file (`recorded.gz`), the same file the launcher's Share my shader list makes. |
| `scripts/shader_list_import.py` | Validates and merges (see `docs/shader-list-merge-2026-12-20.md`): `--index full-locations.tsv` drops recipes whose shaders are not in the game files, `--locations-out` extends `warmup/ship-locations.tsv`. |

## An overnight run

```powershell
.\tools\shader_coverage.ps1 -GameDir E:\Games\KZSF-build\owl-test-13shaders -Fly tools\fly-routes\survey.route -Out E:\Games\KZSF-build\owl-tools\coverage-overnight
```
Then, with the repo's python (`-I`), merge `recorded.gz` into a new list and extend the locations:
```powershell
python -I scripts\shader_list_import.py <Out>\recorded.gz --out merged.list.gz --index E:\Games\KZSF-build\owl-tools\warmup\full-locations.tsv --locations-out ship-locations.tsv
```
Check the counts, copy both files over `warmup\`, run the tests, and play chapter 2 from a copy with an empty cache
(`user\ps4\cache` deleted) before keeping them.

## What the runs do not cover
Combat effects and enemy-specific shaders (god mode keeps the player alive, but nobody fights), later
sections of a chapter (only the start section is loaded), co-op and multiplayer, anything behind DLC.
Fly-throughs need per-level routes to leave the start area. Players' lists fill the rest.

## Measuring a list (OWL 1.3, second pass)

`tools\shader_ab.ps1` compares shipped lists by what one fixed flight costs, on a fresh cache each time:
the list goes into the test copy's `warmup\`, the cache is emptied, the chapter is started by
`shader_coverage.ps1` and flown with `tools\fly-routes\survey.route` (115 s), and `tools\shader_metric.py`
reads `game.log`:

| Column | Meaning |
|---|---|
| `new_keys_in_play` | pipelines the cache gained during play, beyond what the start-up seed wrote: each one was compiled while playing |
| `waits`, `wait_ms`, `worst_wait_ms` | draws that waited for a compile, the time they waited, the longest wait (the game's own "Shaders:" lines, summed over the flight) |
| `skipped` | draws skipped while compiling |
| `slow_secs` | one-second windows whose 99th percentile frame time is above 25 ms, out of `secs` |
| `p99_max`, `fps_min` | worst 99th percentile and lowest FPS of any window |

`tools\shader_sweep.ps1` starts every section of every chapter (chapter select, right = next section) and
flies a short route in each, so the cache learns more than each chapter's first section.

### Making the chapter select reliable
Three things made the scripted menu walk start the prologue instead of the chapter (found by
`-MenuShots`, a screenshot after each menu step, and `-MenuProbe`, which sends tokens on the campaign page):
the title screen is skipped in some starts (a press meant for it then starts "Start a new Campaign");
a mouse pointer resting on the game window moves the menu's highlight to the row under it; and a press
during a slow transition is lost. The script now looks at the pixels where "Start a new Campaign" is lit
before pressing, parks the pointer in a corner of the primary screen before every press, waits for smooth
frames between steps, and treats a game that loaded the prologue for another chapter as a failed try.

## Which recipes depend on the GPU (audit)
A pipeline recipe holds the game's own values: guest depth and colour formats (`z_format`, `data_format`,
`num_format`), blend and write state, sample counts, the program and permutation hashes of its stages. The
Vulkan formats are resolved when the pipeline is built *here*: `Instance::GetSupportedFormat` for the depth
and colour attachments of the pipeline and, the same function, for the images the game draws into, so a
pipeline and its target cannot disagree on this GPU. The shaders are rebuilt on the player's GPU with the
player's own `Shader::Profile`; the list's profile is only used to decide whether the recorded SPIR-V hashes
can be compared. What is left that depends on the GPU:
* a vertex layout in the key (`vertex_buffer_formats`) on a GPU without dynamic vertex input: such recipes
  are skipped by the seed (counted as "need this GPU's vertex layout");
* a stage whose shader the driver or recompiler cannot build here: the recipe is skipped (counted as "need a
  shader that could not be built here"); a shader that ends the process is left out from then on (`CrashGuard`);
* a pipeline the driver refuses at preload: logged and counted in the preload's "N of M", the draw compiles
  later as before.
The seed prints "pipelines left out: ..." with the three counts. Not tested on AMD or Intel hardware.


## The 1.3 list: sweep, measurements, limits (2026-12-22)

**What shipped.** `warmup/variants.list.gz`: 9,433 shader variants and 12,156 pipelines, 753,246 bytes
compressed (list B before the sweep: 8,464 V / 10,501 P, 660 KB; the 1.2.0 list: 3,662 V / 3,467 P, 276 KB).
`warmup/ship-locations.tsv`: 290 game files, 5,592 shaders, 195,740 bytes. The sweep added 810 variants and
1,476 pipelines (all `recorded.gz` of every sweep and flight merged by `shader_list_import.py` with
`--index full-locations.tsv`: nothing dropped, nothing rejected). Offline check against the game files
(`warmup-build-test`): 9,276 identical, 3 identical with another descriptor guess, 0 spec mismatch,
0 SPIR-V differs, 0 faulted, 108 motion and 46 tessellation variants counted separately.
Issue #20 (an NVIDIA player, 1.2.0, 1,481 V / 1,827 P) was merged afterwards with the same tool and the same
`--index`: 159 new variants and 179 new pipelines (the rest was known; 0 dropped, 0 rejected), 84 new shader
locations; the offline check gained exactly the 159 variants (identical).

**New pipelines per chapter section** (the section sweep, `levels.tsv`; the cache already held list B):

| Chapter (level) | Sections reached | New pipelines per section |
|---|---|---|
| 1 prologue | 0-7 | 8, 38, 0, 4, 0, 0, 0, 0 |
| 2 behind_enemy_lines | 0-1 | 0, 5 |
| 3 the_cassandra | 0-5 | 0, 12, 60, 5, 48, 12 |
| 4 terrorist_attack | 0-3 | 11, 77, 70, 29 |
| 5 across_the_wall | 0-7 | 0, 194, 58, 14, 57, 19, 26, 0 |
| 6 escape | 0-5 | 0, 264, 198, 22, 16, 8 |
| 7 the_spire | 0-7 | 5, 3, 3, 15, 10, 24, 0, 0 |
| 8 pyrrhus_deep | 0-4 | 7, 0, 19, 19, 15 |
| 9 pyrrhus_assault | 0-2 | 0, 11, 13 |
| 10 epilogue | 0-1 | 1, 0 |

**Measured flights** (115 s `survey.route`, empty cache, RTX 4090, `tools\shader_ab.ps1`):

| Chapter, list | Compile waits | Wait total | Slow windows | p99 max | FPS min |
|---|---|---|---|---|---|
| 2, old list A | 220 | 1,373 ms | 1 of 23 | n/a | n/a |
| 2, final list | 1 | 3 ms | 2 of 23 | 28.1 ms | 56.4 |
| 5, old list A | 242 | 2,022 ms | 1 of 23 | 114.7 ms | 49.7 |
| 5, list B (before the sweep) | 3 | 363 ms | 4 of 23 | 33.5 ms | 50.2 |
| 5, final list | 1 | 2 ms | 0 of 23 | 24.0 ms | 58.3 |

The list removes nearly all compile waits. It does not remove every slow second: the slow windows that remain in
list B's flights also occur with every pipeline kept ready, and match texture streaming and re-uploads in
`game.log`, not compiles. Say "fewer compiles", not "smoother".

**Start times** (4090, 32 GB): a fresh cache seeds in about 56 s (38.5 s reading the game files, 17.8 s writing),
then preloads in 19.5 s; a top-up of an older seed takes about 40 s once. Every later start preloads 14-20 s
(the launcher's "Precompile shaders at startup", default on). Warm cache, chapter 5:

| Start mode | Pipeline preload | Waits in the flight | Wait total | p99 (last window) |
|---|---|---|---|---|
| precompile on (default) | 19.7 s, blocking | 1 | 9 ms | 16.8 ms |
| precompile off (`GOW3_PRECOMPILE=0`) | none | 10 | 36 ms | 17.4 ms |

Off starts sooner and costs a few small waits when a pipeline is first drawn (the driver's binary cache answers in
about 1 ms each). Both held 60 FPS.

**What the automation could not reach.** Sections stop where the chapter select repeats the same section, so
chapters 2 (two sections), 9 (three) and 10 (two) may have more that the select never offers; the prologue
stopped at the limit of 8 sections (later ones give 0, they may be repeats of the start). Not covered at all:
combat with enemies (god mode, nobody fights), cutscenes, menus and the pause screen, other routes than the
115 s spiral from each section start, multiplayer and co-op, DLC, non-default settings (HDR, upscalers,
other resolutions). One shader (target 0x221480000, a 320 ms compile wait on list A and list B in chapter 5)
is on the final list through the sweep.

**GPU dependence.** Unchanged from the audit above: every recipe was recorded on an RTX 4090; seeds skip what a
GPU cannot build. 324 pipelines of the final list need a shader that could not be built here on this PC. Not
tested on AMD, Intel or a GTX 1070.
