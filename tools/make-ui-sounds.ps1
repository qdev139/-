<#
.SYNOPSIS
  Makes the interface sounds of Sora's menu (resources/synca-ui-*.wav) with tools/sora-synth.cs: glass drops, a soft knock, air, a small
  room round them. The sounds before the hexagon redesign are in backups/pre-hex-redesign/resources.
  Run it from the project folder:  powershell -NoProfile -ExecutionPolicy Bypass -File tools/make-ui-sounds.ps1
#>
$ErrorActionPreference = "Stop"
$out = Join-Path (Split-Path $PSScriptRoot -Parent) "resources"
Add-Type -Path (Join-Path $PSScriptRoot "sora-synth.cs")
[UiSounds]::All($out + "\")
Get-ChildItem $out -Filter "synca-ui-*.wav" | ForEach-Object { "wrote {0} ({1:n0} KB)" -f $_.Name, ($_.Length / 1KB) }
