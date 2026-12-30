# Shared helpers for the automatic tests. Dot-source this file.
$root = Split-Path $PSScriptRoot -Parent
$appExe = if ($env:SOUND_SNOOP_TEST_EXE) { $env:SOUND_SNOOP_TEST_EXE } else { "$root\build\src\app\SoundSnoop_artefacts\Release\Sound Snoop.exe" } # set the variable to a separate copy to run several tests side by side
$troublePlugin = "$root\build\src\trouble_plugin\TroubleMaker_artefacts\Release\VST3\Trouble Maker.vst3"
$examplePlugin = "$root\build\src\example_plugin\ExampleEffect_artefacts\Release\VST3\Example Effect.vst3"
$testOut = "$root\build\testout"
New-Item -ItemType Directory -Force $testOut | Out-Null

Add-Type -AssemblyName System.Drawing
if (-not ('Win' -as [type])) {
Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class Win {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int l, t, r, b; }
  [StructLayout(LayoutKind.Sequential)] public struct POINT { public int x, y; }
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr h, EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
  [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
  [DllImport("user32.dll")] public static extern IntPtr GetAncestor(IntPtr h, uint f);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint f, IntPtr e);
  [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h, uint m, IntPtr w, IntPtr l, uint f, uint t, out IntPtr r);
  [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetWindowPos(IntPtr h, IntPtr a, int x, int y, int w, int ht, uint f);
  [DllImport("ntdll.dll")] public static extern int NtSuspendProcess(IntPtr p);
  [DllImport("ntdll.dll")] public static extern int NtResumeProcess(IntPtr p);
  public static string[] Tops(uint pid) { var o = new List<string>(); EnumWindows((h,l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) o.Add(h + "|" + Text(h)); return true; }, IntPtr.Zero); return o.ToArray(); }
  public static string[] Children(IntPtr top) { var o = new List<string>(); EnumChildWindows(top, (h,l) => { uint p; GetWindowThreadProcessId(h, out p); RECT r; GetWindowRect(h, out r); o.Add(h + "|pid " + p + "|" + Class(h) + "|" + (r.r-r.l) + "x" + (r.b-r.t) + "|visible " + IsWindowVisible(h)); return true; }, IntPtr.Zero); return o.ToArray(); }
  public static string Text(IntPtr h) { var s = new StringBuilder(300); GetWindowText(h, s, 300); return s.ToString(); }
  public static string Class(IntPtr h) { var s = new StringBuilder(300); GetClassName(h, s, 300); return s.ToString(); }
}
'@
}
[void][Win]::SetProcessDPIAware()

# Starts the app with a plugin; every instance has its own log and command file
function Start-TestApp([string]$name, [string]$plugin, [string[]]$extra = @()) {
    $log = "$testOut\$name.json"; $cmd = "$testOut\$name.cmd"
    foreach ($f in $log, $cmd) { if (Test-Path $f) { Remove-Item $f -Confirm:$false } }
    $list = @("--plugin=`"$plugin`"", "--test-log=`"$log`"", "--test-commands=`"$cmd`"") + $extra
    $p = Start-Process $appExe -ArgumentList $list -PassThru
    [pscustomobject]@{ Name = $name; Process = $p; Log = $log; Cmd = $cmd; Count = 0 }
}
function Read-AppLog($app) {
    for ($i = 0; $i -lt 10; $i++) {
        try { return (Get-Content $app.Log -Raw -ErrorAction Stop | ConvertFrom-Json) } catch { Start-Sleep -Milliseconds 50 }
    }
}
function Send-AppCommand($app, [string]$text) { $app.Count++; [IO.File]::WriteAllText($app.Cmd, "$($app.Count) $text") }
function Wait-App($app, [scriptblock]$until, [double]$seconds = 15) {
    $end = (Get-Date).AddSeconds($seconds)
    while ((Get-Date) -lt $end) { $l = Read-AppLog $app; if ($l -and (& $until $l)) { return $true }; Start-Sleep -Milliseconds 100 }
    return $false
}
function Save-WindowPicture([IntPtr]$h, [string]$file) {
    $r = New-Object Win+RECT; [void][Win]::GetWindowRect($h, [ref]$r)
    $b = New-Object Drawing.Bitmap ($r.r - $r.l), ($r.b - $r.t)
    $g = [Drawing.Graphics]::FromImage($b); $dc = $g.GetHdc(); [void][Win]::PrintWindow($h, $dc, 2); $g.ReleaseHdc($dc); $g.Dispose()
    $b.Save($file, [Drawing.Imaging.ImageFormat]::Png); $b.Dispose()
}
function Test-WindowAnswers([IntPtr]$h, [int]$ms = 1000) {
    $x = [IntPtr]::Zero
    return [Win]::SendMessageTimeout($h, 0, [IntPtr]::Zero, [IntPtr]::Zero, 2, $ms, [ref]$x) -ne [IntPtr]::Zero
}
function Stop-TestApp($app) {
    Send-AppCommand $app 'quit'
    if (-not $app.Process.WaitForExit(6000)) { "$($app.Name): had to be force-closed"; Stop-Process -Id $app.Process.Id -Force -Confirm:$false } else { "$($app.Name): closed normally" }
}
