<#
  One update for everything: the source code on GitHub, and the website with its version, its changelog and both downloads (.geode and source).
  Build the release and copy it to build-hex first. It stops at the first step that fails; run it again to go on.
    powershell -ExecutionPolicy Bypass -File tools\post-all.ps1
#>
$ErrorActionPreference = 'Stop'
foreach ($step in 'update-site', 'post-source', 'post-site') {
    "== $step"
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\$step.ps1"
    if ($LASTEXITCODE) { throw "$step failed, nothing after it was posted" }
}
