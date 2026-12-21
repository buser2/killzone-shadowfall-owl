#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Emulates a smaller Windows commit limit (RAM + page file) by committing the difference.

Windows refuses a MEM_COMMIT (and the game's SEC_COMMIT guest memory section, "error 1450", issue #5)
when the committed total would pass the commit limit. This helper commits memory it never touches
(it costs commit charge, not RAM) so that the rest of the system sees a smaller limit:

  python -I tools\\commit_limit.py --limit-gb 22          # as a 16 GB PC with a ~6 GB page file
  python -I tools\\commit_limit.py --limit-gb 11          # as an 8 GB PC
  python -I tools\\commit_limit.py --headroom-gb 12       # leave exactly 12 GB of commit free right now
  python -I tools\\commit_limit.py --report               # print the numbers and exit

--limit-gb L: holds (commit limit - L), so the whole system, other programs included, can commit L GB
in all. This PC's own programs already use part of that; --headroom-gb N holds (free commit now - N)
instead: N GB are left for what starts afterwards (use it to give the game N GB to work with).
It holds until Ctrl+C, the process is stopped, or the file given with --stop-file appears. With --log F it
writes the free commit every 5 s (to see the game's use against the limit). The helper never changes
the page file or any setting; stopping it gives everything back. If Windows grows an automatically managed
page file while the game asks, the limit moves up: the log line shows the commit limit when it changes.
Test on copies only; this affects every program on the PC while it runs."""
import argparse
import ctypes
import os
import sys
import time

GIB = 1 << 30
CHUNK = 256 << 20


class MemoryStatus(ctypes.Structure):
    _fields_ = [('dwLength', ctypes.c_uint32), ('dwMemoryLoad', ctypes.c_uint32),
                ('ullTotalPhys', ctypes.c_uint64), ('ullAvailPhys', ctypes.c_uint64),
                ('ullTotalPageFile', ctypes.c_uint64), ('ullAvailPageFile', ctypes.c_uint64),
                ('ullTotalVirtual', ctypes.c_uint64), ('ullAvailVirtual', ctypes.c_uint64),
                ('ullAvailExtendedVirtual', ctypes.c_uint64)]


def status():
    """(RAM, free RAM, commit limit, free commit) in bytes."""
    m = MemoryStatus(dwLength=ctypes.sizeof(MemoryStatus))
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(m)):
        raise OSError('GlobalMemoryStatusEx failed')
    return m.ullTotalPhys, m.ullAvailPhys, m.ullTotalPageFile, m.ullAvailPageFile


def plan_hold(limit_gb, headroom_gb, held, state):
    """Bytes the helper should hold in all, given what it holds now (pure: tested without Windows)."""
    _, _, limit, free = state
    if limit_gb is not None:
        return max(0, limit - int(limit_gb * GIB))
    return max(0, held + free - int(headroom_gb * GIB))


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    g = p.add_mutually_exclusive_group()
    g.add_argument('--limit-gb', type=float, help='emulate a commit limit of this many GB (whole system)')
    g.add_argument('--headroom-gb', type=float, help='leave this many GB of commit free (from now)')
    g.add_argument('--report', action='store_true', help='print RAM and commit and exit')
    p.add_argument('--log', help='append the free commit to this file every 5 s')
    p.add_argument('--stop-file', help='exit when this file exists')
    a = p.parse_args(argv)
    if sys.platform != 'win32':
        p.error('Windows only')
    kernel = ctypes.windll.kernel32
    kernel.VirtualAlloc.restype = ctypes.c_void_p
    kernel.VirtualAlloc.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_uint32, ctypes.c_uint32]
    ram, free_ram, limit, free = status()
    line = (f'RAM {ram / GIB:.1f} GB ({free_ram / GIB:.1f} free), commit limit {limit / GIB:.1f} GB, '
            f'free commit {free / GIB:.1f} GB')
    print(line, flush=True)
    if a.report or (a.limit_gb is None and a.headroom_gb is None):
        return 0
    held = 0
    chunks = []
    target = plan_hold(a.limit_gb, a.headroom_gb, 0, status())
    if a.limit_gb is not None and target == 0:
        print(f'The commit limit ({limit / GIB:.1f} GB) is already at or under {a.limit_gb} GB; nothing to hold.', flush=True)
    while held < target:
        size = min(CHUNK, target - held)
        ptr = kernel.VirtualAlloc(None, size, 0x3000, 0x04)  # MEM_RESERVE|MEM_COMMIT, PAGE_READWRITE, never touched
        if not ptr:
            print(f'VirtualAlloc stopped at {held / GIB:.2f} GB held (error {kernel.GetLastError()}).', flush=True)
            break
        chunks.append(ptr)
        held += size
    ram, free_ram, limit, free = status()
    print(f'Holding {held / GIB:.2f} GB of commit: free commit now {free / GIB:.2f} GB '
          f'(commit limit {limit / GIB:.1f} GB). Ctrl+C or the stop file ends it.', flush=True)
    last_limit = limit
    try:
        while not (a.stop_file and os.path.exists(a.stop_file)):
            time.sleep(5)
            ram, free_ram, limit, free = status()
            note = f' (commit limit changed from {last_limit / GIB:.1f} GB: the page file grew)' if limit != last_limit else ''
            last_limit = limit
            if a.log:
                with open(a.log, 'a', encoding='ascii') as f:
                    f.write(f'{time.strftime("%H:%M:%S")} free_commit_mb={free >> 20} free_ram_mb={free_ram >> 20} '
                            f'limit_mb={limit >> 20} held_mb={held >> 20}{note}\n')
    except KeyboardInterrupt:
        pass
    print('Released.', flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
