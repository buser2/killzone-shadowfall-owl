# shadPS4 catch-up log

OWL's renderer and shader recompiler (`gpu/shadps4`) are vendored from shadPS4 at b4e7ae7 (see
`VENDOR.txt`) and changed heavily since. Later upstream fixes are taken one commit at a time, in
upstream order, in small batches; each batch is one commit (or a short series) whose message lists
the upstream commits it adapts. Plan and per-commit predictions:
`owl-tools/research/SHADPS4-CATCHUP-MAP.md` (outside the repo); results per batch:
`owl-tools/research/SHADPS4-CATCHUP-RESULTS.md`.

## How a commit is taken

1. Clone upstream into a new empty folder (`git clone --filter=blob:none`); never run anything
   from it.
2. From the root of this checkout: `python -I tools/shadps4_pick.py <clone> <commit>`
   (`--dry-run` to see first, `--only <path>` for part of a commit, `--fork` for a commit of a
   Killzone fork whose paths are OWL's own). Each file is merged three ways (base = upstream
   before the commit, theirs = upstream after it, ours = OWL) and keeps its line endings;
   conflicts are marked `OWL` / `upstream`. Files outside the vendored set are listed, not
   touched (a `gpu/shim` edit may be needed).
3. A textual merge says nothing about meaning. Before keeping a commit, read it against OWL's
   code: several upstream fixes repair code that an earlier upstream refactor introduced, which
   OWL does not have (then the fix is wrong here, even when it merges and builds).
4. Build (`bash build.sh`), then the shader gate below, then a game pass.

## Shader gate (every batch that touches `shader_recompiler`)

`ninja -C out/gpu warmup-build-test`, then with the MSYS2 CLANG64 `bin` on PATH:

    out/gpu/warmup-build-test.exe warmup "<game folder>" [--out <folder for differing SPIR-V>]

It rebuilds every variant of the shipped list (`warmup/variants.list.gz`, 9,274 variants) from the
game files without a GPU and compares the SPIR-V with the recorded hash. Baseline (owl-1.3
47ca8be): identical 9117, other descriptor guess 3, spec mismatch 0, SPIR-V differs 0, faulted 0,
motion 108, tessellation 46. A batch must not add spec mismatches or faults; every new "differs"
needs an explanation, and a batch that changes SPIR-V needs a `ShaderBinaryVersion` bump (and new
recorded hashes in the shipped list before a release).

## Cache and list formats

