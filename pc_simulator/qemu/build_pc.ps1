[CmdletBinding()]
param([ValidateSet('Debug','Release')] [string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
$QemuRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$PcRoot = Split-Path -Parent $QemuRoot
$Build = Join-Path $PcRoot 'build'

& (Join-Path $QemuRoot 'install_qemu.ps1')
& (Join-Path $QemuRoot 'build_qemu.ps1') -Configuration $Configuration
cmake -S $PcRoot -B $Build "-DCMAKE_BUILD_TYPE=$Configuration"
if ($LASTEXITCODE -ne 0) { throw 'PC simulator configure failed' }
cmake --build $Build --parallel
if ($LASTEXITCODE -ne 0) { throw 'PC simulator build failed' }
Write-Host "Simulator: $(Join-Path $Build 'd991_pc_simulator.exe')"
