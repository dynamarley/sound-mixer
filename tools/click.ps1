param([int]$X,[int]$Y)
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class MC { [DllImport("user32.dll")] public static extern bool SetCursorPos(int x,int y);
 [DllImport("user32.dll")] public static extern void mouse_event(uint f,int x,int y,uint d,IntPtr e);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware(); }
"@
[MC]::SetProcessDPIAware()|Out-Null; [MC]::SetCursorPos($X,$Y)|Out-Null; [MC]::mouse_event(2,0,0,0,0); Start-Sleep -m 50; [MC]::mouse_event(4,0,0,0,0)
