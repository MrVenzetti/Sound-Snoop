# Checks the finished app by itself: scan, lock, cancel, equal volume, live info, summary, remembered scans.
# Plays at -60 dB, so practically silent. Run one part per window to save time: -Part example, trouble or fault. They can run side by side.
param([ValidateSet('example', 'trouble', 'fault')][string]$Part = 'example')
. "$PSScriptRoot\helpers.ps1"
if (-not ('Msg' -as [type])) {
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Msg {
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
}
'@
}
$script:all = $true
function Send($a, $text) { Send-AppCommand $a $text; if (-not (Wait-App $a { param($l) $l.command -eq $a.Count } 5)) { "command was ignored: $text" } }
function Check($name, $ok, $detail = '') { $script:all = $script:all -and [bool]$ok; "{0} {1}  {2}" -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $name, $detail }
function Idle($a, $s = 15) { Wait-App $a { param($l) $l.phase -eq 2 -and $l.message -eq '' -and -not $l.summaryBusy -and $l.summaries -ge 1 } $s }
function Same($a, $b) { ($a | ConvertTo-Json -Compress) -eq ($b | ConvertTo-Json -Compress) }

function Check-Volume($a, $sounds) {
    Send $a 'volume -60'; if (-not (Read-AppLog $a).playing) { Send $a 'play' }
    foreach ($s in $sounds) {
        Send $a "sound $s"; Start-Sleep 11; $l = Read-AppLog $a; $with = $l.heardDb
        Send $a 'through'; Start-Sleep 11; $l = Read-AppLog $a
        Check "equal volume, sound $s" ($with -lt -1 -and $with -gt -80 -and [Math]::Abs($with - $l.heardDb) -lt 0.7) ("with {0:n2} dB, without {1:n2} dB, dry adjusted by {2:n1} dB" -f $with, $l.heardDb, $l.matchDb)
        Send $a 'through'
    }
}

