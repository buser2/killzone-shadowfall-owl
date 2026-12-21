#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Writes the "Scene memory" patches of patches/Killzone_Shadow_Fall.xml for CUSA00190 v01.81.

A 3D scene above 1080p (ultrawide: src/scene_res_hook.h renders it at GOW3_RENDER_RES while the
display and UI stay 1080p) needs more memory than the game reserves. Each patch grows two regions of
the memory region table (0x32ba70), and run.py picks the smallest one that covers the scene.
Sites (eboot vaddr, without the 0x400000 base); each line carries its signature (Pattern/At) so
patches.py finds it by content.
  arena:  +0xb0 is the GPU render target arena (0x19f00000).
  rw:     +0x110 is "RW Textures (Garlic)" (8 MiB; at 4K its 1/8-size targets overflow it: "Out of
          memory while creating texture").
  rest:   the last region (+0x140) is the rest of direct memory, total - 0x1a720000 - others.
Larger regions take D from that constant and the patch asks for D more direct memory (Note "DMEM to
N MB", patches.patch_requirements), so the RenderData pool keeps its size. Region names are at
0x11aa319..0x11aa3ad.
The classic resolution patches (renderer settings 0xfc1a88 / 0xfc20cd and the scene size at 0x8e6256)
were retired: above 1080p they shrank the HUD and zoomed videos. Only "Resolution Patch - 720p" is kept
(launcher Display > Render resolution 720p, for low-end GPUs); it is written out below as it was
shipped, and the others are in the git history.
The "Private Multiplayer" patches of the file are written by hand and this tool does not emit them.
Usage: make_kzsf_res_patches.py <eboot.elf> <out.xml>
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / 'scripts'))
from patches import eboot_image  # noqa: E402

BASE = 0x400000
# (site, pattern length, [(offset, field)]): the memory region sizes.
SITES = [(0x32bb34, 12, [(7, 'arena')]),
         (0x32bb4a, 12, [(7, 'rw')]),
         (0x32bb64, 12, [(2, 'rest')])]
# REST is an immediate the game adds to the total direct memory (rest = total - 0x1a720000 - the
# other regions), stored as a 32-bit two's complement: a patch that grows arena and rw by D writes
# (REST - D) & 0xffffffff (unpatched: 00 00 8e e5, little-endian).
ARENA, RW, REST = 0x19f00000, 0x800000, -0x1a720000
NATIVE = {'arena': ARENA, 'rw': RW, 'rest': REST & 0xffffffff}
# Pool size in MiB: extra RW textures MiB. Both grow with the pixel count over 1080p (~430 MiB of
# video pool and 8 MiB of RW textures per extra 1080p).
MEMORY = {256: 8, 512: 8, 768: 16, 1024: 24, 1280: 32}


