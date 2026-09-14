[CmdletBinding()]
param(
    [ValidateSet('status', 'test', 'preflight', 'build', 'flash', 'build-flash', 'reset', 'dump', 'screen', 'measure-lcd', 'layout-preview', 'format-tf')]
    [string]$Action = 'status',
    # Leave empty to let pyocd pick the only attached debug probe. Set it
    # (for example -Uid 000000000000) only when several probes are connected.
    [string]$Uid = '',
    [string]$OutputDirectory = '',
    [int]$Samples = 20,
    [int]$IntervalMs = 20,
    [switch]$Open
)

$ErrorActionPreference = 'Stop'

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path

# pyocd selects the single attached CMSIS-DAP probe when no -u is given, so the
# probe selector is only added when the caller names one explicitly.
function Get-ProbeArgs {
    if ([string]::IsNullOrWhiteSpace($Uid)) { return @() }
    return @('-u', $Uid)
}
$testBuild = Join-Path $root 'driver\tests\build_windows'
$firmwareBuild = Join-Path $root 'keil_project\gcc_ninja_windows'
$firmwareElf = Join-Path $firmwareBuild 'D991_F407.elf'
$toolchain = Join-Path $root 'keil_project\arm-none-eabi-toolchain.cmake'
$defaultDumpDirectory = Join-Path $root 'tmp\swd_dump'
$dumpDirectory = if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
    $defaultDumpDirectory
} elseif ([System.IO.Path]::IsPathRooted($OutputDirectory)) {
    $OutputDirectory
} else {
    Join-Path $root $OutputDirectory
}

function Show-Alert {
    param([string]$Title, [string]$Message)
    try {
        # 16 = error icon, 4096 = system modal; auto-closes after 120s so
        # unattended runs are never blocked by the dialog.
        $shell = New-Object -ComObject WScript.Shell
        $shell.Popup($Message, 120, $Title, 16 + 4096) | Out-Null
    } catch {
        Write-Warning "Could not show alert dialog: $_"
    }
}

function Test-DaplinkPresent {
    # Functional presence check: Windows can keep the composite USB device
    # (and its serial port) enumerated after the probe's CMSIS-DAP debug
    # interface dropped off the bus, so a PnP UID match reports "present"
    # while every pyocd session stalls searching for the probe. Ask pyocd
    # itself -- its enumeration is exactly what the flash path depends on.
    # Guarded with a hard timeout: a wedged USB stack can hang enumeration.
    $stdout = [System.IO.Path]::GetTempFileName()
    $proc = Start-Process -FilePath 'python' `
        -ArgumentList '-m', 'pyocd', 'list' `
        -NoNewWindow -PassThru -RedirectStandardOutput $stdout
    if (-not $proc.WaitForExit(8000)) {
        $null = & taskkill @('/PID', $proc.Id, '/T', '/F')
        Remove-Item -LiteralPath $stdout -Force -ErrorAction SilentlyContinue
        return $false
    }
    $output = Get-Content -LiteralPath $stdout -ErrorAction SilentlyContinue | Out-String
    Remove-Item -LiteralPath $stdout -Force -ErrorAction SilentlyContinue
    if ([string]::IsNullOrWhiteSpace($Uid)) {
        return ($output -match 'STM32F407')
    }
    return ($output -match [regex]::Escape($Uid))
}

function Show-WaitDialog {
    param([string]$Title, [string]$Message)
    # Modeless wait dialog in a child PowerShell; the main script dismisses it
    # (Stop-Process) the moment the probe is detected again.
    $child = @'
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$form = New-Object System.Windows.Forms.Form
$form.Text = '__TITLE__'
$form.TopMost = $true
$form.ShowInTaskbar = $false
$form.ClientSize = New-Object System.Drawing.Size(420, 170)
$form.StartPosition = 'CenterScreen'
$form.FormBorderStyle = 'FixedDialog'
$form.MaximizeBox = $false
$label = New-Object System.Windows.Forms.Label
$label.Text = '__MESSAGE__'
$label.Dock = 'Fill'
$label.TextAlign = 'MiddleCenter'
$form.Controls.Add($label)
$null = $form.ShowDialog()
'@
    $child = $child.Replace('__TITLE__', $Title).Replace('__MESSAGE__', $Message)
    $encoded = [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($child))
    $process = Start-Process -FilePath 'powershell' `
        -ArgumentList @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-EncodedCommand', $encoded) `
        -PassThru -WindowStyle Hidden
    return $process.Id
}

