"""The add-ons (DLC) in the folders the player chose: found by their sce_sys/param.sfo.

Used by the launcher (the "DLC folders" setting lists what it finds) and by run.py, which hands the
game the list (--dlc) and adds the map data to its cache (dlc_cache.py). The folders are only read:
nothing is written there, nothing is copied into the game folder, and the port ships no add-on file.

The folders reach the game in KZSF_DLC_DIRS, separated as PATH is (";" on Windows).
"""
from dataclasses import dataclass
import os
from pathlib import Path
import re
import sys

from prepare import read_sfo

# The release tested (CUSA00190) and the others, for a scan before a game folder is chosen.
TITLE_IDS = {'CUSA00190', 'CUSA00191', 'CUSA00002', 'CUSA00085', 'CUSA00008', 'CUSA00065'}
DEPTH = 3  # a chosen folder, a CUSAxxxxx folder, the add-on's own folder
# SCE_APP_CONTENT_ADDCONT_DOWNLOAD_STATUS: a licence without data, or installed.
NO_EXTRA_DATA, INSTALLED = 0, 4
_LEVEL = re.compile(r'levels\.multi_player\.(mp_dlc\d\d|dlc_coop_\d\d)\.')


@dataclass(frozen=True)
class AddOn:
    label: str          # entitlement label: the end of CONTENT_ID ("MPEXPANSION00001")
    title: str          # its name, without the game's
    path: Path
    content_id: str
    service: int        # the game's service label it belongs to (0: the game's own)
    status: int         # INSTALLED, or NO_EXTRA_DATA for a licence-only package
    levels: tuple = ()  # the game's names of its maps ("MP_DLC02", "COOP_DLC_05")
    data: bool = False  # holds game data (localcachepink)
    damage: str = ''    # '' when whole; else what is wrong with its data: 'missing', 'empty' or 'zero_byte'

    @property
    def kind(self):
        """'coop' (co-op maps and expansion), 'map' (multiplayer maps) or 'unlock'."""
        if not self.data:
            return 'unlock'
        coop = self.label.startswith('COOP') or any(name.startswith('COOP') for name in self.levels)
        return 'coop' if coop else 'map'


# Packs that must carry game data: a map or co-op pack with only its info file is a broken copy.
# (The skins and unlocks are legitimately info-only.)
DATA_PREFIXES = ('FREECONTENT', 'COOPEXPANSION')


def data_damage(path, label, has_data):
    """'' when the pack's data looks whole; 'missing' (no localcachepink where this kind of pack needs
    it), 'empty' (no file in it) or 'zero_byte' (a 0 byte file in it: a copy that failed)."""
    if not has_data:
        return 'missing' if label.startswith(DATA_PREFIXES) else ''
    files = zero = 0
    # With the \\?\ prefix: DLC kept in a deep folder (over 260 characters, long paths off in Windows) is
    # listed and measured instead of reading as empty or full of 0-byte files. A file that cannot be read is
    # not a 0-byte file: only a size of 0 counts.
    top = os.path.abspath(str(path / 'localcachepink'))
    if os.name == 'nt' and not top.startswith('\\\\'):
        top = '\\\\?\\' + top
    for root, _, names in os.walk(top):
        for name in names:
            files += 1
            try:
                if os.stat(os.path.join(root, name)).st_size == 0:
                    zero += 1
            except OSError:
                pass
    return 'empty' if not files else 'zero_byte' if zero else ''


def split_dirs(value):
    """KZSF_DLC_DIRS as a list of folders."""
    return [part.strip() for part in (value or '').split(os.pathsep) if part.strip()]


def service_ids(game_sfo):
    """The service IDs the game reads add-ons from, by service label; [] when unknown."""
    own = str((game_sfo or {}).get('CONTENT_ID', ''))[:19]
    if not own:
        return []
    return [own] + [str(game_sfo.get(f'SERVICE_ID_ADDCONT_ADD_{i}', '')) for i in range(1, 8)]


def display_title(title, label):
    name = re.sub(r'^.*?SHADOW FALL\W*', '', str(title), flags=re.IGNORECASE).strip()
    return name or str(title).strip() or label


def _levels(path):
    lumps = path / 'localcachepink' / 'lumps'
    try:
        names = os.listdir(lumps)
    except OSError:
        return ()
    found = {match.group(1) for match in map(_LEVEL.match, names) if match}
    return tuple(sorted(name.upper().replace('DLC_COOP_', 'COOP_DLC_') for name in found))


def _packages(folder, depth=DEPTH):
    """(directory, param.sfo values) of every package in folder; a package is not searched again."""
    sfo_file = folder / 'sce_sys' / 'param.sfo'
    if sfo_file.is_file():
        yield folder, read_sfo(sfo_file)
        return
    if not depth:
        return
    try:
        children = sorted(entry for entry in folder.iterdir() if entry.is_dir())
    except OSError:
        return
    for child in children:
        yield from _packages(child, depth - 1)


