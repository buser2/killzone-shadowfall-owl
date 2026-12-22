# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
<#
Starts every section of every chapter (chapter select, right = next section) on a test copy and
flies a short route in each, so the cache learns what the sections need, not only the first one.

  tools\shader_sweep.ps1 -GameDir <test copy> [-Chapters 1..10] [-MaxSections 8] [-Fly route] [-Out folder]

A chapter ends at the first section whose level log names the same section as the one before (the
menu stops at the last one). The cache is kept between runs; <Out>\recorded.gz is everything the
cache holds beyond the shipped list. Takes the screen lock like tools\shader_ab.ps1.
#>
param(
    [Parameter(Mandatory)][string]$GameDir,
    [int[]]$Chapters = (1..10),
    [int]$MaxSections = 8,
    [int]$FirstSection = 0,   # for the first chapter only (to resume a sweep)
    [string]$Fly = '',
    [string]$Out = '',
    [int]$LoadSeconds = 60,
    [string]$Owner = 'shaders2',
    [string]$Python = 'C:\Users\buser\AppData\Local\Programs\Python\Python311\python.exe'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
if ($GameDir -notmatch '\\owl-test[^\\]*$') { throw "only test copies named owl-test*: $GameDir" }
if (-not $Fly) { $Fly = "$repo\tools\fly-routes\survey.route" }
if (-not $Out) { $Out = "E:\Games\KZSF-build\owl-tools\sweep-$(Get-Date -Format 'yyyyMMdd-HHmm')" }
New-Item -ItemType Directory -Force $Out | Out-Null
$lock = 'E:\Games\KZSF-build\SCREEN-LOCK.txt'
$cache = "$GameDir\user\ps4\cache\CUSA00190"
function Say($m) { $l = "{0:HH:mm:ss} {1}" -f (Get-Date), $m; Write-Host $l; Add-Content "$Out\sweep.log" $l }
function Take-Lock {
    while ($true) {
        $others = @(Get-Content $lock | Where-Object { $_ -match '^OWNER:' -and $_ -notmatch "^OWNER: $Owner " })
        if (-not $others) { break }
        Say "screen lock held: $($others -join ' | '); waiting 2 min"
        Start-Sleep 120
    }
    Add-Content $lock ("OWNER: {0} since {1:HH:mm} SCREEN CONTROL (unattended section sweep, game on monitor 1, {2})" -f $Owner, (Get-Date), (Split-Path $GameDir -Leaf))
}
function Drop-Lock { Set-Content $lock @(Get-Content $lock | Where-Object { $_ -notmatch "^OWNER: $Owner " }) }

Take-Lock
try {
    foreach ($c in $Chapters) {
        $previous = ''
        $from = if ($c -eq $Chapters[0]) { $FirstSection } else { 0 }
        for ($s = $from; $s -lt $MaxSections; $s++) {
            $o = "$Out\c$c-s$s"
            Say "== chapter $c section $s"
            & "$repo\tools\shader_coverage.ps1" -GameDir $GameDir -Chapters "${c}:$s" -Fly $Fly -LoadSeconds $LoadSeconds -Out $o *>&1 | Out-File "$o.out"
            $log = "$o\ch$c-$s.game.log"
            if (-not (Test-Path $log)) { Say "chapter $c section $s : no log (the run failed)"; break }
            $lv = @(Select-String -Path $log -Pattern 'levels\.single_player\.([a-z0-9_]+)\.' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Where-Object { $_ -notin 'cinematic_only_locations' } | Select-Object -Unique)
            $keys = (Select-String -Path "$o.out" -Pattern 'new shader keys this run: (-?\d+)' | Select-Object -Last 1)
            Add-Content "$Out\levels.tsv" ("{0}`t{1}`t{2}`t{3}" -f $c, $s, ($lv -join ','), $(if ($keys) { $keys.Matches[0].Groups[1].Value } else { '?' }))
            Say "chapter $c section $s : levels in the log: $($lv -join ',')"
            $names = @(Select-String -Path $log -Pattern 'levels\.single_player\.[a-z0-9_]+\.(section_(?!shared)[a-z0-9_]+?)\.' | ForEach-Object { $_.Matches[0].Groups[1].Value } | Select-Object -Unique)
            $now = ($names -join ',')
            Say "chapter $c section $s : sections in the log: $now"
            if ($s -gt $from -and $now -eq $previous) { Say "chapter $c ends at section $($s - 1)"; break }
            $previous = $now
        }
    }
} finally { Drop-Lock }
& $Python -I "$repo\scripts\shader_cache_export.py" $cache --out "$Out\recorded.gz" | ForEach-Object { Say $_ }
Say "done: $Out"
