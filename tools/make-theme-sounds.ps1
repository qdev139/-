<#
.SYNOPSIS
  Makes the sounds of the themes (resources/synca-pick-*.mp3 when a theme is chosen, synca-move-*.mp3 when the page changes) and the music of
  AFTERFLOW and NIGHT STAR (synca-song-*.mp3) with tools/sora-synth.cs + tools/sora-theme-sounds.cs. No samples of anyone else.
    powershell -NoProfile -ExecutionPolicy Bypass -File tools/make-theme-sounds.ps1 [-Only pick|move|songs] [-Names whale,hole]
#>
param([string]$Only = "", [string]$Names = "")
$ErrorActionPreference = "Stop"
$out = Join-Path (Split-Path $PSScriptRoot -Parent) "resources"
Add-Type -TypeDefinition (([IO.File]::ReadAllText((Join-Path $PSScriptRoot "sora-synth.cs"))) + "`n" + (([IO.File]::ReadAllText((Join-Path $PSScriptRoot "sora-theme-sounds.cs"))) -replace '(?m)^using System;\r?$', ''))
Add-Type -AssemblyName System.Runtime.WindowsRuntime
[void][Windows.Storage.StorageFile, Windows.Storage, ContentType = WindowsRuntime]
[void][Windows.Media.Transcoding.MediaTranscoder, Windows.Media.Transcoding, ContentType = WindowsRuntime]
[void][Windows.Media.MediaProperties.MediaEncodingProfile, Windows.Media.MediaProperties, ContentType = WindowsRuntime]
$methods = [System.WindowsRuntimeSystemExtensions].GetMethods() | Where-Object { $_.Name -eq "AsTask" -and $_.GetParameters().Count -eq 1 }
$withResult = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncOperation`1' })[0]
$withProgress = ($methods | Where-Object { $_.GetParameters()[0].ParameterType.Name -eq 'IAsyncActionWithProgress`1' })[0]
function Wait-Result($operation, $type) { $task = $withResult.MakeGenericMethod($type).Invoke($null, @($operation)); [void]$task.Wait(-1); $task.Result }
function Convert-ToMp3([string]$wav, [string]$mp3, [int]$rate) {
    $folder = Wait-Result ([Windows.Storage.StorageFolder]::GetFolderFromPathAsync((Split-Path $mp3))) ([Windows.Storage.StorageFolder])
    $source = Wait-Result ([Windows.Storage.StorageFile]::GetFileFromPathAsync($wav)) ([Windows.Storage.StorageFile])
    $target = Wait-Result ($folder.CreateFileAsync((Split-Path $mp3 -Leaf), [Windows.Storage.CreationCollisionOption]::ReplaceExisting)) ([Windows.Storage.StorageFile])
    $format = [Windows.Media.MediaProperties.MediaEncodingProfile]::CreateMp3([Windows.Media.MediaProperties.AudioEncodingQuality]::High)
    $format.Audio.SampleRate = 44100
    $format.Audio.Bitrate = $rate
    $coder = New-Object Windows.Media.Transcoding.MediaTranscoder
    $ready = Wait-Result ($coder.PrepareFileTranscodeAsync($source, $target, $format)) ([Windows.Media.Transcoding.PrepareTranscodeResult])
    if (-not $ready.CanTranscode) { throw "Windows cannot write this MP3: $($ready.FailureReason)" }
    [void]$withProgress.MakeGenericMethod([double]).Invoke($null, @($ready.TranscodeAsync())).Wait(-1)
}
$work = Join-Path ([IO.Path]::GetTempPath()) ("sora-theme-" + $PID)
New-Item -ItemType Directory -Force $work | Out-Null
$list = if ($Names) { $Names.Split(',') } else { [ThemeSounds]::Names }
foreach ($kind in "pick", "move") {
    if ($Only -and $Only -ne $kind) { continue }
    $sum = 0
    foreach ($name in $list) {
        $b = if ($kind -eq "pick") { [ThemeSounds]::Pick($name) } else { [ThemeSounds]::Move($name) }
        # as loud as each other: by their average, never above the peak
        $peak = [Math]::Min($(if ($kind -eq "pick") { 0.62 } else { 0.46 }), $(if ($kind -eq "pick") { 0.105 } else { 0.075 }) * $b.Peak() / [Math]::Max(1e-5, $b.Rms()))
        $wav = Join-Path $work "$kind-$name.wav"
        $b.Save($wav, $peak, 0, 0)
        $mp3 = Join-Path $out "synca-$kind-$name.mp3"
        Convert-ToMp3 $wav $mp3 128000
        $sum += (Get-Item $mp3).Length
        "{0,-5} {1,-9} {2:n2} s  crest {3:n1}  written at {4:n2}" -f $kind, $name, ($b.N / 44100), ($b.Peak() / $b.Rms()), $peak
    }
    "{0}: {1:n0} KB" -f $kind, ($sum / 1KB)
}
if (-not $Only -or $Only -eq "songs") {
    foreach ($name in "afterflow", "nightstar") {
        $s = if ($name -eq "afterflow") { [ThemeSounds]::Afterflow() } else { [ThemeSounds]::NightStar() }
        $wav = Join-Path $work "$name.wav"
        $s.Save($wav, 0.89, 1.0, 1.0)
        Convert-ToMp3 $wav (Join-Path $out "synca-song-$name.mp3") 160000
        "{0}: loop {1} samples = {2:n2} s, level {3:n3}" -f $name, $s.N, ($s.N / 44100), $s.Rms()
    }
}
Remove-Item $work -Recurse -Force
