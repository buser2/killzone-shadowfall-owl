# SPDX-License-Identifier: GPL-2.0-or-later
"""The launcher page in the player's own web browser: the backup for PCs where the Edge WebView2
window stays black or cannot open (#82, the black window on Windows build 26300).

It is the SAME page as the window (launcher/web/) and the same Api object (kzsf_web.Api). A small
web server inside the launcher process answers the page's calls; a JavaScript shim gives the page
the window.pywebview.api it expects and sends every call to the server.

  * Bound to 127.0.0.1 only, on a random port.
  * A random token for this run: the page's address holds it and every request must carry it
    (the Host header must also be the local address, against DNS rebinding).
  * The server ends when the page is closed (it stops asking for events) or when the Api closes
    the window (an update). While a game runs it waits for the page to come back.
  * Folder and file dialogs are the ones of Windows (ctypes, no .NET needed), opened by the
    launcher process on top of the browser.

  KZSF_LAUNCHER_UI=browser (or "launcher_browser": true in user/launcher.json) opens this version
  from the start. KZSF_BROWSER_NO_OPEN=1 only prints the address (tests).
"""
import ctypes
import json
import os
import secrets
import socketserver
import sys
import threading
import time
import webbrowser
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse

# Calls the page makes by itself when it opens: they do not count as the player using the window.
AUTOMATIC_CALLS = ('get_state', 'ready')
# How long one request for events waits for news before it answers empty.
EVENT_WAIT = 10
# Events wait for the calls in progress to be answered (and this long after): an event a call's own
# thread pushed (the shader count) must not reach the page before the call's answer, which would
# then overwrite it with the older view. A call that takes longer than EVENT_GATE does not hold them.
EVENT_GATE = 1.5
EVENT_AFTER_CALL = 0.04
# How long the server waits for the page's next request for events before it counts as closed.
PAGE_GONE_SECONDS = 40
# No page came at all: show the address.
NO_PAGE_SECONDS = 90

TEXTS = {
    'en': {
        'closed': 'The launcher is closed. You can close this tab.',
        'lost': 'The launcher stopped. Open it again from the game folder, then close this tab.',
        'no_page': 'The launcher page did not open in your web browser.\n\nCopy this address (Ctrl+C) into your '
                   'browser:\n\n{url}',
        'no_page_log': 'The launcher page did not open in your web browser.',
        'folder_title': 'Choose a folder',
        'ask': 'The launcher window was closed twice within a few seconds without being used.\n\nIf it showed '
               'only a black window, OWL can open the same launcher in your web browser instead. It looks and works '
               'the same.\n\nOpen it in your web browser from now on? (You can change this later in Advanced, '
               'under Launcher.)',
    },
    'es': {
        'closed': 'El launcher se cerró. Puedes cerrar esta pestaña.',
        'lost': 'El launcher se detuvo. Ábrelo de nuevo desde la carpeta del juego y cierra esta pestaña.',
        'no_page': 'La página del launcher no se abrió en tu navegador.\n\nCopia esta dirección (Ctrl+C) en tu '
                   'navegador:\n\n{url}',
        'no_page_log': 'La página del launcher no se abrió en tu navegador.',
        'folder_title': 'Elige una carpeta',
        'ask': 'La ventana del launcher se cerró dos veces en pocos segundos sin usarla.\n\nSi solo mostraba una '
               'ventana negra, OWL puede abrir el mismo launcher en tu navegador. Se ve y funciona igual.\n\n'
               '¿Abrirlo en tu navegador a partir de ahora? (Puedes cambiarlo después en Avanzado, en Launcher.)',
    },
}

def text(core, key):
    """A text of this module in the player's language (the launcher's core.LANG)."""
    return TEXTS['es' if core.LANG == 'es' else 'en'][key]


