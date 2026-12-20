param([int]$X=2250,[int]$Y=1100)
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class T2 { [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
[DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
[DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(POINT p);
[DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
[DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
[StructLayout(LayoutKind.Sequential)] public struct POINT { public int X; public int Y; } }
"@
[T2]::SetProcessDPIAware() | Out-Null
function Pos { $p=Get-Process SoundDeck|select -First 1; $c=New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ProcessIdProperty,$p.Id)
 $w=[System.Windows.Automation.AutomationElement]::RootElement.FindFirst('Children',$c); if(-not $w){return "nowin"}
 $sv=$w.FindFirst('Descendants',(New-Object System.Windows.Automation.PropertyCondition([System.Windows.Automation.AutomationElement]::ClassNameProperty,'ScrollViewer')))
 $sp=$sv.GetCurrentPattern([System.Windows.Automation.ScrollPattern]::Pattern); "pos=$($sp.Current.VerticalScrollPercent)" }
$fp=0; [T2]::GetWindowThreadProcessId([T2]::GetForegroundWindow(),[ref]$fp)|Out-Null
"fg pid=$fp sd=$((Get-Process SoundDeck).Id)"
$pt=New-Object T2+POINT; $pt.X=$X; $pt.Y=$Y; $h=[T2]::WindowFromPoint($pt); $sb=New-Object Text.StringBuilder 256; [T2]::GetClassName($h,$sb,256)|Out-Null; $hp=0; [T2]::GetWindowThreadProcessId($h,[ref]$hp)|Out-Null
"under cursor: $sb pid=$hp"
Pos
& "$PSScriptRoot\..\tools\wheel.ps1" -X $X -Y $Y -Count 5
Start-Sleep -m 300
Pos
