#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds an OWL texture pack from a texture dump: kz_texextract's (read from the game files) or the
port's own (GOW3_TEXPACK_DUMP).

    python -I build_pack.py <dump dir> <pack dir> --texconv texconv.exe --upscaler realesrgan-ncnn-vulkan.exe
        [--preset quick|balanced|best] [--model realesrgan-x4plus] [--max-size N] [--limit N]

Presets:
  quick     colour textures up to 512 px, AI-upscaled 4x (2048 px at most)
  balanced  colour textures, AI-upscaled to 4096 px at most (the default)
  best      balanced, plus surface and material maps (normal maps, masks, gloss) enlarged 2x with a
            plain cubic resize: an AI photo upscaler invents values in them (Killzone's showed as
            wrong materials), a resize keeps every value the game stored

Colour textures are decoded to PNG in batches, the upscaler enlarges a whole batch per run (the
model loads once), and texconv encodes the results with a full mip chain on worker threads while
the next batch upscales. Textures the game keeps as BC1 stay BC1 (half the size of BC7).
index.txt gets "<key> <width> <height> <file>", the format the port's texture pack reads; keys of
views that start at level 1 (aliases.txt from kz_texextract) point at the same file. Built entries
are kept, so the script can be stopped and run again. Prints "progress <done>/<total>" lines.
"""
import argparse
import concurrent.futures
import os
import shutil
import subprocess
import sys
import time

from PIL import Image, ImageStat

# Vulkan format numbers (vk::Format) of the dumped textures.
BC1 = {131, 132, 133, 134}
BC2 = {135, 136}
BC3 = {137, 138}
BC4 = {139, 140}
BC5 = {141, 142}
BC7 = {145, 146}
SRGB = {132, 134, 136, 138, 146}  # colour for certain; the rest may hold data

PRESETS = {
    # name: (colour input limit, output limit, data textures too)
    "quick": (512, 2048, False),
    "balanced": (2048, 4096, False),
    "best": (2048, 4096, True),
}

BATCH = 24


def looks_like_normal_map(png):
    """Tangent-space normal maps (RGB around 128,128,255, or the BC3 'DXT5nm' layout with X in
    alpha and Y in green) do not survive a photo upscaler."""
    im = Image.open(png).convert("RGBA")
    im.thumbnail((256, 256))
    r, g, b, a = ImageStat.Stat(im).mean
    rs, gs, bs, _ = ImageStat.Stat(im).stddev
    if b > 190 and 100 < r < 160 and 100 < g < 160 and bs < 40:
        return True
    if r > 240 and b < 20 and 80 < g < 180 and 80 < a < 180:
        return True
    return False


def nearly_flat(png):
    im = Image.open(png).convert("RGBA")
    im.thumbnail((128, 128))
    return max(ImageStat.Stat(im).stddev) < 1.5


def dds_uniform(path):
    """True when a DDS file's first blocks are (nearly) all the same: a blank result. The AI
    upscaler and texconv's GPU encoder can return one without an error when the GPU runs short."""
    size = os.path.getsize(path)
    blocks = set()
    with open(path, "rb") as f:
        start = 148 if f.read(148)[84:88] == b"DX10" else 128
        # 64 samples spread over the whole file: a big texture can have a flat strip at the top.
        for i in range(64):
            f.seek(start + (size - start) * i // 64 // 16 * 16)
            chunk = f.read(4096)
            blocks.update(chunk[j:j + 8] for j in range(0, len(chunk) - 8, 8))
            if len(blocks) > 8:
                return False
        # The samples look flat: read the whole file before calling it blank, since a mostly black
        # texture with a few small details (a thin light strip) can miss every sample.
        f.seek(start)
        while chunk := f.read(1 << 20):
            blocks.update(chunk[j:j + 8] for j in range(0, len(chunk) - 8, 8))
            if len(blocks) > 8:
                return False
    return True


def run(cmd):
    flags = subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                            creationflags=flags)
    if result.returncode != 0:
        raise RuntimeError(f"{os.path.basename(cmd[0])} failed ({result.returncode}): {result.stdout[-400:]}")


