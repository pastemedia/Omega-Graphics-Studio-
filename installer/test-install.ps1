# SPDX-License-Identifier: GPL-3.0-or-later
# Run only on a disposable Windows build agent with a fresh user profile.
param(
    [ValidatePattern('^[A-Fa-f0-9]{40}$')][string]$SigningThumbprint,
    [switch]$TestDisplayScales
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$output = "$root\build\installer"
$target = Join-Path $env:TEMP "Omega QA Ω $([guid]::NewGuid())"
$key = 'HKCU:\Software\Classes\OmegaGraphicsStudio'
$appId = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\{7E8A54E2-3B61-4F29-9A40-9E154E4B91D0}_is1'
if ((Test-Path $appId) -or (Test-Path "$key.Document") -or (Test-Path "$key.Book")) {
    throw 'Refusing to modify an existing installation'
}
$compiler = "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe"
function Assert-OmegaSignature([string]$Path) {
    $signature = Get-AuthenticodeSignature -LiteralPath $Path
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Thumbprint -ne $SigningThumbprint -or
        !$signature.TimeStamperCertificate) { throw "Invalid, unexpected or untimestamped signature on $Path" }
}
$options = @('/Qp')
if ($PSBoundParameters.ContainsKey('SigningThumbprint')) {
    if (!$SigningThumbprint) { throw 'A signing thumbprint is required' }
    $certificate = Get-Item "Cert:\CurrentUser\My\$SigningThumbprint"
    if (!$certificate.HasPrivateKey) { throw 'Signing key unavailable' }
    $tool = (Get-Command signtool.exe -CommandType Application -ErrorAction Stop).Source
    $sign = @('sign','/sha1',$SigningThumbprint,'/fd','SHA256','/tr','http://timestamp.digicert.com','/td','SHA256')
    foreach ($binary in 'omega-cli.exe','omega-desktop.exe') {
        $file = Join-Path "$root\build\win-msvc-x64\portable" $binary
        & $tool @sign $file
        if ($LASTEXITCODE) { throw "Signing failed for $binary" }
        Assert-OmegaSignature $file
    }
    # Inno expands $q to a double quote and $f to the quoted output path.
    $options += '/DOmegaSignedBuild=1'
    $options += ('/Somega_sign=$q' + $tool + '$q ' + ($sign -join ' ') + ' $f')
}
& $compiler @options "$PSScriptRoot\omega_graphics_studio.iss"
if ($LASTEXITCODE) { throw 'Inno Setup compilation failed' }
$setup = Get-Item "$output\OmegaGraphicsStudio-1.0.0-rc.10-win-x64-offline.exe"
if ($SigningThumbprint) { Assert-OmegaSignature $setup.FullName }
function Invoke-CheckedProgram([string]$file, [string]$arguments) {
    $process = Start-Process -FilePath $file -ArgumentList $arguments -PassThru -NoNewWindow -Wait
    if ($process.ExitCode -ne 0) { throw "$file returned $($process.ExitCode)" }
}
$quiet = '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /SP-'
Invoke-CheckedProgram $setup.FullName "$quiet /DIR=`"$target`" /TASKS=assoc_ogd"
$uninstall = "$target\unins000.exe"
try {
    foreach ($item in 'licenses\LICENSE','licenses\NOTICE.md','licenses\sbom.cdx.json','platforms\qwindows.dll','vcruntime140.dll') {
        if (!(Test-Path "$target\$item")) { throw "Missing $item" }
    }
    if ($SigningThumbprint) {
        foreach ($signed in 'omega-cli.exe','omega-desktop.exe','unins000.exe') {
            Assert-OmegaSignature (Join-Path $target $signed)
        }
    }
    foreach ($type in 'Document','Book') {
        $cmd = (Get-Item "$key.$type\shell\open\command").GetValue('')
        if ($cmd -ne "`"$target\omega-desktop.exe`" `"%1`"") { throw "Wrong Open With command for $type" }
    }
    $env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
    $env:QT_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM_PLUGIN_PATH = $null
    $env:QT_QPA_PLATFORM = 'offscreen'
    Invoke-CheckedProgram "$target\omega-cli.exe" '--self-test'
    $scales = if ($TestDisplayScales) { '1','1.25','1.5' } else { '1' }
    foreach ($scale in $scales) {
        $env:QT_SCALE_FACTOR = $scale
        Invoke-CheckedProgram "$target\omega-desktop.exe" '--smoke-test'
        Write-Host "Installed application smoke test passed at Qt scale $scale"
    }
} finally {
    Invoke-CheckedProgram $uninstall $quiet
}
for ($i=0; $i -lt 30 -and (Test-Path "$target\omega-desktop.exe"); $i++) { Start-Sleep 1 }
if ((Test-Path "$target\omega-desktop.exe") -or (Test-Path "$key.Document") -or (Test-Path "$key.Book") -or (Test-Path $appId)) {
    throw 'Uninstall left application files or registration'
}
$hash = (Get-FileHash $setup.FullName -Algorithm SHA256).Hash.ToLowerInvariant()
"$hash  $($setup.Name)" | Set-Content "$output\SHA256SUMS.txt" -Encoding ascii
Write-Host "Installation, registration, smoke tests and removal passed. SHA256 $hash"
