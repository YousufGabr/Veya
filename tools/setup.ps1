# Downloads, checks and unpacks everything needed to build. Safe to run again.
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
& python -I (Join-Path $here 'setup.py') @args
exit $LASTEXITCODE
