# Sound Mixer installer for GitHub release downloads.
# Run from the folder that contains SoundDeck-*.msixbundle and SoundDeck.cer:
#   right-click Install.cmd > Run as administrator  (or: powershell -ExecutionPolicy Bypass -File install.ps1)
# 1. Trusts the package signing certificate (LocalMachine\TrustedPeople, needs admin once).
# 2. Installs the Windows App Runtime 1.5 and VCLibs from Microsoft if they are missing.
# 3. Installs the bundle; Windows picks the x64, x86 or ARM64 package automatically.
$ErrorActionPreference = 'Stop'
$here = $PSScriptRoot
$bundle = Get-ChildItem $here -Filter 'SoundDeck-*.msixbundle' | Sort-Object Name -Descending | Select-Object -First 1
if (-not $bundle) { throw 'SoundDeck-*.msixbundle not found next to install.ps1.' }
$cer = Join-Path $here 'SoundDeck.cer'

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (Test-Path $cer) {
  $cert = New-Object Security.Cryptography.X509Certificates.X509Certificate2 $cer
  $trusted = Get-ChildItem Cert:\LocalMachine\TrustedPeople | Where-Object Thumbprint -eq $cert.Thumbprint
  if (-not $trusted) {
    if (-not $admin) {
      Start-Process powershell -Verb RunAs -Wait -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-Command',
        "Import-Certificate -FilePath '$cer' -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null"
    } else {
      Import-Certificate -FilePath $cer -CertStoreLocation Cert:\LocalMachine\TrustedPeople | Out-Null
    }
    Write-Host 'Signing certificate trusted.'
  }
}

$arch = switch ($env:PROCESSOR_ARCHITECTURE) { 'ARM64' { 'arm64' } 'x86' { 'x86' } default { 'x64' } }
$temp = Join-Path $env:TEMP 'SoundMixerSetup'
New-Item -ItemType Directory -Force $temp | Out-Null

if (-not (Get-AppxPackage Microsoft.VCLibs.140.00.UWPDesktop | Where-Object { $_.Architecture -eq $arch })) {
  Write-Host 'Installing Microsoft VCLibs...'
  $file = Join-Path $temp "VCLibs.$arch.appx"
  Invoke-WebRequest -UseBasicParsing "https://aka.ms/Microsoft.VCLibs.$arch.14.00.Desktop.appx" -OutFile $file
  Add-AppxPackage $file
}
if (-not (Get-AppxPackage Microsoft.WindowsAppRuntime.1.5)) {
  Write-Host 'Installing Windows App Runtime 1.5...'
  $file = Join-Path $temp "WindowsAppRuntimeInstall-$arch.exe"
  Invoke-WebRequest -UseBasicParsing "https://aka.ms/windowsappsdk/1.5/latest/windowsappruntimeinstall-$arch.exe" -OutFile $file
  Start-Process $file -ArgumentList '--quiet' -Wait
}

Get-Process SoundDeck -ErrorAction SilentlyContinue | Stop-Process -Force
Add-AppxPackage -Path $bundle.FullName -ForceApplicationShutdown -ForceUpdateFromAnyVersion
Start-Process 'explorer.exe' 'shell:AppsFolder\SoundDeck_gq9v45z11pcdj!App'
Write-Host 'Sound Mixer is installed. Its icon is in the notification area (bottom right).'
