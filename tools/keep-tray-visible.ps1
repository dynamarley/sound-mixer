# Windows stores "show this icon on the taskbar" per executable path. Every MSIX
# version installs to a new folder, so each update gets a fresh entry that starts
# hidden in the overflow. This copies the latest earlier choice (default: shown)
# to the running version and removes entries of versions that no longer exist.
# Runs outside the package: packaged apps cannot write this key (HKCU writes are
# virtualized), so package-msix.ps1 -Install calls it after launching SoundDeck.
param([int]$TimeoutSeconds = 15)
$ErrorActionPreference = 'Stop'
$key = 'HKCU:\Control Panel\NotifyIconSettings'
$package = Get-AppxPackage -Name SoundDeck | Sort-Object Version -Descending | Select-Object -First 1
if (-not $package) { return }
$currentFolder = "\$(Split-Path $package.InstallLocation -Leaf)\"

$deadline = (Get-Date).AddSeconds($TimeoutSeconds)
do {
  $entries = @(Get-ChildItem $key | ForEach-Object {
      $p = Get-ItemProperty $_.PSPath
      if ("$($p.ExecutablePath)" -like '*\SoundDeck_*\SoundDeck.exe') {
        [pscustomobject]@{ Key = $_; Path = $p.ExecutablePath; Promoted = $p.IsPromoted }
      }
    })
  $mine = $entries | Where-Object { $_.Path -like "*$currentFolder*" } | Select-Object -First 1
  if (-not $mine) { Start-Sleep -Milliseconds 500 }
} while (-not $mine -and (Get-Date) -lt $deadline)
if (-not $mine) { Write-Warning 'SoundDeck tray icon entry not found yet.'; return }

$older = $entries | Where-Object { $_ -ne $mine }
$choice = 1
$decided = $older | Where-Object { $null -ne $_.Promoted } | Sort-Object { [version]($_.Path -replace '.*SoundDeck_([\d.]+)_.*', '$1') } -Descending | Select-Object -First 1
if ($decided) { $choice = [int]$decided.Promoted }
if ($null -eq $mine.Promoted) {
  Set-ItemProperty $mine.Key.PSPath -Name IsPromoted -Value $choice -Type DWord
}
foreach ($entry in $older) { Remove-Item $entry.Key.PSPath -Recurse -Force }
"Tray icon: $(if ($choice) { 'shown' } else { 'hidden' }) ($($older.Count) old entries removed)"
