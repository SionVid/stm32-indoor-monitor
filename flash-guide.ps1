param(
    [ValidatePattern('^COM[1-9][0-9]*$')][string]$Port,
    [switch]$ManualBoot,
    [switch]$Dap,
    [switch]$ProbeOnly,
    [switch]$ValidateOnly
)

$ErrorActionPreference = 'Stop'
$target = @{ Name = 'IndoorMonitor'; File = 'firmware\build\local-monitor.bin' }
$path = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot $target.File)).Path
$firmware = [System.IO.File]::ReadAllBytes($path)
$flashBase = 0x08000000
$pageSize = 2048
# Keep the last 4 KiB outside the application region.
if ($firmware.Length -lt 64 -or $firmware.Length -gt (508 * 1024) -or ($firmware.Length % 4)) {
    throw 'Invalid image size, alignment or application region.'
}
$entry = [BitConverter]::ToUInt32($firmware, 4)
if ([BitConverter]::ToUInt32($firmware, 0) -ne 0x20010000 -or
    $entry -lt ($flashBase + 1) -or $entry -ge ($flashBase + $firmware.Length) -or !($entry -band 1)) {
    throw 'Image has an invalid stack pointer or reset vector for this STM32 target.'
}
$pages = [int][Math]::Ceiling($firmware.Length / [double]$pageSize)
Write-Host "项目 $($target.Name)"
Write-Host "固件 $path（$($firmware.Length) 字节，共 $pages 页）"
if ($ValidateOnly) { return }

if ($Dap) {
    if ($ManualBoot -or $Port) { throw '-Dap 与 -ManualBoot 或 -Port 不能同时使用。' }
    $toolsRoot = Join-Path $env:LOCALAPPDATA 'STM32GuideTools'
    $pyOcd = Join-Path $toolsRoot 'pyocd-0.47'
    if (!(Test-Path -LiteralPath $pyOcd)) {
        throw '找不到本机安装的 pyOCD。'
    }
    $previousPythonPath = $env:PYTHONPATH
    try {
        $env:PYTHONPATH = $pyOcd
        $backupDir = Join-Path (Join-Path $PSScriptRoot '烧录备份') $target.Name
        $dapArgs = @('--image', $path, '--backup-dir', $backupDir)
        if ($ProbeOnly) { $dapArgs += '--probe-only' }
        & python (Join-Path $PSScriptRoot 'flash-guide-dap.py') @dapArgs
        if ($LASTEXITCODE -ne 0) { throw "SWD 操作未完成（退出码 $LASTEXITCODE）。" }
    } finally {
        $env:PYTHONPATH = $previousPythonPath
    }
    return
}

if (!$Port) {
    $present = [System.IO.Ports.SerialPort]::GetPortNames()
    $ports = @(Get-CimInstance Win32_PnPEntity | ForEach-Object {
        if ($_.PNPDeviceID -match '^USB\\VID_1A86&PID_(7523|7522|5523)(?:&|\\)' -and
            $_.Name -match '\((COM[1-9][0-9]*)\)$' -and $Matches[1] -in $present) {
            $Matches[1]
        }
    } | Sort-Object -Unique)
    if ($ports.Count -eq 0) {
        throw '未找到 CH340 串口。请将数据线接到指南者的 USB TO UART 口并打开电源，或使用 -Port COM编号。'
    }
    if ($ports.Count -ne 1) {
        throw "检测到多个 CH340（$($ports -join ', ')）。请只保留目标板，或用 -Port 指定。"
    }
    $Port = $ports[0]
}
Write-Host "串口 $Port"

$serial = [System.IO.Ports.SerialPort]::new($Port, 57600, 'Even', 8, 'One')
$serial.ReadTimeout = 5000
$serial.WriteTimeout = 2500

