Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class RA {
    [DllImport("user32.dll")] public static extern IntPtr LoadIconW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] string name);
    [DllImport("user32.dll")] public static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr ic, int w, int hg, uint st, IntPtr f, uint flags);
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, uint wp, uint lp, uint flags, uint timeout, out IntPtr result);
}
'@
Add-Type -AssemblyName System.Drawing
function RenderIcon($ic, $name) {
  $bmp = New-Object System.Drawing.Bitmap 64,64
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.Clear([System.Drawing.Color]::FromArgb(40,40,40))
  $hdc = $g.GetHdc()
  [RA]::DrawIconEx($hdc, 0, 0, $ic, 64, 64, 0, [IntPtr]::Zero, 3) | Out-Null
  $g.ReleaseHdc($hdc)
  $p = "C:\Users\Administrator\Documents\StarDesktop\.freebuff\tmp\$name.png"
  $bmp.Save($p)
  $g.Dispose(); $bmp.Dispose()
  $p
}
# 1) classic generic application icon
$g1 = [RA]::LoadIconW([IntPtr]::Zero, 'IDI_APPLICATION')
RenderIcon $g1  'idi_application' | Out-Null
'IDI_APPLICATION rendered'
# 2) WM_GETICON (ICON_SMALL2) of specific windows
$found = @{}
[RA]::EnumWindows({ param($h,$l)
  if (-not [RA]::IsWindowVisible($h)) { return $true }
  $t = New-Object System.Text.StringBuilder 256
  [RA]::GetWindowTextW($h, $t, 256) > 0 | Out-Null
  $txt = $t.ToString()
  if ($txt.Length -gt 3 -and -not $found.ContainsKey($txt.Substring(0,20))) {
    $r = [IntPtr]::Zero
    if ([RA]::SendMessageTimeoutW($h, 0x7F, 2, 0, 0x2, 50, [ref]$r) -ne [IntPtr]::Zero -and $r -ne [IntPtr]::Zero) {
      $found['fp'] = $r; RenderIcon $r 'wmi_fp' | Out-Null; "FPilot WM_GETICON(2) handle=$r -> wmi_fp.png"
    }
  }
  if ($txt -match '^Control - File Explorer' -and -not $found.ContainsKey('ex')) {
    $r2 = [IntPtr]::Zero
    if ([RA]::SendMessageTimeoutW($h, 0x7F, 2, 0, 0x2, 50, [ref]$r2) -ne [IntPtr]::Zero -and $r2 -ne [IntPtr]::Zero) {
      $found['ex'] = $r2; RenderIcon $r2 'wmi_explorer' | Out-Null; "explorer WM_GETICON(2) handle=$r2 -> wmi_explorer.png"
    }
  }
  if ($txt -match "^Control Panel$" -and -not $found.ContainsKey('cp')) {
    $r3 = [IntPtr]::Zero
    if ([RA]::SendMessageTimeoutW($h, 0x7F, 2, 0, 0x2, 50, [ref]$r3) -ne [IntPtr]::Zero -and $r3 -ne [IntPtr]::Zero) {
      $found['cp'] = $r3; RenderIcon $r3 'wmi_cp' | Out-Null; "control panel WM_GETICON(2) handle=$r3 -> wmi_cp.png"
    }
  }
  $true
}, [IntPtr]::Zero) | Out-Null
'done'
