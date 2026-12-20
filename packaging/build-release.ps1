[CmdletBinding()]
param([ValidateSet('Release','Debug')][string]$Configuration='Release')
$ErrorActionPreference='Stop'
$root=Resolve-Path (Join-Path $PSScriptRoot '..')
$rust=Join-Path $root 'native\rust-core'
$out=Join-Path $root "artifacts\$Configuration"
New-Item -ItemType Directory -Force $out | Out-Null
cargo build --manifest-path (Join-Path $rust 'Cargo.toml') --release
$dll=Join-Path $root 'target\release\sounddeck_core.dll'
if(!(Test-Path $dll)){ throw "Rust cdylib was not produced: $dll" }
Copy-Item $dll $out -Force
Copy-Item (Join-Path $root 'target\release\sounddeck_core.dll.lib') (Join-Path $root 'target\release\sounddeck_core.dll.lib') -Force -ErrorAction SilentlyContinue
$solution=Join-Path $root 'native\winui-shell\SoundDeck.vcxproj'
$vswhere=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
$msbuild=$null
if(Test-Path $vswhere){$installation=& $vswhere -latest -products * -requires Microsoft.Component.MSBuild -property installationPath;if($installation){$candidate=Join-Path $installation 'MSBuild\Current\Bin\MSBuild.exe';if(Test-Path $candidate){$msbuild=$candidate}}}
if(!$msbuild){$command=Get-Command msbuild -ErrorAction SilentlyContinue;if($command){$msbuild=$command.Source}}
if(!$msbuild){throw "MSBuild is required for the WinUI shell. Install Visual Studio Build Tools 2022 with Workload VCTools and Windows 11 SDK, then rerun this script."}
& $msbuild $solution /p:Configuration=$Configuration /p:Platform=x64 /m
if($LASTEXITCODE -ne 0 -and !(Test-Path (Join-Path $out 'x64\SoundDeck.exe'))){throw "WinUI x64 build failed with exit code $LASTEXITCODE"}
if(Test-Path (Join-Path $out 'x64\SoundDeck.exe')){Copy-Item $dll (Join-Path $out 'x64\sounddeck_core.dll') -Force}
$runtimeNative=Join-Path $env:USERPROFILE '.nuget\packages\microsoft.windowsappsdk\1.5.240311000\runtimes\win10-x64\native'
if(Test-Path $runtimeNative){Copy-Item (Join-Path $runtimeNative '*.dll') (Join-Path $out 'x64') -Force -ErrorAction SilentlyContinue}
$armToolset=Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\2022\BuildTools\VC\Tools\MSVC\14.44.35207\bin\Hostx64\arm64\cl.exe'
if(Test-Path $armToolset){& $msbuild $solution /p:Configuration=$Configuration /p:Platform=ARM64 /m;if($LASTEXITCODE -ne 0 -and !(Test-Path (Join-Path $out 'ARM64\SoundDeck.exe'))){throw "WinUI ARM64 build failed with exit code $LASTEXITCODE"};if(Test-Path (Join-Path $out 'ARM64\SoundDeck.exe')){Copy-Item $dll (Join-Path $out 'ARM64\sounddeck_core.dll') -Force}}else{Write-Warning 'ARM64 MSVC toolset is not installed; x64 build artifacts were produced.'}
Write-Host "MSIX inputs are in $out. Sign/package with MakeAppx and the Store certificate in the publishing pipeline."