function Wait-DaplinkReplug {
    param([string]$StepName, [string]$Reason, [string]$ProgressText)
    # A stalled SWD session is treated as dead regardless of what the USB
    # enumeration claims: the probe can stay enumerated while its debug
    # interface is gone, so always ask for a physical replug instead of
    # retrying in place. The dialog closes itself once the probe returns.
    $message = "「$StepName」步骤中断，已自动停止。`n`n原因：$Reason`n$ProgressText`n`n请拔出 DAPLink 的 USB 线，等待 2 秒后重新插入。`n检测到重新插入后本窗口会自动关闭并继续烧录；`n重新烧录时会跳过已写入的相同页（断点续传）。"
    $dialogPid = Show-WaitDialog -Title 'D991 烧录 - 等待重新插入烧录器' -Message $message
    $seenAbsent = $false
    try {
        while ($true) {
            Start-Sleep -Milliseconds 1500
            $present = Test-DaplinkPresent
            if (-not $present) {
                $seenAbsent = $true
                continue
            }
            # A failed pyOCD session can leave the USB device enumerated while
            # the CMSIS-DAP endpoint is wedged. Require a real disconnect and
            # reconnect before retrying, rather than looping on stale presence.
            if ($seenAbsent) {
                # Re-enumeration right after replug can be flaky; confirm twice.
                Start-Sleep -Milliseconds 800
                if (Test-DaplinkPresent) { break }
            }
        }
    } finally {
        Stop-Process -Id $dialogPid -Force -ErrorAction SilentlyContinue
    }
    Write-Host 'DAPLink detected again; resuming.' -ForegroundColor Yellow
}

function Invoke-Native {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string[]]$ArgumentList,
        # When > 0, guard the command with a timeout (used for SWD steps):
        # on expiry the whole process tree is killed, an alert dialog pops
        # up and the script throws. pyOCD retries forever when the target
        # is unreachable, so without this the script would hang indefinitely.
        [int]$TimeoutSec = 0
    )

    Write-Host ('> ' + $FilePath + ' ' + ($ArgumentList -join ' ')) -ForegroundColor DarkGray
    if ($TimeoutSec -le 0) {
        & $FilePath @ArgumentList
        if ($LASTEXITCODE -ne 0) {
            throw "Command failed with exit code $LASTEXITCODE : $FilePath"
        }
        return
    }
    # Timeout-guarded execution. Start-Process -PassThru returns a Process whose
    # ExitCode reads back null on this host (the object is detached once the
    # process exits), so the command runs through cmd.exe with redirected
    # streams and the exit code echoed to a file via delayed expansion.
    $stdout = [System.IO.Path]::GetTempFileName()
    $stderr = [System.IO.Path]::GetTempFileName()
    $codeFile = [System.IO.Path]::GetTempFileName()
    Remove-Item -LiteralPath $codeFile -Force -ErrorAction SilentlyContinue
    $quotedArgs = $ArgumentList | ForEach-Object {
        if ($_ -match '\s') { '"' + $_ + '"' } else { $_ }
    }
    $commandLine = "$FilePath $($quotedArgs -join ' ') 1> `"$stdout`" 2> `"$stderr`" & echo !ERRORLEVEL! > `"$codeFile`""
    $process = Start-Process -FilePath 'cmd.exe' -ArgumentList '/v:on', '/d', '/c', $commandLine `
        -NoNewWindow -PassThru
    if (-not $process.WaitForExit($TimeoutSec * 1000)) {
        $null = & taskkill @('/PID', $process.Id, '/T', '/F')
        Get-Content -Path $stdout -ErrorAction SilentlyContinue | Write-Host
        Get-Content -Path $stderr -ErrorAction SilentlyContinue | Write-Host
        Remove-Item -Path $stdout, $stderr, $codeFile -Force -ErrorAction SilentlyContinue
        Show-Alert -Title "D991 ${Action} 超时" -Message (
            "命令超过 ${TimeoutSec} 秒无响应，已强制结束：`n$FilePath $($ArgumentList -join ' ')`n`n" +
            'SWD 无响应通常表示目标板失联或 USB 卡死，请拔插 DAPLink USB 后重试。')
        throw "Command timed out after ${TimeoutSec}s : $FilePath"
    }
    Get-Content -Path $stdout -ErrorAction SilentlyContinue | Write-Host
    Get-Content -Path $stderr -ErrorAction SilentlyContinue | Write-Host
    $exitCode = 0
    if (Test-Path -LiteralPath $codeFile -PathType Leaf) {
        $exitCode = [int](Get-Content -LiteralPath $codeFile -First 1)
    }
    Remove-Item -Path $stdout, $stderr, $codeFile -Force -ErrorAction SilentlyContinue
    if ($exitCode -ne 0) {
        throw "Command failed with exit code $exitCode : $FilePath"
    }
}

