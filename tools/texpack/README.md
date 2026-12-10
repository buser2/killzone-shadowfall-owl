# Texture packs

The port can show higher-resolution textures in place of the game's (Insert menu > Image >
Textures > Texture pack). Nothing in the game files changes: when the game binds a texture for
sampling, the port looks up the texture's key in the pack and binds the pack image instead.

A pack is a folder `texpack\<name>\` next to `settings.ini` (in the OWL install: `user\texpack\`)
holding DDS files and an `index.txt` with one line per texture:

    <key> <width> <height> <file>

`<key>` is the XXH3-64 of the texture's tiled mip 0 in the game's memory (hex), `<width> <height>`
the pack image's size, `<file>` its DDS (DX10 header; BC7 colour, BC5 normal maps, BC4 single
channel; a full mip chain). The format comes from tabnul's ps4-texturepack-generator and The Last
Guardian port, whose loader this one is ported from (GPL-2.0-or-later).

## Making a pack

1. Dump the textures while playing: start the game with `GOW3_TEXPACK_DUMP=<folder>`. Every
   block-compressed texture of 128 px or more is written there once as `<key>.dds` (its own
   format and mips), listed in `dump-index.txt`. Play through the parts the pack should cover;
   runs add to the same folder.
2. Build: `python -I build_pack.py <dump folder> <pack folder> --texconv texconv.exe --upscaler
   realesrgan-ncnn-vulkan.exe`. texconv (Microsoft DirectXTex, MIT) decodes and encodes;
   realesrgan-ncnn-vulkan (Real-ESRGAN, BSD-3) upscales 4x, 2x past 4096 px. Only sRGB (colour)
   textures are upscaled by default: Killzone keeps masks and packed normals in plain BC1/BC3,
   and a photo upscaler shifts their values (wrong materials). `--data` includes them anyway.
   Stopping and running again continues where it stopped.
3. Copy the pack folder to `user\texpack\` and pick it in the menu.

The pack only uses video memory the game leaves free (65% of the driver's budget for loading,
least recently used images freed above 70%), and pack images unused for 30 s are freed.

## Test switches

- `GOW3_TEXTURE_PACK=N`: pack N (folders by name) without the menu; `GOW3_TEXPACK_ROOT=<dir>`: look
  for packs there.
- `GOW3_TEXPACK_LOG=1`: loads, misses (textures without an entry) and refusals in the log.
- `GOW3_TEXPACK_TINT=1`: red and blue swapped in pack textures, to see which ones are replaced.
- `GOW3_TEXPACK_KEEP_MIN_LOD=1`: views the game clamps to LOD >= 1 (most of Killzone's) keep the
  original texture instead of the pack's (the pack ignores the clamp by default).
- `GOW3_TEXPACK_BUDGET_MB=N`: act as if the card had N MB (low-memory tests).
