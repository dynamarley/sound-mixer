param([int]$X1,[int]$Y1,[int]$X2,[int]$Y2)
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class DR2 {
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int x,int y,int d,IntPtr e);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i); }
"@
[DR2]::SetProcessDPIAware()|Out-Null
$sw=[DR2]::GetSystemMetrics(0); $sh=[DR2]::GetSystemMetrics(1)
function MoveMouse($x,$y){ [DR2]::mouse_event(0x8001,[int]($x*65535/($sw-1)),[int]($y*65535/($sh-1)),0,[IntPtr]::Zero) }
MoveMouse $X1 $Y1; Start-Sleep -m 400
[DR2]::mouse_event(0x0002,0,0,0,[IntPtr]::Zero); Start-Sleep -m 500
for($i=1;$i -le 40;$i++){ MoveMouse ($X1+($X2-$X1)*$i/40) ($Y1+($Y2-$Y1)*$i/40); Start-Sleep -m 30 }
Start-Sleep -m 500
[DR2]::mouse_event(0x0004,0,0,0,[IntPtr]::Zero); Start-Sleep -m 400
MoveMouse $X2 ($Y2-300)

