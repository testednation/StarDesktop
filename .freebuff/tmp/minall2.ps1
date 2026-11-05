Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class MN {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint c);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
}
'@
[MN]::EnumWindows({ param($h,$l)
  if (-not [MN]::IsWindowVisible($h)) { return $true }
  if ([MN]::GetWindow($h, 4) -ne [IntPtr]::Zero) { return $true }
  $t = New-Object System.Text.StringBuilder 256
  [void][MN]::GetWindowTextW($h, $t, 256)
  $txt = $t.ToString()
  if ($txt.Length -lt 2) { return $true }
  # skip the shell windows and fullscreen-irrelevant ones
  if ($txt -match 'StarDesktop|Freebuff|Windows PowerShell|Windows Input') { return $true }
  [MN]::ShowWindow($h, 6) | Out-Null   # SW_MINIMIZE
  return $true
}, [IntPtr]::Zero) | Out-Null
'done'
Add-Type -AssemblyName System.Drawing
Start-Sleep -Milliseconds 2500
$m = New-Object System.Drawing.Size(1920,1080)
$b = New-Object System.Drawing.Bitmap 1920,1080
$g = [System.Drawing.Graphics]::FromImage($b)
$g.CopyFromScreen(0,0,0,0,$m)
$b.Save('C:/Users/Administrator/Documents/StarDesktop/.freebuff/tmp/deskempty.png')
'..' + 'shot saved: deskempty.png'
