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