The shader meta stores `Shader::InfoPersistent` raw and the shipped list records
`sizeof(Shader::RuntimeInfo)` and the `StageSpecialization` bytes of each variant. A pick that adds
a field to `BufferResource`, `ImageResource`, `Info` or `RuntimeInfo`, or inserts an enum value
that is stored in them (`SharpFetchPostOp`, ...), changes those formats: `ShaderMetaVersion` must be
bumped (every player's cache is rebuilt once) and a `RuntimeInfo` change makes the shipped list
unusable. `vk_pipeline_serialization.cpp` has static_asserts on both sizes so this cannot happen
silently. Such picks are kept for one batch that bumps the versions once.

## Batches

- B0 (tooling): `tools/shadps4_pick.py`, this log, the layout checks, `VENDOR.txt` lists the
  BP03-BP06 ports that were already in the tree.
- B1 (shader recompiler fixes that merge clean): 29 of the map's 37 taken; 8 left out because they
  repair code of upstream refactors OWL does not have, or change the cache formats:
  `4cbd23ef e754ce62 5ae2caf3` (need f6cd16e8, which lowers 1D images to 2D; 5ae2caf3 would
  build 2D coordinates for OWL's real 1D images), `2b9ca0d9` (needs the shared memory segments of
  4788f0b1), `41c0fca5` (needs the SharpFetch summary of c6b24ec1), `4ddaada8` (56 buffers: OWL's
  push constants with the motion and scene-size words would pass 128 bytes), `8bafaa5a 340f0780`
  (new BufferResource/ImageResource fields and SharpFetchPostOp values: shader meta format).
  Shader gate: identical 9117, differs 0 (no shipped variant's SPIR-V changes).
- B2 (GNM driver and command processor, one commit each so each can be reverted alone):
  e0cd957a SampleId on the KHR barycentric path (`spirv_emit_context.cpp`), 30d82c90
  sceGnmSetGsRingSizes / sceGnmSetupMipStatsReport (KZSF calls both; the mip stats buffer is now
  zeroed: texture streaming input, so watch texture sharpness), fec7684d compute ring offset reset
  on map, 9ac8b23b CLEAR_STATE defaults (`amdgpu/regs.cpp`), 3ab91d2b RELEASE_MEM interrupt
  select (`amdgpu/pm4_cmds.h`: INT_SEL 3 raises no interrupt). Left out: a099dce8 (IsExecuteError
  unused in OWL, conflicts), 2319a369 (KZSF never calls sceGnmComputeWaitSemaphore, conflicts).
  Files: gnmdriver.cpp/.h, amdgpu/regs.cpp, amdgpu/pm4_cmds.h, spirv_emit_context.cpp.
  Shader gate: identical 9117, differs 0. `--gpu amd` / `--gpu intel`: 9120 built, 0 faulted,
  spirv-val 0 failed.
- B3 (BlackPope215 fork AMD fixes, ShaderBinaryVersion 9): not on this branch. It is on
  claude/14-shadps4 for 1.4 (needs an AMD tester round and a re-recorded shipped list).
- B5a (VRAM / memory, the small part): 2338a06f sparse backing offsets in blocks (OWL had the
  bug: `Backing::SubRange`/`CanMergeWith` count blocks, `EnsureResident` stored bytes, so merged
  arenas could bind the wrong memory), texture cache GC mark floors (same marks for budgets of
  4 GB and up), GDS access recorded in `bound_buffers`; its integrated-GPU 2 GB budget floor in
  `vk_instance.cpp` is left out (policy change in the owl-131-lowvram area; image.cpp's part was
  already in OWL). 359234bb slot_vector bounds check, c01ae7e6 read-fault probe within its page
  (hand port to OWL's handler), 1ac65aa7 device-address flag on the sparse backing memory (hand
  port). Not applicable: bcf083f0 (OWL's page manager has no EnsurePages), 098292a2 (OWL never had
  the duplicate SynchronizeMemoryFromImage), 78a8a54d (OWL has no CMask path there).
  Files: buffer_cache/buffer_cache.cpp, texture_cache/texture_cache.cpp, renderer_vulkan/
  vk_rasterizer.cpp, common/slot_vector.h, page_manager.cpp. texture_cache.cpp's hunk sits next
  to owl-131-lowvram's Low VRAM marks (textual neighbours, no semantic clash: those replace the
  marks only in Low VRAM mode).
  Shader gate: identical, differs 0 (no shader code).
- B5b (garbage collector part 2: e6faa2e3 with its fixes 0918faa0 9c7b7382, plus eedf851a and
  99e33b7e): deferred. 17 files, about 50 conflicting hunks in texture_cache/buffer_cache/
  vk_rasterizer, the files owl-131-lowvram and owl-131-stall are changing now; port after those
  land, as one batch with an 8 GB / 4 GB test (GOW3_VRAM_LIMIT).

Safe set for 1.3.1 (this branch, owl-1.3 30974e1 + B0 B1 B2 B5a): build OK, 12 unit tests pass,
shipped list (9,433 variants) identical 9,276 / other guess 3 / differs 0 / faulted 0, AMD and
Intel profiles differs 0, spirv-val 0 failed (9,279 modules x 3). Game gate 2026-12-23 (RTX 4090,
chapter 2 1080p, owl-tools/catchup14/confirm.ps1): 60 FPS on and after the route like base, same
seeding, no new errors.log kinds, screenshots the same. Results: owl-tools/research/
SHADPS4-CATCHUP-RESULTS.md.
Note: `pipeline-binary-cache-test` fails its temp-folder save when run from a shell that sourced
`msys2-env.sh`; run it from a plain shell (only the CLANG64 `bin` on PATH).
