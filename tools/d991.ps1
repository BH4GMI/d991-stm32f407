[CmdletBinding()]
param(
    [ValidateSet('status', 'probe', 'test', 'preflight', 'build', 'flash', 'build-flash', 'watch-flash', 'reset', 'dump', 'screen', 'live-screen', 'measure-lcd', 'layout-preview')]
    [string]$Action = 'status',
    # 留空表示自动探测当前连接的探针；多台时用 -Uid 指定其中一台。
    [string]$Uid = '',
    # SWD 时钟。克隆探针（如 CMSIS-DAP_LU）在 10 MHz 下写入大镜像时会卡死，
    # 可用 -SwdClock 4m 降频；Invoke-Flash 在停滞时会自动降一档重试。
    [string]$SwdClock = '10m',
    [string]$OutputDirectory = '',
    [int]$Samples = 20,
    [int]$IntervalMs = 20,
    [int]$Scale = 4,
    [switch]$Open
)

$ErrorActionPreference = 'Stop'
$UidSpecified = -not [string]::IsNullOrWhiteSpace($Uid)
$DaplinkProbeTimeoutSec = 8

$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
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
    # Keep diagnostics in the invoking console. This script may run unattended;
    # no timeout or device error should create a foreground warning window.
    Write-Host ("${Title}: $Message") -ForegroundColor Yellow
}

function Invoke-Captured {
    param(
        [Parameter(Mandatory = $true)][string]$FilePath,
        [Parameter(Mandatory = $true)][string[]]$ArgumentList,
        [int]$TimeoutMs = 8000
    )
    # 用 System.Diagnostics.Process 而不是 Start-Process -NoNewWindow 加重定向：
    # 后者在 Windows PowerShell 5.1 上会一直阻塞到子进程退出，于是"8 秒超时"
    # 根本轮不到执行——pyOCD 的 HID 层卡死时脚本就无限挂在这里（实测 20 分钟
    # 没有任何输出）。这里自己拿管道，超时后 Kill 并如实返回 TimedOut。
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $FilePath
    $psi.Arguments = (($ArgumentList | ForEach-Object {
        if ($_ -match '[\s"]') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ }
    }) -join ' ')
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $process = New-Object System.Diagnostics.Process
    $process.StartInfo = $psi
    try {
        if (-not $process.Start()) { throw "无法启动 $FilePath" }
        $stdoutTask = $process.StandardOutput.ReadToEndAsync()
        $stderrTask = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit($TimeoutMs)) {
            try { $process.Kill() } catch { }
            $null = $process.WaitForExit(2000)
            return [pscustomobject]@{ TimedOut = $true; ExitCode = $null
                                      StdOut = ''; StdErr = '' }
        }
        $process.WaitForExit()
        return [pscustomobject]@{
            TimedOut = $false
            ExitCode = $process.ExitCode
            StdOut   = $stdoutTask.Result
            StdErr   = $stderrTask.Result
        }
    } finally {
        $process.Dispose()
    }
}

function Get-DaplinkReport {
    # 探针体检交给 tools/check_daplink.py：它自己带 2 秒读超时。不能用
    # `pyocd list` 当存在性检查——pyOCD 的 hidapi 读没有超时，探针一旦不应答
    # （USB 控制阶段仍由硬件回描述符，中断端点已死）枚举就永久阻塞。
    $script = Join-Path $root 'tools\check_daplink.py'
    if (-not (Test-Path -LiteralPath $script -PathType Leaf)) { return $null }
    $result = Invoke-Captured -FilePath 'python' -ArgumentList @($script, '--json') `
        -TimeoutMs ($DaplinkProbeTimeoutSec * 1000)
    if ($result.TimedOut) { return $null }
    if ([string]::IsNullOrWhiteSpace($result.StdOut)) { return $null }
    try { return ($result.StdOut | ConvertFrom-Json) } catch { return $null }
}

function Get-DaplinkProbes {
    # 只返回"能应答 CMSIS-DAP 命令"的探针；卡死的探针不能拿去烧录，即使它在
    # USB 上仍然枚举得到。
    $report = Get-DaplinkReport
    if ($null -eq $report) { return $null }
    return @($report.probes | Where-Object { $_.state -eq 'ok' })
}

function Format-DaplinkProblems {
    param($Report)
    $lines = @()
    foreach ($probe in @($Report.probes | Where-Object { $_.state -ne 'ok' })) {
        $lines += "  $($probe.vid):$($probe.pid) serial=$($probe.serial)：$($probe.detail)"
    }
    return ($lines -join "`n")
}

