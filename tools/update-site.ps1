<#
.SYNOPSIS
  Updates the Synca website (the site folder) for a new release.

.DESCRIPTION
  Run this after you built the release and wrote its changelog section. It
    1. reads the version from mod.json,
    2. copies your build (build-hex, the file with the Japanese name) to site\downloads\,
       and refuses to do so if that file is not the version in mod.json,
    3. packs the source code of this folder (only the folders and files named in $parts) to site\downloads\synca-source.zip,
    4. writes site\data\release.js and release.json: version, date, file sizes,
       SHA-256 hashes, counts and the newest changelog section,
    5. writes site\data\changelog.js: every version, for the FULL CHANGELOG button.
  The page reads those two files, so nothing in index.html has to be edited.

.EXAMPLE
  powershell -ExecutionPolicy Bypass -File tools\update-site.ps1
  powershell -ExecutionPolicy Bypass -File tools\update-site.ps1 -Date 2026-11-15
#>
param(
    [string]$Geode = "",                                  # default: the package in build-hex
    [string]$Date  = (Get-Date -Format "yyyy-MM-dd"),     # shown as "Updated" on the page
    [switch]$Force                                        # skip the version check of the .geode
)

$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem

$root   = Split-Path $PSScriptRoot -Parent
$site   = Join-Path $root "site"
$down   = Join-Path $site "downloads"
$utf8   = New-Object System.Text.UTF8Encoding($false)

# ---- numbers that are not read from a file: change them here when the mod grows ----
$counts = [ordered]@{
    tabs      = 24     # menu tabs (NAV in src/shell_ui.inc)
    languages = 18     # the Language page
    gamemodes = 8      # cube ship ball ufo wave robot spider swing
    orbs      = 9      # yellow pink blue red black green spider green-dash pink-dash
    fun       = 20     # the Fun tab
    presets   = 4      # built-in presets
    slots     = 6      # preset save slots
}

# ---- 1. version ----
$mod = Get-Content (Join-Path $root "mod.json") -Raw | ConvertFrom-Json
$version = [string]$mod.version
$modId   = [string]$mod.id
$name    = (-join [char[]](0x3067,0x3044,0x3073,0x3063,0x3069)) + ".geode"   # the name of every package (this file has no BOM, so not typed here)
Write-Host "Version: $version ($modId)"

# ---- 2. the .geode ----
if (-not $Geode) { $Geode = Join-Path $root "build-hex\$name" }
if (-not (Test-Path $Geode)) { throw "Build file not found: $Geode. Build first (see UPDATING.md)." }

# read also with -Force: the versions of the game and of Geode are those of the package, not of mod.json (gd2091/CMakeLists.txt sets them)
& {
    $zip = [System.IO.Compression.ZipFile]::OpenRead($Geode)
    try {
        $entry = $zip.Entries | Where-Object { $_.FullName -eq "mod.json" } | Select-Object -First 1
        if (-not $entry) { throw "The .geode has no mod.json inside." }
        $sr = New-Object System.IO.StreamReader($entry.Open(), [System.Text.Encoding]::UTF8)
        $inner = $sr.ReadToEnd(); $sr.Close()
    } finally { $zip.Dispose() }
    $script:pack = ConvertFrom-Json $inner
    $innerVersion = [string]$pack.version
    if ($innerVersion -ne $version -and -not $Force) {
        throw "The .geode is version $innerVersion but mod.json says $version. Rebuild it, or pass -Force."
    }
}

New-Item -ItemType Directory -Force $down | Out-Null
$geodeOut = Join-Path $down $name
Copy-Item $Geode $geodeOut -Force
$geodeInfo = Get-Item $geodeOut
$geodeHash = (Get-FileHash $geodeOut -Algorithm SHA256).Hash.ToLower()
Write-Host ("Geode:   {0:N1} MB  {1}" -f ($geodeInfo.Length / 1MB), $geodeHash)

# ---- 3. source zip ----
$dirty = & git -C $root status --porcelain 2>$null | Where-Object { $_ -notmatch ' site/' -and $_ -notmatch ' tools/' }
if ($dirty) { Write-Warning "There are uncommitted changes. The source zip contains your working folder as it is now." }

