# SPDX-License-Identifier: GPL-3.0-or-later
# Run with pwsh after the Release Ninja build in an MSVC + Qt 6 environment.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = Join-Path $root 'build\win-msvc-x64'
$stage = New-Item -ItemType Directory -Path "$build\portable"
Copy-Item "$build\bin\*.dll","$build\bin\omega-desktop.exe","$build\bin\omega-cli.exe","$root\LICENSE","$root\NOTICE.md","$build\sbom.cdx.json" $stage
# App-local MSVC redistributables from the build toolchain.
$crt = (Get-ChildItem -Path "$env:VCToolsRedistDir\x64\Microsoft.VC*.CRT" -Directory | Sort-Object Name -Descending | Select-Object -First 1).FullName
if (!(Test-Path "$crt\vcruntime140.dll")) { throw "MSVC redistributable directory missing at $crt" }
Copy-Item "$crt\*.dll" $stage -Force
$deploy = (Get-Command windeployqt.exe).Source
& $deploy --release --no-translations --no-compiler-runtime "$stage\omega-desktop.exe"
if ($LASTEXITCODE) { throw 'Qt deployment failed' }
# windeployqt selects the native backend only. Stage the test backend
# from the same Qt installation, avoiding any global plugin search path.
$qt = Split-Path (Split-Path $deploy)
Copy-Item "$qt\plugins\platforms\qoffscreen.dll" "$stage\platforms" -Force
foreach ($plugin in 'qwindows','qoffscreen') {
    if (!(Test-Path "$stage\platforms\$plugin.dll")) { throw "Missing $plugin" }
}
$work = New-Item -ItemType Directory -Path "$build\Studio Ω 印刷"
$previous = @{}
Push-Location $work
try {
    foreach ($key in 'PATH','QT_PLUGIN_PATH','QT_QPA_PLATFORM_PLUGIN_PATH','QT_QPA_PLATFORM','TEMP','TMP') {
        $previous[$key] = [Environment]::GetEnvironmentVariable($key)
    }
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:QT_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM = 'offscreen'
    $env:TEMP = $env:TMP = $work.FullName
    foreach ($test in @(@('omega-cli','--self-test'),@('omega-desktop','--smoke-test'))) {
        $p = Start-Process "$stage\$($test[0]).exe" -ArgumentList $test[1] -NoNewWindow -PassThru -Wait
        if ($p.ExitCode -ne 0) { throw "$($test[0]) failed with $($p.ExitCode)" }
    }
} finally {
    Pop-Location
    foreach ($key in $previous.Keys) { [Environment]::SetEnvironmentVariable($key,$previous[$key]) }
}