function Test-DaplinkPresent {
    # 判断"此刻能不能真的烧录"：探针必须能应答，光枚举到不算。
    # 探针路径（reset/dump/measure）只走这个轻量检查，不经过
    # Assert-DaplinkReady，所以序列号也必须在这里定下来：否则后面的 pyocd
    # 调用拿到空 -u，PowerShell 的 [string[]] 绑定会直接抛
    # "Cannot bind argument to parameter 'ArgumentList'"。
    $probes = Get-DaplinkProbes
    if ($null -eq $probes) { return $false }
    if ($UidSpecified) {
        return (@($probes | Where-Object { $_.serial -eq $Uid }).Count -ge 1)
    }
    if ($probes.Count -eq 1) {
        $serial = $probes[0].serial
        if (-not [string]::IsNullOrWhiteSpace($serial) -and
            $script:Uid -ne $serial) {
            $script:Uid = $serial
            $name = $probes[0].product
            if ([string]::IsNullOrWhiteSpace($name)) { $name = 'CMSIS-DAP' }
            Write-Host "DAPLink: $($script:Uid)（$name，自动探测）" -ForegroundColor DarkGray
        }
        return -not [string]::IsNullOrWhiteSpace($script:Uid)
    }
    return ($probes.Count -ge 1)
}

function Assert-DaplinkReady {
    param([string]$StepName)
    # 序列号不再写死：用体检报告里能应答的那一台。没有探针、探针卡死、或插了
    # 多台无法区分时必须立刻失败——等重插对"一开始就没插"毫无意义。
    $report = Get-DaplinkReport
    if ($null -eq $report) {
        throw ("「$StepName」未开始：探针体检在 $DaplinkProbeTimeoutSec 秒内没有返回。`n" +
               "请拔出 DAPLink 的 USB 线，等待 2 秒后重新插入，再运行同一条命令。`n" +
               '本次没有写入任何内容。')
    }
    $usable = @($report.probes | Where-Object { $_.state -eq 'ok' })
    if ($UidSpecified) {
        if (@($usable | Where-Object { $_.serial -eq $Uid }).Count -ge 1) { return }
        $problems = Format-DaplinkProblems -Report $report
        if ($problems) { $problems = "`n$problems" }
        throw ("「$StepName」未开始：找不到可用的 -Uid=$Uid。$problems`n" +
               '本次没有写入任何内容。')
    }
    if ($usable.Count -eq 0) {
        $problems = Format-DaplinkProblems -Report $report
        if ($problems) {
            throw ("「$StepName」未开始：DAPLink 枚举到了但不应答 CMSIS-DAP 命令。`n" +
                   "$problems`n" +
                   'USB 控制阶段由硬件应答，所以设备看起来"还在"，但中断端点已死，pyOCD 无法与它通信。' + "`n" +
                   '软件无法复位探针：请拔出 DAPLink 的 USB 线，等待 2 秒后重新插入，再运行同一条命令。' + "`n" +
                   '本次没有写入任何内容。')
        }
        throw ("「$StepName」未开始：没有检测到 DAPLink。`n" +
               '本次没有写入任何内容。插好探针后重新运行同一条命令即可。')
    }
    if ($usable.Count -gt 1) {
        throw ("「$StepName」未开始：检测到 $($usable.Count) 台可用 DAPLink，无法自动选择：`n  " +
               (($usable | ForEach-Object { $_.serial }) -join "`n  ") +
               "`n请用 -Uid 指定其中一台。`n本次没有写入任何内容。")
    }
    if ($script:Uid -ne $usable[0].serial) {
        $script:Uid = $usable[0].serial
        $name = $usable[0].product
        if ([string]::IsNullOrWhiteSpace($name)) { $name = 'CMSIS-DAP' }
        Write-Host "DAPLink: $($script:Uid)（$name，自动探测）" -ForegroundColor DarkGray
    }
}

function Wait-DaplinkReplug {
    param([string]$StepName, [string]$Reason, [string]$ProgressText,
          # 只有"步骤中途探针掉线"才值得等;等待必须有上限,否则脚本会在
          # 无人值守时永久挂住(旧实现没有超时,探针从未插入时会一直等)。
          [int]$TimeoutSec = 120)
    # A stalled SWD session is treated as dead regardless of what the USB
    # enumeration claims: the probe can stay enumerated while its debug
    # interface is gone, so wait for a physical replug instead of retrying
    # in place. Keep the notification in the invoking console; never create
    # a foreground window while a long-running command is unattended.
    Write-Warning ("「$StepName」步骤中断。`n`n原因：$Reason`n$ProgressText`n`n" +
                   "请拔出 DAPLink 的 USB 线，等待 2 秒后重新插入；`n" +
                   "最多等待 $TimeoutSec 秒，超时会直接结束本次命令（已写入的页会跳过）。")
    $deadline = (Get-Date).AddSeconds($TimeoutSec)
    $seenAbsent = $false
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Milliseconds 1500
        if (-not (Test-DaplinkPresent)) {
            $seenAbsent = $true
            continue
        }
        # A failed pyOCD session can leave the USB device enumerated while
        # the CMSIS-DAP endpoint is wedged. Require a real disconnect and
        # reconnect before retrying, rather than looping on stale presence.
        if ($seenAbsent) {
            # Re-enumeration right after replug can be flaky; confirm twice.
            Start-Sleep -Milliseconds 800
            if (Test-DaplinkPresent) {
                Write-Host 'DAPLink detected again; resuming.' -ForegroundColor Yellow
                Assert-DaplinkReady -StepName $StepName
                return
            }
        }
    }
    throw ("「$StepName」已停止：等待 DAPLink($Uid) 重新插入超过 $TimeoutSec 秒。`n" +
           "原因：$Reason`n排除后重新运行同一条命令；已写入的 Flash 页会被跳过。")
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

