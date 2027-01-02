# Install, upgrade and uninstall on a machine that is thrown away afterwards, such as a hosted runner. It uses the real places of this
# user, so it refuses to start where Glancelot is installed or has settings. It deletes only the settings file that it wrote itself.
param(
    [Parameter(Mandatory=$true)][string]$Setup,
    [Parameter(Mandatory=$true)][string]$Package  # the sealed folder that the installer was made from
)
$ErrorActionPreference = 'Stop'
$app = Join-Path $env:LOCALAPPDATA 'Programs\Glancelot'
$settings = Join-Path $env:LOCALAPPDATA 'Glancelot'
$entry = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{4747877F-C36A-4145-B176-21156604E2DA}_is1'
$shortcut = Join-Path ([Environment]::GetFolderPath('Programs')) 'Glancelot.lnk'
$registered = 'HKCU:\Software\RegisteredApplications'
function Assert([bool]$Condition, [string]$Message) { if (-not $Condition) { throw "FAIL: $Message" }; "ok: $Message" }
# What the settings folder holds, apart from Qt's graphics cache. Each start leaves that, also the smoke test's, and Qt makes it again.
function Get-Kept([string]$Folder) {
    if (-not (Test-Path -LiteralPath $Folder)) { return }
    $inner = Join-Path $Folder 'Glancelot'
    Get-ChildItem -LiteralPath $Folder -Force | Where-Object { -not $_.PSIsContainer -or $_.Name -ne 'Glancelot' } | ForEach-Object FullName
    if (Test-Path -LiteralPath $inner -PathType Container) {
        Get-ChildItem -LiteralPath $inner -Force | Where-Object { -not $_.PSIsContainer -or $_.Name -ne 'cache' } | ForEach-Object FullName
    }
}
function Start-Quietly([string]$Program, [string[]]$Arguments) {
    $process = Start-Process -FilePath $Program -ArgumentList $Arguments -PassThru
    if (-not $process.WaitForExit(300000)) { $process.Kill(); throw "$Program did not end" }
    Assert ($process.ExitCode -eq 0) "$(Split-Path $Program -Leaf) $Arguments"
}
function Test-Associated { [bool](Get-ItemProperty -LiteralPath $registered -Name Glancelot -ErrorAction SilentlyContinue) }
function Get-FileTypes { Get-ChildItem -LiteralPath 'HKCU:\Software\Classes' -ErrorAction SilentlyContinue | Where-Object PSChildName -like 'Glancelot*' | ForEach-Object Name }
$used = @($app, $entry, $shortcut | Where-Object { Test-Path -LiteralPath $_ }) + @(Get-Kept $settings) + @(Get-FileTypes) + @(if (Test-Associated) { $registered })
if ($used) { throw "Glancelot is in use on this machine: $($used -join ', ')" }
$silent = '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', '/CURRENTUSER'
$files = (Get-Content -Raw -LiteralPath (Join-Path $Package 'provenance.json') | ConvertFrom-Json).files

Start-Quietly $Setup $silent
$wrong = @($files | Where-Object { (Get-FileHash -LiteralPath (Join-Path $app $_.path) -Algorithm SHA256).Hash -ne $_.sha256 })
Assert ($wrong.Count -eq 0) 'every file of the package is installed unchanged'
Assert ((Test-Path -LiteralPath $entry) -and (Test-Path -LiteralPath $shortcut)) 'Windows lists the program'

Assert (Test-Associated) 'photos can be opened with it'

# An older version with a plugin that is no longer shipped, and with settings.
$stale = Join-Path $app 'plugins\imageformats\made-up.dll'
[IO.File]::WriteAllText($stale, 'made up')
$kept = Join-Path $settings 'Glancelot\settings.json'
$null = New-Item -ItemType Directory -Force (Split-Path $kept)
[IO.File]::WriteAllText($kept, '{"schema":1,"filmstrip":false}')
Start-Quietly $Setup $silent
Assert (-not (Test-Path -LiteralPath $stale)) 'an upgrade removes what no longer ships'
Assert ([IO.File]::ReadAllText($kept) -eq '{"schema":1,"filmstrip":false}') 'an upgrade keeps the settings'

Assert (Test-Associated) 'an upgrade keeps the association'
Start-Quietly (Join-Path $app 'bin\glancelot.exe') '--file-associations', 'remove'
Start-Quietly $Setup $silent
Assert (-not (Test-Associated)) 'an upgrade does not bring back an association that the person removed'
Start-Quietly (Join-Path $app 'bin\glancelot.exe') '--file-associations', 'add'
Assert (Test-Associated) 'the person added it again'

Start-Quietly (Join-Path $app 'unins000.exe') '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART'
# The uninstaller deletes itself through a copy, a moment after it ends.
$deadline = (Get-Date).AddSeconds(60)
while ((Test-Path -LiteralPath $app) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 200 }
Assert (-not (Test-Path -LiteralPath $app)) 'the program folder is gone'
Assert (-not (Test-Path -LiteralPath $entry) -and -not (Test-Path -LiteralPath $shortcut)) 'Windows no longer lists the program'
Assert (-not (Test-Associated)) 'no association is left'
Assert (-not (Get-FileTypes)) 'no file type of Glancelot is left'
Assert ((@(Get-Kept $settings) -join '|') -eq $kept) 'the settings stay, and nothing else'
[IO.File]::Delete($kept) # written above, on a machine that had none