RES_720P = '''    <Metadata Title="Killzone Shadow Fall" Name="Resolution Patch - 720p" Note="Game render resolution 1280x720." Author="lesca" PatchVer="0.1" AppVer="01.81" AppElf="eboot.bin" isEnabled="false">
        <PatchList>
            <Line Type="bytes" Address="0x013c1a8a" Value="80020000" Pattern="48 b8 c0 03 00 00 1c 02 00 00 c7 83 80 03 00 00 80 07 00 00 c7 83 84 03 00 00 38 04 00 00" At="2"/>
            <Line Type="bytes" Address="0x013c1a8e" Value="68010000" Pattern="48 b8 c0 03 00 00 1c 02 00 00 c7 83 80 03 00 00 80 07 00 00 c7 83 84 03 00 00 38 04 00 00" At="6"/>
            <Line Type="bytes" Address="0x013c1a98" Value="00050000" Pattern="48 b8 c0 03 00 00 1c 02 00 00 c7 83 80 03 00 00 80 07 00 00 c7 83 84 03 00 00 38 04 00 00" At="16"/>
            <Line Type="bytes" Address="0x013c1aa2" Value="d0020000" Pattern="48 b8 c0 03 00 00 1c 02 00 00 c7 83 80 03 00 00 80 07 00 00 c7 83 84 03 00 00 38 04 00 00" At="26"/>
            <Line Type="bytes" Address="0x013c20d3" Value="00050000" Pattern="c7 87 80 03 00 00 80 07 00 00 c7 87 84 03 00 00 38 04 00 00 48 b8 c0 03 00 00 1c 02 00 00" At="6"/>
            <Line Type="bytes" Address="0x013c20dd" Value="d0020000" Pattern="c7 87 80 03 00 00 80 07 00 00 c7 87 84 03 00 00 38 04 00 00 48 b8 c0 03 00 00 1c 02 00 00" At="16"/>
            <Line Type="bytes" Address="0x013c20e3" Value="80020000" Pattern="c7 87 80 03 00 00 80 07 00 00 c7 87 84 03 00 00 38 04 00 00 48 b8 c0 03 00 00 1c 02 00 00" At="22"/>
            <Line Type="bytes" Address="0x013c20e7" Value="68010000" Pattern="c7 87 80 03 00 00 80 07 00 00 c7 87 84 03 00 00 38 04 00 00 48 b8 c0 03 00 00 1c 02 00 00" At="26"/>
            <Line Type="bytes" Address="0x00ce6259" Value="00050000" Pattern="c7 45 a0 80 07 00 00 c7 45 a4 38 04 00 00 c7 45 a8 00 00 00 00 c6 45 ac" At="3"/>
            <Line Type="bytes" Address="0x00ce6260" Value="d0020000" Pattern="c7 45 a0 80 07 00 00 c7 45 a4 38 04 00 00 c7 45 a8 00 00 00 00 c6 45 ac" At="10"/>
        </PatchList>
    </Metadata>
'''.rstrip('\n').split('\n')


def lines(image, pool, rw):
    arena, rw = pool << 20, rw << 20
    values = {'arena': ARENA + arena, 'rw': RW + rw, 'rest': (REST - arena - rw) & 0xffffffff}
    out = []
    for site, length, fields in SITES:
        pattern = image[site:site + length]
        for offset, field in fields:
            old = int.from_bytes(image[site + offset:site + offset + 4], 'little')
            if old != NATIVE[field]:
                raise SystemExit(f'{site + offset:#x}: expected {NATIVE[field]:#x}, found {old:#x}')
            out.append(f'            <Line Type="bytes" Address="{BASE + site + offset:#010x}" '
                       f'Value="{values[field].to_bytes(4, "little").hex()}" '
                       f'Pattern="{pattern.hex(" ")}" At="{offset}"/>')
    return out


def main():
    image = eboot_image(Path(sys.argv[1]).read_bytes())
    parts = ['<?xml version="1.0"?>',
             '<!-- kzsf_pc: generated by tools/make_kzsf_res_patches.py for CUSA00190 v01.81. -->',
             '<Patch>', '    <TitleID>', '        <ID>CUSA00190</ID>', '    </TitleID>']
    parts += RES_720P
    for pool, rw in MEMORY.items():
        parts.append(f'    <Metadata Title="Killzone Shadow Fall" Name="Scene memory - {pool} MB" '
                     f'Note="Memory for a 3D scene above 1080p (ultrawide). Grows the GNM video pool by {pool} MB '
                     f'and RW textures by {rw} MB. Requires setting DMEM to {pool + rw} MB or more." '
                     f'Author="lesca" PatchVer="0.1" AppVer="01.81" AppElf="eboot.bin" isEnabled="false">')
        parts += ['        <PatchList>', *lines(image, pool, rw), '        </PatchList>', '    </Metadata>']
    parts.append('</Patch>')
    Path(sys.argv[2]).write_text('\n'.join(parts) + '\n', encoding='utf-8', newline='\n')


if __name__ == '__main__':
    main()
