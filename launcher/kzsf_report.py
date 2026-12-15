# SPDX-License-Identifier: GPL-2.0-or-later
"""The bug-report zip and the benchmark summary, for both launcher windows.

core is the kzsf_launcher module (paths, version, texts). Everything that goes into the zip passes
through scrub().

The benchmark reads the game's "FPS log:" lines (gpu/shim/gow3_overlay.cpp): one summary per 5 s
(FPS, average and 99th-percentile frame time, frames), only while the overlay is drawn (Show FPS
on). No per-frame times are logged, so the 1% low is per 5 s window and there is no 0.1% low.
"""
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import time
import zipfile

try:  # the launcher's health check, when this build has it
    import kzsf_health
except ImportError:
    kzsf_health = None

ISSUES_URL = 'https://github.com/buser2/killzone-shadowfall-owl/issues/new/choose'
MAX_LOG = 10 * 1024 * 1024  # of a longer log: its start and its end
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)

# -- personal data --------------------------------------------------------------------------------

EMAIL = re.compile(r'(?<![\w.+-])[\w.+-]+@[\w-]+(?:\.[\w-]+)*\.[A-Za-z]{2,}')
BEARER = re.compile(r'(?i)\bbearer[ \t]+[A-Za-z0-9._~+/=-]{8,}')
# key = value, "key": "value", Key: value, where the key names something private.
SECRET = re.compile(
    r'''(?i)(?<![\w.-])([\w.-]*(?:token|passw(?:or)?d|pwd|secret|api[_-]?key|authorization|credential|cookie|'''
    r'''private[_-]?key|access[_-]?key|nickname|room[_-]?code)[\w.-]*["']?[ \t]*[:=][ \t]*)'''
    r'''("(?:[^"\\\r\n]|\\.)*"|'[^'\r\n]*'|[^\r\n,;}]+)''')
# The folder under Users\, whoever's it is (also C:\\Users\\name in JSON, and forward slashes).
USER_PATH = re.compile(r'''(?i)(\bUsers[\\/]+)(?!<user>|Public\b|Default\b|All Users\b)[^\\/\r\n"'<>|:*?]+''')
# Account and PC names that are also ordinary words: replaced in Users\ paths only.
PLAIN_WORDS = {'admin', 'administrator', 'owner', 'user', 'users', 'game', 'games', 'gamer', 'gaming',
               'home', 'pc', 'windows', 'player', 'guest', 'public', 'default'}


def user_names():
    """The Windows account name and its profile folder's name (they can differ)."""
    found = {os.environ.get('USERNAME', ''), os.environ.get('USER', ''),
             re.split(r'[\\/]', os.environ.get('USERPROFILE', '').rstrip('\\/'))[-1]}
    return {n for n in found if n}


def machine_names():
    return {n for n in (os.environ.get('COMPUTERNAME', ''), platform.node(), platform.node().split('.')[0]) if n}


def scrub(text, users=None, machines=None):
    """text without the Windows user name, the machine name, e-mail addresses, tokens and passwords."""
    users = user_names() if users is None else users
    machines = machine_names() if machines is None else machines
    text = EMAIL.sub('<email>', text)
    text = BEARER.sub('<redacted>', text)
    text = SECRET.sub(lambda m: m[1] + ('"<redacted>"' if m[2][:1] in '"\'' else '<redacted>'), text)
    text = USER_PATH.sub(lambda m: m[1] + '<user>', text)
    for names, mark in ((users, '<user>'), (machines, '<pc>')):
        for name in sorted(names, key=len, reverse=True):
            if len(name) < 3 or name.lower() in PLAIN_WORDS:
                continue
            text = re.sub(rf'(?i)(?<![^\W_]){re.escape(name)}(?![^\W_])', mark, text)
    return text


# -- this PC --------------------------------------------------------------------------------------

def _registry(path, *names):
    """Values of an HKLM key, '' for the missing ones."""
    try:
        import winreg
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, path) as key:
            values = []
            for name in names:
                try:
                    values.append(str(winreg.QueryValueEx(key, name)[0]).strip())
                except OSError:
                    values.append('')
            return values
    except (ImportError, OSError):
        return [''] * len(names)


