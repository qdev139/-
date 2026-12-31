# Builds the GD 2.2091 / Geode 6 package into build-2091 (the file has the name of the mod, its id stays dd3v.synca).
# The normal build (build\, GD 2.2081 / Geode 5) is not touched.
param(
    [string]$Sdk = "$PSScriptRoot\..\..\Geode-v6",
    [string]$Config = "RelWithDebInfo"
)
$ErrorActionPreference = "Stop"
$root = Resolve-Path "$PSScriptRoot\.."
$env:GEODE_SDK = (Resolve-Path $Sdk).Path
# reuse the bindings clone from the 2.2081 build (it has bindings/2.2091) instead of cloning again
$bind = "$root\build\_deps\bindings-src"
if (-not $env:GEODE_BINDINGS_REPO_PATH -and (Test-Path "$bind\bindings\2.2091")) { $env:GEODE_BINDINGS_REPO_PATH = $bind }
$out = "$root\build-2091"
if (-not (Test-Path "$out\CMakeCache.txt")) {
    cmake -S "$root\gd2091" -B $out -A x64
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
cmake --build $out --config $Config
if ($LASTEXITCODE) { exit $LASTEXITCODE }
$name = (-join [char[]](0x3067, 0x3044, 0x3073, 0x3063, 0x3069)) + ".geode"   # (by numbers: Windows PowerShell misreads the letters in a file without BOM)
Copy-Item "$out\synca\dd3v.synca.geode" "$out\$name" -Force
"built $out\$name (GD 2.2091, not installed)"
