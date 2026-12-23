"""Controller pictures (scripts/pad_art.py, launcher/web/img/pads, launcher/kzsf_pads.py, web/pads.js):
the detection table, the SVG files (ids, valid XML, nothing external, small), the page hook and the
prompt setting's new choices."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import json
import re
import subprocess
import sys
import unittest
import xml.etree.ElementTree as ET

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_pads  # noqa: E402
import pad_art  # noqa: E402

PAD_DIR = ROOT / 'launcher' / 'web' / 'img' / 'pads'
SVG = '{http://www.w3.org/2000/svg}'
# Every pad: the buttons the pad map can bind (launcher PAD_BUTTONS), the fixed triggers and
# sticks, and the menu buttons. Then each pad's own.
COMMON = {'south', 'east', 'west', 'north', 'dpup', 'dpdown', 'dpleft', 'dpright', 'leftshoulder',
          'rightshoulder', 'lefttrigger', 'righttrigger', 'leftstick', 'rightstick', 'start', 'back', 'guide'}
OWN = {'ds4': {'touchpad'}, 'dualsense': {'touchpad', 'misc1'}, 'xbox': {'misc1'},
       'steam': {'misc1', 'left_paddle1', 'right_paddle1', 'left_paddle2', 'right_paddle2', 'left_trackpad',
                 'right_trackpad'},
       'switch2pro': {'misc1', 'misc2', 'left_paddle1', 'right_paddle1'}, 'generic': set()}
SIZE_CAP = 12 * 1024


class DetectionTests(unittest.TestCase):
    def test_table(self):
        cases = {
            (0x054c, 0x05c4): 'ds4', (0x054c, 0x09cc): 'ds4', (0x054c, 0x0ba0): 'ds4',
            (0x054c, 0x0ce6): 'dualsense', (0x054c, 0x0df2): 'dualsense',
            (0x045e, 0x028e): 'xbox', (0x045e, 0x02ea): 'xbox', (0x045e, 0x0b12): 'xbox', (0x045e, 0x0b13): 'xbox',
            (0x045e, 0x0b00): 'xbox',
            (0x057e, 0x2069): 'switch2pro', (0x057e, 0x2009): 'switch2pro', (0x057e, 0x2008): 'switch2pro',
            (0x28de, 0x1302): 'steam', (0x28de, 0x1303): 'steam', (0x28de, 0x1304): 'steam', (0x28de, 0x1205): 'steam',
            (0x28de, 0x1142): 'steam',
            (0x28de, 0x11ff): 'xbox',  # Steam Input's virtual pad: an Xbox 360 one as far as we can tell
            (0x054c, 0x1234): 'ds4', (0x2dc8, 0x3106): 'generic', (0x1d50, 0x6189): 'generic',
        }
        for (vendor, product), kind in cases.items():
            self.assertEqual(kzsf_pads.pad_kind(vendor, product), kind, f'{vendor:04x}:{product:04x}')
        self.assertEqual(kzsf_pads.pad_kind(0x0f0d, 0x00c1, 'HORI Pro Controller'), 'switch2pro')
        self.assertEqual(kzsf_pads.pad_kind(0x20d6, 0x2001, 'Xbox Series X Controller (PowerA)'), 'xbox')
        self.assertEqual(set(kzsf_pads.IDS.values()) | {'xbox', 'generic'}, set(kzsf_pads.PADS))

    def test_instance_ids(self):
        self.assertEqual(kzsf_pads.parse_instance(r'HID\VID_054C&PID_0CE6&MI_03\A&39BFC9D6&0&0000'), (0x054c, 0x0ce6))
        self.assertEqual(kzsf_pads.parse_instance(
            r'HID\{00001124-0000-1000-8000-00805f9b34fb}_VID&0002054c_PID&09cc\9&1'), (0x054c, 0x09cc))
        self.assertEqual(kzsf_pads.parse_instance(r'HID\VID_045E&PID_0B12&IG_00\8&1'), (0x045e, 0x0b12))
        self.assertIsNone(kzsf_pads.parse_instance(r'ROOT\SYSTEM\0002'))

    def test_only_game_controllers(self):
        # What this PC had on 2026-12-22: a DualSense over USB, Sony headphones (the same vendor,
        # not a pad), Razer keyboard and mouse collections.
        devices = [
            (r'HID\VID_054C&PID_0CE6&MI_03\A&39BFC9D6&0&0000',
             ['HID\\VID_054C&PID_0CE6&MI_03', 'HID_DEVICE_SYSTEM_GAME', 'HID_DEVICE'], 'HID-compliant game controller'),
            (r'HID\{0000110e-0000-1000-8000-00805f9b34fb}_VID&0002054C_PID&0D58\8&1', ['HID_DEVICE_SYSTEM_CONTROL'], 'x'),
            (r'HID\VID_1532&PID_007B&MI_01&COL03\A&2', ['HID_DEVICE_SYSTEM_CONTROL'], 'HID-compliant system controller'),
            (r'HID\VID_054C&PID_0CE6&MI_03&COL02\A&3', ['HID_DEVICE_SYSTEM_GAME'], 'second collection'),
            (r'HID\VID_28DE&PID_11FF&IG_00\9&1', [], 'Steam virtual'),
            (r'HID\VID_045E&PID_0B12&IG_00\8&1', [], 'Xbox'),
        ]
        pads = kzsf_pads.from_devices(devices)
        self.assertEqual([p['kind'] for p in pads], ['dualsense', 'xbox', 'xbox'])
        self.assertTrue(pads[-1]['virtual'])
        self.assertEqual(pads[0]['vid'], '054c')

    def test_detect_never_raises(self):
        self.assertIsInstance(kzsf_pads.detect(), list)


class ArtTests(unittest.TestCase):
    def test_files_are_current(self):
        # The committed files are what scripts/pad_art.py draws.
        result = subprocess.run([sys.executable, '-I', str(ROOT / 'scripts' / 'pad_art.py'), '--check'],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_every_pad(self):
        self.assertEqual(sorted(p.stem for p in PAD_DIR.glob('*.svg')), sorted(kzsf_pads.PADS))
        self.assertEqual(tuple(pad_art.PADS), kzsf_pads.PADS)
        for name in kzsf_pads.PADS:
            with self.subTest(pad=name):
                data = (PAD_DIR / f'{name}.svg').read_bytes()
                self.assertLess(len(data), SIZE_CAP)
                root = ET.fromstring(data)  # well-formed XML
                self.assertEqual(root.tag, f'{SVG}svg')
                self.assertEqual(root.get('data-pad'), name)
                self.assertRegex(root.get('viewBox'), r'^-?[\d.]+ -?[\d.]+ [\d.]+ [\d.]+$')
                ids = [e.get('id') for e in root.iter() if e.get('id')]
                self.assertEqual(len(ids), len(set(ids)), 'duplicate ids')
                buttons = {i[4:] for i in ids if i.startswith('btn-')}
                self.assertEqual(buttons, COMMON | OWN[name])
                for e in root.iter():
                    if (e.get('id') or '').startswith('btn-'):
                        self.assertIn('btn', e.get('class').split())
                        self.assertTrue(e.get('data-label'))
                        self.assertTrue(len(e), 'a button with no shape')

    def test_nothing_external(self):
        for name in kzsf_pads.PADS:
            text = (PAD_DIR / f'{name}.svg').read_text(encoding='utf-8')
            with self.subTest(pad=name):
                self.assertEqual(text.count('xmlns="http://www.w3.org/2000/svg"'), 1)
                text = text.replace('xmlns="http://www.w3.org/2000/svg"', '')
                for bad in ('href', 'http:', 'https:', 'url(', '@import', '<image', '<script', '<foreignObject',
                            'data:', 'on' + 'load', 'onclick'):
                    self.assertNotIn(bad, text)
                # No embedded fonts or bitmaps: plain shapes and text only.
                tags = {re.sub(r'\{.*\}', '', e.tag) for e in ET.fromstring(text).iter()}
                self.assertLessEqual(tags, {'svg', 'title', 'style', 'g', 'path', 'rect', 'circle', 'text'})

    def test_layout_facts(self):
        """Where the buttons are on the real pads (centres in the drawing's millimetres)."""
        def centre(name, button):
            root = ET.fromstring((PAD_DIR / f'{name}.svg').read_bytes())
            group = next(e for e in root.iter() if e.get('id') == f'btn-{button}')
            shape = next(iter(group))
            if shape.tag == f'{SVG}circle':
                return float(shape.get('cx')), float(shape.get('cy'))
            if shape.tag == f'{SVG}rect':
                return (float(shape.get('x')) + float(shape.get('width')) / 2,
                        float(shape.get('y')) + float(shape.get('height')) / 2)
            m = re.search(r'translate\(([-\d.]+) ([-\d.]+)\)', shape.get('transform') or '')
            if m:
                return float(m.group(1)), float(m.group(2))
            points = [(float(x), float(y)) for x, y in re.findall(r'(-?[\d.]+),(-?[\d.]+)', shape.get('d'))]
            xs, ys = [p[0] for p in points], [p[1] for p in points]
            return (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
        for name in ('ds4', 'dualsense'):  # symmetric sticks below the d-pad and face buttons
            lx, ly = centre(name, 'leftstick')
            rx, ry = centre(name, 'rightstick')
            self.assertAlmostEqual(lx, -rx)
            self.assertEqual(ly, ry)
            self.assertGreater(ly, centre(name, 'dpup')[1])
            self.assertLess(centre(name, 'touchpad')[0] ** 2, 1)
        for name in ('xbox', 'switch2pro'):  # left stick high, right stick low
            lx, ly = centre(name, 'leftstick')
            rx, ry = centre(name, 'rightstick')
            self.assertLess(ly, ry, name)
        for name in ('xbox', 'switch2pro'):
            self.assertLess(centre(name, 'leftstick')[0], centre(name, 'dpup')[0])  # stick outside the d-pad
        # Face letters: Xbox Y top, A bottom, B right; Nintendo X top, B bottom, A right.
        def letter(name, button):
            root = ET.fromstring((PAD_DIR / f'{name}.svg').read_bytes())
            group = next(e for e in root.iter() if e.get('id') == f'btn-{button}')
            return group.get('data-label')
        self.assertEqual([letter('xbox', b) for b in ('north', 'east', 'south', 'west')], ['Y', 'B', 'A', 'X'])
        self.assertEqual([letter('steam', b) for b in ('north', 'east', 'south', 'west')], ['Y', 'B', 'A', 'X'])
        self.assertEqual([letter('switch2pro', b) for b in ('north', 'east', 'south', 'west')], ['X', 'A', 'B', 'Y'])
        self.assertEqual([letter('ds4', b) for b in ('north', 'east', 'south', 'west')],
                         ['Triangle', 'Circle', 'Cross', 'Square'])
        # Steam: trackpads below the sticks, d-pad and face buttons outside them.
        self.assertGreater(centre('steam', 'left_trackpad')[1], centre('steam', 'leftstick')[1])
        self.assertLess(centre('steam', 'dpup')[0], centre('steam', 'leftstick')[0])


class PageTests(unittest.TestCase):
    def test_page_script(self):
        web = ROOT / 'launcher' / 'web'
        script = kzsf_pads.page_script(web)
        self.assertTrue(script.startswith('window.KZ_PADS = '))
        self.assertNotIn('</script', script.lower())
        data = json.loads(script.split('\n', 1)[0][len('window.KZ_PADS = '):-1].replace('<\\/', '</'))
        self.assertEqual(sorted(data['svgs']), sorted(kzsf_pads.PADS))
        self.assertEqual(data['ids']['054c:0ce6'], 'dualsense')
        self.assertIn('const OwlPads', script)
        self.assertLess(len(script), 80 * 1024)

    def test_in_the_page(self):
        import kzsf_web
        html = kzsf_web.page_html()
        self.assertIn('window.KZ_PADS = ', html)
        self.assertIn('id="btn-south"', html.replace('\\"', '"'))
        self.assertIn('padPicture', html)

    def test_prompt_choices(self):
        import kzsf_launcher as core
        for lang in ('en', 'es'):
            self.assertEqual(len(core.TEXTS[lang]['prompt_styles']), 6, lang)
        page = (ROOT / 'launcher' / 'kzsf_web.py').read_text(encoding='utf-8')
        self.assertIn("select('prompt_style', 'prompt_style', [0, 1, 2, 3, 4, 5]", page)
        import kzsf_web
        for lang in ('en', 'es'):
            for key in ('pad_picture', 'pad_pic_auto', 'pad_detected', 'pad_none', 'pad_hover_help'):
                self.assertTrue(kzsf_web.WEB_TEXTS[lang][key], (lang, key))
        overlay = (ROOT / 'gpu' / 'shim' / 'gow3_overlay.cpp').read_text(encoding='utf-8')
        self.assertIn('"DualSense (PS5)", "Nintendo"};', overlay)
        settings = (ROOT / 'gpu' / 'shim' / 'gow3_settings.cpp').read_text(encoding='utf-8')
        self.assertIn('v.prompt_style = std::clamp(i, 0, 5);', settings)


if __name__ == '__main__':
    unittest.main()
