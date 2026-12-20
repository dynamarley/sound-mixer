[CmdletBinding()]
param(
  [string[]]$Architectures = @('x64','x86','arm64'),
  [string]$Version,
  [switch]$Install
)
# Release build for every architecture: Rust engine (cdylib) + WinUI shell, then
# one MSIX per architecture and a combined .msixbundle in artifacts\.
$ErrorActionPreference = 'Stop'
# Accept both -Architectures x64,arm64 and "x64,arm64" (powershell -File passes one string).
$Architectures = @($Architectures -split '[,; ]+' | Where-Object { $_ } | ForEach-Object { $_.ToLowerInvariant() })
foreach ($a in $Architectures) { if ($a -notin 'x64','x86','arm64') { throw "Unknown architecture '$a' (use x64, x86, arm64)" } }
$root = Resolve-Path (Join-Path $PSScriptRoot '..')
$rustTargets = @{ x64 = 'x86_64-pc-windows-msvc'; x86 = 'i686-pc-windows-msvc'; arm64 = 'aarch64-pc-windows-msvc' }
$platforms = @{ x64 = 'x64'; x86 = 'Win32'; arm64 = 'ARM64' }
$outDirs = @{ x64 = 'x64'; x86 = 'x86'; arm64 = 'ARM64' }

$vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild = $null
if (Test-Path $vswhere) {
  $installation = & $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath
  if ($installation) { $msbuild = Join-Path $installation 'MSBuild\Current\Bin\MSBuild.exe' }
}
if (-not $msbuild -or -not (Test-Path $msbuild)) { throw 'MSBuild not found. Install Visual Studio 2022 Build Tools (C++ workload, Windows 11 SDK, ARM64 tools).' }

cargo test --manifest-path (Join-Path $root 'native\rust-core\Cargo.toml') --quiet
if ($LASTEXITCODE -ne 0) { throw 'Rust unit tests failed.' }

foreach ($arch in $Architectures) {
  $target = $rustTargets[$arch]
  rustup target add $target | Out-Null
  cargo build --manifest-path (Join-Path $root 'native\rust-core\Cargo.toml') --release --target $target
  if ($LASTEXITCODE -ne 0) { throw "Rust build failed for $target" }

  # MSB4062 (AppxPackage task missing in Build Tools) is expected: packaging is done by package-msix.ps1.
  & $msbuild (Join-Path $root 'native\winui-shell\SoundDeck.vcxproj') /restore /nodeReuse:false /m /v:m `
    /p:Configuration=Release /p:Platform=$($platforms[$arch])
  $exe = Join-Path $root "artifacts\Release\$($outDirs[$arch])\SoundDeck.exe"
  if (-not (Test-Path $exe) -or (Get-Item $exe).LastWriteTime -lt (Get-Date).AddMinutes(-30)) { throw "WinUI build failed for $arch" }
}

$params = @{ Architectures = $Architectures; Bundle = $true }
if ($Version) { $params.Version = $Version }
if ($Install) { $params.Install = $true }
& (Join-Path $PSScriptRoot 'package-msix.ps1') @params
