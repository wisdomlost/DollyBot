<#
.SYNOPSIS
    STM32 烧录链路自动诊断 / 自动烧录工具。

.DESCRIPTION
    1. 自动定位 STM32_Programmer_CLI.exe（VS Code STM32Cube 扩展 bundle 优先，其次 STM32CubeIDE 内置）
    2. 列出已连接的 ST-Link 探针
    3. 依次尝试多种 SWD 连接模式（正常 / 热插拔 / 复位下连接 + 不同频率）
    4. 输出成败汇总、探针电压与下一步排查建议
    5. 加 -Flash 参数时，在任一模式连接成功后自动烧写 -ElfPath

.PARAMETER ElfPath
    可选的固件路径（.elf / .hex / .bin）。
    不填或填写的文件不存在时，自动在 build/ 等输出目录中搜索最新固件。

.PARAMETER Flash
    在连接成功后自动执行「全片擦除 + 烧写 + 校验 + 复位」。

.PARAMETER Frequency
    低速重试时使用的 SWD 频率（kHz），默认 100。

.PARAMETER Mode
    指定连接模式，跳过其余模式的试探。
    Auto（默认，依次尝试全部）、Normal、Normal-Freq、HotPlug、UR-HWrst、UR-SWrst。

.EXAMPLE
    .\tools\stm32-flash-doctor.ps1

.EXAMPLE
    # 自动检测 build 下最新的 .elf 并烧写
    .\tools\stm32-flash-doctor.ps1 -Flash

.EXAMPLE
    # 直接使用 SWD 正常模式烧写，跳过诊断试探
    .\tools\stm32-flash-doctor.ps1 -Flash -Mode Normal
#>
[CmdletBinding()]
param(
    [string]$ElfPath = '',
    [switch]$Flash,
    [int]$Frequency = 100,
    [int]$TimeoutSeconds = 60,
    [ValidateSet('Auto', 'Normal', 'Normal-Freq', 'HotPlug', 'UR-HWrst', 'UR-SWrst')]
    [string]$Mode = 'Auto'
)

$ErrorActionPreference = 'SilentlyContinue'

function Write-Section {
    param([string]$Text)
    Write-Host ''
    Write-Host ('-' * 64) -ForegroundColor DarkCyan
    Write-Host "  $Text" -ForegroundColor Cyan
    Write-Host ('-' * 64) -ForegroundColor DarkCyan
}

# --------------------------------------------------------------------------
# 1. 定位编程器 CLI
# --------------------------------------------------------------------------
function Find-ProgrammerCli {
    $found = New-Object System.Collections.Generic.List[string]

    if ($env:STM32_PROGRAMMER_CLI -and (Test-Path $env:STM32_PROGRAMMER_CLI)) {
        $found.Add($env:STM32_PROGRAMMER_CLI)
    }

    # VS Code STM32Cube 扩展安装的 bundle，取版本号最大的
    $bundleRoot = Join-Path $env:LOCALAPPDATA 'stm32cube\bundles\programmer'
    if (Test-Path $bundleRoot) {
        Get-ChildItem $bundleRoot -Directory |
            Where-Object { $_.Name -match '^\d+(\.\d+)+$' } |
            Sort-Object { [version]$_.Name } -Descending |
            ForEach-Object {
                $cli = Join-Path $_.FullName 'bin\STM32_Programmer_CLI.exe'
                if (Test-Path $cli) { $found.Add($cli) }
            }
    }

    # STM32CubeIDE 内置
    foreach ($root in @('C:\ST', 'D:\ST', 'D:\stm32CubeIDE', 'E:\stm32CubeIDE', "$env:ProgramFiles\STMicroelectronics")) {
        if (Test-Path $root) {
            Get-ChildItem $root -Recurse -Depth 6 -Filter 'STM32_Programmer_CLI.exe' -File |
                ForEach-Object { $found.Add($_.FullName) }
        }
    }

    # PATH
    $cmd = Get-Command 'STM32_Programmer_CLI.exe'
    if ($cmd) { $found.Add($cmd.Source) }

    $found | Select-Object -Unique -First 1
}

