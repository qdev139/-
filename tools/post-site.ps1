<#
  Posts the website with both downloads to GitHub in one go. Run tools\update-site.ps1 first.
    powershell -ExecutionPolicy Bypass -File tools\post-site.ps1
  GitHub Pages shows it a minute or two later at https://qdev139.github.io/-website/
#>
param([string]$Repo = 'https://github.com/qdev139/-website.git')
$ErrorActionPreference = 'Stop'
function Invoke-Git { & git @args; if ($LASTEXITCODE) { throw "git $($args[0]) failed" } }

$root = Split-Path $PSScriptRoot
$site = Join-Path $root 'site'
$version = (Get-Content "$root\mod.json" -Raw -Encoding UTF8 | ConvertFrom-Json).version
if ([IO.File]::ReadAllText("$site\data\release.js") -notmatch [regex]::Escape($version.TrimStart('v'))) { throw "The site does not show $version. Run tools\update-site.ps1 first." }
if (@(Get-ChildItem "$site\downloads" -File | Where-Object { $_.Extension -in '.geode', '.zip' }).Count -ne 2) { throw 'site\downloads needs the package and the source zip. Run tools\update-site.ps1 first.' }

# pictures and the video of the old page
$old = 'showcase.mp4', 'shot-path-ghost.png', 'shot-wave.png', 'sora-logo-bg.webp', 'sora-logo-nobg.webp', 'sora-text-banner.webp'
$files = @(Get-ChildItem $site -Recurse -File | Where-Object { $_.Name -notin $old })
$big = @($files | Where-Object { $_.Length -gt 95MB })
if ($big.Count) { throw "GitHub takes at most 100 MB per file: $($big.Name -join ', ')" }

$work = Join-Path ([IO.Path]::GetTempPath()) ('post-site-' + [guid]::NewGuid().ToString('N'))
try {
    Invoke-Git clone -q --depth 1 -c core.autocrlf=false $Repo $work
    Get-ChildItem $work -Force | Where-Object { $_.Name -notin '.git', 'README.md' } | Remove-Item -Recurse -Force
    foreach ($f in $files) {
        $to = Join-Path $work $f.FullName.Substring($site.Length + 1)
        New-Item -ItemType Directory -Force (Split-Path $to) | Out-Null
        Copy-Item -LiteralPath $f.FullName -Destination $to
    }
    [IO.File]::WriteAllText("$work\.nojekyll", '')   # GitHub serves the files as they are
    Invoke-Git -C $work add -A -f
    $changes = @(git -C $work diff --cached --name-only)
    if (-not $changes.Count) { "GitHub already has this site ($version)."; return }
    # GitHub's own no-reply address: commits are public, so the private e-mail stays out of them
    Invoke-Git -C $work -c user.name=DD3V -c user.email=qdev139@users.noreply.github.com commit -q -m "Website $version"
    Invoke-Git -C $work push -q origin HEAD
    "Posted $version`: $($files.Count) files, $($changes.Count) changed"
}
finally { if (Test-Path $work) { Remove-Item $work -Recurse -Force } }
