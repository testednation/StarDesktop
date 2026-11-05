Add-Type @'
using System;
using System.Runtime.InteropServices;
public class Kbd {
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
    public const uint KEYUP = 2;
    public static void Tap(byte vk) { keybd_event(vk, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(60); keybd_event(vk, 0, KEYUP, UIntPtr.Zero); }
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
[Kbd]::Tap(0x5B)      # Win -> opens the shell's start menu
Start-Sleep -Milliseconds 1800
Shot 'C:/Users/Administrator/Documents/StarDesktop/.freebuff/tmp/start.png'
'Shot start.png'
Start-Sleep -Milliseconds 400
[Kbd]::Tap(0x1B)      # Esc closes
'closed'