# What the page gets before its own script: window.pywebview.api (every call goes to the server),
# the events the Api pushes (long polling) and a notice when the launcher is gone.
SHIM = r'''
(() => {
  const K = window.KZ_BROWSER;
  const headers = { 'X-Owl-Token': K.token };
  const call = async (name, args) => {
    const r = await fetch('/api/' + encodeURIComponent(name), {
      method: 'POST', headers: { ...headers, 'Content-Type': 'application/json' }, body: JSON.stringify({ args }) });
    if (!r.ok) throw new Error('launcher call ' + name + ' failed: ' + r.status);
    return r.json();
  };
  window.pywebview = { api: new Proxy({}, { get: (_, name) => (...args) => call(name, args) }) };
  let over = false;
  const gone = (text) => {
    if (over) return;
    over = true;
    const box = document.createElement('div');
    box.style.cssText = 'position:fixed;inset:0;z-index:99999;display:flex;align-items:center;justify-content:center;'
      + 'background:rgba(7,9,12,.94);color:#e8edf2;font:16px/1.5 system-ui,sans-serif;text-align:center;padding:24px';
    box.textContent = text;
    document.body.append(box);
  };
  (async () => {
    let seq = K.seq, failures = 0;
    for (;;) {
      try {
        const r = await fetch('/events?n=' + seq, { headers });
        if (!r.ok) throw new Error(String(r.status));
        const d = await r.json();
        failures = 0;
        seq = d.next;
        if (d.closing) { gone(K.texts.closed); return; }
        for (const e of d.events) { try { window.kz && window.kz.event(e.kind, e.data); } catch (_) {} }
      } catch (_) {
        if (++failures > 4) { gone(K.texts.lost); return; }
        await new Promise(res => setTimeout(res, 1000));
      }
    }
  })();
  addEventListener('pagehide', () => { if (!over) navigator.sendBeacon('/bye?t=' + encodeURIComponent(K.token)); });
})();
'''


# -- Windows' own dialogs (ctypes) -------------------------------------------------------------------

class OPENFILENAMEW(ctypes.Structure):
    _fields_ = [('lStructSize', wintypes.DWORD), ('hwndOwner', wintypes.HWND), ('hInstance', wintypes.HANDLE),
                ('lpstrFilter', ctypes.c_void_p), ('lpstrCustomFilter', wintypes.LPWSTR),
                ('nMaxCustFilter', wintypes.DWORD), ('nFilterIndex', wintypes.DWORD),
                ('lpstrFile', ctypes.c_void_p), ('nMaxFile', wintypes.DWORD),
                ('lpstrFileTitle', wintypes.LPWSTR), ('nMaxFileTitle', wintypes.DWORD),
                ('lpstrInitialDir', wintypes.LPCWSTR), ('lpstrTitle', wintypes.LPCWSTR),
                ('Flags', wintypes.DWORD), ('nFileOffset', wintypes.WORD), ('nFileExtension', wintypes.WORD),
                ('lpstrDefExt', wintypes.LPCWSTR), ('lCustData', wintypes.LPARAM), ('lpfnHook', ctypes.c_void_p),
                ('lpTemplateName', wintypes.LPCWSTR), ('pvReserved', ctypes.c_void_p),
                ('dwReserved', wintypes.DWORD), ('FlagsEx', wintypes.DWORD)]


class BROWSEINFOW(ctypes.Structure):
    _fields_ = [('hwndOwner', wintypes.HWND), ('pidlRoot', ctypes.c_void_p), ('pszDisplayName', ctypes.c_void_p),
                ('lpszTitle', wintypes.LPCWSTR), ('ulFlags', wintypes.UINT), ('lpfn', ctypes.c_void_p),
                ('lParam', wintypes.LPARAM), ('iImage', ctypes.c_int)]


def _filter_text(file_types):
    """pywebview's ('Text files (*.txt)', 'All files (*.*)') as the Windows filter string."""
    parts = []
    for item in file_types or ():
        name, _, pattern = item.rpartition('(')
        pattern = pattern.rstrip(') ').replace(',', ';') or '*.*'
        parts += [name.strip() or pattern, pattern.replace(' ', '')]
    return '\0'.join(parts) + '\0\0' if parts else None