function Send-Bytes([byte[]]$Bytes) { $serial.Write($Bytes, 0, $Bytes.Length) }
function Receive-Bytes([int]$Count) {
    $buffer = [byte[]]::new($Count)
    for ($i = 0; $i -lt $Count; $i++) { $buffer[$i] = $serial.ReadByte() }
    return ,$buffer
}
function Assert-Ack([string]$Operation) {
    $reply = $serial.ReadByte()
    if ($reply -ne 0x79) { throw ('{0} returned 0x{1:X2}' -f $Operation, $reply) }
}
function Send-Command([byte]$Command) {
    Send-Bytes @($Command, ($Command -bxor 255))
    Assert-Ack ('command 0x{0:X2}' -f $Command)
}
function Send-Packet([byte[]]$Bytes) {
    [byte]$checksum = 0
    foreach ($value in $Bytes) { $checksum = $checksum -bxor $value }
    Send-Bytes ($Bytes + $checksum)
    Assert-Ack 'packet'
}
function Send-Address([uint32]$Address) {
    $bytes = [BitConverter]::GetBytes($Address)
    [Array]::Reverse($bytes)
    Send-Packet $bytes
}
function Read-Memory([uint32]$Address, [int]$Count) {
    Send-Command 0x11
    Send-Address $Address
    $length = $Count - 1
    Send-Bytes @($length, ($length -bxor 255))
    Assert-Ack 'read length'
    Receive-Bytes $Count
}

function Enter-GuideBootloader {
    # SerialPort true is asserted (CH340 output at TTL low).
    $serial.RtsEnable = $false
    $serial.DtrEnable = $true
    Start-Sleep -Milliseconds 70
    $serial.RtsEnable = $true
    Start-Sleep -Milliseconds 100
    $serial.DtrEnable = $false
    Start-Sleep -Milliseconds 180
    $serial.DtrEnable = $true
    Start-Sleep -Milliseconds 320
}

function Connect-Bootloader {
    $serial.ReadTimeout = 1000
    $speeds = if ($ManualBoot) { @(57600) } else { @(57600, 115200) }
    $lastFailure = ''
    foreach ($speed in $speeds) {
        $serial.BaudRate = $speed
        Write-Host "下载器握手（$speed bit/s）..."
        if (!$ManualBoot) { Enter-GuideBootloader }
        try {
            $serial.DiscardInBuffer()
            Send-Bytes @(0x7f)
            $reply = $serial.ReadByte()
            if ($reply -ne 0x79 -and $reply -ne 0x1f) {
                throw ('Unexpected synchronization response 0x{0:X2}' -f $reply)
            }
            # An already synchronized ROM may NACK the repeated 0x7F.
            # The GET transaction still has to complete successfully.
            Send-Command 0x00
            $count = $serial.ReadByte() + 1
            $commands = Receive-Bytes $count
            Assert-Ack 'get capabilities'
            $serial.ReadTimeout = 5000
            return ,$commands
        } catch {
            $lastFailure = $_.Exception.GetBaseException().Message
            Write-Host "握手未通过：$lastFailure"
        }
    }
    throw "STM32 ROM 下载器未完成握手。$lastFailure"
}

