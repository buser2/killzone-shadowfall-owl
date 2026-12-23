# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher's new look (launcher/web/app2.js, layout.js, style2.css): its texts in English and Spanish, the
"launcher_ui" setting and KZSF_LAUNCHER_LOOK, "Recommended for your PC" (kzsf_web.Api._recommend), the page with
both looks in it, and the layout rule: every item of every page shows exactly once in the new look (run with
Node on the real pages; skipped without Node)."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402

WEB = ROOT / 'launcher' / 'web'
VULKAN_13 = (1 << 22) | (3 << 12) | 280


def device(name, mb, kind=2, budget=0):
    return {'name': name, 'type': kind, 'api': VULKAN_13, 'vendor': 0x10de, 'driver': 0, 'vram_mb': mb,
            'budget_mb': budget, 'missing': []}


GTX_980M_4 = device('NVIDIA GeForce GTX 980M', 4096, budget=3600)
RTX_4090 = device('NVIDIA GeForce RTX 4090', 24138, budget=23370)
DECK = device('AMD Custom GPU 0405 (RADV VANGOGH)', 6000, kind=1, budget=7000)


class TextTests(unittest.TestCase):
    def test_english_and_spanish_have_the_same_keys(self):
        en, es = kzsf_web.WEB_TEXTS['en'], kzsf_web.WEB_TEXTS['es']
        self.assertEqual(sorted(set(en) - set(es)), [])
        self.assertEqual(sorted(set(es) - set(en)), [])
        for key in en:
            if key.startswith('ui_'):
                self.assertTrue(en[key] and es[key], key)
                self.assertEqual(type(en[key]), type(es[key]), key)
        self.assertEqual(len(en['ui_look_labels']), len(kzsf_web.LOOKS))
        self.assertEqual(len(es['ui_look_labels']), len(kzsf_web.LOOKS))

    def test_placeholders_match(self):
        en, es = kzsf_web.WEB_TEXTS['en'], kzsf_web.WEB_TEXTS['es']
        for key in en:
            if key.startswith('ui_') and isinstance(en[key], str):
                self.assertEqual(set(re.findall(r'\{(\w+)\}', en[key])), set(re.findall(r'\{(\w+)\}', es[key])), key)


class PageBase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        user = Path(self.temp.name) / 'user'
        user.mkdir()
        self.probe = {'error': '', 'devices': [RTX_4090]}
        self.card = ('NVIDIA GeForce RTX 4090', 24564)
        patches = [mock.patch.object(core, 'USER_DIR', user), mock.patch.object(core, 'SETTINGS_FILE', user / 'settings.ini'),
                   mock.patch.object(core, 'LAUNCHER_FILE', user / 'launcher.json'),
                   mock.patch.object(core, 'LANG', 'en'),
                   mock.patch.object(core, 'graphics_card', lambda: self.card),
                   mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: self.probe),
                   mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: self.probe),
                   mock.patch.dict('os.environ', {'KZSF_LAUNCHER_LOOK': ''})]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)

    def api(self, lang='en'):
        core.LANG = lang
        return kzsf_web.Api(core)

    def saved(self):
        return json.loads(core.LAUNCHER_FILE.read_text(encoding='utf-8')) if core.LAUNCHER_FILE.is_file() else {}


