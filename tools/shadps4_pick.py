# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
"""Applies one upstream commit to OWL's vendored copy by a 3-way merge per file.

  python -I tools/shadps4_pick.py <upstream clone> <commit> [--fork] [--dry-run] [--only <path>...]

shadPS4 paths are mapped to OWL's (src/video_core -> gpu/shadps4/video_core, ...); --fork takes a
commit of a Killzone fork whose paths are OWL's own (gpu/...). For each file the commit changes:
base = the file at <commit>^, theirs = the file at <commit>, ours = OWL's working-tree file, merged
with `git merge-file` (conflict regions marked OWL / upstream). Each file keeps its line endings.
Files outside the vendored set are listed, not touched: they may need a matching gpu/shim edit.
Run from the root of an OWL checkout. Prints one line per file and exits 1 when a file conflicts.
The clone is read with git only; nothing in it is run.
"""
import os
import subprocess
import sys
import tempfile

UPSTREAM_MAP = [
    ("src/video_core/", "gpu/shadps4/video_core/"),
    ("src/shader_recompiler/", "gpu/shadps4/shader_recompiler/"),
    ("src/common/", "gpu/shadps4/common/"),
    ("src/core/libraries/gnmdriver/", "gpu/shadps4/core/libraries/gnmdriver/"),
    ("src/core/libraries/videoout/", "gpu/shadps4/core/libraries/videoout/"),
    ("src/core/libraries/avplayer/", "gpu/shadps4/core/libraries/avplayer/"),
    ("src/core/libraries/videodec/video_utils.", "gpu/shadps4/core/libraries/videodec/video_utils."),
    ("src/core/libraries/kernel/", "gpu/shadps4/core/libraries/kernel/"),
    ("src/core/libraries/error_codes.h", "gpu/shadps4/core/libraries/error_codes.h"),
    ("src/core/libraries/system/", "gpu/shadps4/core/libraries/system/"),
    ("src/core/platform.h", "gpu/shadps4/core/platform.h"),
    ("externals/gcn/", "gpu/third_party/gcn/"),
]


def git(repo, *args, check=True):
    r = subprocess.run(["git", "-C", repo, *args], capture_output=True)
    if check and r.returncode:
        raise RuntimeError(r.stderr.decode(errors="replace"))
    return r


def blob(repo, rev, path):
    r = git(repo, "show", f"{rev}:{path}", check=False)
    return r.stdout if r.returncode == 0 else None


def map_path(path, fork):
    if fork:
        return path if path.startswith("gpu/") else None
    for src, dst in UPSTREAM_MAP:
        if path.startswith(src):
            return dst + path[len(src):]
    return None


def lf(data):
    return data.replace(b"\r\n", b"\n")


def main(argv):
    args = [a for a in argv if not a.startswith("--")]
    fork = "--fork" in argv
    dry = "--dry-run" in argv
    only = set()
    if "--only" in argv:
        only = set(argv[argv.index("--only") + 1:])
        args = args[: len(args) - len(only)]
    repo, commit = args[0], args[1]
    owl = os.getcwd()
    changes = git(repo, "diff-tree", "--no-commit-id", "-r", "-M", "--name-status", f"{commit}^",
                  commit).stdout.decode().splitlines()
    conflicts = 0
    for line in changes:
        parts = line.split("\t")
        status = parts[0][0]
        old_path, new_path = (parts[1], parts[2]) if status == "R" else (parts[1], parts[1])
        target = map_path(new_path, fork)
        if only and new_path not in only and (target or "") not in only:
            continue
        if target is None:
            print(f"outside  {new_path}")
            continue
        dst = os.path.join(owl, target)
        base = None if status == "A" else blob(repo, f"{commit}^", old_path)
        theirs = None if status == "D" else blob(repo, commit, new_path)
        ours = open(dst, "rb").read() if os.path.exists(dst) else None
        if ours is None and base is not None:
            print(f"absent   {target} (not in OWL: skipped)")
            continue
        crlf = ours is not None and b"\r\n" in ours
        if theirs is None:  # deleted upstream
            if lf(ours) == lf(base):
                print(f"delete   {target}")
                if not dry:
                    os.remove(dst)
            else:
                print(f"CONFLICT {target} (deleted upstream, changed in OWL)")
                conflicts += 1
            continue
        if ours is None:
            print(f"new      {target}")
            if not dry:
                os.makedirs(os.path.dirname(dst), exist_ok=True)
                open(dst, "wb").write(theirs)
            continue
        with tempfile.TemporaryDirectory() as tmp:
            paths = []
            for name, data in (("ours", ours), ("base", base or b""), ("theirs", theirs)):
                p = os.path.join(tmp, name)
                open(p, "wb").write(lf(data))
                paths.append(p)
            r = subprocess.run(["git", "merge-file", "-p", "-L", "OWL", "-L", "base", "-L",
                                f"upstream {commit[:8]}", *paths], capture_output=True)
            merged = r.stdout
        if r.returncode < 0 or r.returncode > 127:
            raise RuntimeError(r.stderr.decode(errors="replace"))
        state = "clean   " if r.returncode == 0 else "CONFLICT"
        if lf(ours) == merged:
            state = "same    "
        elif lf(ours) == lf(theirs):
            state = "same    "
        if r.returncode:
            conflicts += 1
            state += f" ({r.returncode} hunks)"
        print(f"{state} {target}")
        if not dry and lf(ours) != merged:
            if crlf:
                merged = merged.replace(b"\n", b"\r\n")
            open(dst, "wb").write(merged)
    return 1 if conflicts else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
