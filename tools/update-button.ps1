# Test helper: lists the open panel's buttons, saves its picture (-Out) and presses Update (-Invoke).
param([string]$Out,[switch]$Invoke)
Add-Type -AssemblyName System.Drawing, UIAutomationClient, UIAutomationTypes
Add-Type @"
using System; using System.Text; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class Q { [StructLayout(LayoutKind.Sequential)] public struct R { public int l,t,r,b; }
 delegate bool P(IntPtr h, IntPtr l);
 [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, P cb, IntPtr l);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
 [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint f);
 [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
 public static List<string> Kids(IntPtr h){ var r=new List<string>(); EnumChildWindows(h,(c,l)=>{var s=new StringBuilder(200);GetClassNameW(c,s,200);r.Add(c.ToInt64()+"|"+s);return true;},IntPtr.Zero); return r; } }
"@
[Q]::SetProcessDPIAware()|Out-Null
$h=[Q]::FindWindowW('WinUIDesktopWin32WindowClass','Sound Mixer'); $r=New-Object Q+R; [Q]::GetWindowRect($h,[ref]$r)|Out-Null
if ($Out) { $b=New-Object Drawing.Bitmap ($r.r-$r.l),($r.b-$r.t); $g=[Drawing.Graphics]::FromImage($b); $dc=$g.GetHdc(); "print: $([Q]::PrintWindow($h,$dc,2))"; $g.ReleaseHdc($dc); $b.Save($Out); $g.Dispose(); $b.Dispose() }
foreach ($k in [Q]::Kids($h)) { $k
 $root=[Windows.Automation.AutomationElement]::FromHandle([IntPtr][int64]$k.Split('|')[0])
 foreach ($e in $root.FindAll('Descendants',[Windows.Automation.Condition]::TrueCondition)) {
  if ($e.Current.ControlType.ProgrammaticName -eq 'ControlType.Button') { "  $($e.Current.AutomationId) | $($e.Current.Name) | enabled=$($e.Current.IsEnabled)"
   if ($Invoke -and $e.Current.AutomationId -eq 'UpdateButton') { $e.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke(); '  INVOKED'; exit } } } }