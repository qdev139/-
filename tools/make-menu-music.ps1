<#
.SYNOPSIS
  Composes and renders Sora's menu tracks (resources/synca-menu-*.mp3) with tools/sora-synth.cs: original music, no samples.
  One second of the loop is repeated before and after it, because an MP3 starts a little late: the menu plays the part
  from 1 s to 1 s + the loop's length (the numbers this script prints; MENU_TRACKS in src/popups.cpp).
    powershell -NoProfile -ExecutionPolicy Bypass -File tools/make-menu-music.ps1 [-Only hexnights|drift] [-KeepWav folder]
#>
param([string]$Only = "", [string]$KeepWav = "")
$ErrorActionPreference = "Stop"
$root = Split-Path $PSScriptRoot -Parent
$out = Join-Path $root "resources"
Add-Type -Path (Join-Path $PSScriptRoot "sora-synth.cs")

# Windows' own MP3 encoder (Media Foundation through Windows.Media.Transcoding)
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
[void][Windows.Media.Transcoding.MediaTranscoder, Windows.Media.Transcoding, ContentType = WindowsRuntime]
[void][Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
$methods = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq "AsTask" -and $_.GetParameters().Count -eq 1 }
$withResult = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
$withProgress = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncActionWithProgress`1' })[0]
function Wait-Result($operation, $type) { $task = $withResult.MakeGenericMethod($type).Invoke($null, @($operation)); [void]$task.Wait(-1); $task.Result }
function Convert-ToMp3([string]$wav, [string]$mp3) {
    $folder = Wait-Result ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync((Split-Path $mp3))) ([Windows.Storage.StorageFolder])
    $source = Wait-Result ([Windows.Storage.StorageFile]::GetFileFromPathAsync($wav)) ([Windows.Storage.StorageFile])
    $target = Wait-Result ($folder.CreateFileAsync((Split-Path $mp3 -Leaf), [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
    $format = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp3([Windows.Media.MediaProperties.AudioEncodingQuality]::High)
    $format.Audio.SampleRate = 44100
    $format.Audio.Bitrate = 160000
    $coder = New-Object Windows.Media.Transcoding.MediaTranscoder
    $ready = Wait-Result ($coder.PrepareFileTranscodeAsync($source, $target, $format)) ([Windows.Media.Transcoding.PrepareTranscodeResult])
    if (-not $ready.CanTranscode) { throw "Windows cannot write this MP3: $($ready.FailureReason)" }
    [void]$withProgress.MakeGenericMethod([double]).Invoke($null, @($ready.TranscodeAsync())).Wait(-1)
}

$work = if ($KeepWav) { $KeepWav } else { Join-Path ([IO.Path]::GetTempPath()) "sora-music" }
New-Item -ItemType Directory -Force $work | Out-Null
foreach ($name in "hexnights", "drift") {
    if ($Only -and $Only -ne $name) { continue }
    $watch = [Diagnostics.Stopwatch]::StartNew()
    $song = if ($name -eq "hexnights") { [Song]::HexNights() } else { [Song]::Drift() }
    $wav = Join-Path $work "synca-menu-$name.wav"
    $song.Save($wav, 0.89, 1.0, 1.0)
    "{0}: loop {1} samples = {2:n3} s, level {3:n3}, peak {4:n3}, rendered in {5:n1} s" -f $name, $song.N, ($song.N / 44100), $song.Rms(), $song.Peak(), $watch.Elapsed.TotalSeconds
    Convert-ToMp3 $wav (Join-Path $out "synca-menu-$name.mp3")
    "  wrote synca-menu-$name.mp3 ({0:n0} KB)" -f ((Get-Item (Join-Path $out "synca-menu-$name.mp3")).Length / 1KB)
    if (-not $KeepWav) { Remove-Item $wav }
}
