# The missing runs: waits for an unlocked, untouched PC, then measures with the app window in front.
param([string]$Build,[string]$QtBin,[string]$GateLock,[int]$Minutes=60,[string[]]$Sessions=@('photo','photo-more','thumbs','sustained'))
$ErrorActionPreference='Stop'; Set-Location $PSScriptRoot
if(-not (Test-Path src\64mp.png)){ python generate.py src }
$stamp=Get-Date -f HHmmss
python plan.py src work "front-photo-$stamp" photo default,off,pcores,ecores 5 600
python plan.py src work "front-thumbs-$stamp" thumbs default,off 5 600 24mp.jpg,24mp.png 24
python plan.py src work "front-sustained-$stamp" thumbs default,off 3 600 24mp.png 60
python plan.py src work "front-photo-more-$stamp" photo default,off 8 600
foreach($s in $Sessions){
  $ready=.\ready.ps1 -Minutes $Minutes; $ready
  if("$ready" -cnotmatch 'READY'){ break }
  & $GateLock -Branch claude/decoder-qos -WaitMinutes 60 -Run {
    $ready=.\ready.ps1 -Minutes 0.3; $ready  # never hold the gate while waiting for the person
    if("$ready" -cmatch 'READY'){ .\run.ps1 -Session "work\front-$s-$stamp" -Build $Build -QtBin $QtBin; python summary.py "work\front-$s-$stamp\log.jsonl" --csv "front-$s.csv" }
  }
}