function Ensure-File {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) {
        throw "File not found: $Path"
    }
}

function Ensure-Directory {
    param([Parameter(Mandatory = $true)][string]$Path)
    if (-not (Test-Path -LiteralPath $Path -PathType Container)) {
        New-Item -ItemType Directory -Path $Path -Force | Out-Null
    }
}

function Ensure-TestBuild {
    if (-not (Test-Path -LiteralPath (Join-Path $testBuild 'build.ninja') -PathType Leaf)) {
        Invoke-Native 'cmake' @('-S', (Join-Path $root 'driver\tests'),
                               '-B', $testBuild, '-G', 'Ninja')
    }
}

function Ensure-FirmwareBuild {
    if (-not (Test-Path -LiteralPath (Join-Path $firmwareBuild 'build.ninja') -PathType Leaf)) {
        Invoke-Native 'cmake' @('-S', (Join-Path $root 'keil_project'),
                               '-B', $firmwareBuild, '-G', 'Ninja',
                               ('-DCMAKE_TOOLCHAIN_FILE=' + $toolchain),
                               '-DCMAKE_BUILD_TYPE=Release',
                               '-DD991_ENABLE_RTOS=ON')
    } else {
        Invoke-Native 'cmake' @('-S', (Join-Path $root 'keil_project'),
                               '-B', $firmwareBuild,
                               ('-DCMAKE_TOOLCHAIN_FILE=' + $toolchain),
                               '-DCMAKE_BUILD_TYPE=Release',
                               '-DD991_ENABLE_RTOS=ON')
    }
}

function Invoke-Tests {
    Ensure-TestBuild
    Invoke-Native 'cmake' @('--build', $testBuild, '--parallel')
    Invoke-Native 'ctest' @('--test-dir', $testBuild, '--output-on-failure')
}

function Invoke-FirmwareBuild {
    Ensure-FirmwareBuild
    Invoke-Native 'cmake' @('--build', $firmwareBuild, '--target', 'D991_F407', '--parallel')
    Ensure-File $firmwareElf
}

function Invoke-LayoutPreview {
    Ensure-TestBuild
    $preview = Join-Path $root 'driver\tests\build_windows\layout_validation_preview.exe'
    $previewOutput = if ([string]::IsNullOrWhiteSpace($OutputDirectory)) {
        Join-Path $root 'tmp\layout_validation.bmp'
    } elseif ([System.IO.Path]::IsPathRooted($OutputDirectory)) {
        Join-Path $OutputDirectory 'layout_validation.bmp'
    } else {
        Join-Path (Join-Path $root $OutputDirectory) 'layout_validation.bmp'
    }
    Ensure-Directory (Split-Path -Parent $previewOutput)
    Invoke-Native 'cmake' @('--build', $testBuild, '--target', 'layout_validation_preview', '--parallel')
    Ensure-File $preview
    Invoke-Native $preview @($previewOutput)
    Write-Host "Layout preview: $previewOutput" -ForegroundColor Green
    if ($Open) { Start-Process -FilePath $previewOutput }
}

