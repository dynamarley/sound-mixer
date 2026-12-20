param([int]$X,[int]$Y,[int]$Delta=-120,[int]$Count=5)
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class MW { [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int x,int y,int d,IntPtr e);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }
"@
[MW]::SetProcessDPIAware()|Out-Null; [MW]::SetCursorPos($X,$Y)|Out-Null; Start-Sleep -m 200
foreach($i in 1..$Count){ [MW]::mouse_event(0x0800,0,0,$Delta,0); Start-Sleep -m 120 }
