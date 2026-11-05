Add-Type @'
using System;
using System.Runtime.InteropServices;
public class PC {
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint d, UIntPtr e);
}
'@
Add-Type -AssemblyName System.Drawing
function Shot($p) {
  $m = New-Object System.Drawing.Size(1920,1080)
  $b = New-Object System.Drawing.Bitmap 1920,1080
  $g = [System.Drawing.Graphics]::FromImage($b)
  $g.CopyFromScreen(0,0,0,0,$m)
  $b.Save($p)
  $g.Dispose(); $b.Dispose()
}
function Page($idx, $name) {
  $x = 118 + 24 * ($idx - 1)
  [PC]::SetCursorPos($x, 1040) | Out-Null
  Start-Sleep -Milliseconds 250
  [PC]::mouse_event(2,0,0,0,[UIntPtr]::Zero)
  Start-Sleep -Milliseconds 60
  [PC]::mouse_event(4,0,0,0,[UIntPtr]::Zero)
  Start-Sleep -Milliseconds 1200
  Shot "C:/Users/Administrator/Documents/StarDesktop/.freebuff/tmp/page$name.png"
}
Page 2 'two'
Page 3 'three'
Page 4 'four'
Page 1 'one'
'pages done'