function Invoke-Preflight {
    Invoke-Tests
    Invoke-FirmwareBuild
    Write-Host 'Preflight passed: host tests and current F407 firmware build.' -ForegroundColor Green
}

function Invoke-Watched {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string[]]$ArgumentList,
        # Liveness watchdog instead of a fixed timeout: the process is only
        # killed when its redirected output stops growing for $StallLimitSec.
        # Slow-but-healthy steps keep emitting progress bytes and are never
        # interrupted; a wedged SWD session emits nothing.
        [int]$StallLimitSec = 45,
        # Interpreter startup and imports can outlast the stall limit before
        # the first byte appears, so a silent-from-birth process gets this
        # longer grace instead.
        [int]$StartupGraceSec = 15,
        # Optional hard cap on total runtime as a backstop (0 = unlimited).
        [int]$TimeoutSec = 0
    )
    # Exit code plumbing via cmd.exe delayed expansion; see Invoke-Native.
    $script:LastWatchedOutput = ''
    $stdout = [System.IO.Path]::GetTempFileName()
    $stderr = [System.IO.Path]::GetTempFileName()
    $codeFile = [System.IO.Path]::GetTempFileName()
    Remove-Item -LiteralPath $codeFile -Force -ErrorAction SilentlyContinue
    $quotedArgs = $ArgumentList | ForEach-Object {
        if ($_ -match '\s') { '"' + $_ + '"' } else { $_ }
    }
    $commandLine = "$FilePath $($quotedArgs -join ' ') 1> `"$stdout`" 2> `"$stderr`" & echo !ERRORLEVEL! > `"$codeFile`""
    Write-Host ('> ' + $FilePath + ' ' + ($ArgumentList -join ' ')) -ForegroundColor DarkGray
    $process = Start-Process -FilePath 'cmd.exe' -ArgumentList '/v:on', '/d', '/c', $commandLine `
        -NoNewWindow -PassThru
    $startedAt = Get-Date
    $lastSize = -1L
    $lastChange = Get-Date
    while (-not $process.WaitForExit(1000)) {
        $size = 0L
        foreach ($file in @($stdout, $stderr)) {
            $item = Get-Item -LiteralPath $file -ErrorAction SilentlyContinue
            if ($item) { $size += $item.Length }
        }
        if ($size -ne $lastSize) {
            $lastSize = $size
            $lastChange = Get-Date
            continue
        }
        # Kill on stall: no output growth for the limit once output has
        # started, or for the startup grace while nothing was printed yet.
        $idleSeconds = ((Get-Date) - $lastChange).TotalSeconds
        $limit = if ($size -gt 0) { $StallLimitSec } else { [Math]::Max($StallLimitSec, $StartupGraceSec) }
        $timedOut = ($TimeoutSec -gt 0) -and (((Get-Date) - $startedAt).TotalSeconds -gt $TimeoutSec)
        if (($idleSeconds -gt $limit) -or $timedOut) {
            $null = & taskkill @('/PID', $process.Id, '/T', '/F')
            Start-Sleep -Seconds 1
            $script:LastWatchedOutput = (Get-Content -LiteralPath $stdout -ErrorAction SilentlyContinue |
                                       Select-Object -Last 3) -join '  '
            Remove-Item -LiteralPath $stdout, $stderr, $codeFile -Force -ErrorAction SilentlyContinue
            return $(if ($timedOut) { 'timeout' } else { 'stalled' })
        }
    }
    $script:LastWatchedOutput = (Get-Content -LiteralPath $stdout -ErrorAction SilentlyContinue |
                               Select-Object -Last 3) -join '  '
    Get-Content -LiteralPath $stdout -ErrorAction SilentlyContinue | Write-Host
    Get-Content -LiteralPath $stderr -ErrorAction SilentlyContinue | Write-Host
    $exitCode = 0
    if (Test-Path -LiteralPath $codeFile -PathType Leaf) {
        try { $exitCode = [int](Get-Content -LiteralPath $codeFile -First 1) } catch { $exitCode = 1 }
    }
    Remove-Item -LiteralPath $stdout, $stderr, $codeFile -Force -ErrorAction SilentlyContinue
    if ($exitCode -eq 0) { return 'ok' }
    return "error:$exitCode"
}

function Invoke-PyocdWatched {
    param(
        [Parameter(Mandatory = $true)][string[]]$PyocdArgs,
        [int]$StallLimitSec = 45
    )
    return Invoke-Watched -FilePath 'python' `
        -ArgumentList (@('-m', 'pyocd') + $PyocdArgs) `
        -StallLimitSec $StallLimitSec
}

function Get-PyocdProgressText {
    param([string]$Outcome)
    if ($script:LastWatchedOutput -match '(\d{1,3})\s*%') {
        return "中断前进度：约 $($Matches[1])%"
    }
    if ($Outcome -eq 'stalled') {
        return '中断前阶段：输出长时间无进展（存活看护超时）'
    }
    return ''
}

function Invoke-Flash {
    Ensure-File $firmwareElf
    Write-Host 'DAPLink SWD: 10 MHz; flashing full firmware.' -ForegroundColor Yellow
    # Resume loop: a rerun of `pyocd load --erase sector` skips pages whose
    # content already matches, so each retry after a reconnect only programs
    # what is left. Interruptions (probe unplug, wedged SWD) land in
    # Wait-DaplinkReplug and resume automatically.
    $maxAttempts = 5
    $result = 'error:0'
    for ($attempt = 1; $attempt -le $maxAttempts; ++$attempt) {
        if (-not (Test-DaplinkPresent)) {
            Wait-DaplinkReplug -StepName '写入固件' `
                -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
        }
        $result = Invoke-PyocdWatched -StallLimitSec 20 -PyocdArgs @(
            'load', '-t', 'stm32f407vgtx', '-f', '10m', '-M', 'halt',
            '--erase', 'sector', '--no-reset', $firmwareElf) + (Get-ProbeArgs)
        if ($result -eq 'ok') { break }
        if ($attempt -eq $maxAttempts) { break }
        Wait-DaplinkReplug -StepName '写入固件' `
            -Reason ('pyocd load 异常退出（' + $result + '）') `
            -ProgressText (Get-PyocdProgressText $result)
    }
    if ($result -ne 'ok') {
        Show-Alert -Title 'D991 烧录失败' -Message (
            "「写入固件」在 $maxAttempts 次尝试后仍未完成（$result）。`n" +
            '请检查 DAPLink 连接与目标板供电，排除问题后重新运行烧录。')
        throw "pyocd load failed after $maxAttempts attempts: $result"
    }
    Write-Host 'Flash complete; running NRST reset halt -> go so the MCU is not left halted.' -ForegroundColor Yellow
    # n_srst (NRST pin) instead of the default SYSRESETREQ: after a software
    # core reset the LCD panel can stay unpowered until a real pin reset, so
    # the flash sequence ends with the same reset as the physical button.
    for ($attempt = 1; $attempt -le 3; ++$attempt) {
        if (-not (Test-DaplinkPresent)) {
            Wait-DaplinkReplug -StepName '复位运行' `
                -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
        }
        $result = Invoke-PyocdWatched -StallLimitSec 20 -PyocdArgs @(
            'commander', '-t', 'stm32f407vgtx', '-f', '10m', '-M', 'attach',
            '-c', 'reset halt n_srst', '-c', 'go', '-c', 'exit') + (Get-ProbeArgs)
        if ($result -eq 'ok') { return }
        if ($attempt -eq 3) { break }
        Wait-DaplinkReplug -StepName '复位运行' `
            -Reason ('pyocd commander 异常退出（' + $result + '）') `
            -ProgressText ''
    }
    Show-Alert -Title 'D991 复位失败' -Message (
        "固件已写入，但「复位运行」在 3 次尝试后仍未完成（$result）。`n" +
        '屏幕可能无显示：请按一次物理复位键，或拔插 DAPLink 后重试。')
    throw "pyocd commander reset failed: $result"
}

