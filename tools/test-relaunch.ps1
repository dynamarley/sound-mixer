Add-Type -AssemblyName System.Windows.Forms
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices;
public static class T {
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string c, string t);
 [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
 public delegate bool EP(IntPtr h, IntPtr l);
 [DllImport("user32.dll")] public static extern bool EnumWindows(EP cb, IntPtr l);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
 [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
 public static IntPtr Panel(uint pid){ IntPtr r=IntPtr.Zero; EnumWindows((h,l)=>{uint p; GetWindowThreadProcessId(h,out p); var sb=new StringBuilder(256); GetClassNameW(h,sb,256); if(p==pid && sb.ToString()=="WinUIDesktopWin32WindowClass"){r=h;return false;} return true;},IntPtr.Zero); return r; }
}
"@
function Proc { Get-Process SoundDeck -EA 0 }
function State($tag){ $p=Proc; if(-not $p){ "$tag : process yok"; return }; $w=[T]::Panel([uint32]$p[0].Id); "$tag : pid=$(($p|% Id) -join ',') panelVisible=$([T]::IsWindowVisible($w))" }
$launch={ Start-Process explorer.exe 'shell:AppsFolder\SoundDeck_gq9v45z11pcdj!App'; Start-Sleep 3 }
State 'baslangic'
$w=[T]::Panel([uint32](Proc)[0].Id); [T]::PostMessageW($w,0x10,0,0)|Out-Null; Start-Sleep 1; State 'X/WM_CLOSE sonrasi'
& $launch; State 'ikinci acilis'
$w=[T]::Panel([uint32](Proc)[0].Id); [T]::PostMessageW($w,0x10,0,0)|Out-Null; Start-Sleep 1
$h=[T]::FindWindowW('SoundDeck.TrayHost',[NullString]::Value); [T]::PostMessageW($h,0x8000+42,0,0x0202)|Out-Null; Start-Sleep 1; State 'kapat + tepsi tiklama'
$h=[T]::FindWindowW('SoundDeck.TrayHost',[NullString]::Value); [T]::PostMessageW($h,0x8000+42,0,0x007B)|Out-Null; Start-Sleep 1
[System.Windows.Forms.SendKeys]::SendWait('{UP}'); Start-Sleep -m 300; [System.Windows.Forms.SendKeys]::SendWait('{ENTER}'); Start-Sleep 3; State 'Cikis sonrasi'
& $launch; State 'Cikistan sonra yeniden acilis'

