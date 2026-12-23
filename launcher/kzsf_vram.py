# SPDX-License-Identifier: GPL-2.0-or-later
"""Video memory (VRAM) of the player's graphics card, and what it lets the launcher offer.

  * detect(): the card, from the Vulkan probe (kzsf_health.query_vulkan) or, without it, the
    launcher's own graphics_card() guess. Dedicated cards have a size; integrated ones (Steam Deck,
    laptop APUs: the memory is shared with the system) and unknown ones have none, and nothing is
    greyed out for them, only a warning is shown.
  * the table launcher/data/vram_tiers.json: which options need how much memory. ONE file for the
    greyed-out options, the Auto graphics preset and the texture pack warning, so the numbers can be
    corrected after measurements without touching code.
  * budget_mb(): the 'Video memory budget' setting (Auto, or 2 / 3 / 4 / 6 / 8 GB the player picks).
  * option_state(): enabled / greyed / tight for one option, with a one-line reason in English and Spanish.

Greyed options are only advice: the player's "I know what I'm doing" switch unlocks them and nothing
here ever blocks Play. The budget goes to the game as GOW3_VRAM_BUDGET_MB (run.py), which the game
does not read yet: today it only drives this launcher's advice.
"""
import json
import re
from pathlib import Path

TABLE_FILE = Path(__file__).resolve().parent / 'data' / 'vram_tiers.json'
# Used only when the table file is missing or broken (the launcher must still start, and then it
# offers everything, as before this table existed). Auto's preset limits are the old fixed ones.
FALLBACK = {'version': 0, 'warn_below_mb': 3800, 'shared_memory_cap_mb': 8192,
            'budget_choices_mb': [2048, 3072, 4096, 6144, 8192], 'tiers': [],
            'options': {'graphics_preset': {'low': {'min_mb': 0}, 'medium': {'min_mb': 6000},
                                            'high': {'min_mb': 10000}, 'ultra': {'min_mb': 16000}},
                        'texture_pack': {'quick': {'min_mb': 0}, 'balanced': {'min_mb': 7500},
                                         'best': {'min_mb': 12000}}}}
# Names of integrated graphics for the guess without the Vulkan probe (registry / nvidia-smi only).
INTEGRATED_NAME = re.compile(r'\b(UHD|HD Graphics|Iris|Radeon\(TM\) Graphics|Radeon Graphics|Vega \d|'
                             r'Microsoft Basic|Steam Deck|VanGogh|Van Gogh)\b', re.I)
_table = None


def registry_mb(value):
    """A graphics card's HardwareInformation.qwMemorySize / MemorySize in MB, as Windows drivers store it:
    a number (REG_QWORD / REG_DWORD), little-endian bytes (REG_BINARY) or digits (REG_SZ); 0 otherwise."""
    if isinstance(value, (bytes, bytearray)):
        value = int.from_bytes(bytes(value[:8]), 'little')
    elif isinstance(value, str):
        value = int(value.strip()) if value.strip().isdigit() else 0
    elif not isinstance(value, int):
        return 0
    return max(0, value) // (1 << 20)


def load_table(path=None, fresh=False):
    """The tiers table (a dict); FALLBACK when the file is missing or not what it should be."""
    global _table
    if path is None and _table is not None and not fresh:
        return _table
    try:
        data = json.loads(Path(path or TABLE_FILE).read_text(encoding='utf-8'))
        if not isinstance(data, dict) or not isinstance(data.get('options'), dict):
            raise ValueError('options')
        data.setdefault('tiers', [])
        for key in ('warn_below_mb', 'shared_memory_cap_mb'):
            data[key] = int(data.get(key, FALLBACK[key]))
        data['budget_choices_mb'] = sorted({int(v) for v in data.get('budget_choices_mb', [])
                                            if 256 <= int(v) <= 65536}) or FALLBACK['budget_choices_mb']
    except (OSError, ValueError, TypeError, KeyError):
        data = json.loads(json.dumps(FALLBACK))
    if path is None:
        _table = data
    return data


def limit(group, value, table=None):
    """{'min_mb': .., 'warn_mb': ..} of an option value, {} when it has no limit."""
    entry = (table or load_table())['options'].get(group, {}).get(str(value), {})
    return entry if isinstance(entry, dict) else {}


def preset_for(mb, table=None):
    """The best graphics preset ('low' .. 'ultra') this much video memory suits (Auto uses it)."""
    presets = (table or load_table())['options'].get('graphics_preset') or FALLBACK['options']['graphics_preset']
    best = 'low'
    for name in ('low', 'medium', 'high', 'ultra'):
        if name in presets and int(presets[name].get('min_mb', 0)) <= mb:
            best = name
    return best