function Invoke-Dump {
    Ensure-File $firmwareElf
    Ensure-Directory $dumpDirectory
    # The dump tool prints a progress line per SWD step (connect, halt,
    # read, reset), so a wedged session is detected by the liveness
    # watchdog after ~2 s of silence instead of hanging until a manual
    # cancel. Failed attempts retry; the replug popup only appears when the
    # probe really dropped off the bus.
    $maxAttempts = 5
    $result = 'error:0'
    for ($attempt = 1; $attempt -le $maxAttempts; ++$attempt) {
        if (-not (Test-DaplinkPresent)) {
            Wait-DaplinkReplug -StepName '读取屏幕与诊断' `
                -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
        }
        $result = Invoke-Watched -StallLimitSec 2 -FilePath 'python' -ArgumentList @(
            '-u', (Join-Path $root 'tools\dump_d991_swd.py'),
            '--elf', $firmwareElf, '--frequency', '10000000', '--out', $dumpDirectory) + (Get-ProbeArgs)
        if ($result -eq 'ok') { break }
        if ($attempt -eq $maxAttempts) { break }
        Wait-DaplinkReplug -StepName '读取屏幕与诊断' `
            -Reason ('SWD 读取未完成（' + $result + '）') `
            -ProgressText ''
    }
    if ($result -ne 'ok') {
        Show-Alert -Title "D991 ${Action} 失败" -Message (
            "「读取屏幕与诊断」在 $maxAttempts 次尝试后仍未完成（$result）。`n" +
            'SWD 无响应通常表示 USB 卡死或烧录器已断开，请拔插 DAPLink USB 后重试。')
        throw "SWD dump failed after $maxAttempts attempts: $result"
    }
    Write-Host "Diagnostic: $(Join-Path $dumpDirectory 'diagnostic.txt')" -ForegroundColor Green
    Write-Host "Framebuffer: $(Join-Path $dumpDirectory 'framebuffer.bmp')" -ForegroundColor Green
    if ($Open) {
        Start-Process -FilePath (Join-Path $dumpDirectory 'framebuffer.bmp')
    }
}

