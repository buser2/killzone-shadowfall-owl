# SPDX-License-Identifier: GPL-2.0-or-later
# Unattended shader coverage runs (OWL plan row 0b): start chapters from "Select chapter", optionally
# fly a free-camera route through each level (god mode on), and collect what the game's shader cache
# learned. Run it against a TEST COPY of the port, never a player's or Jan's own folder:
#
#   .\tools\shader_coverage.ps1 -GameDir E:\Games\KZSF-build\owl-test-13shaders -Chapters 2:0,3:0 -Fly tools\fly-routes\spiral.route
#
# What it does for every "chapter:section" in -Chapters (default: all ten chapters, first section):
#   1. restores the saves of the copy to the state they had when this script started (the chapter
#      start overwrites the checkpoint) and puts them back at the end, whatever happens;
#   2. sets cheat_chapters=1 and cheat_god=1 in the copy's user\settings.ini (restored at the end);
#   3. starts the game (--play) with GOW3_PAD_FILE, presses through the title and Select chapter menus
#      (the window must be in front for scripted pad input: the script brings it forward before every press);
#   4. waits -LoadSeconds for the level and its opening cutscene, then either stays -Seconds in the level
#      (chapter run) or, with -Fly, lets the game fly the route (GOW3_FLY_ROUTE; the game logs
#      "Fly route: finished" when it is done) and waits for that line;
#   5. copies game.log to the output folder, counts the new shader keys and stops the game.
# At the end scripts\shader_cache_export.py writes the recipes the copy's cache gained to recorded.gz;
# merge it with scripts\shader_list_import.py (see docs\shader-coverage.md).
#
# Nothing here is pushed or uploaded. Needs Windows PowerShell 5.1 and Python (for the export).
param(
    [Parameter(Mandatory)][string]$GameDir,
    [string[]]$Chapters = @('1:0', '2:0', '3:0', '4:0', '5:0', '6:0', '7:0', '8:0', '9:0', '10:0'),
    [string]$Fly = '',
    [int]$Seconds = 120,
    [int]$LoadSeconds = 100,
    [int]$FlyDelay = 5,
    [string]$Out = '',
    [string]$Python = 'C:\Users\buser\AppData\Local\Programs\Python\Python311\python.exe',
    [int]$Retries = 2,
    [switch]$KeepRunning,
    [string]$MenuProbe = '',   # tokens (up,down,dup,ddown,cross..) sent on the campaign page, a screenshot after each, then the run ends
    [switch]$MenuShots   # a screenshot of the primary screen after each menu step, into -Out (to see where the menu walk goes wrong)
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
foreach ($forbidden in 'E:\Games\Killzone Shadow Fall OWL', 'E:\Games\Killzone Shadow Fall PC', 'E:\Games\Killzone Shadow Fall') {
    if ($GameDir -ieq $forbidden) { throw "$GameDir is not a test copy: refusing to run." }
}
if (-not (Test-Path "$GameDir\user\settings.ini") -or -not (Test-Path "$GameDir\Killzone Shadow Fall OWL.exe")) {
    throw "$GameDir does not look like a port folder (no user\settings.ini or launcher exe)."
}
if (-not $Out) { $Out = Join-Path $GameDir ('coverage-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force $Out | Out-Null
if ($Fly) { $Fly = (Resolve-Path $Fly).Path }

Add-Type @"
using System; using System.Runtime.InteropServices;
public class OwlWin { [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern void keybd_event(byte b, byte s, uint f, UIntPtr e);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r); }
"@
$pad = Join-Path $GameDir 'coverage-pad.txt'
function Shot($name) {
    if (-not $MenuShots) { return }
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $bmp.Save("$Out\shot-$name.png"); $bmp.Dispose()
}
$save = "$GameDir\user\ps4\savedata"
$ini = "$GameDir\user\settings.ini"
$cache = "$GameDir\user\ps4\cache\CUSA00190"
$summary = Join-Path $Out 'summary.txt'
$focusMisses = 0

function Say($text) { $line = '{0:HH:mm:ss} {1}' -f (Get-Date), $text; Write-Host $line; Add-Content $summary $line }
function Game-Processes { Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$GameDir\") } }
function Stop-Game { Game-Processes | Stop-Process -Force -ErrorAction SilentlyContinue; Start-Sleep 3 }
function Put($text, $ms) { [IO.File]::WriteAllText($pad, $text); Start-Sleep -Milliseconds $ms }
# The menus follow the mouse: a pointer resting on the game window highlights the row under it (the
# difficulty list), and the pad's down then moves from there instead of from "Start a new Campaign".
# The pointer is put in the bottom-left corner of the primary screen before every press.
function Park-Mouse {
    Add-Type -AssemblyName System.Windows.Forms
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    [System.Windows.Forms.Cursor]::Position = New-Object System.Drawing.Point ($b.Left + 4), ($b.Bottom - 4)
}
# Whether the campaign page is already up with "Start a new Campaign" lit (teal bar at its place in a
# 4K primary screen, game window at its usual spot): the title screen is skipped in some starts, and
# a press meant for it would then start the prologue.
function Campaign-Page-Up {
    Add-Type -AssemblyName System.Windows.Forms, System.Drawing
    $window = (Get-Process KillzoneShadowFall -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$GameDir\*" }).MainWindowHandle
    if (-not $window) { return $false }
    $r = New-Object OwlWin+RECT
    [void][OwlWin]::GetWindowRect($window, [ref]$r)
    $w = $r.Right - $r.Left
    if ($w -lt 800) { return $false }
    # Positions measured in a 1920-wide window; scaled to the window actually there.
    $k = $w / 1920.0
    $x0 = [int]($r.Left + 570 * $k); $y0 = [int]($r.Top + 440 * $k)
    $bmp = New-Object System.Drawing.Bitmap 300, 30
    [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($x0, $y0, 0, 0, $bmp.Size)
    $teal = 0
    for ($x = 0; $x -lt 300; $x += 4) { for ($y = 0; $y -lt 30; $y += 3) { $c = $bmp.GetPixel($x, $y); if ($c.G -gt 140 -and $c.B -gt 140 -and $c.R -lt 150) { $teal++ } } }
    $bmp.Dispose()
    return ($teal -gt 150)
}
function Focus-Game {
    Park-Mouse
    $window = (Get-Process KillzoneShadowFall -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$GameDir\*" }).MainWindowHandle
    if (-not $window) { return $false }
    [OwlWin]::keybd_event(0x12, 0, 0, [UIntPtr]::Zero); [OwlWin]::keybd_event(0x12, 0, 2, [UIntPtr]::Zero)
    [OwlWin]::ShowWindow($window, 9) | Out-Null
    [OwlWin]::SetForegroundWindow($window) | Out-Null
    return ([OwlWin]::GetForegroundWindow() -eq $window)
}
# A pad token held 250 ms, released; the sticks as in menu-nav.ps1 (ly=255 is down, lx=255 right).
function Tap($name) {
    $token = switch ($name) { 'dup' { 'up' } 'ddown' { 'down' } 'down' { 'ly=255' } 'up' { 'ly=0' } 'left' { 'lx=0' } 'right' { 'lx=255' } default { $name } }
    $front = $false
    for ($try = 0; $try -lt 4 -and -not $front; $try++) { $front = Focus-Game; if (-not $front) { Start-Sleep -Milliseconds 400 } }
    if (-not $front) { $script:focusMisses++ }  # the press is probably ignored: the retry of the chapter catches it
    Put $token 250; Put '' 700
}
function Newest-Log { $d = Get-ChildItem "$GameDir\user\logs" -Directory -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if ($d) { $d.FullName } }
function Wait-Log($log, $pattern, $timeout) {
    for ($i = 0; $i -lt $timeout; $i++) {
        if (-not (Game-Processes)) { return $false }  # the game ended (a crash): no point in waiting
        if ((Test-Path "$log\game.log") -and (Select-String -Path "$log\game.log" -Pattern $pattern -Quiet)) { return $true }
        Start-Sleep 1
    }
    return $false
}
# The newest "N draws/frame" of game.log from line $from on (0 when there is none).
function Draws-Since($log, $from) {
    $m = Select-String -Path "$log\game.log" -Pattern '(\d+) draws/frame' | Where-Object { $_.LineNumber -gt $from } | Select-Object -Last 1
    if ($m) { [int]$m.Matches[0].Groups[1].Value } else { 0 }
}
# Waits at least $min s, then until the last two FPS lines of the log are 55 or more (at most $extra s more):
# with a cold or short shader cache the menus compile their own shaders and are slow, and a press during
# a slow transition is lost (the game then starts the prologue instead of the chapter).
function Settle($log, $min, $extra) {
    Start-Sleep $min
    for ($i = 0; $i -lt $extra; $i += 2) {
        $f = @(Select-String -Path "$log\game.log" -Pattern 'FPS log: ([\d.]+) FPS' | Select-Object -Last 2)
        if ($f.Count -eq 2 -and [double]$f[0].Matches[0].Groups[1].Value -ge 55 -and [double]$f[1].Matches[0].Groups[1].Value -ge 55) { return }
        Start-Sleep 2
    }
}
function Cache-Count { if (Test-Path $cache) { @(Get-ChildItem $cache -Filter *.key -ErrorAction SilentlyContinue).Count } else { 0 } }

# 1 and 2: save and settings guards
$backup = Join-Path $Out 'savedata-before'
Remove-Item $backup -Recurse -Force -ErrorAction SilentlyContinue
if (Test-Path $save) { Copy-Item $save $backup -Recurse -Force }
$iniBackup = Join-Path $Out 'settings.ini.before'
Copy-Item $ini $iniBackup -Force
Say "output $Out; saves backed up to $backup"
Stop-Game
$lines = [string[]](Get-Content $ini)
foreach ($kv in 'cheat_chapters=1', 'cheat_god=1', 'display_mode=windowed') {
    $key = $kv.Split('=')[0]
    if ($lines -match "^$key=") { $lines = $lines -replace "^$key=.*", $kv } else { $lines += $kv }
}
$lines | Set-Content -Encoding ascii $ini
$keysAtStart = Cache-Count
try {
    foreach ($run in $Chapters) {
      $chapter, $section = $run.Split(':'); $chapter = [int]$chapter; $section = [int]$section
      for ($attempt = 0; $attempt -le $Retries; $attempt++) {
        $tag = "ch$chapter-$section"
        Say ("== $tag" + $(if ($attempt) { " (attempt $($attempt + 1): the previous try did not get through)" }))
        Stop-Game
        if (Test-Path $save) { Remove-Item $save -Recurse -Force }
        if (Test-Path $backup) { Copy-Item $backup $save -Recurse -Force }
        Put '' 0
        $env:GOW3_PAD_FILE = $pad
        $env:GOW3_FPS_LOG = '1'
        if ($Fly) { $env:GOW3_FLY_ROUTE = $Fly; $env:GOW3_FLY_DELAY = "$FlyDelay" } else { Remove-Item Env:GOW3_FLY_ROUTE, Env:GOW3_FLY_DELAY -ErrorAction SilentlyContinue }
        $before = Newest-Log
        $keysBefore = Cache-Count
        Start-Process -FilePath "$GameDir\Killzone Shadow Fall OWL.exe" -ArgumentList '--play' -WorkingDirectory $GameDir
        $log = $null
        for ($i = 0; $i -lt 90 -and -not $log; $i++) { Start-Sleep 1; $n = Newest-Log; if ($n -and $n -ne $before) { $log = $n } }
        if (-not $log) { Say "$tag : no game log appeared"; continue }
        if (-not (Wait-Log $log 'Overlay: menu ready' 600)) { Say "$tag : the game never got ready (shader warm-up still running or crashed)" }
        Settle $log 25 60  # title screen settles
        Shot "$tag-1-title"
        if (Campaign-Page-Up) { Say "$tag : the campaign page is up already (no title screen)" }
        else { Tap 'cross'; Settle $log 12 40 }  # title -> campaign page (the page animates in)
        Shot "$tag-2-campaign"
        if ($MenuProbe) {
            $n = 0
            foreach ($t in $MenuProbe.Split(',')) { Tap $t; $n++; $MenuShots = $true; Shot "$tag-probe$n-$t" }
            Say "$tag : probe done"; Stop-Game; continue
        }
        Tap 'down'; Shot "$tag-2b-down"; Tap 'cross'; Settle $log 4 30   # Select chapter
        Shot "$tag-3-select"
        for ($i = 1; $i -lt $chapter; $i++) { Tap 'down' }
        for ($i = 0; $i -lt $section; $i++) { Tap 'right' }
        Shot "$tag-4-picked"
        Tap 'cross'; Start-Sleep 2; Tap 'cross'
        Say "$tag : chapter chosen, loading"
        # The menus are blind steps: a level shows up as a scene with many draws per frame (a menu draws about 3).
        $chosenAt = @(Get-Content "$log\game.log").Count
        $inLevel = $false
        for ($t = 0; $t -lt 180 -and -not $inLevel; $t += 5) {
            if (-not (Game-Processes)) { break }
            $inLevel = (Draws-Since $log $chosenAt) -ge 150
            if (-not $inLevel) { Start-Sleep 5 }
        }
        if ($inLevel -and $chapter -ne 1 -and (Select-String -Path "$log\game.log" -Pattern 'levels\.single_player\.prologue\.' -Quiet)) {
            # The menu walk missed and the game began the first chapter (seen when the title screen was slow): not the level asked for.
            Say "$tag : the game loaded the prologue, not chapter $chapter (menu steps missed)"
            $inLevel = $false
        }
        if (-not $inLevel) { Say "$tag : the level never loaded (menu steps missed or the game ended)" }
        else { Start-Sleep $LoadSeconds }
        if (-not $inLevel) { }
        elseif ($Fly) {
            if (-not (Wait-Log $log 'Fly route: started' 240)) { Say "$tag : the route never started" }
            if (-not (Wait-Log $log 'Fly route: finished' 900)) { Say "$tag : the route did not finish in time" }
        } else {
            for ($t = 0; $t -lt $Seconds; $t += 10) { Focus-Game | Out-Null; Start-Sleep 10 }
        }
        $alive = [bool](Game-Processes) -and $inLevel
        Copy-Item "$log\game.log" "$Out\$tag.game.log" -Force
        if (Test-Path "$log\errors.log") { Copy-Item "$log\errors.log" "$Out\$tag.errors.log" -Force }
        $fps = (Select-String -Path "$log\game.log" -Pattern 'FPS log: ([\d.]+) FPS' | Select-Object -Last 1)
        $waits = (Select-String -Path "$log\game.log" -Pattern '^Shaders: .*waits for a compile' | Select-Object -Last 1)
        $keysNow = Cache-Count
        Say ("$tag : game alive at the end: $alive; new shader keys this run: {0}; last {1}; {2}" -f ($keysNow - $keysBefore),
             $(if ($fps) { $fps.Line } else { 'no FPS line' }), $(if ($waits) { $waits.Line.Substring(0, [Math]::Min(150, $waits.Line.Length)) } else { 'no shader line' }))
        if (-not $KeepRunning) { Stop-Game }
        if ($alive) { break }
        Copy-Item "$Out\$tag.game.log" "$Out\$tag.crashed-$attempt.game.log" -Force
      }
    }
}
finally {
    Stop-Game
    if (Test-Path $save) { Remove-Item $save -Recurse -Force }
    if (Test-Path $backup) { Copy-Item $backup $save -Recurse -Force }
    Copy-Item $iniBackup $ini -Force
    Remove-Item $pad -ErrorAction SilentlyContinue
    Say 'saves and settings.ini put back'
}
Say "presses sent while the game window could not be brought forward: $focusMisses"
Say ("shader keys in the cache: {0} -> {1}" -f $keysAtStart, (Cache-Count))
& $Python -I "$repo\scripts\shader_cache_export.py" $cache --out "$Out\recorded.gz" | ForEach-Object { Say $_ }