function Invoke-EngineUnitTests {
    $cargo = Join-Path $env:USERPROFILE '.cargo\bin\cargo.exe'
    if (-not (Test-Path -LiteralPath $cargo -PathType Leaf)) {
        $cargoCommand = Get-Command 'cargo' -ErrorAction SilentlyContinue
        if ($null -eq $cargoCommand) {
            throw 'Rust engine regression tests require cargo; install rustup or add cargo to PATH.'
        }
        $cargo = $cargoCommand.Source
    }
    # d991-ffi is a no_std static library whose hardware services are supplied
    # by the C firmware/test harness; CTest validates that ABI boundary.
    Invoke-Native $cargo @('test', '--manifest-path',
                           (Join-Path $root 'rust\Cargo.toml'),
                           '--workspace', '--exclude', 'd991-ffi')
}

function Ensure-FirmwareBuild {
    if (-not (Test-Path -LiteralPath (Join-Path $firmwareBuild 'build.ninja') -PathType Leaf)) {
        Invoke-Native 'cmake' @('-S', (Join-Path $root 'keil_project'),
                               '-B', $firmwareBuild, '-G', 'Ninja',
                               ('-DCMAKE_TOOLCHAIN_FILE=' + $toolchain),
                               '-DCMAKE_BUILD_TYPE=Release')
    } else {
        Invoke-Native 'cmake' @('-S', (Join-Path $root 'keil_project'),
                               '-B', $firmwareBuild,
                               ('-DCMAKE_TOOLCHAIN_FILE=' + $toolchain),
                               '-DCMAKE_BUILD_TYPE=Release')
    }
}

function Invoke-Tests {
    Ensure-TestBuild
    Invoke-Native 'cmake' @('--build', $testBuild, '--parallel')
    Invoke-Native 'ctest' @('--test-dir', $testBuild, '--output-on-failure')
    Invoke-EngineUnitTests
}

function Invoke-FirmwareBuild {
    Ensure-FirmwareBuild
    Invoke-Native 'cmake' @('--build', $firmwareBuild, '--target', 'D991_F407', '--parallel')
    Ensure-File $firmwareElf
    $firmwareHex = Join-Path $firmwareBuild 'D991_F407.hex'
    Ensure-File $firmwareHex
    $memoryLayoutCheck = Join-Path $root 'tools\check_memory_layout.py'
    Invoke-Native 'python' @($memoryLayoutCheck, (Join-Path $firmwareBuild 'D991_F407.map'))
    $flashLayoutCheck = Join-Path $root 'tools\check_flash_layout.py'
    Invoke-Native 'python' @($flashLayoutCheck, $firmwareElf)
    Invoke-Native 'python' @($flashLayoutCheck, $firmwareHex)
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
    Invoke-Native 'python' @((Join-Path $root 'tools\check_fx991cw_traceability.py'))
    Invoke-FirmwareBuild
    Write-Host 'Preflight passed: host tests and current F407 firmware build.' -ForegroundColor Green
}

function Write-NewOutput {
    param([Parameter(Mandatory = $true)][string]$Path, [long]$Offset = 0)
    # 输出重定向到临时文件是为了拿退出码，但过程输出必须立刻可见：否则用户和我
    # 看到的只有"没有动静"，无法判断在擦除、在写入、还是探针已经死了。
    if (-not (Test-Path -LiteralPath $Path -PathType Leaf)) { return $Offset }
    $stream = $null
    try {
        $stream = [System.IO.File]::Open($Path, [System.IO.FileMode]::Open,
                                         [System.IO.FileAccess]::Read,
                                         [System.IO.FileShare]::ReadWrite)
        if ($stream.Length -le $Offset) { return $Offset }
        $null = $stream.Seek($Offset, [System.IO.SeekOrigin]::Begin)
        $buffer = New-Object byte[] ([int]($stream.Length - $Offset))
        $read = $stream.Read($buffer, 0, $buffer.Length)
        if ($read -le 0) { return $Offset }
        $text = [System.Text.Encoding]::UTF8.GetString($buffer, 0, $read)
        foreach ($segment in ($text -split '[\r\n]+')) {
            $trimmed = $segment.TrimEnd()
            if ($trimmed.Length -gt 0) { Write-Host $trimmed }
        }
        return ($Offset + $read)
    } catch {
        return $Offset
    } finally {
        if ($null -ne $stream) { $stream.Dispose() }
    }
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
    $outPos = 0L
    $errPos = 0L
    while (-not $process.WaitForExit(1000)) {
        $outPos = Write-NewOutput -Path $stdout -Offset $outPos
        $errPos = Write-NewOutput -Path $stderr -Offset $errPos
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
        $outcome = $null
        if ($idleSeconds -gt $limit) {
            Write-Host ("没有新输出 $([int]$idleSeconds) 秒（上限 $limit 秒），结束该进程。") -ForegroundColor Yellow
            $outcome = 'stalled'
        } elseif ($timedOut) {
            Write-Host "超过总时限 $TimeoutSec 秒，结束该进程。" -ForegroundColor Yellow
            $outcome = 'timeout'
        }
        if ($outcome) {
            $null = & taskkill @('/PID', $process.Id, '/T', '/F')
            Start-Sleep -Seconds 1
            $null = Write-NewOutput -Path $stdout -Offset $outPos
            $null = Write-NewOutput -Path $stderr -Offset $errPos
            $script:LastWatchedOutput = @(foreach ($file in @($stdout, $stderr)) {
                Get-Content -LiteralPath $file -Tail 3 -ErrorAction SilentlyContinue
            }) -join '  '
            Remove-Item -LiteralPath $stdout, $stderr, $codeFile -Force -ErrorAction SilentlyContinue
            return $outcome
        }
    }
    $null = Write-NewOutput -Path $stdout -Offset $outPos
    $null = Write-NewOutput -Path $stderr -Offset $errPos
    $script:LastWatchedOutput = @(foreach ($file in @($stdout, $stderr)) {
        Get-Content -LiteralPath $file -Tail 3 -ErrorAction SilentlyContinue
    }) -join '  '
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
        [int]$StallLimitSec = 45,
        # 硬上限：存活看护只在"没有新输出"时触发，pyocd 若一直吐进度行就永远
        # 不会停。每次 SWD 事务都必须有一个到点即杀的绝对时限，否则"最多 5 次
        # 重试"会变成事实上的无限烧录。
        [int]$TimeoutSec = 300
    )
    return Invoke-Watched -FilePath 'python' `
        -ArgumentList (@('-m', 'pyocd') + $PyocdArgs) `
        -StallLimitSec $StallLimitSec -TimeoutSec $TimeoutSec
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

