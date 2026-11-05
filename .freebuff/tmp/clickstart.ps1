Add-Type @'
using System;
using System.Runtime.InteropServices;
public class Click {
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, uint data, UIntPtr ex);
    public const uint DOWN = 2, UP = 4;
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
[Click]::SetCursorPos(56,1055)
Start-Sleep -Milliseconds 300
[Click]::mouse_event([Click]::DOWN,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 60
[Click]::mouse_event([Click]::UP,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 1800
Shot 'C:/Users/Administrator/Documents/StarDesktop/.freebuff/tmp/menushot1.png'
Start-Sleep -Milliseconds 300
# close: click the same spot again (start toggles closed) then Esc
[Click]::SetCursorPos(56,1055)
[Click]::mouse_event([Click]::DOWN,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 60
[Click]::mouse_event([Click]::UP,0,0,0,[UIntPtr]::Zero)
Start-Sleep -Milliseconds 400
Add-Type @'
using System;using System.Runtime.InteropServices;
public class K { [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte s, uint f, UIntPtr e); }
'@ ; [K]::keybd_event(0x1B,0,0,[UIntPtr]::Zero); [K]::keybd_event(0x1B,0,2,[UIntPtr]::Zero)
'done'
