[CmdletBinding()]
param(
  [string]$Version,
  [string]$CertificateThumbprint,
  [switch]$Install
)
$ErrorActionPreference = 'Stop'
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$kit = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.*\x64\makeappx.exe" | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $kit) { throw 'Windows SDK makeappx.exe not found.' }
$bin = $kit.DirectoryName
$build = Join-Path $root 'artifacts\Release\x64'
$stage = Join-Path $root 'artifacts\msix\x64'
$shell = Join-Path $root 'native\winui-shell'
foreach ($file in 'SoundDeck.exe') { if (-not (Test-Path (Join-Path $build $file))) { throw "Missing $file; run build-release.ps1 first." } }

if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
New-Item -ItemType Directory -Force (Join-Path $stage 'Assets\Icons') | Out-Null
Copy-Item (Join-Path $build 'SoundDeck.exe') $stage
Copy-Item (Join-Path $root 'target\release\sounddeck_core.dll') $stage
Copy-Item (Join-Path $shell 'Assets\*.png') (Join-Path $stage 'Assets')
Copy-Item (Join-Path $shell 'Assets\Icons\*.svg') (Join-Path $stage 'Assets\Icons')
# Localized display name/description (en-US default, tr-TR); compiled into resources.pri below.
Copy-Item (Join-Path $shell 'Strings') $stage -Recurse

$manifest = [xml](Get-Content (Join-Path $shell 'Package.appxmanifest') -Raw)
if ($Version) { $manifest.Package.Identity.Version = $Version }
$manifest.Save((Join-Path $stage 'AppxManifest.xml'))
# Index the scale/targetsize logo variants so Windows picks a sharp icon at every size.
$makepri = Join-Path $bin 'makepri.exe'
$priConfig = Join-Path $root 'artifacts\msix\priconfig.xml'
& $makepri createconfig /cf $priConfig /dq en-US_tr-TR /o | Out-Null
& $makepri new /pr $stage /cf $priConfig /mn (Join-Path $stage 'AppxManifest.xml') /of (Join-Path $stage 'resources.pri') /o | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makepri failed ($LASTEXITCODE)" }
Remove-Item -LiteralPath (Join-Path $stage 'Strings') -Recurse -Force
$version = $manifest.Package.Identity.Version
$output = Join-Path $root "artifacts\SoundDeck-$version-x64.msix"

& (Join-Path $bin 'makeappx.exe') pack /o /d $stage /p $output /nv | Out-Null
if ($LASTEXITCODE -ne 0) { throw "makeappx failed ($LASTEXITCODE)" }

if (-not $CertificateThumbprint) {
  $publisher = $manifest.Package.Identity.Publisher
  $CertificateThumbprint = (Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $publisher -and $_.HasPrivateKey } |
    Sort-Object NotAfter -Descending | Select-Object -First 1).Thumbprint
}
if ($CertificateThumbprint) {
  & (Join-Path $bin 'signtool.exe') sign /fd SHA256 /sha1 $CertificateThumbprint $output | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE)" }
} else {
  Write-Warning 'No signing certificate found; the package is unsigned (Store submission signs it).'
}

if ($Install) {
  Get-Process SoundDeck -ErrorAction SilentlyContinue | Stop-Process -Force
  Add-AppxPackage -Path $output -ForceApplicationShutdown -ForceUpdateFromAnyVersion
  Start-Process 'explorer.exe' 'shell:AppsFolder\SoundDeck_gq9v45z11pcdj!App'
  # Keep the tray icon where the user put it (a new version path starts hidden).
  & (Join-Path $root 'tools\keep-tray-visible.ps1')
}
$output
