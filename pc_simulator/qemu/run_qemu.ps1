[CmdletBinding()]
param(
    [switch]$Gdb,
    [int]$GdbPort = 3333
)

$ErrorActionPreference = 'Stop'
$QemuRoot = Split-Path -Parent $MyInvocation.MyCommand.Path
$PcRoot = Split-Path -Parent $QemuRoot
$Build = Join-Path $QemuRoot 'build'
$Qemu = Join-Path $QemuRoot 'tools/xpack-qemu-arm-9.2.4-1/bin/qemu-system-arm.exe'
$Elf = Join-Path $Build 'D991_QEMU.elf'
$Tf = Join-Path $Build 'tf_card'
$Programs = Join-Path $Tf 'D991/PROGRAMS'
$SourcePrograms = Join-Path $PcRoot 'tf_card/D991/PROGRAMS'

& (Join-Path $QemuRoot 'install_qemu.ps1')
& (Join-Path $QemuRoot 'build_qemu.ps1')
New-Item -ItemType Directory -Force $Programs | Out-Null
Get-ChildItem -LiteralPath $SourcePrograms -Filter '*.BIN' -File -ErrorAction SilentlyContinue |
    Copy-Item -Destination $Programs -Force
Get-ChildItem -LiteralPath $Programs -Filter '*.BIN' -File -ErrorAction SilentlyContinue |
    ForEach-Object { "tf_card/D991/PROGRAMS/$($_.Name)" } |
    Set-Content -LiteralPath (Join-Path $Tf 'qemu_manifest.txt') -Encoding ascii
New-Item -ItemType Directory -Force (Join-Path $Build 'logs') | Out-Null

$Arguments = @(
    '-M', 'olimex-stm32-h405', '-kernel', $Elf,
    '-display', 'none', '-serial', 'stdio', '-monitor', 'none',
    '-semihosting-config', 'enable=on,target=native',
    '-d', 'guest_errors', '-D', (Join-Path $Build 'logs/qemu_guest.log')
)
if ($Gdb) {
    $Arguments += @('-S', '-gdb', "tcp::$GdbPort")
    Write-Host "QEMU paused. Attach arm-none-eabi-gdb to localhost:$GdbPort, then continue."
}
Push-Location $Build
try { & $Qemu @Arguments } finally { Pop-Location }