function Invoke-TfFormat {
    Ensure-File $firmwareElf
    Write-Host 'WARNING: formatting the selected TF FAT32 partition is destructive.' -ForegroundColor Red
    Write-Host 'DAPLink SWD: 10 MHz; the firmware will recreate FAT32 and D991 directories.' -ForegroundColor Yellow
    if (-not (Test-DaplinkPresent)) {
        Wait-DaplinkReplug -StepName 'TF 格式化' `
            -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
    }
    $result = Invoke-Watched -StallLimitSec 2 -TimeoutSec 1800 -FilePath 'python' -ArgumentList @(
        '-u', (Join-Path $root 'tools\swd_tf_format.py'),
        '--elf', $firmwareElf,
        '--frequency', '10000000') + (Get-ProbeArgs)
    if ($result -ne 'ok') {
        Show-Alert -Title 'D991 format-tf 失败' -Message (
            "TF 格式化未完成（$result）。`n" +
            'SWD 无响应通常表示 USB 卡死或烧录器已断开，请拔插 DAPLink USB 后重试。')
        throw "TF format failed: $result"
    }
}

try {
    switch ($Action) {
    'status' {
        Write-Host "Workspace: $root"
        Write-Host "Firmware ELF: $firmwareElf"
        Write-Host "Test build: $testBuild"
        Write-Host 'QEMU: legacy shared-core harness only; not a current F407 validation target.' -ForegroundColor Yellow
        Write-Host 'Debug probe: ' -NoNewline
        if ([string]::IsNullOrWhiteSpace($Uid)) {
            Write-Host 'auto-detect (SWD 10 MHz)' -ForegroundColor Yellow
        } else {
            Write-Host "$Uid (SWD 10 MHz)" -ForegroundColor Yellow
        }
        Write-Host ('Firmware exists: ' + (Test-Path -LiteralPath $firmwareElf -PathType Leaf))
        Write-Host ('Test build exists: ' + (Test-Path -LiteralPath (Join-Path $testBuild 'build.ninja') -PathType Leaf))
    }
    'test' { Invoke-Tests }
    'preflight' { Invoke-Preflight }
    'build' { Invoke-FirmwareBuild }
    'flash' { Invoke-Flash }
    'build-flash' {
        Invoke-Preflight
        Invoke-Flash
    }
    'reset' {
        Write-Host 'Reset and resume through DAPLink at 10 MHz; firmware is not flashed.' -ForegroundColor Yellow
        # n_srst matches the physical reset button; SYSRESETREQ alone can
        # leave the LCD panel unpowered.
        $result = 'error:0'
        for ($attempt = 1; $attempt -le 3; ++$attempt) {
            if (-not (Test-DaplinkPresent)) {
                Wait-DaplinkReplug -StepName '复位运行' `
                    -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
            }
            $result = Invoke-PyocdWatched -StallLimitSec 20 -PyocdArgs @(
                'commander', '-t', 'stm32f407vgtx', '-f', '10m', '-M', 'attach',
                '-c', 'reset halt n_srst', '-c', 'go', '-c', 'exit') + (Get-ProbeArgs)
            if ($result -eq 'ok') { break }
            if ($attempt -eq 3) { break }
            Wait-DaplinkReplug -StepName '复位运行' `
                -Reason ('pyocd commander 异常退出（' + $result + '）') `
                -ProgressText ''
        }
        if ($result -ne 'ok') {
            Show-Alert -Title 'D991 复位失败' -Message (
                "「复位运行」在 3 次尝试后仍未完成（$result）。`n" +
                '请按一次物理复位键，或拔插 DAPLink 后重试。')
            throw "pyocd commander reset failed: $result"
        }
    }
    'dump' { Invoke-Dump }
    'format-tf' { Invoke-TfFormat }
    'screen' {
        Invoke-Dump
        if (-not $Open) {
            Write-Host 'Use -Open to open the framebuffer automatically.' -ForegroundColor DarkGray
        }
    }
    'measure-lcd' {
        Ensure-File $firmwareElf
        if ($Samples -lt 1 -or $IntervalMs -lt 1) {
            throw 'Samples and IntervalMs must be positive.'
        }
        if (-not (Test-DaplinkPresent)) {
            Wait-DaplinkReplug -StepName 'LCD 计时测量' `
                -Reason '未检测到可用的烧录器调试接口' -ProgressText ''
        }
        $result = Invoke-Watched -StallLimitSec 2 -TimeoutSec 900 -FilePath 'python' -ArgumentList @(
            '-u', (Join-Path $root 'tools\measure_lcd_swd.py'),
            '--elf', $firmwareElf,
            '--frequency', '10000000',
            '--samples', $Samples, '--interval-ms', $IntervalMs) + (Get-ProbeArgs)
        if ($result -ne 'ok') {
            Show-Alert -Title 'D991 measure-lcd 失败' -Message (
                "LCD 计时测量未完成（$result）。`n" +
                'SWD 无响应通常表示 USB 卡死或烧录器已断开，请拔插 DAPLink USB 后重试。')
            throw "LCD measurement failed: $result"
        }
    }
    'layout-preview' { Invoke-LayoutPreview }
    }
} catch {
    Show-Alert -Title "D991 ${Action} 操作失败" -Message ("错误原因：" + $_.Exception.Message)
    throw
}
