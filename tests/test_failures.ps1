# Crashes and freezes plugins on purpose, all cases at once (about 50 seconds). Silent.
. "$PSScriptRoot\helpers.ps1"
$cases = @(
    @{ n = 'crash_window';   plugin = $troublePlugin; trouble = 0.2; expect = 'crashed' }
    @{ n = 'crash_sound';    plugin = $troublePlugin; trouble = 0.4; expect = 'crashed' }
    @{ n = 'freeze_window';  plugin = $troublePlugin; trouble = 0.6; expect = 'closedAfterFreeze' }
    @{ n = 'freeze_sound';   plugin = $troublePlugin; trouble = 0.8; expect = 'closedAfterFreeze' }
    @{ n = 'freeze_10s';     plugin = $troublePlugin; trouble = 1.0; expect = 'recovered' }
    @{ n = 'other_crash';      plugin = $examplePlugin;     trouble = 'kill';    expect = 'crashed' }
    @{ n = 'other_freeze';     plugin = $examplePlugin;     trouble = 'suspend'; expect = 'closedAfterFreeze' }
)
foreach ($c in $cases) { $c.app = Start-TestApp $c.n $c.plugin; $c.warned = $null; $c.done = $null; $c.answers = 0; $c.asked = 0 }
foreach ($c in $cases) { [void](Wait-App $c.app { param($l) $l.phase -ge 2 } 20); $l = Read-AppLog $c.app; if ($l.phase -ne 2) { "$($c.n): did not start: $($l.error)"; $cases | ForEach-Object { Stop-TestApp $_.app }; return } }

# Move a setting, and wait until the settings have been saved again
$gainIndex = @{ $troublePlugin = 0; $examplePlugin = 0 }
foreach ($c in $cases) { Send-AppCommand $c.app "param $($gainIndex[$c.plugin]) 0.25" }
Start-Sleep 1
foreach ($c in $cases) { $l = Read-AppLog $c.app; $c.gain = $l.params.Gain; $s = $l.saves; [void](Wait-App $c.app { param($l) $l.saves -ge $s + 2 } 10) }

foreach ($c in $cases) {
    $l = Read-AppLog $c.app; $c.main = [IntPtr]$l.mainWindow
    if ($c.trouble -eq 'kill') { Stop-Process -Id $l.pid -Force -Confirm:$false }
    elseif ($c.trouble -eq 'suspend') { [void][Win]::NtSuspendProcess((Get-Process -Id $l.pid).Handle) }
    else { Send-AppCommand $c.app "param 1 $($c.trouble)" }
    $c.start = Get-Date
}

$end = (Get-Date).AddSeconds(42)
while ((Get-Date) -lt $end -and ($cases | Where-Object { -not $_.done })) {
    foreach ($c in $cases | Where-Object { -not $_.done }) {
        $l = Read-AppLog $c.app; $t = ((Get-Date) - $c.start).TotalSeconds
        if ($l.status -eq 'notResponding') {
            if (-not $c.warned) {
                $c.warned = $t
                $pop = [Win]::Tops([uint32]$c.app.Process.Id) | Where-Object { $_ -match 'stopped responding' } | Select-Object -First 1
                $c.popup = [bool]$pop
                if ($pop -and $c.n -eq 'freeze_window') { Start-Sleep -Milliseconds 300; Save-WindowPicture ([IntPtr][int64]($pop.Split('|')[0])) "$testOut\freeze_popup.png" }
            }
            $c.asked++; if (Test-WindowAnswers $c.main 300) { $c.answers++ }
        }
        if ($l.status -in 'crashed', 'closedAfterFreeze') { $c.done = $t; $c.got = $l.status }
        elseif ($c.expect -eq 'recovered' -and $c.warned -and $l.status -eq 'running') { $c.done = $t; $c.got = 'recovered' }
    }
    Start-Sleep -Milliseconds 150
}

Start-Sleep -Milliseconds 500
foreach ($c in $cases) {
    if ($c.expect -ne 'recovered') {
        $c.reload = (Read-AppLog $c.app).reloadShown
        if ($c.n -eq 'crash_window') { Save-WindowPicture $c.main "$testOut\crash_message.png" }
        Send-AppCommand $c.app 'reload'
    } else { $c.reload = 'n/a' }
}
$allOk = $true
foreach ($c in $cases) {
    $back = Wait-App $c.app { param($l) $l.phase -eq 2 -and $l.status -eq 'running' -and $l.message -eq '' } 15
    $l = Read-AppLog $c.app
    $ok = $c.got -eq $c.expect -and $c.reload -and $back -and $l.params.Gain -eq $c.gain -and -not $c.app.Process.HasExited
    $allOk = $allOk -and $ok
    "{0,-14} {1}  got={2} warned={3:n1}s popup={4} ended={5:n1}s mainAnswered={6}/{7} reloadButton={8} back={9} gain {10} -> {11}" -f `
        $c.n, $(if ($ok) { 'PASS' } else { 'FAIL' }), $c.got, $c.warned, $c.popup, $c.done, $c.answers, $c.asked, $c.reload, $back, $c.gain, $l.params.Gain
}
foreach ($c in $cases) { Send-AppCommand $c.app 'quit' }
foreach ($c in $cases) { if (-not $c.app.Process.WaitForExit(6000)) { "$($c.n): app did not close"; Stop-Process -Id $c.app.Process.Id -Force -Confirm:$false } }
"ALL PASS: $allOk"
