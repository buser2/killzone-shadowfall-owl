#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Builds an OWL texture pack from textures the game dumped (GOW3_TEXPACK_DUMP).

    python -I build_pack.py <dump dir> <pack dir> --texconv texconv.exe --upscaler realesrgan-ncnn-vulkan.exe
        [--model realesrgan-x4plus] [--scale 4] [--max-size 4096] [--limit N] [--normals]

For each <key>.dds in dump-index.txt: texconv decodes it to PNG, the upscaler enlarges it 4x
(2x past --max-size / 2), texconv encodes the result with a full mip chain (BC7 colour, BC4 single
channel; BC5 normal maps only with --normals, 2x), and index.txt gets "<key> <width> <height> <file>",
the format the port's texture pack reads (texpack\\<name>\\index.txt next to settings.ini).
Already built entries are kept, so the script can be stopped and run again.
"""
import argparse
from PIL import Image, ImageStat
import os
import shutil
import subprocess
import sys

# Vulkan format numbers (vk::Format) of the dumped textures.
BC1 = {131, 132, 133, 134}
BC2 = {135, 136}
BC3 = {137, 138}
BC4 = {139, 140}
BC5 = {141, 142}
BC7 = {145, 146}
SRGB = {132, 134, 136, 138, 146}  # colour for certain; the rest may hold data


def looks_like_normal_map(png):
    """Tangent-space normal maps (RGB around 128,128,255, or the BC3 'DXT5nm' layout with X in
    alpha and Y in green) do not survive a photo upscaler: they are left as the game has them."""
    im = Image.open(png).convert("RGBA")
    im.thumbnail((256, 256))
    r, g, b, a = ImageStat.Stat(im).mean
    rs, gs, bs, _ = ImageStat.Stat(im).stddev
    if b > 190 and 100 < r < 160 and 100 < g < 160 and bs < 40:
        return True
    if r > 240 and b < 20 and 80 < g < 180 and 80 < a < 180:  # DXT5nm: X in alpha, Y in green
        return True
    return False


def run(cmd):
    result = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if result.returncode != 0:
        raise RuntimeError(f"{os.path.basename(cmd[0])} failed ({result.returncode}): {result.stdout[-400:]}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("pack")
    ap.add_argument("--texconv", required=True)
    ap.add_argument("--upscaler", required=True, help="realesrgan-ncnn-vulkan.exe")
    ap.add_argument("--model", default="realesrgan-x4plus")
    ap.add_argument("--scale", type=int, default=4)
    ap.add_argument("--max-size", type=int, default=4096)
    ap.add_argument("--limit", type=int, default=0, help="stop after N new textures (tests)")
    ap.add_argument("--normals", action="store_true", help="also upscale BC5 normal maps (2x)")
    ap.add_argument("--data", action="store_true",
                    help="also upscale non-sRGB textures (masks, gloss, packed normals: a photo "
                         "upscaler shifts their values; Killzone's showed as wrong materials)")
    args = ap.parse_args()
    args.texconv = os.path.abspath(args.texconv)
    args.upscaler = os.path.abspath(args.upscaler)

    os.makedirs(args.pack, exist_ok=True)
    work = os.path.join(args.pack, "_work")
    os.makedirs(work, exist_ok=True)
    index_path = os.path.join(args.pack, "index.txt")
    built = {}
    if os.path.exists(index_path):
        for line in open(index_path):
            parts = line.split(maxsplit=3)
            if len(parts) == 4:
                built[parts[0]] = line
    entries = []
    for line in open(os.path.join(args.dump, "dump-index.txt")):
        parts = line.split()
        if len(parts) in (6, 7):  # 7th: the first mip level the dump starts at (informational)
            key, w, h, fmt, levels, name = parts[:6]
            entries.append((key, int(w), int(h), int(fmt), name))
    new = 0
    skipped = {}
    for key, w, h, fmt, name in entries:
        if key in built:
            continue
        if args.limit and new >= args.limit:
            break
        if fmt not in SRGB and fmt not in BC5 and not args.data:
            skipped["data (not sRGB)"] = skipped.get("data (not sRGB)", 0) + 1
            continue
        if fmt in BC5 and not args.normals:
            skipped["normal map"] = skipped.get("normal map", 0) + 1
            continue
        scale = 2 if fmt in BC5 else args.scale
        while scale > 1 and max(w, h) * scale > args.max_size:
            scale //= 2
        if scale <= 1:
            skipped["already at the size limit"] = skipped.get("already at the size limit", 0) + 1
            continue
        src = os.path.join(args.dump, name)
        try:
            # Decode: PNG at the original size (texconv names it after the source).
            # Stored bits pass through unchanged (dumps carry UNORM codes, PNG gamma ignored).
            run([args.texconv, "-nologo", "-y", "--ignore-srgb", "-ft", "png", "-f", "R8G8B8A8_UNORM",
                 "-m", "1", "-o", work, src])
            png = os.path.join(work, key + ".png")
            if looks_like_normal_map(png) and not args.normals:
                os.remove(png)
                skipped["normal map"] = skipped.get("normal map", 0) + 1
                continue
            big = os.path.join(work, key + "_x.png")
            run([args.upscaler, "-i", png, "-o", big, "-n", args.model, "-s", "4", "-f", "png",
                 "-m", os.path.join(os.path.dirname(os.path.abspath(args.upscaler)), "models")])
            out_w, out_h = w * scale, h * scale
            target = ("BC5_SNORM" if fmt == 142 else "BC5_UNORM") if fmt in BC5 else \
                     "BC4_UNORM" if fmt in BC4 else "BC7_UNORM"
            # Encode at the chosen size (the upscaler always gives 4x) with every mip level.
            run([args.texconv, "-nologo", "-y", "--ignore-srgb", "-f", target, "-m", "0", "-w", str(out_w),
                 "-h", str(out_h), "-o", work, big])
            final = os.path.join(args.pack, key + ".dds")
            shutil.move(os.path.join(work, key + "_x.dds"), final)
            for f in (png, big):
                if os.path.exists(f):
                    os.remove(f)
        except RuntimeError as error:
            print(f"{key}: {error}", file=sys.stderr)
            skipped["failed"] = skipped.get("failed", 0) + 1
            continue
        built[key] = f"{key} {out_w} {out_h} {key}.dds\n"
        with open(index_path, "a") as index:
            index.write(built[key])
        new += 1
        if new % 25 == 0:
            print(f"{new} built ({len(built)} in the pack)", flush=True)
    print(f"done: {new} new, {len(built)} in the pack; skipped {skipped}")


if __name__ == "__main__":
    main()
