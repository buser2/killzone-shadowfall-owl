# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
<#
Compares shipped shader lists by what a fixed scripted flight costs.

  tools\shader_ab.ps1 -GameDir <test copy> -Lists A=<dir with variants.list.gz + ship-locations.tsv>,B=<dir>
                      [-Chapters 2:0,5:0] [-Fly tools\fly-routes\survey.route] [-Out <folder>]

For every list and chapter: the cache is emptied (fresh start), the list put into <GameDir>\warmup, the
chapter started by tools\shader_coverage.ps1 and flown, and tools\shader_metric.py reads game.log
(compile waits, slow seconds, new keys). One line per run goes to <Out>\ab.tsv. Test copies only.
It takes the screen lock (E:\Games\KZSF-build\SCREEN-LOCK.txt) while it drives the game.
#>
param(
    [Parameter(Mandatory)][string]$GameDir,
    [Parameter(Mandatory)][string[]]$Lists,
    [string[]]$Chapters = @('2:0'),
    [string]$Fly = '',
    [string]$Out = '',
    [int]$LoadSeconds = 80,
    [string]$Owner = 'shaders2',
    [string]$Python = 'C:\Users\buser\AppData\Local\Programs\Python\Python311\python.exe'
)
$ErrorActionPreference = 'Stop'
$Lists = @($Lists | ForEach-Object { $_ -split ',(?=[A-Za-z0-9]+=)' })
$Chapters = @($Chapters | ForEach-Object { $_ -split ',' })
$repo = Split-Path -Parent $PSScriptRoot
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
if ($GameDir -notmatch '\\owl-test[^\\]*$') { throw "only test copies named owl-test*: $GameDir" }
if (-not $Fly) { $Fly = "$repo\tools\fly-routes\survey.route" }
if (-not $Out) { $Out = "E:\Games\KZSF-build\owl-tools\ab-$(Get-Date -Format 'yyyyMMdd-HHmm')" }
New-Item -ItemType Directory -Force $Out | Out-Null
$lock = 'E:\Games\KZSF-build\SCREEN-LOCK.txt'
$cache = "$GameDir\user\ps4\cache\CUSA00190"
function Say($m) { $l = "{0:HH:mm:ss} {1}" -f (Get-Date), $m; Write-Host $l; Add-Content "$Out\ab.log" $l }

function Take-Lock {
    while ($true) {
        $others = @(Get-Content $lock | Where-Object { $_ -match '^OWNER:' -and $_ -notmatch "^OWNER: $Owner " })
        if (-not $others) { break }
        Say "screen lock held: $($others -join ' | '); waiting 2 min"
        Start-Sleep 120
    }
    Add-Content $lock ("OWNER: {0} since {1:HH:mm} SCREEN CONTROL (unattended shader flights, game on monitor 1, {2})" -f $Owner, (Get-Date), (Split-Path $GameDir -Leaf))
}
function Drop-Lock {
    $keep = @(Get-Content $lock | Where-Object { $_ -notmatch "^OWNER: $Owner " })
    Set-Content $lock $keep
}

$rows = @()
Take-Lock
try {
    foreach ($spec in $Lists) {
        $label, $dir = $spec.Split('=', 2)
        foreach ($run in $Chapters) {
            Say "== list $label, chapter $run"
            if (Test-Path $cache) { Remove-Item $cache -Recurse -Force }
            Copy-Item "$dir\variants.list.gz" "$GameDir\warmup\variants.list.gz" -Force
            Copy-Item "$dir\ship-locations.tsv" "$GameDir\warmup\ship-locations.tsv" -Force
            $o = "$Out\$label-$($run.Replace(':','_'))"
            New-Item -ItemType Directory -Force $o | Out-Null
            & "$repo\tools\shader_coverage.ps1" -GameDir $GameDir -Chapters $run -Fly $Fly -LoadSeconds $LoadSeconds -Out $o *>&1 | Out-File "$o\coverage.out"
            $tag = 'ch' + $run.Replace(':', '-')
            $log = "$o\$tag.game.log"
            if (-not (Test-Path $log)) { Say "$label $run : no game log"; continue }
            $m = & $Python -I "$repo\tools\shader_metric.py" $log
            $keys = (Select-String -Path "$o\coverage.out" -Pattern 'shader keys in the cache: (\d+) -> (\d+)' | Select-Object -Last 1)
            $k = if ($keys) { [int]$keys.Matches[0].Groups[2].Value - [int]$keys.Matches[0].Groups[1].Value } else { -1 }
            $seed = (Select-String -Path $log -Pattern 'Shader warm-up seed: wrote .* in ([\d.]+) s' | Select-Object -Last 1)
            $warm = (Select-String -Path $log -Pattern 'Pipeline warm-up: \d+ of \d+ pipelines in ([\d.]+) s' | Select-Object -Last 1)
            $s = if ($seed) { $seed.Matches[0].Groups[1].Value } else { '' }
            $w = if ($warm) { $warm.Matches[0].Groups[1].Value } else { '' }
            $pipes = (Select-String -Path $log -Pattern 'Shader warm-up seed: wrote .* and (\d+) of \d+ pipelines' | Select-Object -Last 1)
            $seeded = if ($pipes) { [int]$pipes.Matches[0].Groups[1].Value } else { 0 }
            $level = (Select-String -Path $log -Pattern 'levels\.single_player\.([a-z0-9_]+)\.' | Select-Object -First 1)
            $lv = if ($level) { $level.Matches[0].Groups[1].Value } else { '?' }
            $k = $k - $seeded
            $line = "$label`t$run`tlevel=$lv`tnew_keys_in_play=$k`tseed_s=$s`tpreload_s=$w`t$m"
            Add-Content "$Out\ab.tsv" $line
            Say $line
        }
    }
} finally { Drop-Lock }
Say "done: $Out\ab.tsv"
