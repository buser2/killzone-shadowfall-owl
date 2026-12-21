"""Do OWL's game hooks find their code in a copy's eboot.bin? Check my setup asks this of copies from
another region: the hooks (mouse look, FOV, aim set, LOD, free camera, cheats) find their sites by the
original bytes around them (src/signature.h), and a copy whose code differs gets the game without
that feature. launcher/data/hook_signatures.json holds the signatures (tools/make_hook_table.py
writes it from the C sources); the search is the one the XML patches use (patches.find_pattern).
Nothing is written.
"""
import json
from pathlib import Path

from patches import eboot_image, find_pattern, parse_pattern
from prepare import parse_self, read_self

TABLE = Path(__file__).resolve().parent.parent / 'launcher' / 'data' / 'hook_signatures.json'


def load_table(path=None):
    return json.loads(Path(path or TABLE).read_text(encoding='utf-8'))['hooks']


def load_image(game):
    """The code and data of game/eboot.bin at their virtual addresses."""
    elf, _, _, _, _ = parse_self(read_self(Path(game) / 'eboot.bin'))
    return eboot_image(bytes(elf))


def site_found(image, site):
    """Whether a site is in the image: its signature once (as the game's search), or for a fixed site the
    exact bytes at its offset."""
    if 'bytes' in site:
        expected = bytes.fromhex(site['bytes'])
        at = site['offset']
        return image[at:at + len(expected)] == expected
    return len(find_pattern(image, parse_pattern(site['pattern']))) == 1


def scan(image, table=None):
    """{hook id: [names of its sites that were not found]} for every hook in the table."""
    return {hook['id']: [site['name'] for site in hook['sites'] if not site_found(image, site)]
            for hook in table or load_table()}


def scan_game(game, table=None):
    """scan() of game/eboot.bin; raises OSError or ValueError when the eboot.bin cannot be read."""
    return scan(load_image(game), table)
