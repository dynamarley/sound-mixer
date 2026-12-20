[CmdletBinding()]
param(
  [string]$Version,
  [string[]]$Architectures = @('x64'),
  [string]$CertificateThumbprint,
  [switch]$Bundle,
  [switch]$Install
)
# Packs one MSIX per architecture from artifacts\Release\<arch> and, with -Bundle,
# combines them into a single .msixbundle. Run build-release.ps1 first.
$ErrorActionPreference = 'Stop'
# Accept both -Architectures x64,arm64 and "x64,arm64" (powershell -File passes one string).
$Architectures = @($Architectures -split '[,; ]+' | Where-Object { $_ } | ForEach-Object { $_.ToLowerInvariant() })
foreach ($a in $Architectures) { if ($a -notin 'x64','x86','arm64') { throw "Unknown architecture '$a' (use x64, x86, arm64)" } }
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$kit = Get-ChildItem "${env:ProgramFiles(x86)}\Windows Kits\10\bin\10.0.*\x64\makeappx.exe" | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $kit) { throw 'Windows SDK makeappx.exe not found.' }
$bin = $kit.DirectoryName
$shell = Join-Path $root 'native\winui-shell'
$rustTargets = @{ x64 = 'x86_64-pc-windows-msvc'; x86 = 'i686-pc-windows-msvc'; arm64 = 'aarch64-pc-windows-msvc' }

$manifest = [xml](Get-Content (Join-Path $shell 'Package.appxmanifest') -Raw)
if ($Version) { $manifest.Package.Identity.Version = $Version }
$version = $manifest.Package.Identity.Version

if (-not $CertificateThumbprint) {
  $publisher = $manifest.Package.Identity.Publisher
  $CertificateThumbprint = (Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -eq $publisher -and $_.HasPrivateKey } |
    Sort-Object NotAfter -Descending | Select-Object -First 1).Thumbprint
}
function Sign([string]$file) {
  if (-not $CertificateThumbprint) { Write-Warning "Unsigned: $file (Store submission signs it)."; return }
  & (Join-Path $bin 'signtool.exe') sign /fd SHA256 /sha1 $CertificateThumbprint $file | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "signtool failed ($LASTEXITCODE)" }
}

$packages = @()
foreach ($arch in $Architectures) {
  $buildDir = if ($arch -eq 'x86') { 'x86' } elseif ($arch -eq 'arm64') { 'ARM64' } else { 'x64' }
  $build = Join-Path $root "artifacts\Release\$buildDir"
  $dll = Join-Path $root "target\$($rustTargets[$arch])\release\sounddeck_core.dll"
  foreach ($file in (Join-Path $build 'SoundDeck.exe'), $dll) { if (-not (Test-Path $file)) { throw "Missing $file; run build-release.ps1 first." } }

  $stage = Join-Path $root "artifacts\msix\$arch"
  if (Test-Path $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
  New-Item -ItemType Directory -Force (Join-Path $stage 'Assets\Icons') | Out-Null
  Copy-Item (Join-Path $build 'SoundDeck.exe') $stage
  Copy-Item $dll $stage
  Copy-Item (Join-Path $shell 'Assets\*.png') (Join-Path $stage 'Assets')
  Copy-Item (Join-Path $shell 'Assets\Icons\*.svg') (Join-Path $stage 'Assets\Icons')
  # Localized display name/description (en-US default, tr-TR); compiled into resources.pri below.
  Copy-Item (Join-Path $shell 'Strings') $stage -Recurse

  $manifest.Package.Identity.SetAttribute('ProcessorArchitecture', $arch)
  $manifest.Save((Join-Path $stage 'AppxManifest.xml'))
  # Index the scale/targetsize logo variants so Windows picks a sharp icon at every size.
  $makepri = Join-Path $bin 'makepri.exe'
  $priConfig = Join-Path $root 'artifacts\msix\priconfig.xml'
  & $makepri createconfig /cf $priConfig /dq en-US_tr-TR /o | Out-Null
  & $makepri new /pr $stage /cf $priConfig /mn (Join-Path $stage 'AppxManifest.xml') /of (Join-Path $stage 'resources.pri') /o | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "makepri failed ($LASTEXITCODE)" }
  Remove-Item -LiteralPath (Join-Path $stage 'Strings') -Recurse -Force

  $output = Join-Path $root "artifacts\SoundDeck-$version-$arch.msix"
  & (Join-Path $bin 'makeappx.exe') pack /o /d $stage /p $output /nv | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "makeappx pack failed ($LASTEXITCODE)" }
  Sign $output
  $packages += $output
}

if ($Bundle) {
  $bundleDir = Join-Path $root 'artifacts\msix\bundle'
  if (Test-Path $bundleDir) { Remove-Item -LiteralPath $bundleDir -Recurse -Force }
  New-Item -ItemType Directory -Force $bundleDir | Out-Null
  $packages | ForEach-Object { Copy-Item $_ $bundleDir }
  $bundleFile = Join-Path $root "artifacts\SoundDeck-$version.msixbundle"
  & (Join-Path $bin 'makeappx.exe') bundle /o /d $bundleDir /p $bundleFile /bv $version | Out-Null
  if ($LASTEXITCODE -ne 0) { throw "makeappx bundle failed ($LASTEXITCODE)" }
  Sign $bundleFile
  $packages += $bundleFile
}

if ($Install) {
  $native = switch ($env:PROCESSOR_ARCHITECTURE) { 'ARM64' { 'arm64' } 'x86' { 'x86' } default { 'x64' } }
  $target = $packages | Where-Object { $_ -like '*.msixbundle' } | Select-Object -First 1
  if (-not $target) { $target = $packages | Where-Object { $_ -like "*-$native.msix" } | Select-Object -First 1 }
  if (-not $target) { $target = $packages[0] }
  Get-Process SoundDeck -ErrorAction SilentlyContinue | Stop-Process -Force
  Add-AppxPackage -Path $target -ForceApplicationShutdown -ForceUpdateFromAnyVersion
  Start-Process 'explorer.exe' 'shell:AppsFolder\SoundDeck_gq9v45z11pcdj!App'
  # Keep the tray icon where the user put it (a new version path starts hidden).
  & (Join-Path $root 'tools\keep-tray-visible.ps1')
}
$packages