if ($Part -eq 'example') {
    # Begin without a saved scan (this one is made again below)
    Get-ChildItem (Join-Path (Split-Path $appExe) 'Sound Snoop data\scans') -Filter 'Example Effect_*.scan' -ErrorAction Ignore | Move-Item -Destination "$testOut\earlier_example.scan" -Force
    $a = Start-TestApp 'example' $examplePlugin
    Check 'summary measured by itself at the start' (Idle $a 20) (Read-AppLog $a).now
    Send $a 'tip 150 8'; $l = Read-AppLog $a; Check 'a term has a meaning under the mouse' ($l.tip.Length -gt 20) $l.tip
    Send $a 'param 1 0.75'; Start-Sleep -Milliseconds 700
    $l = Read-AppLog $a; Check 'no scan yet: Press Scan first' ($l.now -match 'Squash.*Press Scan first') $l.now
    [void](Wait-App $a { param($l) $l.summaries -ge 2 -and -not $l.summaryBusy } 10)
    $n = Read-AppLog $a; Check 'summary follows the knob' ($n.summaries -ge 2) $n.now
    Save-WindowPicture ([IntPtr]$n.mainWindow) "$testOut\app_noscan.png"

    Check-Volume $a @(1, 3)
    $before = Read-AppLog $a
    Send $a 'scan'; $started = Get-Date
    Check 'scan starts' (Wait-App $a { param($l) $l.scanning -and $l.locked -eq 1 } 5)
    Start-Sleep 1
    $k = [Win]::Children([IntPtr]$before.container) | Where-Object { $_ -match "pid $($before.pid)\|" } | ForEach-Object { [IntPtr][int64]($_.Split('|')[0]) }
    $l = Read-AppLog $a
    Check 'plugin windows are switched off' (-not $l.containerEnabled -and -not [Msg]::IsWindowEnabled($k[0]))
    # Try to turn a knob past the lock: nothing may change
    Send $a 'param 1 0.1'; Start-Sleep 1
    $l = Read-AppLog $a; Check 'settings stay during the scan' (Same $l.params $before.params) "$($l.progress)"
    Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_scanning.png"
    Check 'scan finishes' (Wait-App $a { param($l) $l.hasScan -and -not $l.scanning } 60) ("{0:n0} s" -f ((Get-Date) - $started).TotalSeconds)
    Start-Sleep -Milliseconds 500; $l = Read-AppLog $a
    Check 'unlocked, settings the same' ($l.locked -eq 0 -and $l.containerEnabled -and [Msg]::IsWindowEnabled($k[0]) -and (Same $l.params $before.params))
    Check 'no sound dropouts' ($l.late -eq $before.late) "late blocks $($before.late) -> $($l.late), busiest $('{0:p0}' -f $l.busiest)"
    Check 'self-check passed' ($l.explanations -notmatch 'Warning') ''
    Send $a 'param 1 0.5'; Start-Sleep 1; $l = Read-AppLog $a
    Check 'turned knob is explained' ($l.now -match 'Squash = 50.*At 50%') $l.now
    Send $a 'param 4 0.2'; Start-Sleep 1; Send $a 'param 1 0.6'; Start-Sleep 1; $l = Read-AppLog $a
    Check 'warns when other knobs differ' ($l.now -match 'Mix is set very differently') ''
    Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_overview.png"
    Send $a 'graphs'; Start-Sleep -Milliseconds 600; $l = Read-AppLog $a; Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_graphs.png"
    Check 'graphs shown' ($l.graphs -ge 5) "$($l.graphs) graphs"
    Send $a 'details'; Start-Sleep -Milliseconds 400; Send $a 'tiny'; Start-Sleep -Milliseconds 600; $l = Read-AppLog $a; Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_details.png"
    Check 'details and tiny changes shown' ($l.explanations -match 'Tiny:' -and $l.explanations -match 'Effects involved') ''
    $date = $l.scanDate
    Send $a 'scan'; [void](Wait-App $a { param($l) $l.scanning } 5); Start-Sleep 3; Send $a 'cancel'; $c = Get-Date
    $ok = Wait-App $a { param($l) -not $l.scanning } 10; $l = Read-AppLog $a
    Check 'cancel works and keeps the old scan' ($ok -and $l.scanDate -eq $date -and $l.locked -eq 0) ("{0:n1} s" -f ((Get-Date) - $c).TotalSeconds)
    Stop-TestApp $a
    $a = Start-TestApp 'example' $examplePlugin
    Check 'scan is remembered after a restart' (Wait-App $a { param($l) $l.hasScan -and $l.scanButton -eq 'Scan again' } 15)
    [void](Idle $a); Send $a 'scan'; [void](Wait-App $a { param($l) $l.scanning } 5); [void](Wait-App $a { param($l) -not $l.scanning } 60); Start-Sleep -Milliseconds 400
    $l = Read-AppLog $a; Check 'second scan is compared with the first' ($l.scanDate -ne $date -and $l.explanations -match 'This scan matches|Measured differently') ([regex]::Match($l.explanations, '(This scan matches|Measured differently).*').Value)
    Stop-TestApp $a
}
if ($Part -eq 'trouble') {
    # The plugin crashes and freezes during the scan; the live one crashes meanwhile
    $a = Start-TestApp 'app_trouble' $troublePlugin; [void](Idle $a 20)
    Send $a 'param 0 0.75'; [void](Wait-App $a { param($l) $l.summaries -ge 2 -and -not $l.summaryBusy } 10)
    $l = Read-AppLog $a; Check 'summary measures the user''s setting' ($l.now -match '\+12 dB gain') $l.now
    $s = $l.saves; [void](Wait-App $a { param($l) $l.saves -ge $s + 2 } 10)
    Send $a 'scan'; [void](Wait-App $a { param($l) $l.scanning } 5); $started = Get-Date
    Stop-Process -Id $l.pid -Force -Confirm:$false
    Check 'live plugin dies during a scan: Reload shown, scan goes on' (Wait-App $a { param($l) $l.reloadShown -and $l.scanning } 8)
    Send $a 'reload'
    Check 'reloaded plugin is locked too, with its settings' (Wait-App $a { param($l) $l.phase -eq 2 -and $l.status -eq 'running' -and $l.locked -eq 1 -and -not $l.containerEnabled -and $l.params.Gain -match '^12' } 10)
    Check 'scan survives crashes and freezes' (Wait-App $a { param($l) $l.hasScan -and -not $l.scanning } 150) ("{0:n0} s" -f ((Get-Date) - $started).TotalSeconds)
    $l = Read-AppLog $a; Check 'names the knob that caused it, explains the rest' ($l.explanations -match 'Trouble.*(crashed|froze)' -and $l.explanations -match '\+48 dB gain') ''
    Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_trouble.png"
    Stop-TestApp $a
}
if ($Part -eq 'fault') {
    # A deliberately wrong reading must be caught
    $env:SOUND_SNOOP_TEST_FAULT = 'thd1k_l=3'
    $a = Start-TestApp 'app_fault' $examplePlugin; Remove-Item env:SOUND_SNOOP_TEST_FAULT
    [void](Idle $a 20); Send $a 'scan'; [void](Wait-App $a { param($l) $l.hasScan } 150)
    $l = Read-AppLog $a; Check 'self-check warns about a wrong reading' ($l.explanations -match 'Self-check failed.*THD') ''
    Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\app_fault.png"
    Stop-TestApp $a
    Get-ChildItem (Join-Path (Split-Path $appExe) 'Sound Snoop data\scans') -Filter 'Example Effect_*.scan' | Remove-Item -Confirm:$false # wrong on purpose, so don't keep it
}
"$Part ALL PASS: $script:all"