class LookSettingTests(PageBase):
    def test_new_by_default_and_nothing_saved_for_it(self):
        state = self.api().get_state()
        self.assertEqual(state['values']['launcher_ui'], 'new')
        self.assertEqual(state['look_env'], '')
        self.assertNotIn('launcher_ui', self.saved())

    def test_the_setting_is_saved_and_checked(self):
        api = self.api()
        self.assertEqual(api.set('launcher_ui', 'new'), 'new')
        self.assertEqual(self.saved()['launcher_ui'], 'new')
        self.assertEqual(api.get_state()['values']['launcher_ui'], 'new')
        self.assertEqual(api.set('launcher_ui', 'classic'), 'classic')
        self.assertEqual(self.saved()['launcher_ui'], 'classic')
        self.assertEqual(api.get_state()['values']['launcher_ui'], 'classic')
        self.assertEqual(api.set('launcher_ui', '<script>'), 'new')
        self.assertEqual(self.saved()['launcher_ui'], 'new')

    def test_a_broken_saved_value_reads_the_default(self):
        core.LAUNCHER_FILE.write_text(json.dumps({'launcher_ui': 'neon'}), encoding='utf-8')
        self.assertEqual(self.api().get_state()['values']['launcher_ui'], 'new')

    def test_upscaling_help_is_honest_at_4k(self):
        # owl-tools/research/RENDER-SIZE-4K-QUALITY.md: at a 4K output Quality, Balanced and Performance draw the
        # same 1080p scene as Native (kzsf_launcher.UPSCALE_RENDER); Ultra performance 720p; Full 4K.
        row = core.UPSCALE_RENDER['3840x2160']
        self.assertEqual({row['quality'], row['balanced'], row['performance']}, {'1920x1080'})
        self.assertEqual(row['ultra'], '1280x720')
        en, es = kzsf_web.WEB_TEXTS['en']['upscale_quality_help'], kzsf_web.WEB_TEXTS['es']['upscale_quality_help']
        for text in ('same 1080p scene as Native', 'not faster', '720p at 4K', 'true 4K at 4K'):
            self.assertIn(text, en)
        for text in ('misma escena de 1080p que Nativa', 'no van más rápido', '720p en 4K', '4K real en 4K'):
            self.assertIn(text, es)

    def test_one_click_classic_view(self):
        js = (WEB / 'app2.js').read_text(encoding='utf-8')
        self.assertIn("setValue('launcher_ui', 'classic')", js)
        for lang in ('en', 'es'):
            self.assertTrue(kzsf_web.WEB_TEXTS[lang]['ui_classic_view'])

    def test_the_environment_overrides_for_one_run(self):
        with mock.patch.dict('os.environ', {'KZSF_LAUNCHER_LOOK': ' New '}):
            self.assertEqual(self.api().get_state()['look_env'], 'new')
        with mock.patch.dict('os.environ', {'KZSF_LAUNCHER_LOOK': 'retro'}):
            self.assertEqual(self.api().get_state()['look_env'], '')

    def test_the_switch_is_on_the_advanced_page_in_both_languages(self):
        for lang, labels in (('en', ['Classic', 'New']), ('es', ['Clásico', 'Nuevo'])):
            pages = self.api(lang).get_state()['pages']
            advanced = next(p for p in pages if p['id'] == 'advanced')
            item = next(i for s in advanced['sections'] for i in s.get('items', []) if i.get('key') == 'launcher_ui')
            self.assertEqual([o[0] for o in item['options']], ['classic', 'new'])
            self.assertEqual([o[1] for o in item['options']], labels)


class RecommendTests(PageBase):
    def test_a_big_rtx_card(self):
        r = self.api().get_state()['recommend']
        self.assertEqual((r['preset'], r['method']), ('ultra', 'dlss'))
        self.assertEqual(r['preset_label'], 'Ultra')
        self.assertIn('RTX 4090', r['card'])
        self.assertIn('DLSS', r['method_label'])

    def test_a_4gb_card(self):
        self.probe = {'error': '', 'devices': [GTX_980M_4]}
        self.card = ('NVIDIA GeForce GTX 980M', 4096)
        r = self.api('es').get_state()['recommend']
        self.assertEqual((r['preset'], r['preset_label'], r['method']), ('low', 'Bajo', 'upscale'))

    def test_shared_memory_gets_medium(self):
        self.probe = {'error': '', 'devices': [DECK]}
        self.card = ('', 0)
        r = self.api().get_state()['recommend']
        self.assertEqual(r['preset'], 'medium')
        self.assertIsNone(r['mb'])

    def test_the_budget_changes_it_and_using_it_is_auto(self):
        api = self.api()
        answer = api.set('vram_budget', '4096')
        self.assertEqual(answer['recommend']['preset'], 'low')
        values = api.set('graphics_preset', 'auto')['values']
        self.assertEqual(values['graphics_preset'], 'auto')
        self.assertEqual(self.saved()['graphics_preset'], 'auto')


