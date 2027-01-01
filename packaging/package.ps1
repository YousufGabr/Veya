<#
Builds dist\app (the program with everything it needs) and dist\<name>-Setup.exe from it.

  powershell -ExecutionPolicy Bypass -File packaging\package.ps1                 # the finished app
  powershell -ExecutionPolicy Bypass -File packaging\package.ps1 -Real none      # with stand-ins only

-Real    modules built as real, as for WB_REAL: all (default), none, or e.g. "ink;render"
-Build   build folder, relative to the project
-Clean   empty the build folder first
-Jobs    parallel compile jobs
-Version optional semver X.Y.Z overriding WB_APP_VERSION and naming the output <name>-<version>-Setup.exe
#>
param([string]$Real = 'all', [string]$Build = 'build\P11\release', [switch]$Clean, [int]$Jobs = 3, [string]$Version = '')
$ErrorActionPreference = 'Stop'
if ($Version -and $Version -notmatch '^\d+\.\d+\.\d+$') { throw "Invalid version '$Version' (expected X.Y.Z)." }
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$app = Join-Path $root 'dist\app'
$MaxSetupMB = 80; $MaxAppMB = 150
if ([IO.Path]::IsPathRooted($Build) -or $Build -notmatch '^build[\\/]\w' -or $Build -match '\.\.') { throw 'The build folder must lie in build\.' }