# --------------------------------------------------------------------------
# 2. 自动定位待烧写固件
#    优先顺序：显式参数 > build 输出目录 > 全工作区兜底
#    文件类型优先：.elf > .hex > .bin，同类型取最新修改的那个
# --------------------------------------------------------------------------
function Find-Firmware {
    param(
        [string]$PreferredPath = '',
        [string[]]$SearchRoots = @()
    )

    $priority = @{ '.elf' = 0; '.hex' = 1; '.bin' = 2 }

    # 1) 显式指定且真实存在，直接采用
    if ($PreferredPath) {
        $resolved = Resolve-Path -LiteralPath $PreferredPath -ErrorAction SilentlyContinue
        if ($resolved) {
            $item = Get-Item -LiteralPath $resolved.ProviderPath
            return [pscustomobject]@{
                Path   = $item.FullName
                Name   = $item.Name
                Size   = $item.Length
                Time   = $item.LastWriteTime
                Source = '参数指定'
            }
        }
        Write-Host "  [提示] 指定路径不存在：$PreferredPath，改为自动搜索。" -ForegroundColor Yellow
    }

    # 2) 在候选目录中递归搜索
    $files = New-Object System.Collections.Generic.List[object]
    foreach ($root in $SearchRoots) {
        if (-not (Test-Path -LiteralPath $root)) { continue }
        Get-ChildItem -LiteralPath $root -Recurse -File -ErrorAction SilentlyContinue |
            Where-Object { $priority.ContainsKey($_.Extension.ToLower()) } |
            ForEach-Object { $files.Add($_) }
    }

    if ($files.Count -eq 0) { return $null }

    $best = $files |
        Sort-Object `
            @{ Expression = { $priority[$_.Extension.ToLower()] }; Ascending = $true },
            @{ Expression = { $_.LastWriteTime }; Descending = $true } |
        Select-Object -First 1

    [pscustomobject]@{
        Path   = $best.FullName
        Name   = $best.Name
        Size   = $best.Length
        Time   = $best.LastWriteTime
        Source = '自动搜索'
    }
}

# --------------------------------------------------------------------------
# 3. 调用 CLI 并同时捕获 stdout / stderr（避免 PS 5.1 的 NativeCommandError 干扰）
# --------------------------------------------------------------------------
function Invoke-Programmer {
    param(
        [string]$Cli,
        [string[]]$Arguments
    )

    $outFile = [System.IO.Path]::GetTempFileName()
    $errFile = [System.IO.Path]::GetTempFileName()

    $proc = Start-Process -FilePath $Cli -ArgumentList $Arguments -NoNewWindow -PassThru `
        -RedirectStandardOutput $outFile -RedirectStandardError $errFile

    $finished = $proc.WaitForExit($TimeoutSeconds * 1000)
    if (-not $finished) {
        $proc.Kill()
        $proc.WaitForExit()
    }

    $text = [string]::Join("`n", @(
        [System.IO.File]::ReadAllText($outFile)
        [System.IO.File]::ReadAllText($errFile)
    ))

    Remove-Item $outFile, $errFile -Force

    [pscustomobject]@{
        ExitCode = $proc.ExitCode
        TimedOut = -not $finished
        Text     = $text
    }
}

function Get-Field {
    param([string]$Text, [string]$Pattern)
    $m = [regex]::Match($Text, $Pattern)
    if ($m.Success) { $m.Groups[1].Value.Trim() } else { '' }
}

# ==========================================================================
# 主流程
# ==========================================================================
Write-Host ''
Write-Host 'STM32 烧录链路诊断' -ForegroundColor White -BackgroundColor DarkBlue

Write-Section '第 1 步：定位 STM32_Programmer_CLI'

$cli = Find-ProgrammerCli
if (-not $cli) {
    Write-Host '  [失败] 未找到 STM32_Programmer_CLI.exe' -ForegroundColor Red
    Write-Host '         请安装 STM32CubeIDE，或在 VS Code 中安装 STM32Cube 扩展并下载 programmer bundle。' -ForegroundColor Yellow
    exit 2
}
Write-Host "  [通过] $cli" -ForegroundColor Green

Write-Section '第 2 步：定位待烧写固件'

$workspaceRoot = Split-Path -Parent $PSScriptRoot
$searchRoots = @()
foreach ($sub in @('build', 'out', 'cmake-build-debug', 'cmake-build-release')) {
    $searchRoots += (Join-Path $workspaceRoot $sub)
}

$firmware = Find-Firmware -PreferredPath $ElfPath -SearchRoots $searchRoots

if (-not $firmware) {
    Write-Host '  [提示] 输出目录中未找到固件，正在整个工作区搜索 ...' -ForegroundColor Yellow
    $firmware = Find-Firmware -PreferredPath '' -SearchRoots @($workspaceRoot)
}

