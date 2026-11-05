Add-Type @'
using System;
using System.Runtime.InteropServices;
public class RB {
    [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte sc, uint f, UIntPtr e);
    public const uint UP = 2;
    public static void Combo() {
        keybd_event(0x11,0,0,UIntPtr.Zero);   // Ctrl
        keybd_event(0x12,0,0,UIntPtr.Zero);   // Alt
        keybd_event(0x52,0,0,UIntPtr.Zero);   // R
        System.Threading.Thread.Sleep(80);
        keybd_event(0x52,0,UP,UIntPtr.Zero);
        keybd_event(0x12,0,UP,UIntPtr.Zero);
        keybd_event(0x11,0,UP,UIntPtr.Zero);
    }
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
[Rb]::Combo()
'restart combo sent'
Start-Sleep -Seconds 6
Get-Process StarDesktop -ErrorAction SilentlyContinue | Select-Object Id,StartTime | Format-Table | Out-String
Start-Sleep -Seconds 3
Shot 'C:/Users/Administrator/Documents/StarDesktop/.freebuff/tmp/afterrestart.png'
"screenshot saved"
