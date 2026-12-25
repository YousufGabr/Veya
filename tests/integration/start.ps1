<#
Measures the finished program: time from start to the visible window, memory, and processor use at rest. Uses a portable copy
below build\, so nothing of the user is touched. Run it alone.

  powershell -ExecutionPolicy Bypass -File tests\integration\start.ps1 [-App dist\app] [-Times 6]
#>
param([string]$App = 'dist\app', [int]$Times = 6)
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path (Split-Path $PSScriptRoot -Parent) -Parent)
$copy = 'build\start-test'
if (Test-Path $copy) { Remove-Item -LiteralPath $copy -Recurse -Force -Confirm:$false }
Copy-Item $App $copy -Recurse
Copy-Item 'installer\portable.ini' $copy
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class Win { [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h); }
'@
for ($i = 1; $i -le $Times; $i++) {
    $t = [Diagnostics.Stopwatch]::StartNew()
    $p = Start-Process "$copy\Whiteboard.exe" -PassThru
    try {
        do { Start-Sleep -Milliseconds 5; $p.Refresh() } until ($p.HasExited -or ($p.MainWindowHandle -ne 0 -and [Win]::IsWindowVisible($p.MainWindowHandle)) -or $t.ElapsedMilliseconds -gt 20000)
        $shown = $t.ElapsedMilliseconds
        [void]$p.WaitForInputIdle(10000); $ready = $t.ElapsedMilliseconds
        Start-Sleep -Milliseconds 1500; $p.Refresh(); $cpu = $p.TotalProcessorTime.TotalMilliseconds
        Start-Sleep -Milliseconds 2000; $p.Refresh()
        '{0}: window after {1} ms, ready after {2} ms, {3:N0} MB private, {4:N1} % of one core at rest' -f $i, $shown, $ready, ($p.PrivateMemorySize64 / 1MB), (($p.TotalProcessorTime.TotalMilliseconds - $cpu) / 20)
        [void]$p.CloseMainWindow()
        if (-not $p.WaitForExit(5000)) { 'did not close' }
    } finally { if (-not $p.HasExited) { $p.Kill() } }
}
