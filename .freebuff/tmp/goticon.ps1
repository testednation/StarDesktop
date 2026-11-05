Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class GI {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, uint wp, uint lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", EntryPoint="GetClassLongPtrW")] public static extern IntPtr GetClassLongPtrW(IntPtr h, int i);
    [DllImport("user32.dll")] public static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr ic, int w, int hg, uint st, IntPtr f, uint flags);
    public static string Pics = "";
}
'@
Add-Type -AssemblyName System.Drawing
function RenderIcon($ic, $name) {
  if ($ic -eq [IntPtr]::Zero) { ${"$name: null"}; return }
  $bmp = New-Object System.Drawing.Bitmap 64,64
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.Clear([System.Drawing.Color]::FromArgb(40,40,40))
  $hdc = $g.GetHdc()
  [GI]::DrawIconEx($hdc, 0, 0, $ic, 64, 64, 0, [IntPtr]::Zero, 3) | Out-Null
  $g.ReleaseHdc($hdc)
  $p = "C:\Users\Administrator\Documents\StarDesktop\.freebuff\tmp\$name.png"
  $bmp.Save($p)
  $g.Dispose(); $bmp.Dispose()
  ${"$name: handle=$ic -> rendered"}
}
[GI]::EnumWindows({ param($h,$l)
  if (-not [GI]::IsWindowVisible($h)) { return $true }
  $t = New-Object System.Text.StringBuilder 256
  [void][GI]::GetWindowTextW($h, $t, 256)
  $txt = $t.ToString()
  $wpid = 0; [void][GI]::GetWindowThreadProcessId($h, [ref]$wpid)
  $proc = try { (Get-Process -Id $wpid -ErrorAction Stop).ProcessName } catch { '?' }
  $tag = $null
  if ($proc -eq 'FPilot' -and $txt -match 'StarDesktop') { $tag = 'fpilot_star' }
  elseif ($proc -eq 'explorer' -and $txt -match 'File Explorer') { $tag = 'explorer_filex' }
  elseif ($proc -eq 'ConEmu64') { $tag = 'conemu' }
  if ($tag) {
    $r = [IntPtr]::Zero
    $s2 = [GI]::SendMessageTimeoutW($h, 0x7F, 2, 0, 0x2, 50, [ref]$r)
    if ($r -ne [IntPtr]::Zero -and $s2 -ne [IntPtr]::Zero) {
      RenderIcon $r "$tag`_small2" | Out-Null
      "$tag : WM_GETICON(ICON_SMALL2) handle=$r"
    } else {
      "$tag : WM_GETICON(ICON_SMALL2) returned $s2/$r"
      $big = [IntPtr]::Zero
      $s3 = [GI]::SendMessageTimeoutW($h, 0x7F, 1, 0, 0x2, 50, [ref]$big)
      if ($big -ne [IntPtr]::Zero -and $s3 -ne [IntPtr]::Zero) { RenderIcon $big "$tag`_big" | Out-Null; "$tag : WM_GETICON(ICON_BIG) handle=$big" }
    }
  }
  $true
}, [IntPtr]::Zero) | Out-Null
'done'
