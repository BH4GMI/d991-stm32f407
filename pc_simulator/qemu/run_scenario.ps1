[CmdletBinding()]
param(
    [string]$Scenario = 'smoke.d991',
    [ValidateSet('Debug','Release')] [string]$Configuration = 'Release',
    [switch]$FullTrace
)

$ErrorActionPreference = 'Stop'
$QemuRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$PcRoot = Split-Path -Parent $QemuRoot
$ScenarioPath = if ([IO.Path]::IsPathRooted($Scenario)) { $Scenario } else {
    Join-Path (Join-Path $QemuRoot 'scenarios') $Scenario
}
& (Join-Path $QemuRoot 'build_pc.ps1') -Configuration $Configuration
$Runner = Join-Path $PcRoot 'build/d991_qemu_scenario.exe'
$env:D991_QEMU_DETERMINISTIC = '1'
if ($FullTrace) { $env:D991_QEMU_TRACE = 'full' }
try {
    & $Runner $ScenarioPath
    if ($LASTEXITCODE -ne 0) { throw "Scenario failed with exit code $LASTEXITCODE" }
} finally {
    Remove-Item Env:D991_QEMU_DETERMINISTIC -ErrorAction SilentlyContinue
    Remove-Item Env:D991_QEMU_TRACE -ErrorAction SilentlyContinue
}
