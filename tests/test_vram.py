# SPDX-License-Identifier: GPL-2.0-or-later
"""Video memory in the launcher (launcher/kzsf_vram.py, launcher/data/vram_tiers.json): detection of
dedicated / integrated / unknown cards, the tiers table, the greyed-out options with their reasons in
English and Spanish, the budget setting, Auto's preset, Check my setup, and the pages the window and the
browser launcher both draw (kzsf_web.Api)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_health as health  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_vram as vram  # noqa: E402
import kzsf_web  # noqa: E402

VULKAN_13 = (1 << 22) | (3 << 12) | 280


def device(name, mb, kind=2, budget=0, **extra):
    return {'name': name, 'type': kind, 'api': VULKAN_13, 'vendor': 0x10de, 'driver': 0, 'vram_mb': mb,
            'budget_mb': budget, 'missing': [], **extra}


GTX_980M_4 = device('NVIDIA GeForce GTX 980M', 4096, budget=3600)
GTX_980M_8 = device('NVIDIA GeForce GTX 980M', 8192)
RTX_3070 = device('NVIDIA GeForce RTX 3070', 8192, budget=7400)
RTX_5070TI = device('NVIDIA GeForce RTX 5070 Ti', 15900)
RTX_4090 = device('NVIDIA GeForce RTX 4090', 24138, budget=23370)
RX_580 = device('AMD Radeon RX 580', 8176, **{'vendor': 0x1002})
INTEL_ARC = device('Intel(R) Arc(TM) A380 Graphics', 6128, **{'vendor': 0x8086})
INTEL_UHD = device('Intel(R) UHD Graphics 620', 8192, kind=1, budget=6000, **{'vendor': 0x8086})
DECK = device('AMD Custom GPU 0405 (RADV VANGOGH)', 6000, kind=1, budget=7000, **{'vendor': 0x1002})


class DetectionTests(unittest.TestCase):
    def test_dedicated_cards(self):
        for dev, mb in ((GTX_980M_4, 4096), (GTX_980M_8, 8192), (RTX_3070, 8192), (RTX_4090, 24138),
                        (RX_580, 8176), (INTEL_ARC, 6128)):
            info = vram.detect([dev])
            self.assertEqual((info['kind'], info['mb'], info['source']), ('dedicated', mb, 'vulkan'), dev['name'])

    def test_integrated_cards_have_no_size(self):
        for dev in (INTEL_UHD, DECK):
            info = vram.detect([dev])
            self.assertEqual(info['kind'], 'integrated', dev['name'])
            self.assertIsNone(info['mb'])
            self.assertEqual(vram.budget_mb('auto', info), (None, 'shared'))
        # The shared pool is shown, capped at 8 GB, never used as a limit.
        self.assertEqual(vram.detect([DECK])['shared_mb'], 7000)
        self.assertEqual(vram.detect([INTEL_UHD])['shared_mb'], 6000)
        self.assertEqual(vram.detect([device('big iGPU', 30000, kind=1)])['shared_mb'], 8192)

    def test_the_discrete_card_wins_on_a_hybrid_laptop(self):
        info = vram.detect([INTEL_UHD, GTX_980M_4])
        self.assertEqual((info['name'], info['kind'], info['mb']), (GTX_980M_4['name'], 'dedicated', 4096))
        self.assertEqual(vram.detect([GTX_980M_4, INTEL_UHD])['name'], GTX_980M_4['name'])

    def test_no_gpu_information(self):
        for args in (([],), ([], ('', 0)), ([], None)):
            info = vram.detect(*args)
            self.assertEqual((info['kind'], info['mb'], info['source']), ('unknown', None, 'none'))
            self.assertEqual(vram.budget_mb('auto', info), (None, 'unknown'))
        # The probe failed (crash, no driver): the error does not matter, nothing is greyed out.
        self.assertIsNone(vram.detect([], ('', 0), 'crash')['mb'])

    def test_fallback_to_the_launchers_own_card_guess(self):
        info = vram.detect([], ('NVIDIA GeForce GTX 980M', 4096))
        self.assertEqual((info['kind'], info['mb'], info['source']), ('dedicated', 4096, 'card'))
        # The registry reports an iGPU's small carve-out: not a small VRAM.
        for name in ('Intel(R) UHD Graphics 620', 'AMD Radeon(TM) Graphics', 'Intel(R) Iris(R) Xe Graphics'):
            info = vram.detect([], (name, 512))
            self.assertEqual((info['kind'], info['mb']), ('integrated', None), name)

    def test_vulkan_heap_a_little_under_the_full_size_keeps_the_bigger_number(self):
        # nvidia-smi 16376 against a 15900 heap: a 16 GB card stays Ultra for Auto.
        self.assertEqual(vram.detect([RTX_5070TI], ('NVIDIA GeForce RTX 5070 Ti', 16303))['mb'], 16303)
        # Far apart (another card in the PC): the heap of the game's card stays.
        self.assertEqual(vram.detect([GTX_980M_4], ('NVIDIA GeForce RTX 4090', 24564))['mb'], 4096)
        self.assertEqual(vram.detect([GTX_980M_4], ('NVIDIA GeForce GTX 980M', 3000))['mb'], 4096)

    def test_a_dedicated_card_reporting_no_heap_is_unknown(self):
        self.assertEqual(vram.detect([device('weird', 0)])['kind'], 'unknown')


class FakeGpuTests(unittest.TestCase):
    def test_the_test_switch(self):
        real = [RTX_4090]
        with mock.patch.dict('os.environ', {'KZSF_FAKE_GPU': ''}):
            self.assertEqual(health.fake_devices(real), real)
        with mock.patch.dict('os.environ', {'KZSF_FAKE_GPU': 'NVIDIA GeForce GTX 980M|2|4096|3600'}):
            fake = health.fake_devices(real)
            self.assertEqual((fake[0]['name'], fake[0]['type'], fake[0]['vram_mb'], fake[0]['budget_mb']),
                             ('NVIDIA GeForce GTX 980M', 2, 4096, 3600))
            self.assertEqual(vram.detect(fake)['mb'], 4096)
        with mock.patch.dict('os.environ', {'KZSF_FAKE_GPU': 'Deck|1|6000;Intel UHD|1|8192'}):
            self.assertEqual([d['type'] for d in health.fake_devices(real)], [1, 1])
        with mock.patch.dict('os.environ', {'KZSF_FAKE_GPU': 'broken'}):
            self.assertEqual(health.fake_devices(real), real)


class BudgetTests(unittest.TestCase):
    def test_parse_and_normalize(self):
        self.assertEqual(vram.parse_budget('auto'), 'auto')
        for text, mb in (('4096', 4096), ('4', 4096), ('4 GB', 4096), ('6', 6144), (8192, 8192), ('2.5', 2560)):
            self.assertEqual(vram.parse_budget(text), mb, text)
        for text in ('', 'x', '0', '-1', '100000', None):
            self.assertEqual(vram.parse_budget(text), 'auto', text)
        self.assertEqual(vram.normalize_budget('4'), '4096')
        self.assertEqual(vram.normalize_budget('5000'), '4096')   # the closest offered size
        self.assertEqual(vram.normalize_budget('40960'), '8192')
        self.assertEqual(vram.normalize_budget('nonsense'), 'auto')

    def test_the_players_budget_replaces_the_detected_size(self):
        big, small = vram.detect([RTX_4090]), vram.detect([GTX_980M_4])
        self.assertEqual(vram.budget_mb('4096', big), (4096, 'chosen'))
        self.assertEqual(vram.budget_mb('auto', big), (24138, 'detected'))
        self.assertEqual(vram.budget_mb('8192', small), (8192, 'chosen'))
        # Also where the size is unknown (a Steam Deck player picks 4 GB by hand).
        self.assertEqual(vram.budget_mb('4096', vram.detect([DECK])), (4096, 'chosen'))
        self.assertEqual(vram.budget_mb('4096', vram.detect([])), (4096, 'chosen'))


class TableTests(unittest.TestCase):
    def test_the_shipped_table_is_valid(self):
        table = vram.load_table(vram.TABLE_FILE)
        self.assertGreater(table['version'], 0)
        self.assertEqual(table['budget_choices_mb'], [2048, 3072, 4096, 6144, 8192])
        self.assertEqual([t['id'] for t in table['tiers']], ['minimal', 'small', 'medium', 'large', 'huge'])
        for group, entries in table['options'].items():
            for value, entry in entries.items():
                self.assertIsInstance(entry['min_mb'], int, (group, value))
                self.assertLessEqual(entry['min_mb'], entry.get('warn_mb', 10 ** 6), (group, value))
        # Every limited option exists in the launcher.
        self.assertEqual(set(table['options']['render_resolution']), set(core.RENDER_RESOLUTIONS))
        self.assertEqual(set(table['options']['res_method']), set(core.RES_METHODS))
        self.assertEqual(set(table['options']['frame_gen']), set(core.FRAME_GENS))
        self.assertEqual(set(table['options']['frame_gen_multiplier']), set(core.FRAME_GEN_MULTIPLIERS))
        self.assertTrue(set(table['options']['graphics_preset']) <= set(core.GRAPHICS_PRESETS))

    def test_missing_or_broken_table_greys_nothing_out(self):
        with tempfile.TemporaryDirectory() as folder:
            bad = Path(folder) / 'bad.json'
            for text in ('', '{', '[]', '{"options": 3}'):
                bad.write_text(text, encoding='utf-8')
                table = vram.load_table(bad)
                self.assertEqual(table['version'], 0, text)
                self.assertFalse(vram.option_state('render_resolution', '4K', 2048, 'detected', 'en', False, table)['off'])
            self.assertEqual(vram.load_table(Path(folder) / 'missing.json')['version'], 0)
            # Auto's preset still works from the built-in limits.
            self.assertEqual(vram.preset_for(8192, table), 'medium')

    def test_an_edited_table_is_all_it_takes(self):
        table = json.loads(json.dumps(vram.load_table()))
        table['options']['render_resolution']['native']['min_mb'] = 3500
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / 'tiers.json'
            path.write_text(json.dumps(table), encoding='utf-8')
            edited = vram.load_table(path)
        self.assertFalse(vram.option_state('render_resolution', 'native', 4096, 'detected', 'en', False, edited)['off'])
        self.assertTrue(vram.option_state('render_resolution', 'native', 1500, 'detected', 'en', False)['off'])
        # Low VRAM mode (2026-12-22): 1080p is selectable from 2 GB, marked tight.
        low = vram.option_state('render_resolution', 'native', 2048, 'chosen', 'en', False)
        self.assertEqual((low['off'], low['warn']), (False, True))

    def test_tiers(self):
        for mb, tier in ((2048, 'minimal'), (3500, 'small'), (4096, 'small'), (6144, 'medium'), (8192, 'large'),
                         (12288, 'huge'), (24138, 'huge')):
            self.assertEqual(vram.tier_of(mb)['id'], tier, mb)
        self.assertIsNone(vram.tier_of(None))

    def test_auto_preset_keeps_its_old_numbers(self):
        # The limits moved into the table: nothing changes for a card (the old code: 16000 / 10000 / 6000).
        for mb, expected in ((0, 'medium'), (2048, 'low'), (4096, 'low'), (5999, 'low'), (6000, 'medium'),
                             (8192, 'medium'), (9999, 'medium'), (10000, 'high'), (12288, 'high'), (15999, 'high'),
                             (16000, 'ultra'), (24138, 'ultra')):
            card = ('NVIDIA GeForce GTX 980M', mb)
            self.assertEqual(core.auto_preset(card)[0], expected, mb)
        self.assertEqual(core.auto_preset(('NVIDIA GeForce RTX 3070', 8192)), ('medium', 'dlss'))


class OptionStateTests(unittest.TestCase):
    def state(self, group, value, mb, lang='en', override=False, source='detected'):
        return vram.option_state(group, value, mb, source, lang, override)

    def test_980m_4gb(self):
        mb = 4096
        self.assertFalse(self.state('render_resolution', '720p', mb)['off'])
        for value in ('1440p', '1800p', '4K'):
            self.assertTrue(self.state('render_resolution', value, mb)['off'], value)
        # Measured on a simulated 4 GB limit: 1080p and DLSS Performance survive, so allowed but marked tight.
        self.assertEqual((self.state('render_resolution', 'native', mb)['off'], self.state('render_resolution', 'native', mb)['warn']), (False, True))
        self.assertTrue(self.state('graphics_preset', 'medium', mb)['off'])
        self.assertFalse(self.state('graphics_preset', 'low', mb)['off'])
        self.assertFalse(self.state('graphics_preset', 'auto', mb)['off'])
        self.assertFalse(self.state('graphics_preset', 'custom', mb)['off'])
        self.assertFalse(self.state('res_method', 'upscale', mb)['off'])
        for value in ('dlss', 'fsr4'):
            self.assertEqual((self.state('res_method', value, mb)['off'], self.state('res_method', value, mb)['warn']), (False, True))
        self.assertFalse(self.state('frame_gen', 'off', mb)['off'])
        self.assertTrue(self.state('frame_gen', 'fsr3', mb)['off'])
        self.assertTrue(self.state('frame_gen_multiplier', '3', mb)['off'])
        self.assertFalse(self.state('frame_gen_multiplier', '2', mb)['off'])

    def test_8gb(self):
        mb = 8192
        for value in ('720p', 'native', '1440p', '1800p', '4K'):
            self.assertFalse(self.state('render_resolution', value, mb)['off'], value)
        # 1800p and 4K are allowed but marked tight below 12 GB.
        self.assertTrue(self.state('render_resolution', '4K', mb)['warn'])
        self.assertFalse(self.state('render_resolution', 'native', mb)['warn'])
        self.assertEqual(self.state('graphics_preset', 'medium', mb)['off'], False)
        self.assertTrue(self.state('graphics_preset', 'high', mb)['off'])
        for value in ('fsr4', 'dlss'):
            self.assertFalse(self.state('res_method', value, mb)['off'])
        self.assertFalse(self.state('frame_gen_multiplier', '4', mb)['off'])

    def test_16gb_and_up_greys_nothing(self):
        for mb in (16384, 24138):
            for group, entries in vram.load_table()['options'].items():
                for value in entries:
                    state = self.state(group, value, mb)
                    self.assertEqual((state['off'], state['warn'], state['why']), (False, False, ''), (group, value))

    def test_nothing_is_greyed_when_the_size_is_unknown(self):
        for group, entries in vram.load_table()['options'].items():
            for value in entries:
                self.assertEqual(vram.option_state(group, value, None, 'shared')['off'], False)

    def test_reasons_in_english_and_spanish(self):
        self.assertEqual(self.state('render_resolution', '4K', 4096)['why'],
                         'Needs about 8 GB of video memory; you have 4 GB.')
        self.assertEqual(self.state('render_resolution', '4K', 4096, 'es')['why'],
                         'Necesita unos 8 GB de memoria de video; tienes 4 GB.')
        self.assertEqual(self.state('frame_gen', 'dlss', 4096, 'es')['short'], 'necesita unos 5 GB')
        self.assertEqual(self.state('res_method', 'dlss', 4096, 'es')['short'], 'justo con 4 GB')
        self.assertIn('your budget is 4 GB', self.state('render_resolution', '4K', 4096, source='chosen')['why'])
        self.assertIn('tu presupuesto es 4 GB', self.state('render_resolution', '4K', 4096, 'es', source='chosen')['why'])
        self.assertIn('Tight on 8 GB', self.state('render_resolution', '4K', 8192)['why'])
        # Unknown language: English.
        self.assertTrue(self.state('render_resolution', '4K', 4096, 'fr')['why'].startswith('Needs'))
        # One line each.
        for lang in ('en', 'es'):
            for mb in (2048, 4096, 8192):
                for group, entries in vram.load_table()['options'].items():
                    for value in entries:
                        why = self.state(group, value, mb, lang)['why']
                        self.assertNotIn('\n', why)

    def test_override_unlocks_but_keeps_the_reason(self):
        locked = self.state('render_resolution', '4K', 4096)
        unlocked = self.state('render_resolution', '4K', 4096, override=True)
        self.assertEqual((locked['off'], locked['warn']), (True, False))
        self.assertEqual((unlocked['off'], unlocked['warn']), (False, True))
        self.assertEqual(locked['why'], unlocked['why'])

    def test_annotate_and_note(self):
        entries = [[v, v] for v in core.RENDER_RESOLUTIONS]
        out = vram.annotate('render_resolution', entries, 4096, 'detected', 'en')
        self.assertEqual([bool(o[2].get('off')) for o in out], [False, False, True, True, True])
        self.assertEqual(out[0][2], {})
        self.assertIn('3 greyed out', vram.note(out, 4096, 'en'))
        self.assertIn('3 en gris', vram.note(vram.annotate('render_resolution', entries, 4096, 'detected', 'es'), 4096, 'es'))
        unlocked = vram.annotate('render_resolution', entries, 4096, 'detected', 'en', True)
        self.assertIn('Unlocked', vram.note(unlocked, 4096, 'en', True))
        self.assertEqual(vram.note(vram.annotate('render_resolution', entries, 24138, 'detected', 'en'), 24138), '')
        self.assertEqual(vram.annotate('render_resolution', entries, None, 'shared')[1][2], {})


class HealthTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        user = Path(self.temp.name) / 'user'
        user.mkdir()
        for patcher in (mock.patch.object(core, 'USER_DIR', user), mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                        mock.patch.object(core, 'LANG', 'en'),
                        mock.patch.object(core, 'graphics_card', return_value=('', 0))):
            patcher.start()
            self.addCleanup(patcher.stop)

    def check(self, dev, graphics=None, lang='en', **settings):
        probe = {'error': '', 'devices': [dev] if dev else []}
        with mock.patch.object(core, 'LANG', lang):
            return health.check_vram(health.Context(core, {'game_dir': '', **settings}, graphics or {}, 'web', probe))

    def test_check_my_setup_shows_the_size_and_the_tier(self):
        result = self.check(RTX_3070)
        self.assertEqual(result.status, 'ok')
        self.assertIn('8 GB', result.detail)
        self.assertIn('7.5-12 GB', result.detail)
        self.assertIn('greyed out', result.detail)
        self.assertIn('nivel 12 GB o más', self.check(RTX_4090, lang='es').detail)
        self.assertIn('Nothing is greyed out', self.check(RTX_4090).detail)
        self.assertIn('Nada está en gris', self.check(RTX_4090, lang='es').detail)

    def test_integrated_is_a_warning_and_never_greys(self):
        result = self.check(DECK)
        self.assertEqual(result.status, 'warn')
        self.assertIn('nothing is greyed out', result.detail)
        self.assertEqual(self.check(DECK, lang='es').status, 'warn')

    def test_unknown_gpu_says_nothing(self):
        self.assertIsNone(self.check(None))

    def test_980m_4gb_is_told_what_it_cannot_do(self):
        result = self.check(GTX_980M_4, graphics={'render_resolution': '1440p'})
        self.assertEqual(result.status, 'warn')   # 1440p needs 5 GB; 1080p is allowed (tight) after the 4 GB runs
        self.assertIn('1440p', result.detail)
        self.assertEqual(self.check(GTX_980M_4, graphics={'render_resolution': '720p'}).status, 'ok')
        self.assertEqual(self.check(GTX_980M_4).status, 'ok')

    def test_chosen_budget_counts(self):
        result = self.check(RTX_4090, graphics={'vram_budget': '2048'})
        self.assertEqual(result.status, 'warn')   # under 3800
        result = self.check(RTX_4090, graphics={'vram_budget': '6144'})
        self.assertIn('budget chosen by you', result.detail)
        self.assertEqual(result.status, 'ok')
        # Chosen larger than the card: the player knows better.
        self.assertEqual(self.check(GTX_980M_4, graphics={'vram_budget': '8192', 'render_resolution': 'native'}).status, 'ok')

    def test_chosen_options_the_memory_cannot_carry_are_listed(self):
        result = self.check(GTX_980M_4, graphics={'render_resolution': '720p'}, res_method='dlss', frame_gen='fsr3', frame_gen_multiplier='3')
        self.assertEqual(result.status, 'warn')
        self.assertIn('fsr3', result.detail)


class PageTests(unittest.TestCase):
    """The Graphics page the window and the browser launcher both draw (kzsf_web.Api): same object, same calls."""

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        user = Path(self.temp.name) / 'user'
        user.mkdir()
        self.probe = {'error': '', 'devices': [GTX_980M_4]}
        self.card = ('NVIDIA GeForce GTX 980M', 4096)
        patches = [mock.patch.object(core, 'USER_DIR', user), mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: self.card),
                   mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: self.probe),
                   mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: self.probe),
                   # OWL: XeSS as if its DLL were there (its own greying is tests/test_xess.py).
                   mock.patch.object(core.kzsf_xess, 'status', lambda folder: {
                       'ok': True, 'reason': 'ready', 'folder': str(folder), 'version': ''})]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)

    def api(self, lang='en'):
        core.LANG = lang
        return kzsf_web.Api(core)

    def item(self, state, key):
        for page in state['pages']:
            for section in page.get('sections', []):
                for item in section.get('items', []):
                    if item.get('key') == key:
                        return item
        self.fail(key)

    def greyed(self, item):
        return [o[0] for o in item['options'] if len(o) > 2 and o[2].get('off')]

    def test_980m_4gb_greys_what_it_cannot_carry(self):
        state = self.api().get_state()
        self.assertEqual(self.greyed(self.item(state, 'render_resolution')), ['1440p', '1800p', '4K'])
        self.assertEqual(self.greyed(self.item(state, 'graphics_preset')), ['medium', 'high', 'ultra'])
        self.assertEqual(self.greyed(self.item(state, 'res_method')), [])
        self.assertEqual(self.greyed(self.item(state, 'frame_gen')), ['fsr3', 'dlss'])
        self.assertIn('Needs about 8 GB', self.item(state, 'render_resolution')['options'][4][2]['why'])
        self.assertIn('greyed out', self.item(state, 'render_resolution')['vram_note'])
        self.assertEqual(state['vram']['kind'], 'dedicated')
        self.assertIn('GTX 980M: 4 GB', state['vram']['line'])

    def test_spanish_page(self):
        state = self.api('es').get_state()
        self.assertIn('Necesita unos 8 GB', self.item(state, 'render_resolution')['options'][4][2]['why'])
        self.assertIn('en gris', self.item(state, 'render_resolution')['vram_note'])
        self.assertIn('Presupuesto', self.item(state, 'vram_budget')['label'])

    def test_a_big_card_gets_the_page_it_always_had(self):
        self.probe = {'error': '', 'devices': [RTX_4090]}
        self.card = ('NVIDIA GeForce RTX 4090', 24564)
        state = self.api().get_state()
        for key in ('render_resolution', 'graphics_preset', 'res_method', 'frame_gen', 'frame_gen_multiplier'):
            item = self.item(state, key)
            self.assertEqual([o[2] for o in item['options']], [{}] * len(item['options']), key)
            self.assertEqual(item.get('vram_note', ''), '', key)

    def test_shared_and_unknown_memory_grey_nothing(self):
        for probe, card in (({'error': '', 'devices': [DECK]}, ('', 0)), ({'error': 'crash', 'devices': []}, ('', 0)),
                            ({'error': '', 'devices': [INTEL_UHD]}, ('Intel(R) UHD Graphics 620', 128))):
            self.probe, self.card = probe, card
            state = self.api().get_state()
            self.assertEqual(self.greyed(self.item(state, 'render_resolution')), [])
            for key in ('render_resolution', 'graphics_preset', 'res_method', 'frame_gen'):
                self.assertEqual(self.greyed(self.item(state, key)), [], key)
                self.assertEqual(self.item(state, key).get('vram_note', ''), '', key)
            self.assertIsNone(state['vram']['mb'])

    def test_budget_choice_greys_and_is_written_to_the_ini(self):
        self.probe = {'error': '', 'devices': [RTX_4090]}
        self.card = ('NVIDIA GeForce RTX 4090', 24564)
        api = self.api()
        answer = api.set('vram_budget', '4096')
        self.assertEqual(answer['values']['vram_budget'], '4096')
        item = self.item({'pages': answer['pages']}, 'render_resolution')
        self.assertEqual(self.greyed(item), ['1440p', '1800p', '4K'])
        self.assertIn('your budget is 4 GB', item['options'][4][2]['why'])
        # Auto keeps saying what it would use (the card's 24 GB) while a budget is chosen.
        self.assertEqual(self.item({'pages': answer['pages']}, 'vram_budget')['options'][0][1], 'Auto (24 GB detected)')
        self.assertIn('vram_budget=4096', core.SETTINGS_FILE.read_text(encoding='utf-8'))
        # Auto's preset follows the budget: Low (the card is not 4 GB, the player said so).
        self.assertEqual(core.auto_preset(api._card())[0], 'low')
        self.assertEqual(api.set('vram_budget', 'auto')['values']['vram_budget'], 'auto')
        self.assertIn('vram_budget=auto', core.SETTINGS_FILE.read_text(encoding='utf-8'))
        self.assertEqual(api.set('vram_budget', '4.2e')['values']['vram_budget'], 'auto')

    def test_override_unlocks_and_never_blocks(self):
        api = self.api()
        answer = api.set('vram_override', True)
        item = self.item({'pages': answer['pages']}, 'render_resolution')
        self.assertEqual(self.greyed(item), [])
        self.assertTrue(item['options'][4][2]['warn'])
        self.assertIn('Unlocked', item['vram_note'])
        self.assertTrue(answer['values']['vram_override'])
        self.assertTrue(json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8'))['vram_override'])
        # A saved value the memory cannot carry is kept as it is, not clamped.
        api.set('render_resolution', '4K')
        self.assertEqual(api.set('vram_override', False)['values']['render_resolution'], '4K')

    def test_the_budget_choices_and_their_labels(self):
        item = self.item(self.api().get_state(), 'vram_budget')
        self.assertEqual([o[0] for o in item['options']], ['auto', '2048', '3072', '4096', '6144', '8192'])
        self.assertEqual([o[1] for o in item['options']][1:], ['2 GB', '3 GB', '4 GB', '6 GB', '8 GB or more'])
        self.assertEqual(item['options'][0][1], 'Auto (4 GB detected)')
        self.assertIn('caps the GPU copy buffers', item['help'])

    def test_a_late_probe_redraws_the_page(self):
        self.probe = None   # the page draws before the probe answers: the launcher's own guess
        api = self.api()
        events = []
        api._window = mock.Mock(push=lambda kind, data: events.append((kind, data)))
        state = api.get_state()
        self.assertTrue(api._vram_late)
        self.assertEqual(self.greyed(self.item(state, 'render_resolution')), ['1440p', '1800p', '4K'])  # card guess: 4 GB
        self.probe = {'error': '', 'devices': [DECK]}
        api._probe_job()
        self.assertEqual(events[0][0], 'state')
        self.assertEqual(self.greyed(self.item(events[0][1], 'render_resolution')), [])


class WarmupTests(unittest.TestCase):
    """The launcher's note on the game's shader warm-up rule (free commit 12000 / 14000 MiB, free RAM 2500)."""

    def test_edges(self):
        for free, mode in ((0, 'skip'), (11999, 'skip'), (12000, 'light'), (13999, 'light'), (14000, 'light'),
                           (14001, 'keep'), (60000, 'keep')):
            self.assertEqual(health.warmup_mode(free), mode, free)

    def test_little_free_ram_is_light_even_with_commit_to_spare(self):
        self.assertEqual(health.warmup_mode(40000, 2500), 'light')
        self.assertEqual(health.warmup_mode(40000, 2501), 'keep')
        self.assertEqual(health.warmup_mode(11000, 99999), 'skip')

    def with_memory(self, commit_free, ram_free=16000, lang='en'):
        status = {'ram': 32000, 'commit_limit': 60000, 'commit_free': commit_free, 'ram_free': ram_free}
        return mock.patch.multiple('guest_memory', memory_status=lambda: status), mock.patch.object(core, 'LANG', lang)

    def test_note_and_check_text(self):
        import guest_memory  # noqa: F401
        for lang, word in (('en', 'warm-up'), ('es', 'precompilación')):
            start = health.GAME_START_PRIVATE_MB  # the launcher's snapshot is taken before the game's own start-up
            for free, mode in ((11999 + start, 'skip'), (12000 + start, 'light'), (14001 + start, None)):
                a, b = self.with_memory(free, lang=lang)
                with a, b:
                    note = health.warmup_note(core)
                    ctx = health.Context(core, {'game_dir': ''}, {}, 'web', {'error': '', 'devices': []})
                    result = health.check_warmup(ctx)
                if mode is None:
                    self.assertEqual(note, '')       # fine: nothing is shown
                    self.assertIsNone(result)
                else:
                    self.assertIn(word, note)
                    self.assertIn(str(round(free / 1024, 1)), note)
                    self.assertEqual(result.status, 'warn')
                    self.assertNotIn('\n', note)
                    self.assertNotIn('will be smooth', note.lower())  # no promise of smoothness

    def test_no_memory_reading_shows_nothing(self):
        with mock.patch('guest_memory.memory_status', return_value=None):
            self.assertEqual(health.warmup_note(core), '')
            self.assertIsNone(health.warmup_state(core))


class CpuLineTests(unittest.TestCase):
    def test_line_with_fake_values(self):
        memory = {'ram': 32768, 'commit_free': 20480}
        with mock.patch.object(core, 'LANG', 'en'):
            line = health.cpu_line(core, {'name': 'AMD Ryzen 7 5800X3D 8-Core Processor', 'cores': 8, 'threads': 16}, memory)
            self.assertEqual(line, 'AMD Ryzen 7 5800X3D 8-Core Processor, 8 cores / 16 threads, 32.0 GB RAM, 20.0 GB free virtual memory')
            self.assertEqual(health.cpu_line(core, {'name': '', 'cores': 0, 'threads': 12}, {}), '?, 12 threads')
            self.assertEqual(health.cpu_line(core, {'name': 'X', 'cores': 0, 'threads': 0}, {}), 'X')
        with mock.patch.object(core, 'LANG', 'es'):
            self.assertIn('núcleos / 16 hilos', health.cpu_line(core, {'name': 'X', 'cores': 8, 'threads': 16}, memory))

    def test_real_reading_never_raises_and_is_in_the_report(self):
        info = health.cpu_info()
        self.assertEqual(set(info), {'name', 'cores', 'threads'})
        with mock.patch.object(health.ctypes, 'WinDLL', side_effect=OSError), mock.patch('os.cpu_count', return_value=4):
            self.assertEqual(health.cpu_info()['threads'], 4)
        with mock.patch.object(health, 'cpu_info', return_value={'name': 'Fake CPU 9000', 'cores': 6, 'threads': 12}):
            text = health.report_text(core)
        self.assertIn('Fake CPU 9000, 6', text)


if __name__ == '__main__':
    unittest.main()