class _Owner:
    """An invisible top-most window that owns the dialog, so it opens on top of the browser (the
    launcher is not the foreground program there)."""

    def __enter__(self):
        user32 = ctypes.windll.user32
        user32.CreateWindowExW.restype = wintypes.HWND
        user32.CreateWindowExW.argtypes = [wintypes.DWORD, wintypes.LPCWSTR, wintypes.LPCWSTR, wintypes.DWORD,
                                           ctypes.c_int, ctypes.c_int, ctypes.c_int, ctypes.c_int, wintypes.HWND,
                                           wintypes.HANDLE, wintypes.HANDLE, ctypes.c_void_p]
        # WS_EX_TOPMOST | WS_EX_TOOLWINDOW, a visible STATIC window of 1 x 1
        # (a file dialog opens with its corner there: about where a 1200 x 900 dialog is centered)
        x, y = max(0, (user32.GetSystemMetrics(0) - 1200) // 2), max(0, (user32.GetSystemMetrics(1) - 900) // 2)
        self.hwnd = user32.CreateWindowExW(0x8 | 0x80, 'STATIC', 'OWL', 0x90000000, x, y, 1, 1, None, None, None, None)
        # Windows lets a program take the foreground only after it received input: an Alt key press
        # counts (the usual trick).
        user32.keybd_event(0x12, 0, 0, 0)
        user32.keybd_event(0x12, 0, 2, 0)
        if self.hwnd:
            user32.SetForegroundWindow(self.hwnd)
        return self.hwnd

    def __exit__(self, *_):
        if self.hwnd:
            ctypes.windll.user32.DestroyWindow(self.hwnd)


def _pick_folder(initial, title):
    shell32, ole32 = ctypes.windll.shell32, ctypes.windll.ole32
    shell32.SHBrowseForFolderW.restype = ctypes.c_void_p
    shell32.SHBrowseForFolderW.argtypes = [ctypes.POINTER(BROWSEINFOW)]
    shell32.SHGetPathFromIDListW.argtypes = [ctypes.c_void_p, wintypes.LPWSTR]
    ole32.CoTaskMemFree.argtypes = [ctypes.c_void_p]
    ctypes.windll.user32.SendMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    ctypes.windll.user32.SendMessageW.restype = ctypes.c_ssize_t
    callback_type = ctypes.WINFUNCTYPE(ctypes.c_int, wintypes.HWND, wintypes.UINT, wintypes.LPARAM, wintypes.LPARAM)

    def on_event(hwnd, message, _lparam, data):
        if message == 1 and data:  # BFFM_INITIALIZED: start in the folder the page had
            ctypes.windll.user32.SendMessageW(hwnd, 0x467, 1, data)  # BFFM_SETSELECTIONW
            ctypes.windll.user32.SetForegroundWindow(hwnd)
        return 0

    callback = callback_type(on_event)
    start = ctypes.create_unicode_buffer(initial) if initial else None
    start_pointer = ctypes.cast(start, ctypes.c_void_p).value if start else 0
    with _Owner() as owner:
        name = ctypes.create_unicode_buffer(260)
        info = BROWSEINFOW(owner, None, ctypes.cast(name, ctypes.c_void_p), title, 0x1 | 0x10 | 0x40, ctypes.cast(callback, ctypes.c_void_p),
                           start_pointer, 0)  # RETURNONLYFSDIRS | EDITBOX | NEWDIALOGSTYLE
        pidl = shell32.SHBrowseForFolderW(ctypes.byref(info))
    if not pidl:
        return None
    path = ctypes.create_unicode_buffer(32768)
    found = shell32.SHGetPathFromIDListW(pidl, path)
    ole32.CoTaskMemFree(pidl)
    return path.value if found else None


def _pick_file(save, directory, filename, file_types):
    comdlg32 = ctypes.windll.comdlg32
    buffer = ctypes.create_unicode_buffer(32768)
    buffer.value = filename or ''
    flt = _filter_text(file_types)
    flt_buffer = ctypes.create_unicode_buffer(flt, len(flt)) if flt else None
    with _Owner() as owner:
        info = OPENFILENAMEW()
        info.lStructSize = ctypes.sizeof(OPENFILENAMEW)
        info.hwndOwner = owner
        info.lpstrFilter = ctypes.cast(flt_buffer, ctypes.c_void_p) if flt_buffer else None
        info.nFilterIndex = 1
        info.lpstrFile = ctypes.cast(buffer, ctypes.c_void_p)
        info.nMaxFile = 32768
        info.lpstrInitialDir = directory or None
        # OFN_EXPLORER | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR, and for open: OFN_FILEMUSTEXIST; save: OVERWRITEPROMPT
        info.Flags = 0x80000 | 0x800 | 0x8 | (0x2 if save else 0x1000)
        ok = comdlg32.GetSaveFileNameW(ctypes.byref(info)) if save else comdlg32.GetOpenFileNameW(ctypes.byref(info))
    return buffer.value if ok else None


# -- the window the Api talks to --------------------------------------------------------------------

class BrowserWindow:
    """What kzsf_web.Api uses of the pywebview window, for the page in a browser."""

    def __init__(self, server):
        self._server = server

    def push(self, kind, data):
        self._server.push(kind, data)

    def destroy(self):
        self._server.stop(closing=True)

    def create_file_dialog(self, kind, directory='', allow_multiple=False, save_filename='', file_types=()):
        """Like pywebview's: a tuple of paths (open, folder), a string (save); None when cancelled."""
        if os.name != 'nt':
            return None
        # Windows' dialogs want a single-threaded (STA) COM thread of their own (see Api._file_dialog).
        box = {}

        def run():
            ctypes.windll.ole32.CoInitializeEx(None, 0x2)  # COINIT_APARTMENTTHREADED
            try:
                if kind == 'folder':
                    box['path'] = _pick_folder(directory, self._server.text('folder_title'))
                else:
                    box['path'] = _pick_file(kind == 'save', directory, save_filename, file_types)
            except Exception as error:  # shown as "nothing chosen" rather than a stuck call
                print(f'File dialog failed: {error!r}')
            finally:
                ctypes.windll.ole32.CoUninitialize()

        thread = threading.Thread(target=run, name='file-dialog', daemon=True)
        thread.start()
        thread.join()
        path = box.get('path')
        if not path:
            return None
        return path if kind == 'save' else (path,)


class Server:
    def __init__(self, core, api, html):
        self.core, self.api, self._html = core, api, html
        self.token = secrets.token_urlsafe(24)
        self.lang = 'es' if core.LANG == 'es' else 'en'
        self._events, self._first, self._lock = [], 0, threading.Condition()
        self._seen = time.monotonic()  # the page's last request for events
        self._polling = 0
        self._active = 0  # API calls being answered
        self._call_end = 0.0  # when the last one was
        self._connected = False  # a page asked for events at least once
        self._leaving = None  # a page said bye at this time (a reload says it too)
        self.closing = False
        self.interacted = False
        self.httpd = _Httpd(('127.0.0.1', 0), _Handler)
        self.httpd.owner = self
        self.port = self.httpd.server_address[1]
        self.window = BrowserWindow(self)

    def text(self, key, **values):
        text = TEXTS[self.lang][key]
        return text.format(**values) if values else text

    @property
    def url(self):
        return f'http://127.0.0.1:{self.port}/?t={self.token}'

    # events for the page
    def push(self, kind, data):
        with self._lock:
            self._events.append({'kind': kind, 'data': data})
            if len(self._events) > 400:
                del self._events[:100]
                self._first += 100
            self._lock.notify_all()

    def sequence(self):
        with self._lock:
            return self._first + len(self._events)

    def wait_events(self, after, timeout=None):
        """The events after number `after` (waits up to `timeout` seconds for one)."""
        with self._lock:
            self._connected = True
            self._polling += 1
            self._leaving = None
            try:
                end = time.monotonic() + (EVENT_WAIT if timeout is None else timeout)
                while not self.closing and self._first + len(self._events) <= after:
                    left = end - time.monotonic()
                    if left <= 0:
                        break
                    self._lock.wait(left)
                gate = time.monotonic() + EVENT_GATE
                while not self.closing and self._first + len(self._events) > after:
                    now = time.monotonic()
                    pause = 0.0 if self._active == 0 and now - self._call_end >= EVENT_AFTER_CALL else EVENT_AFTER_CALL
                    if not pause or now >= gate:
                        break
                    self._lock.wait(min(pause, gate - now))
                start = max(0, after - self._first)
                return {'events': self._events[start:], 'next': self._first + len(self._events),
                        'closing': self.closing}
            finally:
                self._polling -= 1
                self._seen = time.monotonic()

    def call_started(self):
        with self._lock:
            self._active += 1

    def call_ended(self):
        with self._lock:
            self._active -= 1
            self._call_end = time.monotonic()
            self._lock.notify_all()

    def say_bye(self):
        self._leaving = time.monotonic()

    # life cycle
    def stop(self, closing=False):
        with self._lock:
            self.closing = closing or self.closing
            self._lock.notify_all()
        threading.Thread(target=self.httpd.shutdown, daemon=True).start()

    def _game_running(self):
        return getattr(self.api, '_process', None) is not None or getattr(self.api, '_updating', False)

    def watch(self):
        """Ends the server when the page is gone; shows the address if no page ever came."""
        started = time.monotonic()
        warned = False
        while True:
            time.sleep(1)
            now = time.monotonic()
            with self._lock:
                if self.closing:
                    return
                polling, seen, leaving, connected = self._polling, self._seen, self._leaving, self._connected
            if self._game_running():
                with self._lock:
                    self._seen = now
                continue
            if not connected:
                if not warned and now - started > NO_PAGE_SECONDS:
                    warned = True
                    print(self.text('no_page_log'))
                    ctypes.windll.user32.MessageBoxW(None, self.text('no_page', url=self.url),
                                                     'Killzone Shadow Fall OWL', 0x30)
                    started = time.monotonic()  # waits as long again after the message
                elif warned and now - started > 600:
                    self.stop()
                    return
                continue
            if leaving is not None and not polling and now - leaving > 4:
                print('Launcher in browser: the page was closed')
                self.stop()
                return
            if not polling and now - seen > PAGE_GONE_SECONDS:
                print('Launcher in browser: the page stopped asking for events')
                self.stop()
                return

    # what the page is sent
    def page(self):
        html = self._html(shim=SHIM)
        config = {'token': self.token, 'seq': self.sequence(), 'texts': {
            'closed': self.text('closed'), 'lost': self.text('lost')}}
        head = f'<script>window.KZ_BROWSER = {json.dumps(config)};</script>\n'
        icon = self.core.PORT_DIR / 'launcher' / 'kzsf.ico'
        link = '<link rel="icon" href="/favicon.ico">\n' if icon.is_file() else ''
        return html.replace('</head>', link + head + '</head>', 1)


class _Httpd(socketserver.ThreadingMixIn, HTTPServer):
    daemon_threads = True
    allow_reuse_address = False
    owner = None

    def handle_error(self, request, client_address):
        # A page that went away mid-request is not an error worth a traceback in the log.
        if not isinstance(sys.exc_info()[1], ConnectionError):
            super().handle_error(request, client_address)


class _Handler(BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    server_version = 'OWL'

    def log_message(self, *_):
        pass

    # -- checks, answers
    def _allowed(self, query):
        owner = self.server.owner
        host = (self.headers.get('Host') or '').lower()
        if host not in (f'127.0.0.1:{owner.port}', f'localhost:{owner.port}'):
            return False
        origin = self.headers.get('Origin')
        if origin and origin not in (f'http://127.0.0.1:{owner.port}', f'http://localhost:{owner.port}'):
            return False
        token = self.headers.get('X-Owl-Token') or (query.get('t') or [''])[0]
        return secrets.compare_digest(token.encode('utf-8'), owner.token.encode('utf-8'))

    def _send(self, code, body=b'', kind='application/json; charset=utf-8'):
        self.send_response(code)
        self.send_header('Content-Type', kind)
        self.send_header('Content-Length', str(len(body)))
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Referrer-Policy', 'no-referrer')
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.end_headers()
        if body and self.command != 'HEAD':
            self.wfile.write(body)

    def _json(self, value, code=200):
        self._send(code, json.dumps(value, default=str).encode('utf-8'))

    def do_GET(self):
        url = urlparse(self.path)
        query = parse_qs(url.query)
        owner = self.server.owner
        if not self._allowed(query):
            return self._send(403, b'Forbidden', 'text/plain')
        try:
            if url.path == '/':
                return self._send(200, owner.page().encode('utf-8'), 'text/html; charset=utf-8')
            if url.path == '/events':
                after = int((query.get('n') or ['0'])[0])
                return self._json(owner.wait_events(after))
            if url.path == '/favicon.ico':
                icon = owner.core.PORT_DIR / 'launcher' / 'kzsf.ico'
                if icon.is_file():
                    return self._send(200, icon.read_bytes(), 'image/x-icon')
        except (BrokenPipeError, ConnectionError):
            return
        self._send(404, b'Not found', 'text/plain')

    def do_POST(self):
        url = urlparse(self.path)
        query = parse_qs(url.query)
        owner = self.server.owner
        if not self._allowed(query):
            return self._send(403, b'Forbidden', 'text/plain')
        if url.path == '/bye':
            owner.say_bye()
            return self._send(204)
        if not url.path.startswith('/api/'):
            return self._send(404, b'Not found', 'text/plain')
        name = url.path[5:]
        method = None if name.startswith('_') else getattr(owner.api, name, None)
        if not callable(method) or self.headers.get('Content-Type', '').split(';')[0] != 'application/json':
            return self._send(404, b'Not found', 'text/plain')
        try:
            length = int(self.headers.get('Content-Length') or 0)
            args = json.loads(self.rfile.read(length) or b'{}').get('args', [])
            if not isinstance(args, list):
                raise ValueError('args')
        except ValueError:
            return self._send(400, b'Bad request', 'text/plain')
        if name not in AUTOMATIC_CALLS:
            owner.interacted = True
        owner.call_started()
        try:
            try:
                result = method(*args)
            except Exception:  # noqa: BLE001  (the page's promise fails, like pywebview's)
                import traceback
                traceback.print_exc()
                return self._send(500, b'{"error": "launcher call failed"}')
            try:
                self._json(result)
            except (BrokenPipeError, ConnectionError):
                pass
        finally:
            owner.call_ended()


def run(core, make_api, page_html):
    """Serves the launcher page to the player's browser until it is closed. Returns a dict:
    'interacted' (the player used the page), 'seconds' (how long the page was open)."""
    api = make_api(core)
    server = Server(core, api, page_html)
    api._window = server.window
    started = time.monotonic()
    print(f'Launcher in browser: 127.0.0.1 port {server.port}')
    if os.environ.get('KZSF_BROWSER_NO_OPEN'):
        print(f'Launcher in browser, test address: {server.url}')
    elif not webbrowser.open(server.url):
        print('Launcher in browser: no web browser could be opened')
        ctypes.windll.user32.MessageBoxW(None, server.text('no_page', url=server.url), 'Killzone Shadow Fall OWL', 0x30)
    threading.Thread(target=server.watch, daemon=True).start()
    try:
        server.httpd.serve_forever(poll_interval=0.3)
    finally:
        server.httpd.server_close()
    if api._online:  # a room this page opened ends with it
        api._online.close()
    return {'interacted': server.interacted, 'seconds': time.monotonic() - started}
