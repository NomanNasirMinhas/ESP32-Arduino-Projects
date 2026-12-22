param(
    [string]$Port = "COM4",
    [int]$OffsetMs = 150,   # Positive = delay LCD slightly to match ffplay startup latency
    [switch]$AudioOnly
)

$ErrorActionPreference = "Stop"
$dir = Split-Path -Parent $MyInvocation.MyCommand.Path
$media = Join-Path $dir "dracula_snippet.mp4"

if (-not (Test-Path $media)) {
    Write-Error "Missing $media"
}

Write-Host "Opening $Port (115200 baud)..." -ForegroundColor Cyan
$serial = New-Object System.IO.Ports.SerialPort $Port, 115200, "None", 8, "One"
$serial.DtrEnable = $false
$serial.RtsEnable = $false
$serial.Open()

try {
    $ffArgs = @("-autoexit", "-loglevel", "quiet", "-window_title", "Tame Impala - Dracula (LCD Synced)")
    if ($AudioOnly) { $ffArgs += "-nodisp" }
    $ffArgs += $media

    Write-Host "Launching synced playback (OffsetMs = $OffsetMs ms)..." -ForegroundColor Green
    $proc = Start-Process -FilePath "ffplay" -ArgumentList $ffArgs -PassThru

    if ($OffsetMs -gt 0) {
        Start-Sleep -Milliseconds $OffsetMs
    }
    $serial.WriteLine("GO")
    Write-Host "Sent GO -> $Port! Lyrics locked to 120 BPM timeline." -ForegroundColor Yellow

    $proc.WaitForExit()
}
finally {
    if ($serial.IsOpen) { $serial.Close() }
}
