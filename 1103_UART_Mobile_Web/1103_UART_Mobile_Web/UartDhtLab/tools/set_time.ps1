<#
    一键对时：把电脑当前时间通过串口发给开发板（实验六 串口校时）

    用法：
        set_time.ps1                      # 自动找串口，发给板子
        set_time.ps1 -Port COM3           # 指定串口
        set_time.ps1 -Port COM3 -Verbose  # 打印来回的字节
        set_time.ps1 -DryRun              # 不接板子，只显示将要发送的 7 个字节

    协议：7 字节，年（后两位）月 日 星期 时 分 秒，115200 8N1，无换行。
          每发 1 字节板子回 1 字节累计计数，脚本逐字节核对。
#>
[CmdletBinding()]
param(
    [string]$Port = '',
    [int]$Baud = 115200,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'

function Get-Frame {
    $now = Get-Date
    # .NET 的 DayOfWeek：Sunday=0 … Saturday=6；协议要求 Monday=1 … Sunday=7
    $dow = [int]$now.DayOfWeek
    $week = if ($dow -eq 0) { 7 } else { $dow }
    $yy = [byte](($now.Year - 2000) -band 0xFF)
    $mm = [byte]$now.Month
    $dd = [byte]$now.Day
    $ww = [byte]$week
    $hh = [byte]$now.Hour
    $mi = [byte]$now.Minute
    $ss = [byte]$now.Second
    return [byte[]]($yy, $mm, $dd, $ww, $hh, $mi, $ss)
}

function Show-Frame([byte[]]$f) {
    $weekNames = @('', 'Mon', 'Tue', 'Wed', 'Thu', 'Fri', 'Sat', 'Sun')
    $hex = ($f | ForEach-Object { '{0:X2}' -f $_ }) -join ' '
    Write-Host ("  {0}" -f $hex)
    Write-Host ("  20{0:D2}-{1:D2}-{2:D2} {3} {4:D2}:{5:D2}:{6:D2}" -f `
        $f[0], $f[1], $f[2], $weekNames[$f[3]], $f[4], $f[5], $f[6])
}

$frame = Get-Frame
Write-Host '要发送的时间：'
Show-Frame $frame

if ($DryRun) {
    Write-Host '（-DryRun：没有打开串口）'
    exit 0
}

if (-not $Port) {
    $cands = [System.IO.Ports.SerialPort]::GetPortNames() | Sort-Object
    if (-not $cands) {
        Write-Error '没找到任何串口。请先插好 USB 转串口，或用 -Port COM3 指定。'
    }
    Write-Host ("可用串口：{0}" -f ($cands -join ', '))
    $Port = $cands[-1]
    Write-Host ("自动选择：{0}（如果不是这块板，请用 -Port 指定）" -f $Port)
}

$sp = New-Object System.IO.Ports.SerialPort $Port, $Baud, 'None', 8, 'One'
$sp.ReadTimeout = 1000
$sp.WriteTimeout = 1000
# 不要把 DTR/RTS 拉高：不少 USB 转串口板用 DTR 控制目标复位，拉高会让板子一直处于复位
$sp.DtrEnable = $false
$sp.RtsEnable = $false

try {
    $sp.Open()
    Start-Sleep -Milliseconds 120
    $sp.DiscardInBuffer()
    Start-Sleep -Milliseconds 50

    $ack = New-Object System.Collections.Generic.List[string]
    $expect = $null
    $gap = $false
    for ($i = 0; $i -lt $frame.Length; $i++) {
        $sp.Write($frame, $i, 1)
        if ($sp.BytesToRead -eq 0) { Start-Sleep -Milliseconds 30 }
        if ($sp.BytesToRead -gt 0) {
            $b = $sp.ReadByte()
            $ack.Add(('{0:X2}' -f $b))
            if ($null -ne $expect -and $b -ne (($expect + 1) -band 0xFF)) { $gap = $true }
            $expect = $b
        } else {
            $ack.Add('--')
        }
    }
    Start-Sleep -Milliseconds 120

    Write-Host '板子的应答：'
    Write-Host ('  {0}' -f ($ack -join ' '))
    if ($null -ne $expect) {
        Write-Host ("  最后一个应答 0x{0:X2}" -f $expect)
    }
    if ($ack -contains '--') {
        Write-Host '有字节没有等到应答：检查是否选错串口，或板子没在运行。' -ForegroundColor Yellow
    } elseif ($gap) {
        Write-Host '应答计数不连续：可能丢了字节，重发一次。' -ForegroundColor Yellow
    } else {
        Write-Host '发送完成。LCD 应显示刚才的时间，并在下一秒开始走。' -ForegroundColor Green
    }
} catch {
    Write-Host ''
    Write-Host ('串口 {0} 打开或收发失败：{1}' -f $Port, $_.Exception.Message) -ForegroundColor Red
    Write-Host '常见原因：串口被别的软件（串口助手、Keil 的 UART 窗口）占用，或 Port 写错。' -ForegroundColor Yellow
    Write-Host '可以先关掉其他串口工具，或换一个 -Port COMx 再试。' -ForegroundColor Yellow
    exit 1
} finally {
    if ($sp.IsOpen) { $sp.Close() }
    $sp.Dispose()
}