def scan(folders, game_sfo=None, issues=None):
    """(add-ons, problems): every add-on of this game in folders, and one line for each folder or
    package left out. game_sfo, the game's param.sfo values, decides which release's add-ons count;
    without it, those of any release of Killzone Shadow Fall. issues, a list, also gets the same
    findings as (code, path, detail) for the launcher's checks: 'no_folder', 'unreadable', 'no_label',
    'other_release' (detail: its service id), 'other_game' (its title id), 'duplicate' (the one used)
    and 'empty_folder'."""
    services = service_ids(game_sfo)
    found, problems = {}, []

    def note(code, path, detail, text):
        problems.append(f'{path}: {text}' if text else f'{path}')
        if issues is not None:
            issues.append((code, str(path), detail))
    for chosen in folders:
        folder = Path(chosen)
        if not folder.is_dir():
            note('no_folder', chosen, '', 'folder not found')
            continue
        before = len(found) + len(problems)
        for path, sfo in _packages(folder):
            if sfo is None:
                note('unreadable', path, '', 'sce_sys/param.sfo cannot be read')
                continue
            category = str(sfo.get('CATEGORY', ''))
            if category not in ('ac', 'al'):
                continue  # a game or an update, not an add-on
            content_id = str(sfo.get('CONTENT_ID', ''))
            label = content_id[20:]
            if not re.fullmatch(r'[A-Z0-9_]{1,16}', label):
                note('no_label', path, content_id, f'no entitlement label in CONTENT_ID "{content_id}"')
                continue
            if services:
                if content_id[:19] not in services:
                    note('other_release', path, content_id[:19], f'for another release of the game ({content_id[:19]})')
                    continue
                service = services.index(content_id[:19])
            elif str(sfo.get('TITLE_ID')) in TITLE_IDS:
                service = 0
            else:
                note('other_game', path, str(sfo.get('TITLE_ID')), f'an add-on of another game ({sfo.get("TITLE_ID")})')
                continue
            if (service, label) in found:
                if found[service, label].path != path:
                    note('duplicate', path, str(found[service, label].path),
                         f'{label} found twice, using {found[service, label].path}')
                continue
            data = (path / 'localcachepink').is_dir()
            found[service, label] = AddOn(label=label, title=display_title(sfo.get('TITLE', ''), label),
                                          path=path, content_id=content_id, service=service,
                                          status=INSTALLED if category == 'ac' else NO_EXTRA_DATA,
                                          levels=_levels(path) if data else (), data=data,
                                          damage=data_damage(path, label, data))
        if len(found) + len(problems) == before:
            note('empty_folder', chosen, '', 'no add-on in this folder')
    order = {'map': 0, 'coop': 1, 'unlock': 2}
    return sorted(found.values(), key=lambda a: (order[a.kind], a.label)), problems


def manifest(addons, keys):
    """The list the game's loader reads (--dlc, src/runtime_content.c): one add-on per line."""
    return ''.join(f'{a.service}\t{a.label}\t{a.status}\t{keys.get(a.label) or "-"}\t{a.path.resolve()}\n'
                   for a in addons)


def prepare_game(value, game, out):
    """run.py: the add-ons of KZSF_DLC_DIRS for this game folder. Writes out/dlc.txt and returns
    (add-ons, the loader's options)."""
    import dlc_keys
    game, out = Path(game), Path(out)
    addons, problems = scan(split_dirs(value), read_sfo(game / 'sce_sys' / 'param.sfo'))
    for line in problems:
        print(f'DLC: {line}', flush=True)
    if not addons:
        print('DLC: no add-on found in the DLC folders', flush=True)
        return [], []
    try:
        keys = dlc_keys.entitlement_keys(game, addons)
    except (OSError, ValueError) as error:
        print(f'DLC: entitlement keys not read from the game data: {error}', flush=True)
        keys = {}
    for addon in addons:
        note = '' if keys.get(addon.label) else ' (no entitlement key found: the game may not unlock it)'
        print(f'DLC: {addon.kind:6} {addon.label:16} {addon.title}{note}', flush=True)
    # The loader reads narrow paths in the system code page, as it does its command line.
    encoding = 'mbcs' if sys.platform == 'win32' else 'utf-8'
    usable = []
    for addon in addons:
        path = str(addon.path.resolve())
        try:
            if path.encode(encoding, errors='strict').decode(encoding) != path or len(path.encode(encoding)) > 500:
                raise UnicodeError
        except UnicodeError:
            print(f'DLC: {addon.label} skipped: its folder path cannot be passed to the game ({path})', flush=True)
            continue
        usable.append(addon)
    listing = out / 'dlc.txt'
    listing.write_bytes(manifest(usable, keys).encode(encoding))
    return usable, ['--dlc', str(listing)]
