# Only run on a disposable GitHub-hosted Windows machine.
param([Parameter(Mandatory)][string]$Package)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
    throw 'Use a disposable GitHub-hosted runner'
}
if (Get-Service -Name mftd -ErrorAction SilentlyContinue) { throw 'Existing service found' }
$destination = Join-Path $env:ProgramFiles 'MFTD test'
if (Test-Path -LiteralPath $destination) { throw 'Test destination already exists' }
Copy-Item -LiteralPath $Package -Destination $destination -Recurse
$exe = Join-Path $destination 'bin/mftd.exe'
& $exe -i
if ($LASTEXITCODE) { throw 'Registration failed' }
try {
    Start-Service -Name mftd
    $state = Invoke-RestMethod 'http://127.0.0.1:6789/status.json' -NoProxy -TimeoutSec 5
    if (!$state.monitor -or $state.dhcp -or $state.tunnel -or $state.fdns) { throw 'Unexpected service settings' }
    Stop-Service -Name mftd
    Start-Service -Name mftd
} finally {
    & $exe -u
    if ($LASTEXITCODE) { throw 'Service removal failed' }
}
if (Get-Service -Name mftd -ErrorAction SilentlyContinue) { throw 'Registration still present' }
