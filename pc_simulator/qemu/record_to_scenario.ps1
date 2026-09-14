[CmdletBinding()]
param(
    [Parameter(Mandatory)] [string]$ProtocolLog,
    [Parameter(Mandatory)] [string]$OutputScenario
)

$ErrorActionPreference = 'Stop'
$lines = Get-Content -LiteralPath $ProtocolLog
$output = [Collections.Generic.List[string]]::new()
$output.Add('# Replayed from ' + (Resolve-Path -LiteralPath $ProtocolLog).Path)
$previous = $null
foreach ($line in $lines) {
    if ($line -notmatch '^(\d+) TX D991\|1\|CMD\|(.+)$') { continue }
    $timestamp = [uint64]$Matches[1]
    $command = $Matches[2]
    if ($null -ne $previous) {
        $delay = [Math]::Min(30000, $timestamp - $previous)
        if ($delay -gt 0) { $output.Add("SLEEP $delay") }
    }
    if ($command -match '^KEY\|(\d+)\|(\d+)$') {
        $output.Add("KEY $($Matches[1]) $($Matches[2])")
    } elseif ($command -eq 'RESET') {
        $output.Add('RESET')
    } else {
        $output.Add("COMMAND $command")
    }
    $previous = $timestamp
}
if ($output.Count -eq 1) { throw 'No transmitted commands found in protocol log' }
$output.Add('EXPECT_CONNECTED')
$output | Set-Content -LiteralPath $OutputScenario -Encoding utf8
Write-Host "Scenario written: $OutputScenario"
