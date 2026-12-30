# Builds Sound Snoop. The finished program is saved as dist\SoundSnoop.exe
#   .\build.ps1            the app
#   .\build.ps1 -Tests     also the test effects and the command-line scanner
param([switch]$Tests)
$ErrorActionPreference = 'Stop'
$juceUrl = 'https://github.com/juce-framework/JUCE/releases/download/9.0.7/juce-9.0.7-windows.zip'
$juce = "$PSScriptRoot\third_party\juce-9.0.7"

if (-not (Test-Path "$juce\JUCE\CMakeLists.txt")) {
    'Downloading JUCE 9.0.7 (about 40 MB)...'
    New-Item -ItemType Directory -Force "$PSScriptRoot\third_party" | Out-Null
    $zip = "$PSScriptRoot\third_party\juce.zip"
    [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
    Invoke-WebRequest $juceUrl -OutFile $zip -UseBasicParsing
    Expand-Archive $zip $juce
    Remove-Item $zip
}

$cmake = (Get-Command cmake -ErrorAction SilentlyContinue).Source
if (-not $cmake) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    if (Test-Path $vswhere) { $cmake = & $vswhere -latest -products * -find '**\CMake\bin\cmake.exe' | Select-Object -First 1 }
}
if (-not $cmake) { throw 'CMake was not found. Install Visual Studio with "Desktop development with C++".' }

$targets = @('SoundSnoop')
if ($Tests) { $targets += 'ScanTool', 'TroubleMaker_VST3', 'ExampleEffect_VST3' }
$env:CL = '/MP'
& $cmake -S $PSScriptRoot -B "$PSScriptRoot\build" -A x64
if ($LASTEXITCODE) { throw 'CMake could not prepare the build.' }
& $cmake --build "$PSScriptRoot\build" --config Release --target $targets --parallel 2
if ($LASTEXITCODE) { throw 'The build failed.' }

New-Item -ItemType Directory -Force "$PSScriptRoot\dist" | Out-Null
Copy-Item "$PSScriptRoot\build\src\app\SoundSnoop_artefacts\Release\Sound Snoop.exe" "$PSScriptRoot\dist\SoundSnoop.exe" -Force
Copy-Item "$PSScriptRoot\Uninstall-SoundSnoop.cmd" "$PSScriptRoot\dist" -Force
'Done: dist\SoundSnoop.exe'
