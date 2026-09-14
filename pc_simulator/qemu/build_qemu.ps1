[CmdletBinding()]
param([ValidateSet('Debug','Release')] [string]$Configuration = 'Release')

$ErrorActionPreference = 'Stop'
$QemuRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$ProjectRoot = Split-Path -Parent (Split-Path -Parent $QemuRoot)
$Source = Join-Path $QemuRoot 'firmware'
$Build = Join-Path $QemuRoot 'build'
$Toolchain = Join-Path $ProjectRoot 'keil_project/arm-none-eabi-toolchain.cmake'

cmake -S $Source -B $Build -G Ninja `
    "-DCMAKE_TOOLCHAIN_FILE=$Toolchain" "-DCMAKE_BUILD_TYPE=$Configuration"
if ($LASTEXITCODE -ne 0) { throw 'QEMU firmware configure failed' }
cmake --build $Build --parallel
if ($LASTEXITCODE -ne 0) { throw 'QEMU firmware build failed' }
Write-Host "ARM ELF: $(Join-Path $Build 'D991_QEMU.elf')"