$stage = '打开串口'
try {
    $serial.Open()
    $stage = 'ROM 下载器握手'
    $capabilities = Connect-Bootloader
    $stage = '读取芯片型号和 Flash 容量'
    Send-Command 0x02
    $idLength = $serial.ReadByte() + 1
    $id = Receive-Bytes $idLength
    Assert-Ack 'get device id'
    if ($idLength -ne 2 -or $id[0] -ne 0x04 -or $id[1] -ne 0x14) {
        throw "Unexpected silicon ID ($($id | ForEach-Object { '{0:X2}' -f $_ })); expected 0414."
    }
    $capacity = [BitConverter]::ToUInt16((Read-Memory 0x1ffff7e0 2), 0)
    if ($capacity -ne 512) { throw "Unexpected flash capacity: $capacity KiB; expected 512 KiB." }
    "STM32F103 high-density ROM bootloader verified on $Port (ID 0414, Flash $capacity KiB)."
    if ($ProbeOnly) { Write-Host '只检查了芯片，未擦写。'; return }
    foreach ($required in @(0x11, 0x31)) {
        if ($capabilities -notcontains $required) { throw ('Required command missing: 0x{0:X2}' -f $required) }
    }
    if (($capabilities -notcontains 0x44) -and
        (($capabilities -notcontains 0x43) -or $pages -gt 255)) {
        throw 'The bootloader cannot erase the required pages without a full erase.'
    }

    $stage = '备份原有应用页'
    $backup = [byte[]]::new($pages * $pageSize)
    for ($i = 0; $i -lt $backup.Length; $i += 256) {
        $block = Read-Memory ($flashBase + $i) 256
        [Array]::Copy($block, 0, $backup, $i, 256)
    }
    $backupDir = Join-Path (Join-Path $PSScriptRoot '烧录备份') $target.Name
    New-Item -Path $backupDir -ItemType Directory -Force | Out-Null
    $fileName = 'previous-{0}-{1}.bin' -f $Port, [DateTime]::Now.ToString('yyyyMMdd-HHmmss-fff')
    $backupPath = Join-Path $backupDir $fileName
    [IO.File]::WriteAllBytes($backupPath, $backup)
    "Backed up affected flash pages to $backupPath"

    $stage = '擦除应用页'
    if ($capabilities -contains 0x44) {
        $erase = [System.Collections.Generic.List[byte]]::new()
        $erase.Add([byte](($pages - 1) -shr 8))
        $erase.Add([byte](($pages - 1) -band 255))
        for ($page = 0; $page -lt $pages; $page++) {
            $erase.Add([byte]($page -shr 8))
            $erase.Add([byte]($page -band 255))
        }
        Send-Command 0x44
        Send-Packet ($erase.ToArray())
    } elseif (($capabilities -contains 0x43) -and $pages -lt 256) {
        Send-Command 0x43
        Send-Packet (@($pages - 1) + @(0..($pages - 1)))
    } else {
        throw 'No supported page erase command.'
    }

    $stage = '写入固件'
    for ($i = 0; $i -lt $firmware.Length; $i += 256) {
        $size = [Math]::Min(256, $firmware.Length - $i)
        Send-Command 0x31
        Send-Address ($flashBase + $i)
        Send-Packet (@($size - 1) + $firmware[$i..($i + $size - 1)])
    }
    $stage = '回读校验'
    for ($i = 0; $i -lt $firmware.Length; $i += 256) {
        $size = [Math]::Min(256, $firmware.Length - $i)
        $block = Read-Memory ($flashBase + $i) $size
        for ($j = 0; $j -lt $size; $j++) {
            if ($block[$j] -ne $firmware[$i + $j]) {
                throw ('Flash verification failed at 0x{0:X8}' -f ($flashBase + $i + $j))
            }
        }
    }
    Write-Host "烧录成功，逐字节回读校验通过（$($firmware.Length) 字节）。"
    if ($capabilities -contains 0x21) {
        try {
            Send-Command 0x21
            Send-Address $flashBase
            Write-Host '启动命令已应答。'
        } catch {
            Write-Warning '固件通过校验，但启动命令未应答。请将 BOOT0 设为 0，再按 RESET。'
        }
    } else {
        Write-Host '烧录已验证。请将 BOOT0 设为 0，再按 RESET。'
    }
    if ($ManualBoot) { Write-Host '手动下载结束后请将 BOOT0 恢复为 0。' }
} catch {
    $detail = $_.Exception.GetBaseException().Message
    if ($stage -eq 'ROM 下载器握手') {
        throw "[$Port / $stage] $detail 尚未擦写。请检查板是否上电，USB TO UART 是否连接，串口旁 TX/RX 跳帽是否在位。也可设 BOOT0=1、BOOT1=0，按 RESET 后对同一脚本加 -ManualBoot 重试。"
    }
    throw "[$Port / $stage] $detail"
} finally {
    $serial.Dispose()
}
