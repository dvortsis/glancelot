# Make the installer from a package that windows_package.ps1 has sealed, so that the zip and the installer hold the same files.
param(
    [Parameter(Mandatory=$true)][string]$Package,  # the sealed folder, <output of windows_package.ps1>\Glancelot
    [Parameter(Mandatory=$true)][string]$Output,   # the folder that gets Glancelot-windows-x86_64-setup.exe
    [string]$Compiler = ''                         # ISCC.exe of Inno Setup; empty looks where its own installer puts it
)
$ErrorActionPreference = 'Stop'
$repoRoot = Split-Path (Split-Path $PSScriptRoot -Parent) -Parent
$Package = (Resolve-Path -LiteralPath $Package).Path
$Output = (Resolve-Path -LiteralPath $Output).Path
$setup = Join-Path $Output 'Glancelot-windows-x86_64-setup.exe'
if (Test-Path -LiteralPath $setup) { throw 'The installer must be new.' }
if (-not $Compiler) {
    $folders = foreach ($base in $env:ProgramFiles, ${env:ProgramFiles(x86)}, (Join-Path $env:LOCALAPPDATA 'Programs')) { foreach ($major in 7, 6) { Join-Path $base "Inno Setup $major\ISCC.exe" } }
    $Compiler = $folders | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $Compiler) { throw 'Inno Setup is missing. Which version, and how to check it: docs/RELEASING.md, "Packages and the installer".' }
}
$python = Get-Command python -ErrorAction SilentlyContinue
$python = if ($python) { $python.Source } else { Join-Path (Split-Path (git -C $repoRoot rev-parse --path-format=absolute --git-common-dir) -Parent) '.tools/python/Scripts/python.exe' }
& $python (Join-Path $PSScriptRoot 'artifacts.py') verify-tree $Package
if ($LASTEXITCODE -ne 0) { throw 'The package is not as it was sealed.' }
$version = (Get-Content -Raw -LiteralPath (Join-Path $Package 'provenance.json') | ConvertFrom-Json).build.app_version
if ($version -notmatch '^(\d+\.\d+\.\d+)(-(rc|dev)\.\d+)?$') { throw "Unexpected version: $version" }
& $Compiler /Q "/DPackage=$Package" "/DRepo=$repoRoot" "/DOutput=$Output" "/DVersion=$version" "/DNumber=$($Matches[1]).0" (Join-Path $PSScriptRoot 'installer.iss')
if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $setup)) { throw 'Inno Setup failed.' }
"PASS $setup"
