#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
# Runs spirv-val (MSYS2 CLANG64 spirv-tools) over every module a `warmup-build-test --dump <dir>`
# wrote, as a Vulkan 1.3 driver would see it, on all cores.
#
#   bash tools/spirv_validate.sh <dump folder> [<report file>]
#
# Prints the number of modules and failures; each failure's first messages go to the report
# (default <dump folder>/spirv-val.txt), one block per module.
set -euo pipefail
dir=$1
report=${2:-$dir/spirv-val.txt}
val=$(command -v spirv-val || echo /c/msys64/clang64/bin/spirv-val)
export val
: > "$report"
total=$(find "$dir" -maxdepth 1 -name '*.spv' | wc -l)
find "$dir" -maxdepth 1 -name '*.spv' -print0 |
    xargs -0 -n 64 -P "$(nproc)" bash -c '
        for f; do
            if ! out=$("$val" --target-env vulkan1.3 --scalar-block-layout "$f" 2>&1); then
                printf "== %s\n%s\n" "$(basename "$f")" "$(echo "$out" | head -4)"
            fi
        done' _ >> "$report"
failed=$(grep -c '^== ' "$report" || true)
echo "spirv-val: $total modules, $failed failed (report: $report)"
