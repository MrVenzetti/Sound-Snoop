# Runs one or more scans side by side and saves each as <OutDir>\<name>.json
# Example: .\scan.ps1 -Targets 'code:ExampleMix','C:\path\plugin.vst3' -OutDir ..\build\testout\scans
param([Parameter(Mandatory)][string[]]$Targets, [string]$OutDir = "$PSScriptRoot\..\build\testout\scans", [int]$AtOnce = 4, [int]$Workers = 3)
$tool = "$PSScriptRoot\..\build\src\scan_tool\ScanTool_artefacts\Release\ScanTool.exe"
New-Item -ItemType Directory -Force $OutDir | Out-Null
$OutDir = (Resolve-Path $OutDir).Path
$running = @()
foreach ($t in $Targets) {
    while (@($running | Where-Object { -not $_.P.HasExited }).Count -ge $AtOnce) { Start-Sleep -Milliseconds 100 }
    $name = if ($t.StartsWith('code:')) { $t.Substring(5) } else { [IO.Path]::GetFileNameWithoutExtension($t) }
    $line = '"--scan={0}" "--out={1}\{2}.json" --workers={3}' -f $t, $OutDir, $name, $Workers
    $p = Start-Process $tool -ArgumentList $line -RedirectStandardOutput "$OutDir\$name.log" -NoNewWindow -PassThru
    $running += [pscustomobject]@{ N = $name; P = $p }
}
$running.P | Wait-Process
foreach ($r in $running) { "$($r.N): $(Get-Content "$OutDir\$($r.N).log" -Tail 1)" }
