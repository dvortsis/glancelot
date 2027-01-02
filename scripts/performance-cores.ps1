# Runs a block, and every process it starts, on the performance cores of a hybrid Windows PC. Windows can keep programs
# without a visible window on the slow efficiency cores; UI tests then take about five times as long, and tests with a
# time limit fail. Affinity is used because child processes inherit it; they don't inherit the power-throttling (QoS)
# setting. Where all cores are equal, the block runs unchanged. The affinity is restored afterwards. Inside the block,
# this script's own variables ($Run, $self, $before, $mask, $allowed) hide the caller's variables of the same name. Usage:
#   & <repo>\scripts\performance-cores.ps1 -Run { ctest --test-dir build -R folder_grid --output-on-failure }
param([Parameter(Mandatory)][scriptblock]$Run)
$ErrorActionPreference = 'Stop'
function Get-PerformanceCoreMask {  # 0 when there is nothing to choose, or more than one processor group
    if (-not ($IsWindows -or $env:OS -eq 'Windows_NT') -or [Environment]::ProcessorCount -gt 64) { return [long]0 }
    if (-not ('Glancelot.CpuSets' -as [type])) {
        Add-Type -Namespace Glancelot -Name CpuSets -MemberDefinition '[DllImport("kernel32.dll", SetLastError = true)] public static extern bool GetSystemCpuSetInformation(byte[] information, int length, out int returned, IntPtr process, int flags);'
    }
    $length = 0
    [void][Glancelot.CpuSets]::GetSystemCpuSetInformation($null, 0, [ref]$length, [IntPtr]::Zero, 0)
    $bytes = [byte[]]::new($length)
    if (-not $length -or -not [Glancelot.CpuSets]::GetSystemCpuSetInformation($bytes, $length, [ref]$length, [IntPtr]::Zero, 0)) { throw 'GetSystemCpuSetInformation failed.' }
    # SYSTEM_CPU_SET_INFORMATION: Size at 0, Group at 12, LogicalProcessorIndex at 14, EfficiencyClass at 18 (higher is faster)
    $cpus = for ($at = 0; $at -lt $length; $at += [BitConverter]::ToInt32($bytes, $at)) {
        [pscustomobject]@{ Group = [BitConverter]::ToUInt16($bytes, $at + 12); Index = $bytes[$at + 14]; Class = $bytes[$at + 18] }
    }
    $classes = @($cpus.Class | Sort-Object -Unique)
    if ($classes.Count -lt 2 -or @($cpus.Group | Sort-Object -Unique).Count -gt 1) { return [long]0 }
    [long]$mask = 0
    foreach ($cpu in $cpus) { if ($cpu.Class -eq $classes[-1]) { $mask = $mask -bor ([long]1 -shl $cpu.Index) } }
    $mask
}
$self = [Diagnostics.Process]::GetCurrentProcess(); $before = $null
try {
    $mask = Get-PerformanceCoreMask
    if ($mask) {
        $before = $self.ProcessorAffinity
        $allowed = $mask -band $before.ToInt64()  # respect a limit the caller already set
        if ($allowed) { $self.ProcessorAffinity = [IntPtr]$allowed }
        else { Write-Warning 'No performance core is available: the caller already limited this process to efficiency cores, so timing tests may be slow.' }
        Write-Host ('Performance cores: affinity 0x{0:X} of 0x{1:X}.' -f $self.ProcessorAffinity.ToInt64(), $before.ToInt64())
    } else { Write-Host 'Performance cores: affinity unchanged (equal cores, or a machine this script does not handle).' }
} catch { Write-Warning "Performance cores not selected, so timing tests may be slow: $_" }
try { & $Run } finally { if ($null -ne $before) { $self.ProcessorAffinity = $before } }