def windows_version():
    build, release, patch, edition = _registry(
        r'SOFTWARE\Microsoft\Windows NT\CurrentVersion', 'CurrentBuild', 'DisplayVersion', 'UBR', 'EditionID')
    if not build.isdigit():
        return platform.platform()
    name = 'Windows 11' if int(build) >= 22000 else 'Windows 10'  # ProductName still says 10 on 11
    return f'{name} {edition} {release} (build {build}.{patch})'


def cpu_name():
    name, = _registry(r'HARDWARE\DESCRIPTION\System\CentralProcessor\0', 'ProcessorNameString')
    return name or platform.processor()


def gpu_list():
    """One "name, driver ..." line per graphics adapter Windows knows."""
    nvidia = {}
    try:
        out = subprocess.run(['nvidia-smi', '--query-gpu=name,driver_version', '--format=csv,noheader'],
                             capture_output=True, text=True, timeout=5, creationflags=NO_WINDOW).stdout
        nvidia = dict(line.rsplit(', ', 1) for line in out.splitlines() if ', ' in line)
    except (OSError, ValueError, subprocess.SubprocessError):
        pass
    found = []
    for i in range(16):
        name, driver, date = _registry(
            rf'SYSTEM\CurrentControlSet\Control\Class\{{4d36e968-e325-11ce-bfc1-08002be10318}}\{i:04d}',
            'DriverDesc', 'DriverVersion', 'DriverDate')
        if not name:
            continue
        version = f'{nvidia[name]} ({driver})' if name in nvidia else driver
        line = f'{name}, driver {version or "?"}' + (f', {date}' if date else '')
        if line not in found:
            found.append(line)
    return found or [f'{name}, driver {version}' for name, version in nvidia.items()]


def system_text(core):
    gpus = gpu_list() or ['unknown']
    return '\n'.join([f'OWL {core.OWL_VERSION} (port {core.VERSION})', f'Windows: {windows_version()}',
                      f'CPU: {cpu_name()}'] + [f'GPU: {g}' for g in gpus]) + '\n'


# -- bug report -----------------------------------------------------------------------------------

# The player's trophy key (user/ps4/trophy/key.txt, kzsf_trophy.py) and anything like it never goes into a
# report: the zip only takes the files named in make_bug_report, and this is the second lock on that door.
PRIVATE_FILE = re.compile(r'(?i)(^|[\\/])(trophy[\\/]|key\.txt$|commid\.txt$|[^\\/]*\.key$)')


def never_in_report(name):
    """True for a file name or path that must not be put in the zip (the trophy key and its folder)."""
    return bool(PRIVATE_FILE.search(str(name)))


def sessions(core):
    """The log folders of the runs, newest first (their names are the start time)."""
    try:
        return sorted((p for p in core.LOGS_DIR.iterdir() if p.is_dir()), key=lambda p: p.name, reverse=True)
    except OSError:
        return []


