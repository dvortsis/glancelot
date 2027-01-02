# Runs one planned session of the probe build with its own settings folder, and stops it by id if it overruns.
param([string]$Session,[string]$Build,[string]$QtBin,[int]$LimitSeconds=290,[string]$Platform)
$ErrorActionPreference='Stop'
$folder=(Resolve-Path $Session).Path
$plan=Get-Content "$folder\plan.json" -Raw | ConvertFrom-Json
$env:PATH="$QtBin;$env:PATH"; $env:GLANCELOT_CONFIG_DIR="$folder\config"; $env:QOS_PLAN="$folder\plan.json"; $env:QOS_LOG="$folder\log.jsonl"
$env:QT_QPA_PLATFORM=$Platform  # empty: the normal window
New-Item -ItemType Directory -Force $env:GLANCELOT_CONFIG_DIR | Out-Null
$app=Start-Process "$Build\glancelot.exe" -ArgumentList '--no-resume','--window-size','1280x800',$plan.first -PassThru
if(-not $app.WaitForExit($LimitSeconds*1000)){ "time limit: stopping $($app.Id)"; $app.Kill($true) }
"exit $($app.ExitCode)"
