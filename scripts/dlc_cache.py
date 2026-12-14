"""Mount the add-on map data (free and co-op packs) together with the updated base cache.

The packs are the FREECONTENT##### / COOPEXPANSION### folders inside the game folder, and those
found in the player's DLC folders (dlc_scan.py). Nothing is written to either."""
from contextlib import contextmanager
import os
from pathlib import Path
import re
import shutil
import tempfile

from mods import LINKED, expand, make_link, symlinks_work


def _reject_link(path):
    if path.is_symlink() or (hasattr(path, 'is_junction') and path.is_junction()):
        raise ValueError(f'DLC content links are unsupported: {path}')


def _game_addons(game):
    return [addon for addon in sorted(game.iterdir())
            if re.fullmatch(r'FREECONTENT[0-9]{5}|COOPEXPANSION[0-9]{3}', addon.name)]


def _files(addons):
    files = []
    for addon in addons:
        _reject_link(addon)
        cache = addon / 'localcachepink'
        _reject_link(cache)
        if not cache.is_dir():
            continue
        for directory, folders, names in os.walk(cache, followlinks=False):
            directory = Path(directory)
            for name in folders + names:
                _reject_link(directory / name)
            for name in sorted(names):
                source = directory / name
                if not source.is_file():
                    raise ValueError(f'Not a regular DLC file: {source}')
                files.append((source.relative_to(cache), source))
    return files


def _linkable(additions, game, directory):
    """Without symlink rights a file on another drive could only be copied (gigabytes of maps):
    those packs stay out of the cache; the game still reads them as mounted add-ons."""
    device = directory.stat().st_dev
    kept = [(relative, source) for relative, source in additions if source.stat().st_dev == device]
    if len(kept) == len(additions) or symlinks_work(directory):
        return additions
    print(f'DLC cache: {len(additions) - len(kept)} files on another drive than the game left out '
          '(put the DLC folders on the same drive)', flush=True)
    return kept


@contextmanager
def cache_mounts(game, directory, folders=()):
    """The --mount options of a cache view with the packs of the game folder and of folders (the
    add-ons with data found in the DLC folders); [] when there is nothing to add."""
    game = Path(game).resolve(strict=True)
    directory = Path(directory).resolve()
    if directory == game or directory.is_relative_to(game):
        raise ValueError('The temporary DLC cache must be outside Game.')
    additions = _files(_game_addons(game) + [Path(folder).resolve(strict=True) for folder in folders])
    if not additions:
        yield []
        return
    directory.mkdir(parents=True, exist_ok=True)
    # Keep hard links on the game volume; a cross-volume fallback would copy gigabytes.
    if game.stat().st_dev != directory.stat().st_dev:
        raise ValueError('Game and the private launcher must be on the same volume for DLC.')
    additions = _linkable(additions, game, directory)
    cache = game / 'localcachepink'
    _reject_link(cache)
    # A short path also keeps the game's long asset names within Windows path limits.
    view = Path(tempfile.mkdtemp(prefix='dlc-', dir=directory))
    try:
        if cache.is_dir():
            for entry in cache.iterdir():
                make_link(view / entry.name, entry)
        added = 0
        for relative, source in additions:
            parent = view
            for part in relative.parts[:-1]:
                parent = parent / part
                expand(parent)
            target = parent / relative.name
            if target.exists():
                if not target.is_file():
                    raise ValueError(f'DLC file conflicts with a directory: {relative}')
                # The base update wins; its .core.patch files remain beside DLC .core files.
                continue
            make_link(target, source)
            added += 1
        print(f'DLC cache: {added} installed files added; base files preserved.', flush=True)
        yield ['--mount', f'/app0/localcachepink={view}',
               '--mount', f'/hostapp/localcachepink={view}']
    finally:
        # view is our new directory outside Game; rmtree does not traverse directory links.
        shutil.rmtree(view)
        for name in list(LINKED):
            if Path(name).is_relative_to(view):
                LINKED.pop(name)
