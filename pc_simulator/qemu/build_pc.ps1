[CmdletBinding()]
param(
    [ValidateSet('Debug','Release')] [string]$Configuration = 'Release',
    [switch]$CliOnly
)

$ErrorActionPreference = 'Stop'
$QemuRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$PcRoot = Split-Path -Parent $QemuRoot
$Build = Join-Path $PcRoot 'build_current'

$BundledQemu = Join-Path $QemuRoot 'tools/xpack-qemu-arm-9.2.4-1/bin/qemu-system-arm.exe'
if (-not (Test-Path -LiteralPath $BundledQemu) -and
    -not (Get-Command qemu-system-arm -ErrorAction SilentlyContinue)) {
    & (Join-Path $QemuRoot 'install_qemu.ps1')
}
cmake -S $PcRoot -B $Build -G Ninja "-DCMAKE_BUILD_TYPE=$Configuration"
if ($LASTEXITCODE -ne 0) { throw 'PC simulator configure failed' }
if ($CliOnly) {
    cmake --build $Build --parallel --target d991_sim_cli
} else {
    cmake --build $Build --parallel
}
if ($LASTEXITCODE -ne 0) { throw 'PC simulator build failed' }
if (-not $CliOnly) { Write-Host "Simulator: $(Join-Path $Build 'd991_pc_simulator.exe')" }
Write-Host "CLI: $(Join-Path $Build 'd991_sim_cli.exe')"
