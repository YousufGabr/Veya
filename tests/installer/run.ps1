<#
Tests dist\Veya-Setup.exe: install, start, update, uninstall, portable copy. Build it first with packaging\package.ps1.

  powershell -ExecutionPolicy Bypass -File tests\installer\run.ps1 [-Build build\P11\release]

Installs into build\P11\install-test. The Start menu entry and registry entries of the installed copy are real for a moment and
must be gone afterwards. Does nothing if the app is really installed for this user.
The settings and the list of boards of the current user (from a copy that is not installed) are saved first and put back at the end.
#>
param([string]$Build = 'build\P11\release', [string]$Work = 'build\P11\install-test')
$ErrorActionPreference = 'Stop'
$root = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
Set-Location $root
$setup = Join-Path $root 'dist\Veya-Setup.exe'
$work = Join-Path $root $Work
$iss = Get-Content 'installer\whiteboard.iss' -Raw
$setupId = [regex]::Match($iss, '#define SetupId "([^"]+)"').Groups[1].Value
$branding = Get-Content "$Build\generated\branding.iss" -Raw
function Brand($name) { [regex]::Match($branding, "#define $name `"([^`"]*)`"").Groups[1].Value }
$name = Brand 'AppName'; $id = Brand 'AppId'; $ext = Brand 'FileExtension'
$uninstallKey = "HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{$setupId}_is1"
$roaming = "$env:APPDATA\$id"; $local = "$env:LOCALAPPDATA\$id"
$startMenu = Join-Path ([Environment]::GetFolderPath('Programs')) "$name.lnk"
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) "$name.lnk"
$documents = Join-Path ([Environment]::GetFolderPath('MyDocuments')) $name

$script:failed = 0; $script:passed = 0
function Check([string]$what, [bool]$ok, $detail = '') {
    if ($ok) { $script:passed++; Write-Host "ok    $what" } else { $script:failed++; Write-Host "FAIL  $what  $detail" }
}
if (-not (Test-Path $setup)) { throw 'Build the setup file first: packaging\package.ps1' }
if (Test-Path $uninstallKey) { Write-Host 'SKIPPED: the app is really installed for this user. Nothing was touched.'; exit 4 }
if ((Test-Path "HKCU:\Software\Classes\.$ext") -or (Test-Path $startMenu) -or (Test-Path $desktop)) {
    Write-Host "SKIPPED: a file type .$ext or an icon named $name exists already. Nothing was touched."; exit 4
}
$hadSettings = Test-Path $roaming
$elevated = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators')

Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Collections.Generic; using System.Drawing; using System.IO; using System.Runtime.InteropServices; using System.Text;
public class Watch : IDisposable {                 // every file event in some folders
    readonly List<FileSystemWatcher> all = new List<FileSystemWatcher>(); readonly SortedSet<string> seen = new SortedSet<string>();
    public bool Lost;
    public Watch(string[] folders) {
        foreach (var f in folders) {
            if (!Directory.Exists(f)) continue;
            var w = new FileSystemWatcher(f) { IncludeSubdirectories = true, InternalBufferSize = 65536 };
            FileSystemEventHandler h = (s, e) => { lock (seen) seen.Add(e.FullPath); };
            w.Created += h; w.Changed += h; w.Renamed += (s, e) => { lock (seen) seen.Add(e.FullPath); };
            w.Error += (s, e) => Lost = true; w.EnableRaisingEvents = true; all.Add(w);
        }
    }
    public string[] Seen() { lock (seen) { var a = new string[seen.Count]; seen.CopyTo(a); return a; } }
    public void Dispose() { foreach (var w in all) w.Dispose(); }
}
public static class Win {
    [DllImport("shlwapi.dll", CharSet = CharSet.Unicode)]
    static extern int AssocQueryStringW(int flags, int str, string assoc, string extra, StringBuilder o, ref uint size);
    public static string Opens(string ext) {       // the program Windows would open such files with
        uint n = 1024; var b = new StringBuilder(1024);
        return AssocQueryStringW(0, 2, ext, "open", b, ref n) == 0 ? b.ToString() : "";
    }
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Rectangle r);
    public static void Picture(IntPtr h, string file) {
        Rectangle r; GetWindowRect(h, out r);      // Width and Height hold right and bottom
        using (var b = new Bitmap(r.Width - r.X, r.Height - r.Y)) {
            using (var g = Graphics.FromImage(b)) { var dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
            b.Save(file);
        }
    }
}
'@

$script:runs = 0
function Run-Setup([string]$file, [string[]]$arguments) {
    $script:runs++
    $p = Start-Process $file -ArgumentList (@('/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$work\log-$script:runs.txt`"") + $arguments) -PassThru
    $null = $p.Handle
    if (-not $p.WaitForExit(180000)) { throw "The setup (process $($p.Id)) did not end within 3 minutes." }
    if ($p.ExitCode) { Write-Host "      exit code $($p.ExitCode), log-$script:runs.txt" }
    $p.ExitCode
}
# The uninstaller ends before its helper in the temporary folder does. That one has finished when it lets go of the log.
function Run-Uninstall([string]$folder, [string[]]$arguments = @()) {
    $code = Run-Setup "$folder\unins000.exe" $arguments
    $log = "$work\log-$script:runs.txt"
    for ($i = 0; $i -lt 100; $i++) {
        try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Close(); break } catch { Start-Sleep -Milliseconds 200 }
    }
    $code
}
# Starts the app with only Windows itself on PATH, and waits for its window.
function Start-App([string]$folder) {
    $i = New-Object Diagnostics.ProcessStartInfo "$folder\$name.exe"
    $i.UseShellExecute = $false; $i.WorkingDirectory = $env:SystemRoot
    $i.EnvironmentVariables['PATH'] = "$env:SystemRoot\System32;$env:SystemRoot"
    foreach ($k in @($i.EnvironmentVariables.Keys)) { if ($k -match '^(QT|QML|QSG|WB)_') { $i.EnvironmentVariables.Remove($k) } }
    $p = [Diagnostics.Process]::Start($i)
    for ($n = 0; $n -lt 150 -and -not $p.HasExited -and $p.MainWindowHandle -eq 0; $n++) { Start-Sleep -Milliseconds 100; $p.Refresh() }
    $p
}
function Stop-App($p) {     # as if the user closed the window
    if ($p.HasExited) { return $false }
    Start-Sleep -Milliseconds 1500
    [void]$p.CloseMainWindow()
    if ($p.WaitForExit(15000)) { return $p.ExitCode -eq 0 }
    $p.Kill(); $false
}
function Test-App([string]$what, [string]$folder, [string]$picture) {
    $p = Start-App $folder
    $shown = -not $p.HasExited -and $p.MainWindowHandle -ne 0
    Check "$what`: starts without Qt and Visual Studio on PATH" $shown $(if ($p.HasExited) { "ended with $($p.ExitCode)" })
    if ($shown) {
        Start-Sleep -Milliseconds 1000
        if ($picture) { [Win]::Picture($p.MainWindowHandle, $picture) }
        $foreign = @($p.Modules | ForEach-Object FileName | Where-Object {
            -not $_.StartsWith($folder, 'OrdinalIgnoreCase') -and $_ -match '(?i)\\(Qt|Microsoft Visual Studio)|\\Qt6|\\(msvcp|vcruntime)\d|pdfium' })
        Check "$what`: uses its own libraries" ($foreign.Count -eq 0) ($foreign -join ', ')
    }
    Check "$what`: closes normally" (Stop-App $p)
}
function Hashes([string]$folder) {
    (Get-ChildItem -LiteralPath $folder -Recurse -File -Force | Sort-Object FullName |
        ForEach-Object { "$($_.FullName.Substring($folder.Length)) $((Get-FileHash -LiteralPath $_.FullName).Hash)" }) -join "`n"
}
# Everything of the current user in the registry that has to do with this app or these tests.
function Registry-Entries {
    $file = "$work\hkcu.reg"
    & reg.exe export HKCU $file /y | Out-Null
    $words = @("$id.Board", ".$ext", $setupId, ($work -replace '\\', '\\'), "$name.lnk")
    $key = ''; $found = New-Object 'System.Collections.Generic.SortedSet[string]'
    foreach ($line in [IO.File]::ReadLines($file)) {
        if ($line.StartsWith('[')) { $key = $line }
        foreach ($w in $words) { if ($line.IndexOf($w, [StringComparison]::OrdinalIgnoreCase) -ge 0) { [void]$found.Add($(if ($line -eq $key) { $key } else { "$key $line" })); break } }
    }
    Remove-Item $file -Confirm:$false
    ,@($found)
}
function User-Files {
    @($startMenu, $desktop, $roaming, $local, "$env:LOCALAPPDATA\Programs\$name", $documents) | Where-Object { Test-Path $_ } | ForEach-Object {
        $_; Get-ChildItem -LiteralPath $_ -Recurse -Force -ErrorAction SilentlyContinue | ForEach-Object FullName }
}
function Compare-State([string]$what, $before, $after) {
    $new = @($after | Where-Object { $_ -notin $before }); $gone = @($before | Where-Object { $_ -notin $after })
    Check $what ($new.Count + $gone.Count -eq 0) (($new | ForEach-Object { "`n        new: $_" }) + ($gone | ForEach-Object { "`n        gone: $_" }))
}

# Windows itself notes the name of every program that is started. A portable copy cannot prevent or undo that.
$notes = 'Software\Classes\Local Settings\Software\Microsoft\Windows\Shell\MuiCache', 'Software\Microsoft\Windows\CurrentVersion\Search\JumplistData'
function Is-Note([string]$entry) { foreach ($n in $notes) { if ($entry.StartsWith("[HKEY_CURRENT_USER\$n]")) { return $true } }; $false }
function Remove-Notes {      # only those about programs in the test folder
    foreach ($n in $notes) {
        $k = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($n, $true)
        if ($k) { $k.GetValueNames() | Where-Object { $_.StartsWith("$work\", 'OrdinalIgnoreCase') } | ForEach-Object { $k.DeleteValue($_) }; $k.Close() }
    }
}

# ---- prepare
Remove-Notes
if (Test-Path $work) { Remove-Item -LiteralPath $work -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force "$work\newer", "$work\other", "$work\boards" | Out-Null
$iscc = Join-Path $root '.tools\inno\ISCC.exe'
function Build-Variant([string]$folder, [string]$text, [string[]]$more = @()) {
    Set-Content "$folder\branding.iss" $text -Encoding utf8
    & $iscc /Qp --no-compression "/DBranding=$folder\branding.iss" "/DAppFiles=$root\dist\app" "/O$folder" @more "$root\installer\whiteboard.iss" | Out-Null
    if ($LASTEXITCODE) { throw "Could not build the test setup in $folder" }
    (Get-ChildItem $folder -Filter *-Setup.exe).FullName
}
$newer = Build-Variant "$work\newer" ($branding -replace '(#define AppVersion ")[^"]*', '${1}99.0.0')
# The same setup under another name, so that removing settings can be tested without going near the real ones.
$testId = 'WbSetupTest'
$other = Build-Variant "$work\other" (($branding -replace '(#define AppId ")[^"]*', "`${1}$testId") -replace '(#define AppName ")[^"]*', "`${1}$testId" -replace '(#define FileExtension ")[^"]*', '${1}wbsetuptest') `
    @('/DSetupId=00000000-0000-4000-8000-57424F415244', '/DOldAppName=WbSetupTestOld')
'a board' | Set-Content "$work\boards\Mine.wboard"

# Caches of earlier runs of the app are put aside, so that new ones show.
$kept = "$work-cache"
if ((Test-Path "$local\cache") -and -not (Test-Path $kept)) { Move-Item "$local\cache" $kept }
if ((Test-Path $local) -and -not (Get-ChildItem $local -Force)) { Remove-Item $local -Confirm:$false }
# So are the user's settings and list of boards: the installed copy writes them, and the uninstaller removes the list when
# there are no backups. Copies, so that a test that is killed loses nothing; those left by such a run are used first.
$saved = "$work-user"; $own = @{ 'settings' = $roaming; 'list' = $local }
function Restore-Own {
    foreach ($k in $own.Keys) {
        if (-not (Test-Path "$saved\$k")) { continue }
        New-Item -ItemType Directory -Force $own[$k] | Out-Null
        Get-ChildItem "$saved\$k" -File -Force | ForEach-Object { Copy-Item -LiteralPath $_.FullName $own[$k] -Force }
    }
    if (Test-Path $saved) { Remove-Item -LiteralPath $saved -Recurse -Force -Confirm:$false }
}
Restore-Own
foreach ($k in $own.Keys) {
    $files = @(Get-ChildItem -LiteralPath $own[$k] -File -Force -ErrorAction SilentlyContinue)
    if ($files) { New-Item -ItemType Directory -Force "$saved\$k" | Out-Null; $files | ForEach-Object { Copy-Item -LiteralPath $_.FullName "$saved\$k" } }
}
if ((Test-Path "$saved\list\library.json") -and -not (Test-Path "$local\Backups")) {
    Remove-Item "$local\library.json" -Confirm:$false
    if (-not (Get-ChildItem $local -Force)) { Remove-Item $local -Confirm:$false }
}
$screen = New-Object Threading.Mutex($false, 'Local\WhiteboardScreen')
try { if (-not $screen.WaitOne([TimeSpan]::FromMinutes(10))) { throw 'The screen was busy for 10 minutes.' } } catch [Threading.AbandonedMutexException] {}
$installed = "$work\Installed app"
try {
    $files0 = @(User-Files); $registry0 = Registry-Entries
    Write-Host "Administrator: $elevated"

    # ---- installed
    Check 'install: succeeds' ((Run-Setup $setup @("/DIR=`"$installed`"")) -eq 0)
    Check 'install: listed under installed apps' (Test-Path $uninstallKey)
    Check 'install: Start menu entry' ((Test-Path $startMenu) -and (New-Object -ComObject WScript.Shell).CreateShortcut($startMenu).TargetPath -eq "$installed\$name.exe")
    Check 'install: no desktop icon unless asked for' (-not (Test-Path $desktop))
    Check "install: .$ext opens with the app" ([Win]::Opens(".$ext") -eq "$installed\$name.exe") ([Win]::Opens(".$ext"))
    Check 'install: not portable' (-not (Test-Path "$installed\portable.ini"))
    'a board' | Set-Content "$installed\In the wrong place.wboard"
    Test-App 'installed' $installed "$work\installed.png"

    # ---- while the app is open
    $before = Hashes $installed
    $p = Start-App $installed
    Check 'update while open: refused' ((Run-Setup $newer @()) -eq 7)
    Check 'uninstall while open: refused' ((Run-Uninstall $installed) -ne 0)
    Check 'app still open and untouched' (-not $p.HasExited -and (Hashes $installed) -eq $before)
    Check 'app closes normally afterwards' (Stop-App $p)

    # ---- update
    New-Item -ItemType Directory "$installed\qml\Old" | Out-Null
    'old' | Set-Content "$installed\qml\Old\old.qml"; 'old' | Set-Content "$installed\Qt6Old.dll"
    Check 'update: succeeds' ((Run-Setup $newer @('/TASKS=desktopicon')) -eq 0)
    Check 'update: same folder, new version' ((Get-ItemProperty $uninstallKey).DisplayVersion -eq '99.0.0' -and (Get-ItemProperty $uninstallKey).InstallLocation -eq "$installed\")
    Check 'update: old files removed' (-not (Test-Path "$installed\qml\Old") -and -not (Test-Path "$installed\Qt6Old.dll"))
    Check 'update: desktop icon when asked for' (Test-Path $desktop)
    Check 'update: board untouched' ((Get-Content "$installed\In the wrong place.wboard") -eq 'a board')
    Test-App 'updated' $installed
    Check 'portable copy into the installed folder: refused' ((Run-Setup $setup @('/PORTABLE=1', "/DIR=`"$installed`"")) -ne 0 -and -not (Test-Path "$installed\portable.ini"))

    # ---- uninstall
    # The program saved its settings when it was closed. They stay unless asked otherwise; the user's own are never removed here.
    $removeSettings = [int](-not $hadSettings)
    Check 'uninstall: succeeds' ((Run-Uninstall $installed @("/REMOVESETTINGS=$removeSettings")) -eq 0)
    $left = @(Get-ChildItem -LiteralPath $installed -Recurse -Force | ForEach-Object Name)
    Check 'uninstall: only the board is left in its folder' ($left.Count -eq 1 -and $left[0] -eq 'In the wrong place.wboard') ($left -join ', ')
    Check 'uninstall: boards elsewhere untouched' ((Get-Content "$work\boards\Mine.wboard") -eq 'a board')
    Compare-State 'uninstall: no files left for this user' $files0 @(User-Files)
    Compare-State 'uninstall: no registry entries left' $registry0 (Registry-Entries)

    # ---- settings, with the renamed setup
    foreach ($case in 'keep settings', 'remove settings', 'no backups') {
        $remove = $case -ne 'keep settings'; $backups = $case -ne 'no backups'
        $r = "$env:APPDATA\$testId"; $l = "$env:LOCALAPPDATA\$testId"; $t = "$work\Renamed"
        Check "$case`: installs" ((Run-Setup $other @("/DIR=`"$t`"")) -eq 0)
        New-Item -ItemType Directory -Force $r, "$l\Backups", "$l\Rescued", "$l\cache\qml" | Out-Null
        '{}' | Set-Content "$r\settings.json"; '{}' | Set-Content "$l\library.json"
        if ($backups) { 'a board' | Set-Content "$l\Backups\b.wboard"; 'a board' | Set-Content "$l\Rescued\r.wboard"; '{}' | Set-Content "$l\move.json" }
        $before = Hashes $l
        'x' | Set-Content "$l\cache\qml\x"
        Check "$case`: uninstalls" ((Run-Uninstall $t @("/REMOVESETTINGS=$([int]$remove)")) -eq 0)
        Check "$case`: settings $(if ($remove) { 'removed' } else { 'kept' })" ((Test-Path $r) -ne $remove -and ($remove -or (Test-Path "$r\settings.json")))
        if ($backups) {
            Check "$case`: backups and all that restoring needs kept, caches removed" ((Test-Path $l) -and (Hashes $l) -eq $before -and (Test-Path "$l\library.json") -and -not (Test-Path "$l\cache"))
        } else { Check "$case`: nothing left" (-not (Test-Path $l)) }
        foreach ($d in $r, $l) { if (Test-Path $d) { Remove-Item $d -Recurse -Force -Confirm:$false } }     # made by this test
    }

    # ---- portable
    $strange = "$work\USB drive " + [string][char]0x00FC + ' ' + (-join [char[]](0x0414, 0x043E, 0x0441, 0x043A, 0x0430)) + ' ' + (-join [char[]](0x767D, 0x677F))
    $registry1 = Registry-Entries
    $watch = New-Object Watch (, @($env:APPDATA, $env:LOCALAPPDATA, "$env:USERPROFILE\Documents", [Environment]::GetFolderPath('DesktopDirectory')))
    $mine = { @($watch.Seen() | Where-Object { $_ -match "(?i)\\$id(\\|$)|\\$name\.lnk|\\Documents\\$name(\\|$)" -and -not $_.StartsWith($root, 'OrdinalIgnoreCase') }) }
    Check 'portable: unpacks' ((Run-Setup $setup @('/PORTABLE=1', "/DIR=`"$strange`"")) -eq 0)
    Check 'portable: switched on, no uninstaller' ((Test-Path -LiteralPath "$strange\portable.ini") -and -not (Get-ChildItem -LiteralPath $strange -Filter unins*))
    Compare-State 'portable: no registry entries' $registry1 (Registry-Entries)
    New-Item -ItemType Directory -Force "$strange\Data\Boards" | Out-Null
    'a board' | Set-Content -LiteralPath "$strange\Data\Boards\Mine.wboard"; '{}' | Set-Content -LiteralPath "$strange\Data\settings.json"
    Test-App 'portable' $strange "$work\portable.png"
    New-Item -ItemType Directory "$work\moved" | Out-Null
    $moved = "$work\moved\" + (Split-Path $strange -Leaf)
    Move-Item -LiteralPath $strange $moved
    Test-App 'portable, moved' $moved
    $data = Hashes "$moved\Data"
    Check 'portable: update' ((Run-Setup $newer @('/PORTABLE=1', "/DIR=`"$moved`"")) -eq 0)
    Check 'portable: update keeps Data' ((Hashes "$moved\Data") -eq $data)
    Check 'installing over the portable copy: refused' ((Run-Setup $setup @("/DIR=`"$moved`"")) -ne 0 -and -not (Test-Path $uninstallKey))
    Start-Sleep -Milliseconds 500
    $written = & $mine
    Check 'portable: nothing written outside its folder' ($written.Count -eq 0 -and -not $watch.Lost) (($written | ForEach-Object { "`n        $_" }) + $(if ($watch.Lost) { "`n        some file events were lost" }))
    $watch.Dispose()
    $registry2 = Registry-Entries
    Compare-State 'portable: still no registry entries by the app' $registry1 @($registry2 | Where-Object { -not (Is-Note $_) })
    @($registry2 | Where-Object { Is-Note $_ }) | ForEach-Object { Write-Host "note  made by Windows itself: $_" }
} finally {
    foreach ($f in $installed, "$work\Renamed") { if (Test-Path -LiteralPath "$f\unins000.exe") { [void](Run-Uninstall $f) } }
    if (Test-Path $kept) {
        if (Test-Path "$local\cache") { Remove-Item "$local\cache" -Recurse -Force -Confirm:$false }
        New-Item -ItemType Directory -Force $local | Out-Null
        Move-Item $kept "$local\cache"
    }
    Restore-Own
    Remove-Notes
    $screen.ReleaseMutex()
}
Write-Host "$passed passed, $failed failed"
exit [int]($failed -gt 0)