class PageHtmlTests(unittest.TestCase):
    def test_both_looks_in_one_page(self):
        html = kzsf_web.page_html()
        for marker in ('/*STYLE*/', '/*STYLE2*/', '/*SCRIPT*/'):
            self.assertNotIn(marker, html)
        self.assertIn('<style id="css-classic">', html)
        self.assertIn('<style id="css-new" media="not all">', html)
        self.assertLess(html.index('function owlLayout'), html.index('function renderPage()'))
        self.assertLess(html.index('function renderPage()'), html.index('function renderNew()'))
        self.assertIn('.hero2', html)
        self.assertIn('--rail', html)

    def test_every_text_the_new_look_asks_for_exists(self):
        js = (WEB / 'app2.js').read_text(encoding='utf-8') + (WEB / 'layout.js').read_text(encoding='utf-8')
        wanted = set(re.findall(r"\bT\('(\w+)'\)", js))
        self.assertTrue(wanted)
        with tempfile.TemporaryDirectory() as temp, \
                mock.patch.object(core, 'LAUNCHER_FILE', Path(temp) / 'launcher.json'), \
                mock.patch.object(core, 'SETTINGS_FILE', Path(temp) / 'settings.ini'), \
                mock.patch.object(core, 'graphics_card', lambda: ('', 0)), \
                mock.patch.object(kzsf_web.kzsf_health, 'probe_result', lambda: {'error': '', 'devices': []}), \
                mock.patch.object(kzsf_web.kzsf_health, 'gpu_info', lambda core, fresh=False: {'error': '', 'devices': []}):
            for lang in ('en', 'es'):
                with mock.patch.object(core, 'LANG', lang):
                    texts = kzsf_web.Api(core)._texts()
                self.assertEqual(sorted(wanted - set(texts)), [], lang)


@unittest.skipUnless(shutil.which('node'), 'Node is not installed')
class LayoutTests(PageBase):
    RUN = r'''
const { owlLayout, owlLayoutCount } = require(process.argv[1]);
let data = '';
process.stdin.on('data', d => data += d).on('end', () => {
  const pages = JSON.parse(data);
  const layout = owlLayout(pages, k => k);
  console.log(JSON.stringify({ counts: owlLayoutCount(pages, layout),
    primary: layout.primary.map(p => p.id), more: layout.more.map(p => p.id),
    pages: Object.fromEntries(layout.all.map(p => [p.id, (p.sections || []).concat(...(p.tabs || []).map(t => t.sections))
      .flatMap(s => (s.items || []).map(i => i.key || i.type))])) }));
});'''

    def layout(self, pages):
        out = subprocess.run(['node', '-e', self.RUN, str(WEB / 'layout.js')], input=json.dumps(pages),
                             capture_output=True, text=True, encoding='utf-8', timeout=60)
        self.assertEqual(out.returncode, 0, out.stderr)
        return json.loads(out.stdout)

    def check(self, pages):
        result = self.layout(pages)
        wrong = [c for c in result['counts'] if c['n'] != 1]
        self.assertEqual(wrong, [])
        self.assertGreater(len(result['counts']), 80)
        return result

    def test_every_item_shows_once(self):
        result = self.check(self.api().get_state()['pages'])
        self.assertEqual(result['primary'], ['home', 'graphics', 'display', 'controls', 'performance', 'health'])
        self.assertEqual(result['more'], ['trophies', 'online', 'cheats', 'advanced'])
        pages = result['pages']
        self.assertIn('vram_budget', pages['performance'])
        self.assertIn('vram_override', pages['performance'])
        self.assertIn('precompile', pages['performance'])
        self.assertIn('shader_share', pages['performance'])
        self.assertIn('cache', pages['performance'])
        self.assertIn('paths', pages['performance'])   # Storage (kzsf_paths): next to the shader cache
        self.assertNotIn('paths', pages['advanced'])
        self.assertIn('owl_menu', pages['controls'])   # the in-game OWL tab toggle (owl-1.3 bc2b4ce)
        self.assertIn('third_person', pages['controls'])  # experimental third-person camera (B20)
        self.assertIn('res_method', pages['graphics'])  # its XeSS choice greyed by kzsf_web._xess_select
        self.assertIn('game_language', pages['display'])
        self.assertIn('sound_output', pages['display'])
        self.assertNotIn('vram_budget', pages['graphics'])
        self.assertIn('graphics_preset', pages['graphics'])
        for key in ('draw_pipe', 'launcher_ui', 'launcher_browser', 'reset_all', 'discord_rpc'):
            self.assertIn(key if key != 'reset_all' else 'button', pages['advanced'], key)

    def test_spanish_small_card_and_unknown_pages(self):
        self.probe = {'error': '', 'devices': [GTX_980M_4]}
        self.card = ('NVIDIA GeForce GTX 980M', 4096)
        pages = self.api('es').get_state()['pages']
        self.check(pages)
        pages.append({'id': 'future', 'icon': 'info', 'title': 'Future', 'sections': [{'items': [{'type': 'toggle', 'key': 'x'}]}]})
        result = self.check(pages)
        self.assertEqual(result['more'][-1], 'future')


if __name__ == '__main__':
    unittest.main()