function Reset-DaplinkDevice {
    param(
        [string]$Serial,
        # 设备重启后重新枚举要几秒，期间 DAP_Info 还会失败；必须轮询，不能只等
        # 一次固定延时，否则刚救回来的探针会被误判成"还在卡死"。
        [int]$WaitSec = 20
    )
    # 探针固件卡死时（USB 上枚举得到、中断端点不应答），Windows 的设备重启等价
    # 于拔插 USB，但需要管理员；没有权限就让调用方去等真正的拔插，不要假装能修。
    $instance = $null
    $deadline = (Get-Date).AddSeconds($WaitSec)
    if ($Serial) {
        $instance = (Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue |
            Where-Object { $_.InstanceId -like "*$Serial*" -and $_.Class -eq 'USB' } |
            Select-Object -First 1).InstanceId
    }
    if (-not $instance) { return $false }
    Write-Host "重启 USB 设备 $instance（等价于拔插探针）" -ForegroundColor Yellow
    $null = & pnputil /restart-device "$instance" 2>&1
    while ((Get-Date) -lt $deadline) {
        Start-Sleep -Seconds 2
        if (Test-DaplinkPresent) {
            Write-Host '探针已重新应答。' -ForegroundColor Yellow
            return $true
        }
    }
    return $false
}

function Assert-F407Target {
    param([string]$StepName, [int]$TimeoutMs = 30000, [switch]$ProbeAlreadyChecked)
    # 探针的 SWD 接的是哪颗芯片，必须写之前就知道：插了多台探针时，-Uid 只选
    # "哪台探针"，不保证"哪块目标板"。把 F407 固件灌进另一块板上的 F103 会
    # 直接毁掉那颗芯片，所以先用只读方式读一次 DBGMCU_IDCODE 核对 DEV_ID。
    # 读目标前先把探针序列号定下来：两台可用探针同时插着时只有 -Uid 能区分。
    if (-not $ProbeAlreadyChecked) { Assert-DaplinkReady -StepName $StepName }
    $result = Invoke-Captured -FilePath 'python' -ArgumentList @(
        '-m', 'pyocd', 'commander', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', '1m',
        '-W', '-M', 'attach', '-c', 'read32 0xe0042000', '-c', 'exit') `
        -TimeoutMs $TimeoutMs
    if ($result.TimedOut) {
        throw ("「$StepName」未开始：读取目标芯片身份超时（$($TimeoutMs / 1000) 秒）。`n" +
               '目标板可能未上电或 SWD 未接好。' + "`n" +
               '本次没有写入任何内容。')
    }
    $match = [regex]::Match([string]$result.StdOut, '(?im)^\s*(?:0x)?e0042000:\s+(?:0x)?([0-9a-f]{8})\b')
    if ($result.ExitCode -ne 0 -or -not $match.Success) {
        $detail = (@($result.StdOut, $result.StdErr) | Where-Object {
            -not [string]::IsNullOrWhiteSpace($_)
        }) -join "`n"
        throw ("「$StepName」未开始：读不到 DBGMCU_IDCODE，无法确认目标是 STM32F407。`n" +
               "pyOCD（退出码 $($result.ExitCode)）：$($detail.Trim())`n" +
               '本次没有写入任何内容。')
    }
    $idcode = [Convert]::ToUInt32($match.Groups[1].Value, 16)
    $devId = $idcode -band 0xFFF
    if ($devId -ne 0x413) {
        throw ("「$StepName」未开始：探针 SWD 上连的不是 D991（期望 STM32F407，DEV_ID 0x413，实际 0x{0:X3}）。`n" -f $devId +
               '请确认烧录用的是接在 991 上的那台探针（-Uid），不要指向别的板子。' + "`n" +
               '本次没有写入任何内容。')
    }
    Write-Host ("目标确认：STM32F407（DBGMCU_IDCODE=0x{0:X8}）" -f $idcode) -ForegroundColor DarkGray
}
function Play-FlashTone {
    param([ValidateSet('waiting', 'start', 'success', 'failure')][string]$Event)
    $notes = switch ($Event) {
        'waiting' { 440 }
        'start'   { 880 }
        'success' { 880; 1320 }
        'failure' { 660; 330 }
    }
    $durationMs = if ($Event -eq 'waiting') { 70 } else { 120 }
    try {
        foreach ($note in $notes) { [Console]::Beep($note, $durationMs) }
    } catch {
        try { [System.Media.SystemSounds]::Exclamation.Play() } catch { }
    }
}

