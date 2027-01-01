<#
.SYNOPSIS
  Prepares the songs, pictures and the video loop of the themes EVERLASTING ETERNITY, ECHOES OF MEMORIA and DEMON SHOT from the owner's own
  files, with what Windows brings (no ffmpeg). Writes resources/synca-song-*.mp3, synca-*-bg.jpg and synca-demon-loop.mp4.
    powershell -NoProfile -ExecutionPolicy Bypass -File tools/make-theme-media.ps1 -From <folder> [-Only songs|video|pictures|alya]
#>
param([Parameter(Mandatory = $true)][string]$From, [string]$Only = "", [double]$Start = 70, [double]$Length = 24, [int]$Rate = 900000, [string]$To = "")
$ErrorActionPreference = "Stop"
$out = if ($To) { $To } else { Join-Path (Split-Path $PSScriptRoot -Parent) "resources" }
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
[void][Windows.Media.Transcoding.MediaTranscoder, Windows.Media.Transcoding, ContentType = WindowsRuntime]
[void][Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
$methods = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq "AsTask" -and $_.GetParameters().Count -eq 1 }
$withResult = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
$withProgress = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncActionWithProgress`1' })[0]
function Wait-Result($operation, $type) { $task = $withResult.MakeGenericMethod($type).Invoke($null, @($operation)); [void]$task.Wait(-1); $task.Result }
function Convert-Media([string]$source, [string]$target, $format, [double]$begin = 0, [double]$end = 0) {
    $folder = Wait-Result ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync((Split-Path $target))) ([Windows.Storage.StorageFolder])
    $in = Wait-Result ([Windows.Storage.StorageFile]::GetFileFromPathAsync($source)) ([Windows.Storage.StorageFile])
    $to = Wait-Result ($folder.CreateFileAsync((Split-Path $target -Leaf), [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
    $coder = New-Object Windows.Media.Transcoding.MediaTranscoder
    if ($end -gt $begin) { $coder.TrimStartTime = [TimeSpan]::FromSeconds($begin); $coder.TrimStopTime = [TimeSpan]::FromSeconds($end) }
    $ready = Wait-Result ($coder.PrepareFileTranscodeAsync($in, $to, $format)) ([Windows.Media.Transcoding.PrepareTranscodeResult])
    if (-not $ready.CanTranscode) { throw "Windows cannot convert ${source}: $($ready.FailureReason)" }
    [void]$withProgress.MakeGenericMethod([double]).Invoke($null, @($ready.TranscodeAsync())).Wait(-1)
    "wrote {0} ({1:n0} KB)" -f (Split-Path $target -Leaf), ((Get-Item $target).Length / 1KB)
}
function Get-Mp3Format([int]$rate) {
    $f = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp3([Windows.Media.MediaProperties.AudioEncodingQuality]::High)
    $f.Audio.SampleRate = 44100
    $f.Audio.Bitrate = $rate
    $f
}
if (-not $Only -or $Only -eq "songs") {
    Convert-Media (Join-Path $From "everlasting eternity.MP3") (Join-Path $out "synca-song-eternity.mp3") (Get-Mp3Format 128000)
    # (the file is silent for its first 177.3 s and 381 s long: only the part with sound)
    Convert-Media (Join-Path $From "echoes of memoria.MP3") (Join-Path $out "synca-song-memoria.mp3") (Get-Mp3Format 128000) 177.25 380.9
    Convert-Media (Join-Path $From "demon shot.mov") (Join-Path $out "synca-song-demon.mp3") (Get-Mp3Format 128000)
}
if (-not $Only -or $Only -eq "video") {
    $f = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp4([Windows.Media.MediaProperties.VideoEncodingQuality]::Wvga)
    $f.Audio = $null
    $f.Video.Width = 848; $f.Video.Height = 480
    $f.Video.Bitrate = 1500000
    $f.Video.FrameRate.Numerator = 30; $f.Video.FrameRate.Denominator = 1
    Convert-Media (Join-Path $From "demon shot.mov") (Join-Path $out "synca-demon-loop.mp4") $f $Start ($Start + $Length)
}
if (-not $Only -or $Only -eq "pictures") {
    Add-Type -AssemblyName System.Drawing
    $codec = [Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq "image/jpeg" }
    $q = New-Object Drawing.Imaging.EncoderParameters 1
    $q.Param[0] = New-Object Drawing.Imaging.EncoderParameter ([Drawing.Imaging.Encoder]::Quality), 90L
    foreach ($pair in @(@("everlasting eternity.png", "synca-eternity-bg.jpg"), @("echoes of memoria.png", "synca-memoria-bg.jpg"))) {
        $im = [Drawing.Image]::FromFile((Join-Path $From $pair[0]))
        $b = New-Object Drawing.Bitmap $im.Width, $im.Height, ([Drawing.Imaging.PixelFormat]::Format24bppRgb)
        $g = [Drawing.Graphics]::FromImage($b)
        $g.Clear([Drawing.Color]::White)
        $g.DrawImage($im, 0, 0, $im.Width, $im.Height)
        $g.Dispose(); $im.Dispose()
        $b.Save((Join-Path $out $pair[1]), $codec, $q); $b.Dispose()
        "wrote {0} ({1:n0} KB)" -f $pair[1], ((Get-Item (Join-Path $out $pair[1])).Length / 1KB)
    }
}
# ALYA: her video without its sound and without the other channel's logo at the end, and the song, 0.04 s in, where the video begins
if ($Only -eq "alya") {
    $f = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp4([Windows.Media.MediaProperties.VideoEncodingQuality]::HD720p)
    $f.Audio = $null
    $f.Video.Width = 1280; $f.Video.Height = 720
    $f.Video.Bitrate = $Rate
    $f.Video.FrameRate.Numerator = 25; $f.Video.FrameRate.Denominator = 1
    Convert-Media (Join-Path $From "kawaikute gomen video.mp4") (Join-Path $out "synca-alya.mp4") $f 0 89.6
    Convert-Media (Join-Path $From "Kawaikute Gomen.mp3") (Join-Path $out "synca-song-alya.mp3") (Get-Mp3Format 192000) 0.039 89.639
}
