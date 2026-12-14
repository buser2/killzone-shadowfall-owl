"""The entitlement keys the game asks for, read from the player's own game data.

Killzone Shadow Fall knows an add-on by its 16-byte entitlement key, not by its label: it compares
what sceAppContentGetEntitlementKey answers with keys written (32 hex digits) in its own data. The
level lists name the key of each map beside it; the application assets name the key of each skin
and expansion beside its store label. They are read from there for the add-ons the player has:
the port holds no key.

The data are Decima core files: LZ4 chunks, with the update as a .core.patch beside the file.
"""
from pathlib import Path
import re
import struct

CORE_MAGIC = bytes.fromhex('83c110cb')
LIMIT = 256 << 20  # far above the files read here (a few MiB): a damaged size stops there
# Strings in a core file: u32 length, then the characters (the byte after them can be anything).
_KEY = rb'\x20\x00\x00\x00(?P<key>0{28}[0-9A-F]{4})'
_LEVEL = rb'\x08\x00\x00\x00(?P<mp>MP_DLC\d\d)|\x0b\x00\x00\x00(?P<coop>COOP_DLC_\d\d)'
_LABEL = rb'\x10\x00\x00\x00(?P<label>SKIN[A-Z0-9]{12}|MPEXPANSION\d{5}|COOPEXPANSION\d{3})'
LEVEL_LISTS = ('levellist_levellist_assets', 'levellist_dlc_levellist_assets_dlc')
APPLICATION = 'application_application_assets'


def lz4_block(data, out):
    """One LZ4 block appended to out (matches may reach back into earlier chunks)."""
    i, end = 0, len(data)

    def length(value):
        nonlocal i
        if value == 15:
            while True:
                byte = data[i]
                i += 1
                value += byte
                if byte != 255:
                    break
        return value

    while i < end:
        token = data[i]
        i += 1
        literals = length(token >> 4)
        out += data[i:i + literals]
        i += literals
        if i >= end:
            break
        offset = data[i] | data[i + 1] << 8
        i += 2
        match = length(token & 15) + 4
        start = len(out) - offset
        if not offset or start < 0 or len(out) + match > LIMIT:
            raise ValueError('damaged LZ4 data')
        while match:
            part = out[start:start + min(match, offset)]
            out += part
            start += len(part)
            match -= len(part)


def decompress(raw):
    """A core file's bytes; an uncompressed one is returned as it is."""
    if raw[:4] != CORE_MAGIC:
        return raw
    chunk, total = struct.unpack_from('<IQ', raw, 4)
    if not chunk or total > LIMIT:
        raise ValueError('damaged core file header')
    count = (total + chunk - 1) // chunk
    sizes = struct.unpack_from(f'<{count}I', raw, 32)  # after a 16-byte hash
    out, position = bytearray(), 32 + 4 * count
    for size in sizes:
        lz4_block(raw[position:position + size], out)
        position += size
    if len(out) != total:
        raise ValueError('core file shorter than its header says')
    return bytes(out)


def apply_patch(base, patch):
    """A .core.patch applied to the file beside it: u32 table size, new-data size, result size, then
    (position in the result | 0x80000000 from the old file, offset in the source) pairs; the new
    data ends the patch."""
    _, literal_size, size = struct.unpack_from('<III', patch, 0)
    start = len(patch) - literal_size
    if start < 12 or size > LIMIT:
        raise ValueError('damaged core patch')
    literals = patch[start:]
    entries = [struct.unpack_from('<II', patch, 12 + 8 * i) for i in range((start - 12) // 8)]
    out = bytearray()
    for i, (position, offset) in enumerate(entries):
        end = entries[i + 1][0] & 0x7fffffff if i + 1 < len(entries) else size
        if position & 0x7fffffff != len(out) or end < len(out):
            raise ValueError('unsupported core patch layout')
        source = base if position >> 31 else literals
        out += source[offset:offset + end - len(out)]
    if len(out) != size:
        raise ValueError('core patch and file do not match')
    return bytes(out)


def game_core(game, name):
    """localcachepink/lumps/assets_description.<name>.core with its update; b'' when missing."""
    path = Path(game) / 'localcachepink' / 'lumps' / f'assets_description.{name}.core'
    update = path.with_name(path.name + '.patch')
    raw = path.read_bytes() if path.is_file() else b''
    if update.is_file():
        try:
            raw = apply_patch(raw, update.read_bytes())
        except struct.error as error:
            raise ValueError(f'damaged core patch {update.name}') from error
    try:
        return decompress(raw)
    except (struct.error, IndexError) as error:
        raise ValueError(f'damaged core file {path.name}') from error


def level_keys(data):
    """{level name: key} of a level list: a level's key follows its name, before the next one."""
    keys, level = {}, None
    for match in re.finditer(_LEVEL + rb'|' + _KEY, data):
        if match['key'] is None:
            level = (match['mp'] or match['coop']).decode()
        elif level:
            keys.setdefault(level, match['key'].decode())
            level = None
    return keys


def label_keys(data):
    """{store label: {keys}} of the application assets: the label follows the key in its record."""
    keys, key, position = {}, None, 0
    for match in re.finditer(_LABEL + rb'|' + _KEY, data):
        if match['key'] is not None:
            key, position = match['key'].decode(), match.end()
        elif key and match.start() - position < 600:
            keys.setdefault(match['label'].decode(), set()).add(key)
            key = None
    return keys


def pick_key(addon, levels, labels, application):
    """The key of one add-on, or None."""
    # Map packs: the key of their maps.
    found = sorted({levels[name] for name in addon.levels if name in levels})
    if found:
        return found[0]
    paired = sorted(labels.get(addon.label, ()))
    if addon.label.startswith('MPEXPANSION'):
        # The expansion's own key (…E00x); a skin of another package can carry its store label.
        paired = [key for key in paired if key[-4] == 'E']
    if len(paired) == 1:
        return paired[0]
    if addon.label.startswith('SKIN'):
        # A skin sold inside an expansion too has that label: match its number (…B018).
        key = '0' * 28 + addon.label[-4:]
        return key if key.encode() in application else None
    if addon.kind == 'coop':
        # The Intercept expansion: its maps carry no key, its challenges (EP2_Coop_...) do.
        match = re.search(rb'EP2_Coop_\w+.{0,12}?' + _KEY, application, re.DOTALL)
        return match['key'].decode() if match else None
    return None


def entitlement_keys(game, addons):
    """{label: key as 32 hex digits} for the add-ons the game data name a key for."""
    levels = {}
    for name in LEVEL_LISTS:
        levels.update(level_keys(game_core(game, name)))
    application = game_core(game, APPLICATION)
    if not application:
        raise ValueError(f'assets_description.{APPLICATION}.core is missing')
    labels = label_keys(application)
    result = {}
    for addon in addons:
        if key := pick_key(addon, levels, labels, application):
            result[addon.label] = key
    return result
