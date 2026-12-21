# SPDX-License-Identifier: GPL-2.0-or-later
# Logs the memory of a running game every few seconds: per process (private bytes = commit the process
# owns, working set, peak commit, peak working set) for the game folder's process tree, plus what the
# whole system reports (free commit, free RAM). The guest memory pool is a pagefile-backed section: it is
# charged to the system commit, not to a process's private bytes, so "commit used" (limit - free) is the
# column that shows it; "game commit" = commit used now minus commit used when the trace started.
#
#   .\tools\ram_trace.ps1 -GameDir E:\Games\KZSF-build\owl-test-13lowram -Out C:\temp\trace.csv -Seconds 300
#   .\tools\ram_trace.ps1 -GameDir ... -Out ... -Seconds 300 -Launch -Env GOW3_X=1 -Pad   # also starts the game and presses Continue
#
# -Launch starts "Killzone Shadow Fall OWL.exe --play" in the folder (never Jan's own folder: refused),
# -Pad then drives the title screen with GOW3_PAD_FILE (one cross press after -TitleWait seconds) so
# "Continue Campaign" loads. The game stops at the end unless -KeepRunning.
param(
    [Parameter(Mandatory)][string]$GameDir,
    [Parameter(Mandatory)][string]$Out,
    [int]$Seconds = 300,
    [int]$Interval = 5,
    [switch]$Launch,
    [switch]$Pad,
    [int]$TitleWait = 40,
    [string[]]$Env = @(),
    [switch]$KeepRunning
)
$ErrorActionPreference = 'Stop'
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
foreach ($forbidden in 'E:\Games\Killzone Shadow Fall OWL', 'E:\Games\Killzone Shadow Fall PC', 'E:\Games\Killzone Shadow Fall') {
    if ($GameDir -ieq $forbidden) { throw "$GameDir is not a test copy: refusing to run." }
}
Add-Type @"
using System; using System.Runtime.InteropServices;
public class RamTraceMem {
  [StructLayout(LayoutKind.Sequential)] public struct MS { public uint dwLength, dwMemoryLoad; public ulong ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual, ullAvailExtendedVirtual; }
  [DllImport("kernel32.dll")] public static extern bool GlobalMemoryStatusEx(ref MS m);
  public static MS Get() { MS m = new MS(); m.dwLength = (uint)Marshal.SizeOf(typeof(MS)); GlobalMemoryStatusEx(ref m); return m; } }
"@
function Mb($b) { [math]::Round($b / 1MB) }
function Sys-Mem { $m = [RamTraceMem]::Get(); [pscustomobject]@{ Used = [int](Mb ($m.ullTotalPageFile - $m.ullAvailPageFile)); Limit = [int](Mb $m.ullTotalPageFile); FreeRam = [int](Mb $m.ullAvailPhys) } }
function Tree-Pids {
    $all = Get-CimInstance Win32_Process -Property ProcessId, ParentProcessId, ExecutablePath
    $mine = @{}
    foreach ($p in $all) { if ($p.ExecutablePath -and $p.ExecutablePath.StartsWith("$GameDir\", [StringComparison]::OrdinalIgnoreCase)) { $mine[[int]$p.ProcessId] = $true } }
    do { $added = $false
        foreach ($p in $all) { if (-not $mine.ContainsKey([int]$p.ProcessId) -and $mine.ContainsKey([int]$p.ParentProcessId)) { $mine[[int]$p.ProcessId] = $true; $added = $true } }
    } while ($added)
    $mine.Keys
}
$padFile = Join-Path $GameDir 'ram-trace-pad.txt'
function Put($t, $ms) { [IO.File]::WriteAllText($padFile, $t); Start-Sleep -Milliseconds $ms }
$base = Sys-Mem
"time,t_s,pid,name,private_mb,ws_mb,peak_commit_mb,peak_ws_mb,sys_commit_used_mb,game_commit_mb,sys_free_ram_mb,sys_limit_mb" | Set-Content -Encoding ascii $Out
if ($Launch) {
    Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$GameDir\") } | Stop-Process -Force
    Put '' 0
    foreach ($kv in $Env) { $k, $v = $kv.Split('=', 2); Set-Item "Env:$k" $v }
    if ($Pad) { $env:GOW3_PAD_FILE = $padFile }
    $env:GOW3_FPS_LOG = '1'
    Start-Process -FilePath (Join-Path $GameDir 'Killzone Shadow Fall OWL.exe') -ArgumentList '--play' -WorkingDirectory $GameDir
}
$start = Get-Date; $pressed = $false
while (((Get-Date) - $start).TotalSeconds -lt $Seconds) {
    $t = [int]((Get-Date) - $start).TotalSeconds
    if ($Launch -and $Pad -and -not $pressed -and $t -ge $TitleWait) { Put 'cross' 250; Put '' 100; $pressed = $true }
    $sys = Sys-Mem
    $rows = foreach ($id in (Tree-Pids)) {
        $p = Get-Process -Id $id -ErrorAction SilentlyContinue
        if ($p) { '{0},{1},{2},{3},{4},{5},{6},{7},{8},{9},{10},{11}' -f (Get-Date -Format 'HH:mm:ss'), $t, $id, $p.ProcessName, (Mb $p.PrivateMemorySize64), (Mb $p.WorkingSet64), (Mb $p.PeakPagedMemorySize64), (Mb $p.PeakWorkingSet64), $sys.Used, ($sys.Used - $base.Used), $sys.FreeRam, $sys.Limit }
    }
    if ($rows) { $rows | Add-Content -Encoding ascii $Out } else { '{0},{1},0,none,0,0,0,0,{2},{3},{4},{5}' -f (Get-Date -Format 'HH:mm:ss'), $t, $sys.Used, ($sys.Used - $base.Used), $sys.FreeRam, $sys.Limit | Add-Content -Encoding ascii $Out }
    Start-Sleep -Seconds $Interval
}
if ($Launch -and -not $KeepRunning) {
    Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$GameDir\") } | Stop-Process -Force
}