def _read(path):
    with open(path, 'rb') as f:
        data = f.read(MAX_LOG // 10)
        size = f.seek(0, os.SEEK_END)
        if size > MAX_LOG:
            f.seek(size - (MAX_LOG - len(data)))
            data += b'\n\n[... the middle of this log is left out ...]\n\n' + f.read()
        else:
            f.seek(len(data))
            data += f.read()
    return data.decode('utf-8', errors='replace')


def _scrubbed_file(path):
    text = _read(path)
    if path.suffix == '.json':  # written unescaped again, so a name with accents is found
        try:
            text = json.dumps(json.loads(text), indent=2, ensure_ascii=False) + '\n'
        except ValueError:
            pass
    return scrub(text)


def make_bug_report(core):
    """Writes user/bug-report-<date>.zip and returns its path; OSError. Takes a few seconds (the health
    check asks the graphics card): call it off the window's thread."""
    latest = next(iter(sessions(core)), None)
    files = [(f'logs/{latest.name}/{name}', latest / name) for name in ('game.log', 'errors.log')] if latest else []
    files += [(name, core.USER_DIR / name) for name in ('launcher.log', 'settings.ini', 'launcher.json')]
    entries = [('system.txt', scrub(system_text(core)))]
    for name, path in files:
        if path.is_file() and not never_in_report(name) and not never_in_report(path):
            entries.append((name, _scrubbed_file(path)))
    if kzsf_health is not None:
        try:
            health = str(kzsf_health.report_text(core))
        except Exception as error:  # noqa: BLE001  (a broken check must not stop the report)
            health = f'The health check failed: {type(error).__name__}: {error}'
        entries.append(('health.txt', scrub(health)))
    core.USER_DIR.mkdir(parents=True, exist_ok=True)
    target = core.USER_DIR / f"bug-report-{time.strftime('%Y-%m-%d_%H-%M-%S')}.zip"
    with zipfile.ZipFile(target, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, text in entries:
            z.writestr(name, text)
    return target


def show_in_folder(path):
    """The file's folder with the file selected."""
    if os.name == 'nt':
        subprocess.Popen(['explorer', '/select,', str(path)])  # noqa: S603, S607
    else:
        subprocess.Popen(['xdg-open', str(Path(path).parent)])  # noqa: S603, S607


# -- benchmark ------------------------------------------------------------------------------------

FPS_LINE = re.compile(r'^FPS log: ([\d.]+) FPS, frame ([\d.]+) ms avg, ([\d.]+) ms 99th percentile, (\d+) frames',
                      re.MULTILINE)
# The run's own account of what it drew with (the options may have changed since).
RUN_LINES = ('GPU: using ', 'Graphics: scene at ', 'Frame generation: DLSS, ', 'Frame generation: FSR 3.1, ',
             'Swapchain: ')


def fps_summary(text):
    """The whole run's numbers from a game.log's "FPS log:" lines; None without any."""
    windows = [(float(fps), float(avg), float(p99), int(frames))
               for fps, avg, p99, frames in FPS_LINE.findall(text) if float(fps) > 0]
    if not windows:
        return None
    frames = sum(w[3] for w in windows)
    seconds = sum(w[3] / w[0] for w in windows)
    return {'average': frames / seconds,
            'low1': 1000 / statistics.median(w[2] for w in windows),
            'low1_worst': 1000 / max(w[2] for w in windows),
            'seconds': seconds, 'frames': frames, 'windows': len(windows)}


def run_lines(text):
    """The last of each of RUN_LINES in the log."""
    found = {}
    for line in text.splitlines():
        for start in RUN_LINES:
            if line.startswith(start):
                found[start] = line.strip()
    return [found[start] for start in RUN_LINES if start in found]


def benchmark(core):
    """The newest run with FPS data, for the window: {'title', 'rows', 'notes', 'text'}, or
    {'none': message}. 'text' is for hardware reports, in English."""
    for index, folder in enumerate(sessions(core)):
        try:
            text = (folder / 'game.log').read_text(encoding='utf-8', errors='replace')
        except OSError:
            continue
        result = fps_summary(text)
        if result:
            break
    else:
        return {'none': core.tr('bench_none')}
    date, _, clock = folder.name.partition('_')
    when = f'{date} {clock.replace("-", ":")}'.strip()
    length = f'{int(result["seconds"]) // 60}:{int(result["seconds"]) % 60:02d}'
    rows = [(core.tr('bench_avg'), f'{result["average"]:.1f}'),
            (core.tr('bench_low1'), f'{result["low1"]:.1f}'),
            (core.tr('bench_low1_worst'), f'{result["low1_worst"]:.1f}'),
            (core.tr('bench_low01'), core.tr('bench_low01_na'))]
    notes = [core.tr('bench_older')] if index else []
    notes.append(core.tr('bench_note', time=length, frames=result['frames']))
    lines = [f'Killzone Shadow Fall OWL {core.OWL_VERSION} benchmark, {when}',
             f'Average FPS: {result["average"]:.1f}',
             f'1% low (typical 5 s window): {result["low1"]:.1f}',
             f'1% low (worst 5 s window): {result["low1_worst"]:.1f}',
             '0.1% low: not available (the game logs 5 s summaries only)',
             f'Measured: {length} min, {result["frames"]} frames; menus, loading and generated frames included',
             f'CPU: {cpu_name()}']
    lines += [f'GPU: {g}' for g in gpu_list()]
    lines += [f'Windows: {windows_version()}'] + run_lines(text)
    return {'title': core.tr('bench_session', date=when), 'rows': rows, 'notes': notes,
            'text': scrub('\n'.join(lines) + '\n')}
