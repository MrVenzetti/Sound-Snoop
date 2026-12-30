# Checks that the app makes room when a plugin's window grows. Silent.
. "$PSScriptRoot\helpers.ps1"
$t = Start-TestApp 'resize' $troublePlugin
[void](Wait-App $t { param($l) $l.phase -eq 2 -and $l.message -eq '' })
$l = Read-AppLog $t
Send-AppCommand $t 'param 4 1'; Start-Sleep -Milliseconds 900
$n = Read-AppLog $t; $r = New-Object Win+RECT; [void][Win]::GetWindowRect([IntPtr]$l.container, [ref]$r)
$ok = $n.editor -ne $l.editor -and $n.editor -eq "$($r.r-$r.l)x$($r.b-$r.t)"
"plugin $($l.editor) -> $($n.editor), its place in the app $($r.r-$r.l)x$($r.b-$r.t)"
Save-WindowPicture ([IntPtr]$l.mainWindow) "$testOut\resize.png"
Stop-TestApp $t
"ALL PASS: $ok"
