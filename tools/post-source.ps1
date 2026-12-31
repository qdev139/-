<#
  Posts the whole source code to GitHub in one go (git has no 100-file limit, only the upload page in the browser has).
  Run tools\update-site.ps1 first: it packs site\downloads\synca-source.zip and stops on private addresses. This posts what is in it.
    powershell -ExecutionPolicy Bypass -File tools\post-source.ps1            posts
    powershell -ExecutionPolicy Bypass -File tools\post-source.ps1 -Check     only shows what would change
  The first time, a GitHub sign-in window may open. Old versions stay in the history on GitHub.
#>
param([string]$Repo = 'https://github.com/qdev139/-.git', [switch]$Check)
$ErrorActionPreference = 'Stop'
function Invoke-Git { & git @args; if ($LASTEXITCODE) { throw "git $($args[0]) failed" } }

$root = Split-Path $PSScriptRoot
$zip = Join-Path $root 'site\downloads\synca-source.zip'
if (-not (Test-Path $zip)) { throw 'No source zip. Run tools\update-site.ps1 first.' }
$version = (Get-Content "$root\mod.json" -Raw -Encoding UTF8 | ConvertFrom-Json).version

$work = Join-Path ([IO.Path]::GetTempPath()) ('post-source-' + [guid]::NewGuid().ToString('N'))
try {
    Invoke-Git clone -q -c core.autocrlf=false $Repo "$work\repo"
    Expand-Archive $zip "$work\zip"
    $new = @(Get-ChildItem "$work\zip" -Directory)
    if ($new.Count -ne 1 -or $new[0].Name -ne "synca-$version") { throw "The source zip is not $version. Run tools\update-site.ps1 again." }

    # GitHub becomes the zip; the page's own README and .gitignore stay when the zip has none
    Get-ChildItem "$work\repo" -Force | Where-Object { $_.Name -notin '.git', 'README.md', '.gitignore' } | Remove-Item -Recurse -Force
    # .github stays out: its workflow still builds the old Android version and would fail at every post
    Get-ChildItem $new[0].FullName -Force | Where-Object Name -ne '.github' | Copy-Item -Destination "$work\repo" -Recurse -Force
    Invoke-Git -C "$work\repo" -c core.autocrlf=false -c core.safecrlf=false add -A -f

    $have = @(git -C "$work\repo" ls-files).Count
    $changes = @(git -C "$work\repo" -c core.quotepath=false diff --cached --name-status -M)
    if (-not $changes.Count) { "GitHub already has $version."; return }
    "$version`: $have files on GitHub after this, $($changes.Count) changed"
    if ($Check) { $changes; return }

    # GitHub's own no-reply address: commits are public, so the private e-mail stays out of them
    Invoke-Git -C "$work\repo" -c user.name=DD3V -c user.email=qdev139@users.noreply.github.com commit -q -m "Source code $version"
    Invoke-Git -C "$work\repo" push -q origin HEAD
    "Posted: $($Repo -replace '\.git$')"
}
finally { if (Test-Path $work) { Remove-Item $work -Recurse -Force } }
