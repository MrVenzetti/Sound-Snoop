# Opens several effects at once, checks sound timing, and checks that nothing is left behind if the main app dies. Silent.
. "$PSScriptRoot\helpers.ps1"
$list = [ordered]@{ trouble = $troublePlugin; missing = 'C:\no such plugin.vst3'; example = $examplePlugin }
$apps = foreach ($k in $list.Keys) { Start-TestApp "misc_$k" $list[$k] }
foreach ($a in $apps) {
    [void](Wait-App $a { param($l) $l.phase -ge 2 -and ($l.phase -eq 3 -or $l.blocks -gt 500) } 20)
    $l = Read-AppLog $a; $names = @($l.params.PSObject.Properties)
    "{0,-13} status={1} phase={2} window={3} late={4} busiest={5:p1} settings(first 5): {6} {7}" -f $a.Name, $l.status, $l.phase, $l.editor, $l.late, $l.busiest, (($names | Select-Object -First 5 | ForEach-Object { "$($_.Name)=$($_.Value)" }) -join ', '), $l.error
    if ($l.phase -eq 2) { Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\$($a.Name).png" }
}
$last = $apps[-1]; $livePid = (Read-AppLog $last).pid
Stop-Process -Id $last.Process.Id -Force -Confirm:$false; Start-Sleep 1
"main app killed, plugin process gone too: $($null -eq (Get-Process -Id $livePid -ErrorAction SilentlyContinue))"
$apps[0..($apps.Count - 2)] | ForEach-Object { Stop-TestApp $_ }