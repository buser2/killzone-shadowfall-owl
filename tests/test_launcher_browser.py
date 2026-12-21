# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher page in a web browser (launcher/kzsf_browser.py): the local server's checks, the
calls and events, the shutdown, the "Turn off overlays" environment and the quick-close count."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import http.client
import json
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_browser as browser  # noqa: E402
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402


class FakeApi:
    def __init__(self):
        self._process = None
        self._online = None
        self._window = None
        self._hidden = 'no'

    def get_state(self):
        return {'lang': 'en'}

    def echo(self, *values):
        return list(values)

    def boom(self):
        raise RuntimeError('boom')

    def set(self, key, value):
        return value

    def push_then_slowly_answer(self):
        # like shader_consent: a thread of its own pushes at once, the call returns a moment later
        threading.Thread(target=self._window.push, args=('shader', {'count': 0})).start()
        time.sleep(0.3)
        return {'count': None}


class ServerTests(unittest.TestCase):
    def setUp(self):
        self.core = SimpleNamespace(LANG='en', PORT_DIR=Path(tempfile.mkdtemp()))
        self.api = FakeApi()
        self.server = browser.Server(self.core, self.api, lambda shim='': f'<html><head></head><body>{len(shim)}</body></html>')
        self.thread = threading.Thread(target=self.server.httpd.serve_forever, kwargs={'poll_interval': 0.05}, daemon=True)
        self.thread.start()
        self.addCleanup(self.stop)

    def stop(self):
        self.server.httpd.shutdown()
        self.server.httpd.server_close()

    def request(self, method, path, body=None, token=True, host=None, headers=None):
        conn = http.client.HTTPConnection('127.0.0.1', self.server.port, timeout=10)
        h = dict(headers or {})
        if token:
            h['X-Owl-Token'] = self.server.token
        if host:
            h['Host'] = host
        if body is not None:
            h['Content-Type'] = 'application/json'
            body = json.dumps(body)
        conn.request(method, path, body, h)
        response = conn.getresponse()
        data = response.read()
        conn.close()
        return response.status, data

    def test_binds_to_loopback_only(self):
        self.assertEqual(self.server.httpd.server_address[0], '127.0.0.1')

    def test_every_request_needs_the_token(self):
        self.assertEqual(self.request('GET', '/', token=False)[0], 403)
        self.assertEqual(self.request('GET', '/?t=wrong', token=False)[0], 403)
        self.assertEqual(self.request('GET', '/events?n=0', token=False)[0], 403)
        self.assertEqual(self.request('POST', '/api/get_state', {'args': []}, token=False)[0], 403)
        self.assertEqual(self.request('POST', '/bye', token=False)[0], 403)
        self.assertEqual(self.request('GET', f'/?t={self.server.token}', token=False)[0], 200)
        self.assertEqual(self.request('GET', '/')[0], 200)

    def test_a_foreign_host_or_origin_is_refused(self):
        self.assertEqual(self.request('GET', '/', host='evil.example:80')[0], 403)
        self.assertEqual(self.request('GET', '/', headers={'Origin': 'http://evil.example'})[0], 403)
        self.assertEqual(self.request('GET', '/', host=f'localhost:{self.server.port}')[0], 200)

    def test_the_page_holds_the_token_shim_and_sequence(self):
        status, data = self.request('GET', '/')
        html = data.decode('utf-8')
        self.assertIn('window.KZ_BROWSER', html)
        self.assertIn(self.server.token, html)
        self.assertNotIn('<body>0</body>', html)  # the shim went to the page builder

    def test_calls_return_json_and_hidden_ones_do_not_exist(self):
        status, data = self.request('POST', '/api/echo', {'args': [1, 'a', {'k': [True, None]}]})
        self.assertEqual((status, json.loads(data)), (200, [1, 'a', {'k': [True, None]}]))
        self.assertEqual(self.request('POST', '/api/get_state', {'args': []})[0], 200)
        self.assertEqual(self.request('POST', '/api/_hidden', {'args': []})[0], 404)
        self.assertEqual(self.request('POST', '/api/_process', {'args': []})[0], 404)
        self.assertEqual(self.request('POST', '/api/nothing', {'args': []})[0], 404)
        self.assertEqual(self.request('POST', '/api/boom', {'args': []})[0], 500)
        # a form post from another page (no JSON content type) is not a call
        conn = http.client.HTTPConnection('127.0.0.1', self.server.port)
        conn.request('POST', '/api/echo', 'args=1', {'X-Owl-Token': self.server.token,
                                                    'Content-Type': 'application/x-www-form-urlencoded'})
        self.assertEqual(conn.getresponse().status, 404)

    def test_interaction_is_noted_but_not_the_pages_own_calls(self):
        self.request('POST', '/api/get_state', {'args': []})
        self.assertFalse(self.server.interacted)
        self.request('POST', '/api/set', {'args': ['k', 1]})
        self.assertTrue(self.server.interacted)

    def test_events_arrive_in_order_and_after_the_given_number(self):
        start = self.server.sequence()
        self.api._window = self.server.window
        self.server.window.push('cache', {'size': '1 MB'})
        self.server.window.push('status', {'text': 'x'})
        status, data = self.request('GET', f'/events?n={start}')
        events = json.loads(data)
        self.assertEqual([e['kind'] for e in events['events']], ['cache', 'status'])
        self.assertEqual(events['next'], start + 2)
        began = time.monotonic()
        with mock.patch.object(browser, 'EVENT_WAIT', 1):  # nothing new: waits, answers empty
            status, data = self.request('GET', f"/events?n={events['next']}")
        self.assertEqual(json.loads(data)['events'], [])
        self.assertGreater(time.monotonic() - began, 0.8)

    def test_an_event_a_call_started_arrives_after_the_calls_answer(self):
        self.api._window = self.server.window
        start = self.server.sequence()
        order = []

        def poll():
            self.request('GET', f'/events?n={start}')
            order.append('event')

        thread = threading.Thread(target=poll)
        thread.start()
        time.sleep(0.1)
        status, data = self.request('POST', '/api/push_then_slowly_answer', {'args': []})
        order.append('answer')
        thread.join(5)
        self.assertEqual(order, ['answer', 'event'])

    def test_events_wake_a_waiting_page(self):
        start = self.server.sequence()
        threading.Timer(0.3, self.server.window.push, ('state', {'a': 1})).start()
        began = time.monotonic()
        status, data = self.request('GET', f'/events?n={start}')
        self.assertLess(time.monotonic() - began, 3)
        self.assertEqual(json.loads(data)['events'][0]['kind'], 'state')

    def test_destroy_tells_the_page_it_is_over(self):
        start = self.server.sequence()
        threading.Timer(0.2, self.server.window.destroy).start()
        status, data = self.request('GET', f'/events?n={start}')
        self.assertTrue(json.loads(data)['closing'])

    def test_unknown_paths_and_methods(self):
        self.assertEqual(self.request('GET', '/nothing')[0], 404)
        self.assertEqual(self.request('GET', '/favicon.ico')[0], 404)  # no icon next to the stand-in core

    def test_bye_ends_the_server_when_no_page_comes_back(self):
        self.server._connected = True
        with mock.patch.object(browser, 'PAGE_GONE_SECONDS', 1000):
            self.server.say_bye()
            self.server._leaving -= 10  # said bye 10 s ago
            watcher = threading.Thread(target=self.server.watch, daemon=True)
            watcher.start()
            watcher.join(5)
        self.assertFalse(watcher.is_alive())

    def test_a_reload_keeps_the_server(self):
        self.server._connected = True
        with mock.patch.object(browser, 'PAGE_GONE_SECONDS', 1000):
            self.server.say_bye()
            self.server._leaving -= 3
            watcher = threading.Thread(target=self.server.watch, daemon=True)
            watcher.start()
            time.sleep(0.2)
            threading.Thread(target=self.server.wait_events, args=(self.server.sequence(), 1.5), daemon=True).start()
            watcher.join(2.5)
            self.assertTrue(watcher.is_alive())  # the new page's poll cancelled the bye
            self.server.stop()
            watcher.join(3)

    def test_a_running_game_keeps_the_server_without_a_page(self):
        self.server._connected = True
        self.api._process = object()
        self.server._seen -= 1000
        with mock.patch.object(browser, 'PAGE_GONE_SECONDS', 5):
            watcher = threading.Thread(target=self.server.watch, daemon=True)
            watcher.start()
            watcher.join(2.5)
            self.assertTrue(watcher.is_alive())
            self.server.stop()
            watcher.join(3)


