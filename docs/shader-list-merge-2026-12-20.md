# Shipped shader list: merge of 20 Dec 2026 (OWL 1.3)

Recipes only (shader hashes, specialization, pipeline state), no game code, no compiled shaders.
Tool: `scripts/shader_list_import.py` with `--index` (the developer's full-locations.tsv from
`kzexport.py`) and `--locations-out` (extends `warmup/ship-locations.tsv`). Run with `python -I`.

Sources (public GitHub issues of buser2/killzone-shadowfall-owl, "Shader list" attachments, OWL 1.2.0):
\#6 (7 pipelines), #7 (3655), #8 (2669), #10 (2551), #12 (5995), #13 (2873), #15 (478), #16 (598),
\#17 (259, and a second file of 765 pipelines that is game version 01.00: rejected, see below), #18 (906).
Issue #9 has no list (a log in the text).

| | before | after |
|---|---|---|
| V lines (shader variants) | 3662 | 8235 |
| P lines (pipelines) | 3467 | 10198 |
| `variants.list.gz` | 276,340 bytes | 638,026 bytes |
| `ship-locations.tsv` | 2119 rows in 59 game files | 5026 rows in 277 game files |

Not merged:
- 1379 lines of the #17 file `owl-shaders-2026-12-18_22-52-55.gz`: its header says game version 01.00, the
  shipped list is 01.81 (other game files, other shader hashes).
- 503 V and 549 P lines from the #12 list: their programs are not in the game files the index was built from
  (a DLC, a mod or another copy of the game), so no other PC could rebuild them.
- Variants and pipelines that other lists already had (merging by program + specialization, not by the
  players' own permutation numbers): the first, naive merge counted 7652 new V and 13362 new P; most were the
  same variants numbered differently, which made the game log "Cached permutation N of ... conflicts".

Test (copy of the 1.3 build, empty cache, RTX 4090): the seed wrote 8082 shaders and 9933 of 10198 pipelines in
15 s after 31 s of reading game files; chapter 2 played at 60 FPS with 1 short compile wait; no permutation
conflicts; errors.log only the usual lines.
