# Builds and runs Synca's offline unit tests (no game needed). Usage: powershell -File tools/tests/run_tests.ps1
$ErrorActionPreference = "Stop"
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$out = Join-Path $env:TEMP "synca-tests"
New-Item -ItemType Directory -Force $out | Out-Null
$vcvars = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
$failed = 0
foreach ($test in Get-ChildItem $here -Filter "*_test.cpp") {
    $exe = Join-Path $out ($test.BaseName + ".exe")
    $bat = Join-Path $out "build.bat"
    Set-Content $bat -Encoding ascii -Value @(
        "@set PATH=%PATH%;C:\Program Files (x86)\Microsoft Visual Studio\Installer",
        "@call `"$vcvars`" >nul",
        "cl /nologo /O2 /EHsc /std:c++20 /W4 /WX- `"$($test.FullName)`" /Fe:`"$exe`" /Fo:`"$out\\`""
    )
    $build = cmd /c $bat 2>&1
    if (-not (Test-Path $exe)) {
        Write-Output "BUILD FAILED: $($test.Name)"
        $build | Select-String -Pattern "error|warning" | ForEach-Object { Write-Output $_.Line }
        $failed++
        continue
    }
    $warnings = $build | Select-String -Pattern "warning C"
    foreach ($w in $warnings) { Write-Output $w.Line }
    Write-Output "== $($test.BaseName)"
    & $exe
    if ($LASTEXITCODE -ne 0) { $failed++ }
    Remove-Item $exe -Force
}
if ($failed -gt 0) { Write-Output "$failed test program(s) failed"; exit 1 }
Write-Output "all test programs passed"
