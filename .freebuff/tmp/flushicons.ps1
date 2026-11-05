$post = @'
using System;
using System.Runtime.InteropServices;
public class IPost {
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint msg, UIntPtr wp, IntPtr lp);
}
'@
Add-Type -TypeDefinition $post
$h = [IPost]::FindWindowW('StarDesktopTaskbar', $null)
"taskbar hwnd: $h"
if ($h -ne [IntPtr]::Zero) {
  $ok = [IPost]::PostMessageW($h, 0x8033, [UIntPtr]::Zero, [IntPtr]::Zero)   # WM_APP(0x8000)+51
  "posted WM_APP_ICONCACHE: $ok"
}