def pack_min_mb(preset, table=None):
    """Video memory a texture pack preset ('quick' / 'balanced' / 'best') asks for; 0 when unknown."""
    return int(limit('texture_pack', preset, table).get('min_mb', 0))


def tier_of(mb, table=None):
    """The tier dict ({'id', 'min_mb', 'name': {en, es}}) of this memory; None without tiers or size."""
    best = None
    for tier in (table or load_table())['tiers']:
        if mb is not None and mb >= int(tier.get('min_mb', 0)):
            best = tier
    return best


# -- detection ------------------------------------------------------------------------------------

def detect(devices, fallback_card=('', 0), probe_error=''):
    """What the launcher knows about the graphics card's memory.

    devices: kzsf_health.query_vulkan()['devices'] ([] when the probe did not answer); fallback_card:
    core.graphics_card() = (name, MB). Returns {'name', 'kind': 'dedicated' | 'integrated' | 'unknown',
    'mb': size in MB or None (only dedicated cards), 'heap_mb', 'budget_mb': what the system lets this
    program use now (VK_EXT_memory_budget, 0 when not reported), 'shared_mb': integrated cards'
    shared pool (capped), 'source': 'vulkan' | 'card' | 'none'}."""
    info = {'name': '', 'kind': 'unknown', 'mb': None, 'heap_mb': 0, 'budget_mb': 0, 'shared_mb': 0, 'source': 'none'}
    device = None
    if devices:
        from kzsf_health import game_gpu
        device = game_gpu(devices)
    if device is not None:
        heap, budget = int(device.get('vram_mb', 0) or 0), int(device.get('budget_mb', 0) or 0)
        info.update(name=device.get('name', ''), source='vulkan', heap_mb=heap, budget_mb=budget)
        kind = device.get('type')
        if kind == 2 and heap > 0:                      # discrete: the heap is the card's own memory
            mb = heap
            # nvidia-smi / the registry name the card's full size; Vulkan's heap is a little smaller
            # (a "16 GB" card shows 15.9). Within 6 % keep the bigger, as the launcher always did,
            # so a 16 GB card stays Ultra for Auto.
            if fallback_card and heap < int(fallback_card[1] or 0) <= heap * 1.06:
                mb = int(fallback_card[1])
            info.update(kind='dedicated', mb=mb)
        elif kind == 1:                                 # integrated: shared with the system, size unknown
            cap = load_table()['shared_memory_cap_mb']
            info.update(kind='integrated', shared_mb=min(budget or heap, cap) if (budget or heap) else 0)
        return info
    name, mb = fallback_card if fallback_card else ('', 0)
    if name or mb:
        info.update(name=name, source='card')
        if mb and INTEGRATED_NAME.search(name):         # the registry shows an iGPU's small carve-out
            info.update(kind='integrated')
        elif mb:
            info.update(kind='dedicated', mb=int(mb), heap_mb=int(mb))
    return info


def parse_budget(value):
    """'auto' or a number of MB (also '4', '4 GB', '4096'): 'auto' | int MB."""
    text = str(value).strip().lower().replace('gb', '').replace('mb', '').strip()
    try:
        number = float(text)
    except ValueError:
        return 'auto'
    if number <= 0:
        return 'auto'
    mb = int(round(number * 1024)) if number < 256 else int(round(number))
    return mb if 256 <= mb <= 65536 else 'auto'


def normalize_budget(value, table=None):
    """The saved text of the setting: 'auto' or the closest offered size in MB as text."""
    parsed = parse_budget(value)
    if parsed == 'auto':
        return 'auto'
    return str(min((table or load_table())['budget_choices_mb'], key=lambda c: abs(c - parsed)))


def budget_mb(setting, info):
    """(MB the launcher plans with or None, source). source: 'chosen' (the player's budget),
    'detected' (the card), 'shared' (integrated card: unknown, nothing greyed) or 'unknown'."""
    chosen = parse_budget(setting)
    if chosen != 'auto':
        return chosen, 'chosen'
    if info.get('kind') == 'dedicated' and info.get('mb'):
        return info['mb'], 'detected'
    return None, 'shared' if info.get('kind') == 'integrated' else 'unknown'


# -- texts ----------------------------------------------------------------------------------------