$srcName = "synca-source.zip"
$srcOut  = Join-Path $down $srcName
if (Test-Path $srcOut) { Remove-Item $srcOut -Force }
$parts = "src", "resources", "tools", "gd2091", "server", ".github", "CMakeLists.txt", "mod.json", "about.md", "changelog.md", "support.md", "logo.png", "BUILD.md", "NOTICE.md", ".gitignore"
$raw   = & git -C $root -c core.quotepath=false ls-files -z --cached --others --exclude-standard -- $parts
$files = ($raw -join "") -split [char]0 | Where-Object { $_ }
# nothing private may go out: an e-mail address or a folder of this computer in a text file stops the script
$bad = & git -C $root -c core.quotepath=false grep -l -I --untracked --exclude-standard -i -E -e "[a-z0-9._-]+@(gmail|outlook|hotmail|proton)" -e "C:.{1,2}Users.{1,2}[a-z]" -- $parts
if ($bad) { throw "Private text in: $($bad -join ', '). Take it out before you publish the source." }
$prefix = "synca-$version/"
$zip = [System.IO.Compression.ZipFile]::Open($srcOut, "Create")
$packed = 0
try {
    foreach ($rel in $files) {
        $full = Join-Path $root $rel
        if (-not (Test-Path -LiteralPath $full -PathType Leaf)) { continue }   # listed but deleted
        [void][System.IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip, $full, ($prefix + $rel), [System.IO.Compression.CompressionLevel]::Optimal)
        $packed++
    }
} finally { $zip.Dispose() }
$srcInfo = Get-Item $srcOut
$srcHash = (Get-FileHash $srcOut -Algorithm SHA256).Hash.ToLower()
Write-Host ("Source:  {0:N1} MB  {1} files  {2}" -f ($srcInfo.Length / 1MB), $packed, $srcHash)

# ---- 4. numbers from the code ----
$settingCount = @($mod.settings.PSObject.Properties).Count
$codeLines = 0
Get-ChildItem (Join-Path $root "src") -Recurse -Include *.cpp, *.hpp, *.inc, *.h | ForEach-Object {
    $codeLines += (Get-Content $_.FullName | Measure-Object -Line).Lines
}
$codeLines = [int]([math]::Floor($codeLines / 1000) * 1000)    # 17,432 lines -> 17,000+
$counts["settings"]  = $settingCount
$counts["codeLines"] = $codeLines

# ---- 5. changelog: every version (newest first, as in the file) ----
$sections = New-Object System.Collections.ArrayList
$cur = $null
foreach ($line in (Get-Content (Join-Path $root "changelog.md") -Encoding UTF8)) {
    if ($line -match '^#{1,2}\s+(.*\S)\s*$') { $cur = [ordered]@{ version = $Matches[1]; lines = New-Object System.Collections.ArrayList }; [void]$sections.Add($cur) }
    elseif ($cur -and $line.Trim()) { [void]$cur.lines.Add($line.TrimEnd()) }
}
if (-not $sections.Count -or $sections[0].version -ne $version) { throw "changelog.md does not begin with $version." }
$counts["themes"] = [int][regex]::Match([IO.File]::ReadAllText((Join-Path $root "src\synca_state.hpp")), "THEME_COUNT = (\d+)").Groups[1].Value

# ---- 6. write release.json + release.js ----
$release = [ordered]@{
    version  = $version
    id       = $modId
    date     = $Date
    gd       = [string]$pack.gd.win
    geode    = [string]$pack.geode
    download = [ordered]@{ name = $name; url = "downloads/$([Uri]::EscapeDataString($name))?v=${version}"; bytes = $geodeInfo.Length; sha256 = $geodeHash }
    source   = [ordered]@{ name = $srcName; url = "downloads/${srcName}?v=${version}"; bytes = $srcInfo.Length; sha256 = $srcHash; files = $packed }
    counts   = $counts
    changelog = @($sections[0])
}
$json = $release | ConvertTo-Json -Depth 6
$dataDir = Join-Path $site "data"
New-Item -ItemType Directory -Force $dataDir | Out-Null
[System.IO.File]::WriteAllText((Join-Path $dataDir "release.json"), $json, $utf8)
[System.IO.File]::WriteAllText((Join-Path $dataDir "release.js"), "window.SYNCA_RELEASE = $json;`n", $utf8)

[System.IO.File]::WriteAllText((Join-Path $dataDir "changelog.js"), "window.CHANGELOG = $(ConvertTo-Json @($sections) -Depth 4 -Compress);`n", $utf8)
Write-Host ("Changelog: {0} versions" -f $sections.Count)
Write-Host ""
Write-Host "Done. The site in '$site' now shows $version." -ForegroundColor Green
Write-Host "Upload the whole site folder to your host (see docs\WEBSITE.md)."