if ($firmware) {
    Write-Host "  [通过] $($firmware.Path)" -ForegroundColor Green
    Write-Host ("         大小 {0:N1} KB   构建时间 {1}   来源：{2}" -f ($firmware.Size / 1KB), $firmware.Time.ToString('yyyy-MM-dd HH:mm:ss'), $firmware.Source) -ForegroundColor Gray

    # 与源码时间比对，提示固件是否可能已过期
    $srcRoot = Join-Path $workspaceRoot 'Core'
    if (Test-Path -LiteralPath $srcRoot) {
        $newestSrc = Get-ChildItem -LiteralPath $srcRoot -Recurse -File -Include '*.c', '*.h', '*.s' -ErrorAction SilentlyContinue |
            Sort-Object LastWriteTime -Descending |
            Select-Object -First 1
        if ($newestSrc -and $newestSrc.LastWriteTime -gt $firmware.Time) {
            Write-Host "  [警告] 源码比固件更新（$($newestSrc.Name) $($newestSrc.LastWriteTime.ToString('yyyy-MM-dd HH:mm:ss'))），建议先重新编译。" -ForegroundColor Yellow
        }
    }
}
else {
    Write-Host '  [失败] 未找到任何 .elf / .hex / .bin 固件' -ForegroundColor Red
    Write-Host '         请先执行「STM32 编译 (Debug)」任务生成固件。' -ForegroundColor Yellow
}

Write-Section '第 3 步：检查 ST-Link 探针'

$list = Invoke-Programmer -Cli $cli -Arguments @('--list')
$probeCount = ([regex]::Matches($list.Text, 'ST-LINK SN\s*:')).Count
$probes = [regex]::Matches($list.Text, 'ST-LINK SN\s*:\s*(\S+)[\s\S]*?ST-LINK FW\s*:\s*(\S+)')

if ($probeCount -eq 0) {
    Write-Host '  [失败] 没有检测到任何 ST-Link 探针' -ForegroundColor Red
    Write-Host '         请检查 USB 线（要数据线，不要纯充电线）、驱动是否正常。' -ForegroundColor Yellow
    exit 3
}

$probeIndex = 0
foreach ($p in $probes) {
    Write-Host "  [通过] ST-Link #$probeIndex  S/N: $($p.Groups[1].Value)   FW: $($p.Groups[2].Value)" -ForegroundColor Green
    $probeIndex++
}
Write-Host "  检测到 $probeCount 个探针。" -ForegroundColor Gray

if ($Mode -eq 'Auto') {
    Write-Section '第 4 步：依次尝试各种 SWD 连接模式'
}
else {
    Write-Section "第 4 步：使用指定模式 $Mode 连接"
}

$attempts = @(
    [pscustomobject]@{ Id = 'Normal';      Name = '正常模式 / 默认频率';                                  Conn = @('-c', 'port=SWD') },
    [pscustomobject]@{ Id = 'Normal-Freq'; Name = "正常模式 / $Frequency kHz";                            Conn = @('-c', 'port=SWD', "freq=$Frequency") },
    [pscustomobject]@{ Id = 'HotPlug';     Name = "热插拔模式 / $Frequency kHz";                          Conn = @('-c', 'port=SWD', 'mode=HotPlug', "freq=$Frequency") },
    [pscustomobject]@{ Id = 'UR-HWrst';    Name = "复位下连接 UR + 硬件复位 / $Frequency kHz";           Conn = @('-c', 'port=SWD', 'mode=UR', 'reset=HWrst', "freq=$Frequency") },
    [pscustomobject]@{ Id = 'UR-SWrst';    Name = "复位下连接 UR + 软件复位 / $Frequency kHz";           Conn = @('-c', 'port=SWD', 'mode=UR', 'reset=SWrst', "freq=$Frequency") }
)

if ($Mode -ne 'Auto') {
    $attempts = @($attempts | Where-Object { $_.Id -like "$Mode*" })
    Write-Host "  已跳过自动试探，仅尝试：$(($attempts | ForEach-Object { $_.Name }) -join ' | ')" -ForegroundColor Gray
}

$results = @()
$voltage = ''
$deviceId = ''
$ok = $false
$successConn = $null