function Invoke-Flash {
    param([scriptblock]$OnTargetReady)
    Ensure-File $firmwareElf
    $targetReadTimeoutMs = if ($OnTargetReady) { 5000 } else { 30000 }
    Assert-F407Target -StepName '写入固件' -TimeoutMs $targetReadTimeoutMs `
        -ProbeAlreadyChecked:([bool]$OnTargetReady)
    Invoke-Native 'python' @((Join-Path $root 'tools\check_flash_layout.py'), $firmwareElf)
    if ($OnTargetReady) { & $OnTargetReady }
    $completed = $false
    try {
        Play-FlashTone -Event start
        Invoke-FlashProgramming
        $completed = $true
    } finally {
        if ($completed) { Play-FlashTone -Event success }
        else { Play-FlashTone -Event failure }
    }
}

function Invoke-FlashProgramming {
    Write-Host "DAPLink SWD: $SwdClock; flashing full firmware." -ForegroundColor Yellow
    # Resume loop: a rerun of `pyocd load --erase sector` skips pages whose
    # content already matches, so each retry after a reconnect only programs
    # what is left.
    $maxAttempts = 5
    $result = 'error:0'
    $slowerClock = @{ '20m' = '15m'; '15m' = '10m'; '10m' = '4m'; '4m' = '2m' }
    for ($attempt = 1; $attempt -le $maxAttempts; ++$attempt) {
        Assert-DaplinkReady -StepName '写入固件'
        # A full-sector erase and 1 MiB image transfer may remain quiet while
        # the target completes a flash operation. Give the transaction enough
        # time before treating a quiet USB interval as a stalled probe.
        $result = Invoke-PyocdWatched -StallLimitSec 120 -TimeoutSec 300 -PyocdArgs @(
            'load', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', $SwdClock, '-M', 'halt',
            '--erase', 'sector', '--no-reset', $firmwareElf)
        if ($result -eq 'ok') { break }
        if ($attempt -eq $maxAttempts) { break }
        $linkFailure = $result -in @('stalled', 'timeout') -or
            $script:LastWatchedOutput -match 'Unexpected ACK|SWD/JTAG communication failure|reduce debugger clock'
        if ($linkFailure -and $slowerClock.ContainsKey($SwdClock)) {
            $nextClock = $slowerClock[$SwdClock]
            Write-Host "SWD $SwdClock 通信异常或超时，降到 $nextClock 重试。" -ForegroundColor Yellow
            $SwdClock = $nextClock
        }
        # 探针卡死时先自己救一次（需要管理员），救不回来才等人拔插 USB。
        if (-not (Test-DaplinkPresent)) {
            $null = Reset-DaplinkDevice -Serial $Uid
        }
        if (Test-DaplinkPresent) {
            Write-Host "探针仍可用，直接重试（第 $($attempt + 1) 次）。" -ForegroundColor Yellow
            continue
        }
        Wait-DaplinkReplug -StepName '写入固件' `
            -Reason ('pyocd load 异常退出（' + $result + '）') `
            -ProgressText (Get-PyocdProgressText $result)
    }
    if ($result -ne 'ok') {
        Show-Alert -Title 'D991 烧录失败' -Message (
            "「写入固件」在 $maxAttempts 次尝试后仍未完成（$result）。`n" +
            '注意：本次已经擦除并可能部分写入，Flash 内容不完整，必须重新烧录成功后再使用。' + "`n" +
            '请检查 DAPLink 连接与目标板供电，排除问题后重新运行烧录。')
        throw "pyocd load failed after $maxAttempts attempts: $result"
    }
    Write-Host 'Flash complete; resetting so the MCU is not left halted and the LCD re-initialises.' -ForegroundColor Yellow
    # Invoke-TargetReset prefers n_srst (physical-button equivalent) but verifies
    # the core actually rebooted (uwTick restarts) and falls back to SYSRESETREQ
    # on probes whose NRST is not wired to the target (e.g. the dap42 port), so
    # the LCD panel is always re-initialised after flashing.
    if (-not (Invoke-TargetReset -BestEffort)) {
        Show-Alert -Title 'D991 复位失败' -Message (
            "固件已写入，但「复位运行」未完成。`n" +
            '屏幕可能无显示：请按一次物理复位键，或拔插 DAPLink 后重试。')
        throw 'pyocd commander reset failed after flash'
    }
}