TEXTS = {
    'en': {
        'need': 'Needs about {need} GB of video memory; you have {have}.',
        'need_chosen': 'Needs about {need} GB of video memory; your budget is {have}.',
        'tight': 'Tight on {have} GB: {need} GB or more is comfortable.',
        'short_need': 'needs about {need} GB',
        'short_tight': 'tight on {have} GB',
        'unlocked': 'unlocked',
        'note_greyed': '{n} greyed out: video memory is {have} GB. Each one says what it needs; "I know what I\'m doing" unlocks them.',
        'note_override': 'Unlocked by "I know what I\'m doing": {n} may not fit in {have} GB (marked in red).',
        'have_gb': '{gb} GB',
        'budget_chosen': '{gb} GB chosen by you',
    },
    'es': {
        'need': 'Necesita unos {need} GB de memoria de video; tienes {have}.',
        'need_chosen': 'Necesita unos {need} GB de memoria de video; tu presupuesto es {have}.',
        'tight': 'Justo con {have} GB: con {need} GB o más va con holgura.',
        'short_need': 'necesita unos {need} GB',
        'short_tight': 'justo con {have} GB',
        'unlocked': 'desbloqueado',
        'note_greyed': '{n} en gris: la memoria de video es de {have} GB. Cada una dice lo que necesita; «Sé lo que hago» las desbloquea.',
        'note_override': 'Desbloqueado con «Sé lo que hago»: {n} puede(n) no caber en {have} GB (en rojo).',
        'have_gb': '{gb} GB',
        'budget_chosen': '{gb} GB elegidos por ti',
    },
}


def gb_text(mb):
    gb = mb / 1024
    return f'{gb:.0f}' if abs(gb - round(gb)) < 0.15 else f'{gb:.1f}'


NOMINAL_GB = (2, 3, 4, 5, 6, 8, 10, 12, 16, 24)


def need_gb(mb):
    """The memory a limit asks for as the card size the player knows (7500 -> 8, 5000 -> 5, 12000 -> 12)."""
    gb = mb / 1024 * 0.97
    return str(next((n for n in NOMINAL_GB if n >= gb), round(gb)))


def option_state(group, value, mb, source, lang='en', override=False, table=None):
    """The state of one option for this memory: {'off': greyed out (cannot be picked), 'warn': picked
    allowed but marked (tight, or unlocked by the override), 'kind': 'need' | 'tight' | '', 'why': one line,
    'short': label suffix}.
    mb None (integrated / unknown): everything is available, no text."""
    plain = {'off': False, 'warn': False, 'kind': '', 'why': '', 'short': ''}
    if mb is None:
        return plain
    entry = limit(group, value, table)
    texts = TEXTS.get(lang, TEXTS['en'])
    need, tight = int(entry.get('min_mb', 0) or 0), int(entry.get('warn_mb', 0) or 0)
    have = gb_text(mb)
    if need > mb:
        why = texts['need_chosen' if source == 'chosen' else 'need'].format(need=need_gb(need), have=have + ' GB')
        return {'off': not override, 'warn': bool(override), 'kind': 'need', 'why': why,
                'short': texts['short_need'].format(need=need_gb(need))}
    if tight > mb:
        return {'off': False, 'warn': True, 'kind': 'tight', 'why': texts['tight'].format(need=need_gb(tight), have=have),
                'short': texts['short_tight'].format(have=have)}
    return plain


def annotate(group, entries, mb, source, lang='en', override=False, table=None):
    """entries: [[value, label], ...] -> [[value, label, state], ...] with the greying (the page draws it).
    state is the option_state dict, or {} when the option has nothing to say."""
    out = []
    for value, label in entries:
        state = option_state(group, value, mb, source, lang, override, table)
        out.append([value, label, state if (state['off'] or state['warn']) else {}])
    return out


def summary(info, setting, lang='en', override=False, table=None):
    """The one-line description for the Graphics page and Check my setup:
    {'kind', 'mb', 'source', 'name', 'tier', 'text'}."""
    texts = TEXTS.get(lang, TEXTS['en'])
    mb, source = budget_mb(setting, info)
    tier = tier_of(mb, table)
    name = (tier or {}).get('name', {}).get(lang) or (tier or {}).get('name', {}).get('en', '')
    return {'kind': info.get('kind', 'unknown'), 'mb': mb, 'source': source, 'name': info.get('name', ''),
            'tier': name, 'gb': gb_text(mb) if mb else '', 'override': bool(override)}


def note(states, mb, lang='en', override=False):
    """The one line under a control that has greyed (or unlocked) options; '' when it has none."""
    texts = TEXTS.get(lang, TEXTS['en'])
    greyed = sum(1 for _, _, st in states if st.get('off'))
    unlocked = sum(1 for _, _, st in states if st.get('kind') == 'need' and st.get('warn'))
    if greyed:
        return texts['note_greyed'].format(n=greyed, have=gb_text(mb))
    if override and unlocked:
        return texts['note_override'].format(n=unlocked, have=gb_text(mb))
    return ''
