#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Memory check for the guest memory pool (src/runtime_memory.c) before the game starts.

On Windows the pool is one SEC_COMMIT section of GOW3_DMEM_MB plus the 1 GiB flexible span,
charged in full at start. The 4K patch asks for about 11 GiB of direct memory: on a 16 GB PC
with a small system managed page file the start then depends on Windows growing the page file
in time, and the game closes ("cannot create ... MiB of guest memory (error 1450)") when it
does not. The installed RAM is compared (memory_warning), and, since the 1450 also happens with
the default pool (issue #5, GTX 1070 PC), the commit still free (RAM + page file, as Windows
counts it) and the free space of the drive the page file grows on (commit_problem). Both only
warn: the page file may still grow in time, so Play is never blocked.
"""
import os
import sys

DMEM_RETAIL_MB = 5056  # runtime_memory.c pool_size_bytes default
FLEX_SPAN_MB = 1024    # runtime_memory.c FLEX_SPAN
# Pools up to the retail size plus 2048 MB are not warned (the largest Scene memory patch asks
# for 1312 MB); a larger GOW3_DMEM_MB is.
DMEM_DEFAULT_MB = DMEM_RETAIL_MB + 2048
# The probe's own memory besides the pool. Measured on one PC (RTX 5070, 16 GB, 4K): about
# 2 GiB with stream buffers in GPU memory, more with them in system RAM (cached/host).
HEADROOM_MB = {'device': 2048, 'cached': 4096, 'host': 4096}


def pool_mb(dmem_mb):
    """The section runtime_memory.c commits for GOW3_DMEM_MB (out of range: the retail size)."""
    try:
        mb = int(dmem_mb) if dmem_mb else 0
    except ValueError:
        mb = 0
    if mb < DMEM_RETAIL_MB or mb > 16384:
        mb = DMEM_RETAIL_MB
    return mb + FLEX_SPAN_MB


def memory_status():
    """GlobalMemoryStatusEx in MiB: {'ram', 'commit_limit', 'commit_free', 'ram_free'}, or None off Windows."""
    if sys.platform != 'win32':
        return None
    import ctypes

    class MemoryStatus(ctypes.Structure):
        _fields_ = [('dwLength', ctypes.c_uint32), ('dwMemoryLoad', ctypes.c_uint32),
                    ('ullTotalPhys', ctypes.c_uint64), ('ullAvailPhys', ctypes.c_uint64),
                    ('ullTotalPageFile', ctypes.c_uint64), ('ullAvailPageFile', ctypes.c_uint64),
                    ('ullTotalVirtual', ctypes.c_uint64), ('ullAvailVirtual', ctypes.c_uint64),
                    ('ullAvailExtendedVirtual', ctypes.c_uint64)]

    status = MemoryStatus(dwLength=ctypes.sizeof(MemoryStatus))
    if not ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status)):
        return None
    # ullTotalPageFile / ullAvailPageFile are the commit limit and what is left of it (RAM + page file).
    return {'ram': status.ullTotalPhys >> 20, 'commit_limit': status.ullTotalPageFile >> 20,
            'commit_free': status.ullAvailPageFile >> 20, 'ram_free': status.ullAvailPhys >> 20}


def physical_memory_mb():
    """The installed RAM (GlobalMemoryStatusEx ullTotalPhys), or None off Windows."""
    status = memory_status()
    return status['ram'] if status else None


def system_drive_free_mb():
    """Free space of the Windows drive (where the page file normally lives), or None."""
    import shutil
    try:
        return shutil.disk_usage(os.environ.get('SystemDrive', 'C:') + '\\').free >> 20
    except OSError:
        return None


def commit_problem(dmem_mb, commit_free_mb, drive_free_mb, stream_memory='cached'):
    """None when the pool and the probe's headroom fit in the free commit; else (kind, numbers):
    kind 'drive' when the Windows drive has less free space than the shortfall (the page file cannot
    grow enough), else 'pagefile'. Numbers: needed, free, short (MiB) and drive (MiB or None)."""
    if commit_free_mb is None:
        return None
    needed = pool_mb(dmem_mb) + HEADROOM_MB.get(stream_memory, HEADROOM_MB['cached'])
    if needed <= commit_free_mb:
        return None
    short = needed - commit_free_mb
    kind = 'drive' if drive_free_mb is not None and drive_free_mb < short else 'pagefile'
    return kind, {'needed': needed, 'free': commit_free_mb, 'short': short, 'drive': drive_free_mb}


def commit_warning(dmem_mb, commit_free_mb, drive_free_mb, stream_memory='cached'):
    """The console text for commit_problem, or None."""
    problem = commit_problem(dmem_mb, commit_free_mb, drive_free_mb, stream_memory)
    if not problem:
        return None
    kind, n = problem
    cause = (f'the Windows drive has only {n["drive"]} MiB free, so the page file cannot grow enough'
             if kind == 'drive' else 'the page file may be too small')
    return (f'Memory: the game needs about {n["needed"]} MiB of Windows virtual memory (RAM + page file) and '
            f'{n["free"]} MiB is free; {cause}. The game may close at start (error 1450): turn on the '
            f'automatically managed page file, free space on the Windows drive and close other programs.')


def memory_warning(dmem_mb, physical_mb, stream_memory='cached'):
    """A warning when the pool and the probe's headroom need more than the installed RAM."""
    pool = pool_mb(dmem_mb)
    if physical_mb is None or pool <= DMEM_DEFAULT_MB + FLEX_SPAN_MB:
        return None
    stream = stream_memory if stream_memory in HEADROOM_MB else 'cached'
    needed = pool + HEADROOM_MB[stream]
    if needed <= physical_mb:
        return None
    advice = 'set Performance -> Stream buffer memory to GPU memory, ' if stream != 'device' else ''
    return (f'Memory: the guest memory pool commits {pool} MiB and the game needs about {needed} MiB '
            f'in all, more than the {physical_mb} MiB of RAM. The game may close at start (error 1450): '
            f'{advice}make sure the Windows page file can grow, or choose a lower render resolution.')