function Invoke-WatchFlash {
    param([string]$RequestedUid, [string]$Clock)
    $watcher = [System.Threading.Mutex]::new($false, 'Local\D991-WatchFlash')
    $ownsWatcher = $false
    try {
        try {
            $ownsWatcher = $watcher.WaitOne(0)
        } catch [System.Threading.AbandonedMutexException] {
            $ownsWatcher = $true
        }
        if (-not $ownsWatcher) { throw '已有一个 D991 自动烧录脚本在运行。' }

        # Build and check before monitoring so a USB insertion need not wait for a build.
        Invoke-Preflight
        $SwdClock = $Clock
        $UidSpecified = $true
        $attempted = [System.Collections.Generic.HashSet[string]]::new(
            [System.StringComparer]::OrdinalIgnoreCase)
        $reportedAmbiguity = $false
        $reportedProbeError = $false
        $waitingForTarget = ''
        Write-Host "正在等待 CMSIS-DAP。目标确认后立即烧录（SWD $SwdClock）；Ctrl+C 停止监听。"
        while ($true) {
            Play-FlashTone -Event waiting
            $report = Get-DaplinkReport
            if ($null -eq $report) {
                if (-not $reportedProbeError) {
                    Write-Warning '暂时无法读取 CMSIS-DAP 探针状态。'
                    $reportedProbeError = $true
                }
            } else {
                $reportedProbeError = $false
                $connected = @($report.probes | Where-Object {
                    -not [string]::IsNullOrWhiteSpace($_.serial) -and
                    (-not $RequestedUid -or $_.serial -eq $RequestedUid)
                })
                $serials = @($connected | ForEach-Object { $_.serial } | Sort-Object -Unique)
                # A wedged probe is still attached. Only physical absence rearms it.
                $hadAttempted = $attempted.Count -gt 0
                $attempted.IntersectWith([string[]]$serials)
                if ($hadAttempted -and $attempted.Count -eq 0) {
                    Write-Host '已重新进入等待连接。'
                }
                if ($serials -notcontains $waitingForTarget) { $waitingForTarget = '' }
                if ($serials.Count -gt 1 -and -not $reportedAmbiguity) {
                    Write-Warning '检测到多台 CMSIS-DAP。请只保留目标探针，或用 -Uid 启动监听。'
                }
                $reportedAmbiguity = $serials.Count -gt 1
                if ($serials.Count -eq 1 -and ($connected.state -contains 'ok')) {
                    $Uid = $serials[0]
                    if (-not $attempted.Contains($Uid)) {
                        try {
                            Invoke-Flash -OnTargetReady {
                                $null = $attempted.Add($Uid)
                                Write-Host "CMSIS-DAP $Uid 已连接 STM32F407，开始烧录。"
                            }
                        } catch {
                            if ($attempted.Contains($Uid)) {
                                Write-Warning "本次自动烧录结束：$($_.Exception.Message)"
                            } elseif ($waitingForTarget -ne $Uid) {
                                $waitingForTarget = $Uid
                                if ($_.Exception.Message -match 'No ACK') {
                                    Write-Host "CMSIS-DAP $Uid 已识别，等待探针接触目标板。"
                                } else {
                                    Write-Warning "CMSIS-DAP $Uid 暂未通过烧录前检查，将继续检测：$($_.Exception.Message)"
                                }
                            }
                        }
                    }
                }
            }
            Start-Sleep -Milliseconds 500
        }
    } finally {
        if ($ownsWatcher) { $watcher.ReleaseMutex() }
        $watcher.Dispose()
    }
}

function Invoke-Dump {
    Ensure-File $firmwareElf
    Ensure-Directory $dumpDirectory
    # The dump tool prints a progress line per SWD step (connect, halt,
    # read, reset), so a wedged session is detected by the liveness
    # A read-only dump must never wait for a physical replug or open a
    # foreground prompt. Probe absence and a stalled SWD transaction are
    # reported to the caller so it can decide when to retry.
    if (-not (Test-DaplinkPresent)) {
        Write-Warning 'D991 SWD dump skipped: DAPLink is not available.'
        return $false
    }
    if ([string]::IsNullOrWhiteSpace($Uid)) {
        # 两台可用探针同时插着：没有 -Uid 就无法确定读哪一台。报告的措辞与
        # reset/flash 保持一致，而不是让 pyocd 拿到空序列号。
        try {
            Assert-DaplinkReady -StepName 'SWD 读取'
        } catch {
            Write-Warning $_.Exception.Message
            return $false
        }
    }
    $result = Invoke-Watched -StallLimitSec 2 -FilePath 'python' -ArgumentList @(
        '-u', (Join-Path $root 'tools\dump_d991_swd.py'),
        '--elf', $firmwareElf, '--uid', $Uid,
        '--frequency', '10000000', '--out', $dumpDirectory)
    # The Python reader halts the core for coherent reads and pyocd's
    # session.close() leaves it halted on disconnect, so a read would otherwise
    # stop the calculator. Hand the board back running without rebooting: a
    # lossless CLI `go` preserves the UI scene. Only if that resume command
    # fails do we fall back to a controlled reset. This runs even when the dump
    # itself failed, so an aborted read never leaves the core stopped.
    if (-not (Invoke-TargetGo)) {
        Invoke-TargetReset -Attempts 1 -BestEffort | Out-Null
    }
    if ($result -ne 'ok') {
        Write-Warning "D991 SWD dump stopped without retry: $result."
        return $false
    }
    Write-Host "Diagnostic: $(Join-Path $dumpDirectory 'diagnostic.txt')" -ForegroundColor Green
    Write-Host "Framebuffer: $(Join-Path $dumpDirectory 'framebuffer.bmp')" -ForegroundColor Green
    if ($Open) {
        Start-Process -FilePath (Join-Path $dumpDirectory 'framebuffer.bmp')
    }
    return $true
}