function Step($text) { Write-Host "== $text" }
# Runs a command in the developer environment. Its output goes to a log, or is returned with -Return.
function Dev([string[]]$command, [string]$log, [switch]$Return) {
    $line = ($command | ForEach-Object { if ($_ -match '[\s;]') { "`"$_`"" } else { $_ } }) -join ' '
    $old = $ErrorActionPreference; $ErrorActionPreference = 'Continue'
    try { $out = & cmd.exe /d /s /c "`"tools\dev.cmd $line 2>&1`""; $code = $LASTEXITCODE } finally { $ErrorActionPreference = $old }
    if ($log) { $out | Out-File $log -Encoding utf8 }
    if ($code -ne 0) { $out | Select-Object -Last 40 | Write-Host; throw "Failed ($code): $line" }
    if ($Return) { $out }
}
function Size($path) { [long](Get-ChildItem -LiteralPath $path -Recurse -File | Measure-Object Length -Sum).Sum }

# ---- build
Step "Building (real modules: $Real)"
if ($Clean -and (Test-Path $Build)) { Remove-Item -LiteralPath $Build -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force $Build | Out-Null
$wbReal = if ($Real -eq 'none') { '' } else { $Real }
$cfgArgs = @('cmake', '--preset', 'release', '-B', $Build, "-DWB_REAL=$wbReal", '-DWB_TESTS=OFF')
if ($Version) { $cfgArgs += "-DWB_APP_VERSION=$Version" }
Dev $cfgArgs "$Build\configure.log"
Dev @('cmake', '--build', $Build, '--target', 'Whiteboard', '-j', "$Jobs") "$Build\build.log"
$cache = Get-Content "$Build\CMakeCache.txt"
$qt = (($cache | Select-String '^Qt6_DIR:').Line -replace '^.*?=', '') -replace '/lib/cmake/Qt6/?$', ''
if (-not (Test-Path "$qt/bin/windeployqt.exe")) { throw "windeployqt not found in $qt" }

# ---- collect
Step 'Collecting files'
if (Test-Path $app) { Remove-Item -LiteralPath $app -Recurse -Force -Confirm:$false }
New-Item -ItemType Directory -Force $app | Out-Null
$appName = [regex]::Match((Get-Content "$Build\generated\branding.iss" -Raw), '#define AppName "([^"]*)"').Groups[1].Value
$exe = Join-Path $app "$appName.exe"
Copy-Item "$Build\bin\$appName.exe" $exe

$qmlFolders = @('qml', 'src\fakes\ui') + @(Get-ChildItem 'qml-modules' -Directory -ErrorAction SilentlyContinue |
    ForEach-Object { "qml-modules\$($_.Name)" }) | Where-Object { Test-Path $_ }
$deploy = @("$qt/bin/windeployqt.exe", '--release', '--verbose', '1', '--no-translations', '--no-opengl-sw', '--no-system-d3d-compiler',
            '--no-system-dxc-compiler', '--no-compiler-runtime', '--no-ffmpeg', '--skip-plugin-types', 'qmltooling,generic,styles',
            '--plugindir', 'dist\app\plugins')
foreach ($f in $qmlFolders) { $deploy += @('--qmldir', $f) }
Dev ($deploy + "dist\app\$appName.exe") "$Build\deploy.log"
Set-Content "$app\qt.conf" "[Paths]`r`nPrefix = .`r`nPlugins = plugins`r`nQmlImports = qml" -Encoding ascii

# Styles of Qt Quick Controls that no QML file asks for. The app always uses Basic.
$used = @('Basic') + @($qmlFolders | ForEach-Object { Get-ChildItem $_ -Recurse -Filter *.qml } |
    Select-String '^\s*import\s+QtQuick\.Controls\.(\w+)' | ForEach-Object { $_.Matches[0].Groups[1].Value }) | Select-Object -Unique
$styles = 'Fusion', 'Imagine', 'Material', 'Universal', 'Windows', 'FluentWinUI3', 'Native' | Where-Object { $_ -notin $used }
$drop = @($styles | ForEach-Object { "$app\qml\QtQuick\Controls\$_" })
if ('Windows' -in $styles -and 'Native' -in $styles) { $drop += "$app\qml\QtQuick\NativeStyle" }
$drop += @(Get-ChildItem "$app\qml" -Recurse -Directory | Where-Object { $_.Name -in 'designer', 'tooling' } | ForEach-Object FullName)
$drop += @(Get-ChildItem "$app\qml" -Recurse -Filter *.qmltypes | ForEach-Object FullName)
$drop += @(Get-ChildItem "$app\plugins\sqldrivers" -ErrorAction SilentlyContinue | Where-Object Name -ne 'qsqlite.dll' | ForEach-Object FullName)
$drop += @(Get-ChildItem "$app\plugins\platforms" | Where-Object Name -ne 'qwindows.dll' | ForEach-Object FullName)
# Picture formats that the app does not offer. WebP comes from the same Qt package.
$drop += @('qicns', 'qtga', 'qtiff', 'qwbmp' | ForEach-Object { "$app\plugins\imageformats\$_.dll" })
$drop += "$app\plugins\networkinformation"
$drop | Where-Object { Test-Path -LiteralPath $_ } | ForEach-Object { Remove-Item -LiteralPath $_ -Recurse -Force -Confirm:$false }

# Keep only Windows native Schannel TLS backend for HTTPS (Clerk OAuth & cloud API).
New-Item -ItemType Directory -Force -Path "$app\plugins\tls" | Out-Null
$schannel = "$app\plugins\tls\qschannelbackend.dll"
if (-not (Test-Path -LiteralPath $schannel)) {
    $srcTls = "$qt\plugins\tls\qschannelbackend.dll"
    if (-not (Test-Path -LiteralPath $srcTls)) { throw "TLS backend not found: $srcTls" }
    Copy-Item -LiteralPath $srcTls -Destination $schannel
}
Get-ChildItem "$app\plugins\tls" -ErrorAction SilentlyContinue | Where-Object Name -ne 'qschannelbackend.dll' |
    ForEach-Object { Remove-Item -LiteralPath $_.FullName -Recurse -Force -Confirm:$false }

Copy-Item 'third_party\pdfium\bin\pdfium.dll' $app
Copy-Item 'LICENSE' "$app\LICENSE.txt"
Copy-Item 'packaging\README-user.txt' "$app\README.txt"
New-Item -ItemType Directory "$app\licenses", "$app\licenses\pdfium" | Out-Null
Copy-Item 'third_party\notices\*.txt' "$app\licenses"
Copy-Item 'third_party\pdfium\LICENSE' "$app\licenses\pdfium\LICENSE.txt"
Copy-Item 'third_party\pdfium\licenses\*' "$app\licenses\pdfium"
if (Test-Path 'THIRD_PARTY.md') { Copy-Item 'THIRD_PARTY.md' "$app\licenses" }

# ---- libraries: keep what something needs, add the Visual C++ runtime, and find anything missing
Step 'Checking libraries'
$redist = (Dev @('set', 'VCToolsRedistDir') -Return | Select-String '^VCToolsRedistDir=').Line -replace '^.*?=', ''
$crt = (Get-ChildItem (Join-Path $redist 'x64') -Directory -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1).FullName
if (-not $crt) { throw "Visual C++ runtime files not found in $redist" }
$imports = @{}
function Read-Imports([string[]]$files) {
    for ($i = 0; $i -lt $files.Count; $i += 20) {
        $part = $files[$i..([Math]::Min($i + 19, $files.Count - 1))] | ForEach-Object { $_.Substring($root.Length + 1) }
        $current = $null
        foreach ($l in Dev (@('dumpbin', '/nologo', '/dependents') + $part) -Return) {
            if ($l -match '^Dump of file (.+)$') { $current = (Join-Path $root $Matches[1].Trim()).ToLower(); $imports[$current] = @() }
            elseif ($current -and $l -match '^\s+(\S+\.dll)\s*$') { $imports[$current] += $Matches[1].ToLower() }
        }
    }
}
$binaries = @(Get-ChildItem $app -Recurse -Include *.dll, *.exe | ForEach-Object FullName)
Read-Imports $binaries
$needed = @{}; $missing = @()
$queue = New-Object System.Collections.Queue
$binaries | Where-Object { $_ -eq $exe -or (Split-Path $_) -ne $app } | ForEach-Object { $queue.Enqueue($_.ToLower()) }
while ($queue.Count) {
    $from = $queue.Dequeue()
    foreach ($name in $imports[$from]) {
        $path = (Join-Path $app $name).ToLower()
        if ($needed[$path]) { continue }
        if (-not (Test-Path -LiteralPath $path)) {
            if (Test-Path (Join-Path $crt $name)) { Copy-Item (Join-Path $crt $name) $app; Read-Imports @((Join-Path $app $name)) }
            elseif ($name -match '^(api|ext)-ms-' -or ((Test-Path "$env:SystemRoot\System32\$name") -and $name -notmatch '^(msvcp|vcruntime|concrt|vccorlib|vcomp)\d')) { continue }
            else { $missing += "$name, needed by $(Split-Path $from -Leaf)"; continue }
        }
        $needed[$path] = $true
        $queue.Enqueue($path)
    }
}
if ($missing) { throw "Missing libraries:`n$($missing -join "`n")" }
Get-ChildItem $app -Filter *.dll | Where-Object { -not $needed[$_.FullName.ToLower()] } | ForEach-Object {
    Write-Host "   left out, nothing uses it: $($_.Name)"
    Remove-Item -LiteralPath $_.FullName -Force -Confirm:$false
}

# ---- nothing for debugging, nothing about this computer
Step 'Checking for debug files and paths of this computer'
$problems = @(Get-ChildItem $app -Recurse -File | Where-Object { $_.Extension -in '.pdb', '.ilk', '.lib', '.exp', '.obj' } | ForEach-Object { "debug file: $($_.FullName)" })
foreach ($k in $imports.Keys) {
    if ((Test-Path -LiteralPath $k) -and ($imports[$k] -match '^(ucrtbased|(msvcp|vcruntime|concrt)\d+(_\w+)?d|qt6\w+d)\.dll$' | Where-Object { $_ -notmatch '^qt6\w*(cmd|add)\.dll$' })) { $problems += "debug build: $k" }
}
$latin = [Text.Encoding]::GetEncoding(28591)
$paths = @($root, $env:USERPROFILE, ($qt -replace '/', '\')) | Sort-Object -Unique
$patterns = foreach ($p in $paths) {
    foreach ($v in $p, ($p -replace '\\', '/'), ($p -replace '\\', '\\')) { $v; $latin.GetString([Text.Encoding]::Unicode.GetBytes($v)) }
}
foreach ($f in Get-ChildItem $app -Recurse -File) {
    $text = $latin.GetString([IO.File]::ReadAllBytes($f.FullName))
    foreach ($p in $patterns) {
        if ($text.IndexOf($p, [StringComparison]::OrdinalIgnoreCase) -ge 0) { $problems += "path of this computer ($($p -replace "`0", '')): $($f.FullName)"; break }
    }
}
if ($problems) { throw "Not fit to be passed on:`n$($problems -join "`n")" }

# ---- list
$appBytes = Size $app
$files = Get-ChildItem $app -Recurse -File | Sort-Object Length -Descending
@("{0:N1} MB in {1} files" -f ($appBytes / 1MB), $files.Count) + ($files | ForEach-Object { '{0,12:N0}  {1}' -f $_.Length, $_.FullName.Substring($app.Length + 1) }) |
    Out-File 'dist\app-files.txt' -Encoding utf8

# ---- setup file
Step 'Building the setup file'
$iscc = Join-Path $root '.tools\inno\ISCC.exe'
$setupBase = if ($Version) { "$appName-$Version-Setup" } else { "$appName-Setup" }
$staleSetup = Join-Path $root "dist\$setupBase.exe"
if (Test-Path -LiteralPath $staleSetup) { Remove-Item -LiteralPath $staleSetup -Force -Confirm:$false }
$isccOut = & $iscc /Qp "/DBranding=$root\$Build\generated\branding.iss" "/DAppFiles=$app" "/DSetupBaseName=$setupBase" "/O$root\dist" "$root\installer\whiteboard.iss"
$isccOut | Out-File "$Build\installer.log" -Encoding utf8
if ($LASTEXITCODE -ne 0) { $isccOut | Select-Object -Last 20 | Write-Host; throw 'Inno Setup failed.' }
$setup = Get-Item -LiteralPath $staleSetup

Write-Host ('{0}: {1:N1} MB (limit {2}). Installed: {3:N1} MB (limit {4}). Files: dist\app-files.txt' -f
    $setup.FullName, ($setup.Length / 1MB), $MaxSetupMB, ($appBytes / 1MB), $MaxAppMB)
if ($setup.Length -gt $MaxSetupMB * 1MB -or $appBytes -gt $MaxAppMB * 1MB) {
    $files | Select-Object -First 15 | ForEach-Object { Write-Host ('{0,8:N1} MB  {1}' -f ($_.Length / 1MB), $_.Name) }
    Write-Host 'TOO LARGE. The largest files are listed above.'; exit 2
}
