param(
    [Parameter(Mandatory=$true)] [string]$InputFile,
    [string]$Remote = '0:/D991/PROGRAMS/VIDEO.BIN',
    [string]$Elf = '',
    [string]$Uid = '',
    [int]$Frequency = 10000000,
    [int]$Offset = 0,
    [int]$Timeout = 15,
    [int]$StallTimeout = 5,
    [switch]$AutoRetry
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path $PSScriptRoot -Parent
if ([string]::IsNullOrWhiteSpace($Elf)) { $Elf = Join-Path $repo 'keil_project/gcc_ninja_windows/D991_F407.elf' }
$python = (Get-Command python -ErrorAction SilentlyContinue).Source
if (-not $python) { throw 'Python not found in PATH' }
if (-not (Test-Path -LiteralPath $InputFile)) { throw "Input file not found: $InputFile" }
if (-not (Test-Path -LiteralPath $Elf)) { throw "ELF not found: $Elf" }
$script = Join-Path $PSScriptRoot 'swd_tf_upload.py'
$probeArgs = if ([string]::IsNullOrWhiteSpace($Uid)) { @() } else { @('--uid', $Uid) }
while ($true) {
    Write-Host "TF upload: $InputFile -> $Remote (offset=$Offset)"
    & $python $script $InputFile $Remote --elf $Elf --frequency $Frequency --offset $Offset --timeout $Timeout --stall-timeout $StallTimeout --no-reset @probeArgs
    $code = $LASTEXITCODE
    if ($code -eq 0) { Write-Host 'TF upload complete'; exit 0 }
    if (-not $AutoRetry) { throw "TF upload failed (exit $code). Retry with -Offset." }
    $OffsetMatch = $null
    if ($Host.UI.RawUI) {
        $answer = Read-Host 'Upload stopped. Replug DAPLink, then enter offset (blank keeps current, Q quits)'
        if ($answer -match '^[qQ]$') { exit $code }
        if ($answer -match '^\d+$') { $Offset = [int]$answer }
    } else { exit $code }
}
