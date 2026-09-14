[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
$Version = '9.2.4-1'
$ArchiveName = "xpack-qemu-arm-$Version-win32-x64.zip"
$ExpectedSha256 = 'f029d6549fabe5b0ddce07921832bb97a20f56d54b63c8f4d3d5e82c3c8eae33'
$Root = Split-Path -Parent $MyInvocation.MyCommand.Path
$Tools = Join-Path $Root 'tools'
$Archive = Join-Path $Tools $ArchiveName
$Destination = Join-Path $Tools "xpack-qemu-arm-$Version"
$Executable = Join-Path $Destination 'bin/qemu-system-arm.exe'
$Url = "https://github.com/xpack-dev-tools/qemu-arm-xpack/releases/download/v$Version/$ArchiveName"

New-Item -ItemType Directory -Force $Tools | Out-Null
if (-not (Test-Path -LiteralPath $Archive)) {
    Write-Host "Downloading xPack QEMU Arm $Version..."
    Invoke-WebRequest -Uri $Url -OutFile $Archive
}
$ActualSha256 = (Get-FileHash -LiteralPath $Archive -Algorithm SHA256).Hash.ToLowerInvariant()
if ($ActualSha256 -ne $ExpectedSha256) {
    throw "QEMU archive SHA-256 mismatch. Expected $ExpectedSha256, got $ActualSha256"
}
if (-not (Test-Path -LiteralPath $Executable)) {
    $Temp = Join-Path $Tools "extract-$Version"
    if (Test-Path -LiteralPath $Temp) { Remove-Item -LiteralPath $Temp -Recurse -Force }
    Expand-Archive -LiteralPath $Archive -DestinationPath $Temp -Force
    $Extracted = Get-ChildItem -LiteralPath $Temp -Directory | Select-Object -First 1
    if ($null -eq $Extracted) { throw 'QEMU archive did not contain a directory' }
    if (Test-Path -LiteralPath $Destination) { Remove-Item -LiteralPath $Destination -Recurse -Force }
    Move-Item -LiteralPath $Extracted.FullName -Destination $Destination
    Remove-Item -LiteralPath $Temp -Recurse -Force
}
if (-not (Test-Path -LiteralPath $Executable)) { throw "QEMU executable missing: $Executable" }
& $Executable --version | Select-Object -First 1
Write-Host "QEMU ready: $Executable"