foreach ($a in $attempts) {
    Write-Host ''
    Write-Host "  >> $($a.Name)" -ForegroundColor White

    $r = Invoke-Programmer -Cli $cli -Arguments ($a.Conn + @('-l'))

    if ($r.TimedOut) {
        $status = '超时'
    }
    elseif ($r.Text -match 'No STM32 target found' -or $r.Text -match 'Unable to get core ID') {
        $status = '目标无响应'
    }
    elseif ($r.Text -match 'Device ID|Device name|Flash size|NVM size') {
        $status = '连接成功'
        $ok = $true
        if (-not $successConn) { $successConn = $a.Conn }
    }
    else {
        $status = "退出码 $($r.ExitCode)"
    }

    if (-not $voltage) { $voltage = Get-Field $r.Text 'Voltage\s*:\s*([\d.]+)\s*V' }
    if (-not $deviceId) { $deviceId = Get-Field $r.Text 'Device ID\s*:\s*(\S+)' }

    switch ($status) {
        '连接成功' { Write-Host "     结果：$status" -ForegroundColor Green }
        default { Write-Host "     结果：$status" -ForegroundColor Yellow }
    }

    $results += [pscustomobject]@{
        模式   = $a.Name
        结果   = $status
        电压V  = (Get-Field $r.Text 'Voltage\s*:\s*([\d.]+)\s*V')
    }
}

Write-Section '诊断汇总'

$results | ForEach-Object {
    $mark = if ($_.结果 -eq '连接成功') { '  [成功] ' } else { '  [失败] ' }
    Write-Host "$mark$($_.模式)  ->  $($_.结果)"
}
if ($voltage)  { Write-Host "  探针读到电压      : $voltage V" -ForegroundColor Gray }
if ($deviceId) { Write-Host "  芯片 Device ID    : $deviceId" -ForegroundColor Gray }

if (-not $ok) {
    Write-Host ''
    Write-Host '  结论：ST-Link 正常，但目标芯片完全没有应答（SWD 链路不通）。' -ForegroundColor Red
    Write-Host ''
    Write-Host '  注意：Voltage 读数来自 ST-Link 自身的 3.3V 输出脚，' -ForegroundColor Yellow
    Write-Host '        即使目标板一根线都没接也可能显示 3.2V 左右，不能作为供电证据。' -ForegroundColor Yellow
    Write-Host ''
    Write-Host '  请按以下顺序排查（详见 docs/flash-troubleshooting.md）：' -ForegroundColor White
    Write-Host '    1. SWDIO / SWCLK 是否接反或虚接（SWDIO->PA13，SWCLK->PA14，GND->GND）'
    Write-Host '    2. 目标板自己的电源指示灯是否点亮（先确认板子真的上电）'
    Write-Host '    3. 接上 NRST，再用「复位下连接 UR」重试'
    Write-Host '    4. 目标板若已由 USB 供电，不要再从 ST-Link 反灌 3.3V，只接 GND + SWDIO + SWCLK'
    Write-Host '    5. 换短线、换 USB 口、换 ST-Link 交叉验证'
    Write-Host '    6. 确认 BOOT0 接地、芯片未被外部电路拉住 SWD 引脚'
    Write-Host ''
    exit 1
}

Write-Host ''
Write-Host '  结论：SWD 连接成功，烧录链路可用。' -ForegroundColor Green

if (-not $Flash) {
    Write-Host '  （未指定 -Flash，本次只做连接检测）' -ForegroundColor Gray
    if ($firmware) {
        Write-Host "  已检测到可烧写固件：$($firmware.Path)" -ForegroundColor Gray
    }
    exit 0
}

if (-not $firmware) {
    Write-Host '  [跳过] 没有可烧写的固件，请先编译。' -ForegroundColor Yellow
    exit 4
}

$elf = $firmware.Path
Write-Section "第 5 步：烧写 $($firmware.Name)"
Write-Host "  固件路径: $elf" -ForegroundColor Gray

# 用实测成功的连接参数烧写，避免依赖未接线的 NRST
$flashArgs = @()
$flashArgs += $successConn
$flashArgs += @(
    '-e', 'all',
    '-w', "`"$elf`"",
    '-v',
    '-rst'
)
Write-Host "  连接参数: $($successConn -join ' ')" -ForegroundColor Gray

$r = Invoke-Programmer -Cli $cli -Arguments $flashArgs
Write-Host $r.Text

# 以输出文本为准判定结果（避免不同版本退出码差异）
if ($r.Text -match 'Download verified successfully' -and $r.Text -notmatch 'Error') {
    Write-Host '  [成功] 烧写并校验完成，目标已复位运行。' -ForegroundColor Green
    exit 0
}

Write-Host '  [失败] 烧写未成功，请检查上方输出。' -ForegroundColor Red
exit 1
