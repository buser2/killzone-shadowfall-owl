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
