param([string]$Out = "$PSScriptRoot\..\artifacts\panel.png", [switch]$NoOpen)
Add-Type -AssemblyName System.Drawing, System.Windows.Forms
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class SdW {
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
 [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
}
"@
[SdW]::SetProcessDPIAware() | Out-Null
if (-not $NoOpen) {
  $h = [SdW]::FindWindowW("SoundDeck.TrayHost", [NullString]::Value)
  if ($h -eq [IntPtr]::Zero) { throw "tray host not found" }
  [SdW]::PostMessageW($h, 0x8000 + 42, [IntPtr]0, [IntPtr]0x0400) | Out-Null
  Start-Sleep -Milliseconds 1200
}
$s = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$w = [Math]::Min(1000, $s.Width); $hgt = [Math]::Min(1450, $s.Height)
$bmp = New-Object System.Drawing.Bitmap $w, $hgt
$g = [System.Drawing.Graphics]::FromImage($bmp)
$g.CopyFromScreen($s.Right - $w, $s.Bottom - $hgt, 0, 0, $bmp.Size)
$bmp.Save($Out)
$g.Dispose(); $bmp.Dispose()
$Out


