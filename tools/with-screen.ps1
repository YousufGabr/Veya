# Runs a command while holding the screen, so that only one agent at a time uses windows and keyboard focus.
$ErrorActionPreference = 'Stop'
$mutex = New-Object System.Threading.Mutex($false, 'Local\WhiteboardScreen')
$held = $false
try {
    try { $held = $mutex.WaitOne([TimeSpan]::FromMinutes(10)) } catch [System.Threading.AbandonedMutexException] { $held = $true }
    if (-not $held) { Write-Host 'The screen was busy for 10 minutes.'; exit 3 }
    $exe = $args[0]
    $rest = @($args | Select-Object -Skip 1)
    & $exe @rest
    exit $LASTEXITCODE
} finally { if ($held) { $mutex.ReleaseMutex() } }