class FilterTests(unittest.TestCase):
    def test_file_types_become_a_windows_filter(self):
        self.assertEqual(browser._filter_text(('Text files (*.txt)', 'All files (*.*)')),
                         'Text files\0*.txt\0All files\0*.*\0\0')
        self.assertIsNone(browser._filter_text(()))


class OverlaysEnvTests(unittest.TestCase):
    def env(self, **settings):
        values = {**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', **settings}
        return core.game_env(values, dict(core.GRAPHICS_DEFAULTS), False)

    def test_off_by_default_and_never_touches_the_players_own_variable(self):
        with mock.patch.dict('os.environ', {'VK_LOADER_LAYERS_DISABLE': 'VK_LAYER_x'}):
            self.assertEqual(self.env()['VK_LOADER_LAYERS_DISABLE'], 'VK_LAYER_x')
        with mock.patch.dict('os.environ', {}, clear=False):
            import os
            os.environ.pop('VK_LOADER_LAYERS_DISABLE', None)
            self.assertNotIn('VK_LOADER_LAYERS_DISABLE', self.env())

    def test_on_turns_off_implicit_layers_for_the_game(self):
        self.assertEqual(self.env(overlays_off=True)['VK_LOADER_LAYERS_DISABLE'], '~implicit~')

    def test_the_launcher_process_itself_is_not_changed(self):
        import os
        before = os.environ.get('VK_LOADER_LAYERS_DISABLE')
        self.env(overlays_off=True)
        self.assertEqual(os.environ.get('VK_LOADER_LAYERS_DISABLE'), before)


class QuickCloseTests(unittest.TestCase):
    def setUp(self):
        self.store = {'launcher_quick_closes': 0}
        self.core = SimpleNamespace(load_launcher=lambda: dict(self.store),
                                    save_launcher=lambda s: self.store.update(s), LANG='en')

    def api(self, seconds, touched=False):
        return SimpleNamespace(_ready_at=time.monotonic() - seconds, _touched=touched)

    def test_two_quick_unused_closes_in_a_row_are_counted(self):
        kzsf_web.note_quick_close(self.core, self.api(3))
        kzsf_web.note_quick_close(self.core, self.api(4))
        self.assertEqual(self.store['launcher_quick_closes'], 2)

    def test_using_the_window_or_staying_resets_the_count(self):
        kzsf_web.note_quick_close(self.core, self.api(3))
        kzsf_web.note_quick_close(self.core, self.api(3, touched=True))
        self.assertEqual(self.store['launcher_quick_closes'], 0)
        kzsf_web.note_quick_close(self.core, self.api(3))
        kzsf_web.note_quick_close(self.core, self.api(60))
        self.assertEqual(self.store['launcher_quick_closes'], 0)

    def test_a_window_that_never_drew_is_not_a_quick_close(self):
        kzsf_web.note_quick_close(self.core, SimpleNamespace(_ready_at=None, _touched=False))
        self.assertEqual(self.store['launcher_quick_closes'], 0)

    def test_only_calls_from_the_page_count_as_using_it(self):
        class Fake:
            _touched = False

            def get_state(self):
                return self.online_info()  # the Api asking itself

            def online_info(self):
                return {}

            def ready(self):
                self.cache_size()

            def cache_size(self):
                return 1

            def set(self, key, value):
                return self.online_info()

        api = Fake()
        kzsf_web.track_use(api)
        api.get_state()
        api.ready()
        self.assertFalse(api._touched)
        api.set('a', 1)
        self.assertTrue(api._touched)

    def test_the_offer_comes_after_two(self):
        self.store['launcher_quick_closes'] = 1
        self.assertFalse(kzsf_web.ask_browser_version(self.core, dict(self.store)))
        self.store['launcher_quick_closes'] = 2
        with mock.patch('ctypes.windll', create=True) as windll:
            windll.user32.MessageBoxW.return_value = 6  # Yes
            settings = dict(self.store)
            self.assertTrue(kzsf_web.ask_browser_version(self.core, settings))
        self.assertTrue(self.store['launcher_browser'])
        self.assertEqual(self.store['launcher_quick_closes'], 0)
        self.store['launcher_quick_closes'] = 2
        with mock.patch('ctypes.windll', create=True) as windll:
            windll.user32.MessageBoxW.return_value = 7  # No
            self.assertFalse(kzsf_web.ask_browser_version(self.core, dict(self.store)))
        self.assertEqual(self.store['launcher_quick_closes'], 0)


if __name__ == '__main__':
    unittest.main()