function Get-TargetUwTick {
    # HAL uwTick (0x200151D4) restarts near 0 on a real core reset.  Reading it
    # before/after a reset tells us whether the reset actually happened: some
    # probes (e.g. the dap42 port whose NRST is not wired to the target) accept
    # `reset halt n_srst` without asserting NRST, so the core never reboots and
    # the LCD panel is never re-initialised (frozen display after flashing).
    $r = Invoke-Captured -FilePath 'python' -ArgumentList @(
        '-m', 'pyocd', 'commander', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', '1m',
        '-M', 'attach', '-c', 'read32 0x200151d4', '-c', 'go', '-c', 'exit') `
        -TimeoutMs 30000
    if ($r.TimedOut) { return $null }
    $m = [regex]::Match([string]$r.StdOut, '200151d4:\s+([0-9a-fA-F]{8})')
    if ($m.Success) { return [Convert]::ToUInt32($m.Groups[1].Value, 16) }
    return $null
}

function Invoke-TargetReset {
    # n_srst matches the physical reset button; SYSRESETREQ alone can leave the
    # LCD panel unpowered. -BestEffort skips the replug wait and returns false
    # instead of throwing, so cleanup paths never mask the real failure.
    param([int]$Attempts = 3, [switch]$BestEffort)
    # Presence alone is not enough: with two usable probes plugged in the serial
    # must come from -Uid (or the single-probe auto-detect), otherwise pyocd
    # would run with an empty -u and PowerShell rejects the argument list.
    if (-not $BestEffort) {
        Assert-DaplinkReady -StepName '复位运行'
    } elseif ([string]::IsNullOrWhiteSpace($Uid)) {
        if (-not (Test-DaplinkPresent) -or [string]::IsNullOrWhiteSpace($Uid)) {
            return $false
        }
    }
    $result = 'error:0'
    for ($attempt = 1; $attempt -le $Attempts; ++$attempt) {
        if (-not (Test-DaplinkPresent)) {
            if ($BestEffort) { break }
            Assert-DaplinkReady -StepName '复位运行'
        }
        $tickBefore = Get-TargetUwTick
        $result = Invoke-PyocdWatched -StallLimitSec 20 -TimeoutSec 60 -PyocdArgs @(
            'commander', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', $SwdClock, '-M', 'attach',
            '-c', 'reset halt n_srst', '-c', 'go', '-c', 'exit')
        if ($result -eq 'ok') {
            Start-Sleep -Milliseconds 600
            $tickAfter = Get-TargetUwTick
            # A real reset restarts uwTick near 0.  If it kept counting, NRST was
            # never asserted (probe NRST unwired) and the LCD was not re-init'd;
            # fall back to SYSRESETREQ, which reboots and re-inits the panel.
            if ($null -eq $tickBefore -or $null -eq $tickAfter -or $tickAfter -lt $tickBefore) {
                return $true
            }
            Write-Host 'n_srst 未真正复位内核（探针 NRST 未生效），改用 SYSRESETREQ 复位。' -ForegroundColor Yellow
            $result = Invoke-PyocdWatched -StallLimitSec 20 -TimeoutSec 60 -PyocdArgs @(
                'commander', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', $SwdClock, '-M', 'attach',
                '-c', 'reset halt sysresetreq', '-c', 'go', '-c', 'exit')
            if ($result -eq 'ok') { return $true }
        }
        if ($BestEffort -or $attempt -eq $Attempts) { break }
        Wait-DaplinkReplug -StepName '复位运行' `
            -Reason ('pyocd commander 异常退出（' + $result + '）') `
            -ProgressText ''
    }
    if ($BestEffort) {
        Write-Warning ('复位运行未完成（' + $result + '）；目标可能仍停在 debug halt，请按物理复位键或拔插 DAPLink。')
        return $false
    }
    throw "pyocd commander reset failed: $result"
}

function Invoke-TargetGo {
    # Lossless resume after a Python SWD read. dump/screen halt the core for
    # coherent reads, and pyocd's session.close() leaves it halted on disconnect
    # (SysTick only advances while a session is open). A CLI `go` continues
    # execution WITHOUT reset, so the UI scene survives and the board keeps
    # running -- verified on-board: uwTick keeps counting from where it stopped
    # instead of rebooting to ~0. Best-effort: never throws, never waits for a
    # replug; the caller falls back to a controlled reset if this fails.
    if ([string]::IsNullOrWhiteSpace($Uid)) {
        if (-not (Test-DaplinkPresent) -or [string]::IsNullOrWhiteSpace($Uid)) {
            return $false
        }
    }
    if (-not (Test-DaplinkPresent)) { return $false }
    $result = Invoke-PyocdWatched -StallLimitSec 20 -TimeoutSec 60 -PyocdArgs @(
        'commander', '-u', $Uid, '-t', 'stm32f407vgtx', '-f', $SwdClock, '-M', 'attach',
        '-c', 'go', '-c', 'exit')
    return ($result -eq 'ok')
}

function Invoke-LiveScreen {
    # The LCD panel is only a sink. With no panel fitted (or a damaged one) the
    # firmware still maintains a complete framebuffer in RAM, so the PC can
    # mirror it. Each frame halts the core for the transfer because running
    # reads through this probe come back corrupted; see the tool docstring.
    Ensure-File $firmwareElf
    if (-not (Test-DaplinkPresent)) {
        Write-Warning 'D991 live screen skipped: DAPLink is not available.'
        return $false
    }
    try {
        Invoke-Native 'python' @('-u', (Join-Path $root 'tools\live_screen_swd.py'),
                                 '--elf', $firmwareElf, '--uid', $Uid,
                                 '--frequency', '10000000',
                                 '--scale', $Scale, '--interval-ms', $IntervalMs)
    } finally {
        # A SWD halt outlives the debugger that set it. If the viewer is closed
        # or killed between halt and resume, the core stays stopped: the screen
        # freezes, the matrix scanner never runs and the keypad looks dead.
        # Hand the target back running no matter how the viewer ended. Prefer a
        # lossless CLI `go` (no reset, so the live UI scene survives); fall back
        # to a controlled reset only if the resume command itself fails.
        if (-not (Invoke-TargetGo)) {
            Invoke-TargetReset -Attempts 1 -BestEffort | Out-Null
        }
    }
    return $true
}

try {
    switch ($Action) {
    'status' {
        Write-Host "Workspace: $root"
        Write-Host "Firmware ELF: $firmwareElf"
        Write-Host "Test build: $testBuild"
        Write-Host 'QEMU: legacy shared-core harness only; not a current F407 validation target.' -ForegroundColor Yellow
        Write-Host 'DAPLink UID: ' -NoNewline
        if ($UidSpecified) {
            Write-Host "$Uid (SWD 10 MHz)" -ForegroundColor Yellow
        } else {
            Write-Host '自动探测当前连接的探针 (SWD 10 MHz)' -ForegroundColor Yellow
        }
        Write-Host ('Firmware exists: ' + (Test-Path -LiteralPath $firmwareElf -PathType Leaf))
        Write-Host ('Test build exists: ' + (Test-Path -LiteralPath (Join-Path $testBuild 'build.ninja') -PathType Leaf))
    }
    'probe' {
        # Read-only: ask the probe whether it answers CMSIS-DAP. No target
        # connection, no Flash write; exits 0 only when a probe is usable.
        & python (Join-Path $root 'tools\check_daplink.py')
        if ($LASTEXITCODE -ne 0) {
            Write-Host 'probe: no usable DAPLink (see above)' -ForegroundColor Yellow
        }
    }
    'test' { Invoke-Tests }
    'preflight' { Invoke-Preflight }
    'build' { Invoke-FirmwareBuild }
    'flash' { Invoke-Flash }
    'build-flash' {
        Invoke-Preflight
        Invoke-Flash
    }
    'watch-flash' {
        $watchClock = if ($PSBoundParameters.ContainsKey('SwdClock')) { $SwdClock } else { '15m' }
        Invoke-WatchFlash -RequestedUid $Uid -Clock $watchClock
    }
    'reset' {
        Write-Host 'Reset and resume through DAPLink at 10 MHz; firmware is not flashed.' -ForegroundColor Yellow
        if (-not (Invoke-TargetReset)) {
            Show-Alert -Title 'D991 复位失败' -Message (
                "「复位运行」在 3 次尝试后仍未完成。`n" +
                '请按一次物理复位键，或拔插 DAPLink 后重试。')
        }
    }
    'dump' { if (-not (Invoke-Dump)) { exit 1 } }
    'screen' {
        if (-not (Invoke-Dump)) { exit 1 }
        if (-not $Open) {
            Write-Host 'Use -Open to open the framebuffer automatically.' -ForegroundColor DarkGray
        }
    }
    'live-screen' { if (-not (Invoke-LiveScreen)) { exit 1 } }
    'measure-lcd' {
        Ensure-File $firmwareElf
        if ($Samples -lt 1 -or $IntervalMs -lt 1) {
            throw 'Samples and IntervalMs must be positive.'
        }
        Assert-DaplinkReady -StepName 'LCD 计时测量'
        $result = Invoke-Watched -StallLimitSec 2 -TimeoutSec 900 -FilePath 'python' -ArgumentList @(
            '-u', (Join-Path $root 'tools\measure_lcd_swd.py'),
            '--elf', $firmwareElf, '--uid', $Uid,
            '--frequency', '10000000',
            '--samples', $Samples, '--interval-ms', $IntervalMs)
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
    Write-Error "D991 ${Action} 操作失败：$($_.Exception.Message)"
    throw
}