def target_format(fmt):
    if fmt in BC5:
        return "BC5_SNORM" if fmt == 142 else "BC5_UNORM"
    if fmt in BC4:
        return "BC4_UNORM"
    if fmt in BC1:
        return "BC1_UNORM"
    return "BC7_UNORM"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("pack")
    ap.add_argument("--texconv", required=True)
    ap.add_argument("--upscaler", required=True, help="realesrgan-ncnn-vulkan.exe")
    ap.add_argument("--preset", choices=sorted(PRESETS), default="balanced")
    ap.add_argument("--model", default="realesrgan-x4plus")
    ap.add_argument("--max-size", type=int, default=0, help="override the preset's output limit")
    ap.add_argument("--limit", type=int, default=0, help="stop after N new textures (tests)")
    ap.add_argument("--workers", type=int, default=2, help="parallel encoders")
    # Older switches, kept for scripts: --data/--normals turn the 'best' extras on.
    ap.add_argument("--data", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--normals", action="store_true", help=argparse.SUPPRESS)
    ap.add_argument("--scale", type=int, default=4, help=argparse.SUPPRESS)
    args = ap.parse_args()
    args.texconv = os.path.abspath(args.texconv)
    args.upscaler = os.path.abspath(args.upscaler)
    in_limit, out_limit, data_too = PRESETS[args.preset]
    if args.max_size:
        out_limit = args.max_size
    data_too = data_too or args.data or args.normals
    models = os.path.join(os.path.dirname(args.upscaler), "models")

    os.makedirs(args.pack, exist_ok=True)
    work = os.path.join(args.pack, "_work")
    if os.path.exists(os.path.join(args.pack, "complete")):
        os.remove(os.path.join(args.pack, "complete"))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    index_path = os.path.join(args.pack, "index.txt")
    built = {}
    if os.path.exists(index_path):
        for line in open(index_path):
            parts = line.split(maxsplit=3)
            if len(parts) == 4:
                built[parts[0]] = parts

    colour, data, skipped = [], [], {}

    def skip(reason):
        skipped[reason] = skipped.get(reason, 0) + 1

    for line in open(os.path.join(args.dump, "dump-index.txt")):
        parts = line.split()
        if len(parts) not in (6, 7):
            continue
        key, w, h, fmt, levels, name = parts[:6]
        w, h, fmt = int(w), int(h), int(fmt)
        if key in built:
            continue
        entry = (key, w, h, fmt, os.path.join(args.dump, name))
        if max(w, h) < 128:
            skip("small")
        elif fmt in SRGB:
            if max(w, h) > in_limit:
                skip("over the preset's input size")
            elif max(w, h) * 2 > out_limit:
                skip("already at the size limit")
            else:
                colour.append(entry)
        elif data_too and max(w, h) * 2 <= out_limit:
            data.append(entry)
        else:
            skip("data (not sRGB)" if not data_too else "already at the size limit")
    if args.limit:
        colour = colour[:args.limit]
        data = data[:max(0, args.limit - len(colour))]
    total = len(colour) + len(data)
    print(f"preset {args.preset}: {len(colour)} colour + {len(data)} data textures to build "
          f"({len(built)} already built)", flush=True)

    index = open(index_path, "a")
    done = 0
    started = time.time()

    def record(key, out_w, out_h):
        nonlocal done
        built[key] = [key, str(out_w), str(out_h), key + ".dds"]
        index.write(f"{key} {out_w} {out_h} {key}.dds\n")
        index.flush()

    def progress():
        rate = done / max(1e-6, time.time() - started)
        eta = (total - done) / rate if rate > 0 else 0
        print(f"progress {done}/{total} eta {int(eta)}s", flush=True)

    def encode(key, w, h, fmt, src, out_w, out_h, orig=None):
        sub = os.path.join(work, "enc_" + key)
        os.makedirs(sub, exist_ok=True)
        try:
            produced = os.path.join(sub, os.path.splitext(os.path.basename(src))[0] + ".dds")
            command = [args.texconv, "-nologo", "-y", "--ignore-srgb", "-f", target_format(fmt), "-m", "0",
                       "-w", str(out_w), "-h", str(out_h), "-if", "CUBIC", "-o", sub, src]
            run(command)
            # A blank result from a detailed source: encode again on the CPU.
            if dds_uniform(produced) and not dds_uniform(orig or src):
                # Data textures often leave alpha at zero, and the resize weights colour by alpha,
                # which turns every pixel black: resize alpha on its own. The CPU encoder (minutes
                # for a 4K BC7 texture) is the last resort, for a GPU that returned nothing.
                run(command[:1] + ["-sepalpha"] + command[1:])
                if dds_uniform(produced):
                    run(command[:1] + ["-nogpu", "-sepalpha"] + command[1:])
                if dds_uniform(produced):
                    raise RuntimeError(f"{key}: blank result")
            shutil.move(produced, os.path.join(args.pack, key + ".dds"))
            return key, out_w, out_h
        finally:
            shutil.rmtree(sub, ignore_errors=True)
            if os.path.abspath(src).startswith(os.path.abspath(work)):
                os.remove(src)  # an upscaled PNG: tens of MB each

    pool = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.workers))
    pending = []

    def collect(block):
        nonlocal done
        still = []
        for fut in pending:
            if block or fut.done():
                try:
                    record(*fut.result())
                except RuntimeError as error:
                    print(error, file=sys.stderr)
                    skip("failed")
                done += 1
                if done % 10 == 0:
                    progress()
            else:
                still.append(fut)
        pending[:] = still

    # Colour: decode a batch to PNG (the next batch is decoded while this one upscales), upscale
    # the batch in one run, encode on the pool.
    def prepare(start):
        """Decodes and sorts one batch; runs on its own thread, so it only returns what it found."""
        batch = colour[start:start + BATCH]
        bin_dir = os.path.join(work, f"in{start}")
        bout_dir = os.path.join(work, f"out{start}")
        os.makedirs(bin_dir)
        os.makedirs(bout_dir)
        try:
            run([args.texconv, "-nologo", "-y", "--ignore-srgb", "-ft", "png", "-f", "R8G8B8A8_UNORM",
                 "-m", "1", "-o", bin_dir] + [e[4] for e in batch])
        except RuntimeError as error:
            print(error, file=sys.stderr)
        todo, skips, as_data = [], [], []
        for key, w, h, fmt, src in batch:
            png = os.path.join(bin_dir, key + ".png")
            if not os.path.exists(png):
                skips.append("failed")
            elif looks_like_normal_map(png):
                os.remove(png)
                if data_too and max(w, h) * 2 <= out_limit:
                    as_data.append((key, w, h, fmt, src))
                else:
                    skips.append("normal map")
            elif nearly_flat(png):
                os.remove(png)
                skips.append("nearly flat")
            else:
                todo.append((key, w, h, fmt))
        return bin_dir, bout_dir, todo, skips, as_data

    decoder = concurrent.futures.ThreadPoolExecutor(max_workers=1)
    starts = list(range(0, len(colour), BATCH))
    upcoming = decoder.submit(prepare, starts[0]) if starts else None
    for i, start in enumerate(starts):
        bin_dir, bout_dir, todo, skips, as_data = upcoming.result()
        upcoming = decoder.submit(prepare, starts[i + 1]) if i + 1 < len(starts) else None
        for reason in skips:
            skip(reason)
            done += 1
        for key, w, h, fmt, src in as_data:
            pending.append(pool.submit(encode, key, w, h, fmt, src, w * 2, h * 2))
        if todo:
            try:
                run([args.upscaler, "-i", bin_dir, "-o", bout_dir, "-n", args.model, "-s", "4", "-f", "png",
                     "-m", models, "-j", "2:2:2"])
            except RuntimeError as error:
                print(error, file=sys.stderr)
        sources = {e[0]: e[4] for e in colour[start:start + BATCH]}
        for key, w, h, fmt in todo:
            big = os.path.join(bout_dir, key + ".png")
            scale = 4
            while scale > 1 and max(w, h) * scale > out_limit:
                scale //= 2
            # A missing or blank upscale (the source was not flat): a plain 2x resize instead.
            if not os.path.exists(big) or nearly_flat(big):
                skip("upscaler failed, resized")
                big, scale = sources[key], 2
            pending.append(pool.submit(encode, key, w, h, fmt, big, w * scale, h * scale, sources[key]))
        collect(False)
        # Keep at most a couple of batches waiting for the encoders.
        while len(pending) > BATCH * 2:
            time.sleep(0.2)
            collect(False)
        shutil.rmtree(bin_dir, ignore_errors=True)

    decoder.shutdown()
    # Data textures: a plain 2x cubic resize, values kept; no upscaler, so more encoders at once.
    pool.shutdown()
    pool = concurrent.futures.ThreadPoolExecutor(max_workers=max(1, args.workers) * 3)
    for key, w, h, fmt, src in data:
        pending.append(pool.submit(encode, key, w, h, fmt, src, w * 2, h * 2))
        if len(pending) > 64:
            collect(True)
    collect(True)
    pool.shutdown()
    index.close()

    # Views that start at level 1 use the same file.
    aliases_path = os.path.join(args.dump, "aliases.txt")
    added = 0
    if os.path.exists(aliases_path):
        with open(index_path, "a") as index:
            for line in open(aliases_path):
                parts = line.split()
                if len(parts) == 2 and parts[1] in built and parts[0] not in built:
                    _, ow, oh, f = built[parts[1]]
                    built[parts[0]] = [parts[0], ow, oh, f]
                    index.write(f"{parts[0]} {ow} {oh} {f}\n")
                    added += 1
    shutil.rmtree(work, ignore_errors=True)
    # Marks the pack finished (the launcher shows packs without it as unfinished).
    open(os.path.join(args.pack, "complete"), "w").close()
    progress()
    print(f"done: {done} processed, {len(built)} keys in the pack ({added} level-1 aliases); skipped {skipped}")


if __name__ == "__main__":
    main()
