# Prints one line when the screen is unlocked and nobody has touched the PC for 210 s, or after the limit.
param([double]$Minutes=28)
Add-Type -Namespace W -Name I -MemberDefinition '[StructLayout(LayoutKind.Sequential)] public struct L { public uint s; public uint t; } [DllImport("user32.dll")] public static extern bool GetLastInputInfo(ref L l);'
$end=(Get-Date).AddMinutes($Minutes); $was=$null
while((Get-Date) -lt $end){
  $l=[W.I+L]::new(); $l.s=8; [void][W.I]::GetLastInputInfo([ref]$l); $idle=([uint32][Environment]::TickCount-$l.t)/1000
  $locked=[bool](Get-Process LogonUI -EA 0)
  if($locked -ne $was){ "$(Get-Date -f T) locked=$locked idle=$([int]$idle)s"; $was=$locked }
  if(-not $locked -and $idle -gt 210){ "READY $(Get-Date -f T)"; exit }
  Start-Sleep 10
}
"still not ready $(Get-Date -f T)"
