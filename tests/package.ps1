param([Parameter(Mandatory)][string]$Directory)
$ErrorActionPreference = 'Stop'
$package = @(Get-ChildItem -LiteralPath $Directory -Filter '*.zip' -File)
if ($package.Count -ne 1) { throw 'Expected one ZIP' }
$file = $package[0].FullName
$expected = ((Get-Content -LiteralPath "$file.sha256" -Raw).Trim() -split '\s+')[0]
if ((Get-FileHash -LiteralPath $file).Hash -ne $expected) { throw 'Checksum mismatch' }
$target = Join-Path $Directory 'unpacked'
Expand-Archive -LiteralPath $file -DestinationPath $target -Force
$root = Join-Path $target $package[0].BaseName
foreach ($path in 'README.md','LICENSE','UNLICENSE','etc/mftd.ini','docs/CONFIGURATION.md','bin/mftd.exe','examples/loopback.ps1') {
    if (!(Test-Path -LiteralPath (Join-Path $root $path) -PathType Leaf)) { throw "Missing $path" }
}
$exe = Join-Path $root 'bin/mftd.exe'
& $exe --check
if ($LASTEXITCODE) { throw 'Config lookup failed' }
& (Join-Path $root 'examples/loopback.ps1')
Write-Output "Verified $file SHA-256 $expected"
