Add-Type @'
using System;
using System.Runtime.InteropServices;

public static class Raster {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    public struct SHFILEINFOW { public IntPtr hIcon; public int iIcon; public uint dwAttributes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=260)] public string szDisplayName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=80)] public string szTypeName; }
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr SHGetFileInfoW(string path, uint attr, ref SHFILEINFOW sfi, uint cb, uint flags);
    [DllImport("user32.dll")] public static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr h, int w, int hgt, uint step, IntPtr f, uint flags);
    [DllImport("user32.dll")] public static extern bool DestroyIcon(IntPtr h);
}
'@
Add-Type -AssemblyName System.Drawing
$w = [System.Runtime.InteropServices.Marshal]::SizeOf([type][Raster+SHFILEINFOW])
$dir = 'C:\Users\Administrator\Documents\StarDesktop\.freebuff\tmp'
foreach ($p in @('C:\Windows\explorer.exe','C:\Windows\SYSTEM32\cmd.exe','C:\Windows\SYSTEM32\notepad.exe')) {
  $s = New-Object Raster+SHFILEINFOW
  $r = [Raster]::SHGetFileInfoW($p, 0, [ref]$s, $w, 0x100)   # SHGFI_ICON small
  if ($r -eq 0 -or $s.hIcon -eq [IntPtr]::Zero) { "$p  FAILED"; continue }
  $bmp = New-Object System.Drawing.Bitmap 64,64
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.Clear([System.Drawing.Color]::FromArgb(40,40,40))
  $g.InterpolationMode = 'HighQualityBicubic'
  $hdc = $g.GetHdc()
  [Raster]::DrawIconEx($hdc, 0, 0, $s.hIcon, 64, 64, 0, [IntPtr]::Zero, 3) | Out-Null
  $g.ReleaseHdc($hdc)
  $name = [IO.Path]::GetFileNameWithoutExtension($p)
  $bmp.Save("$dir\ic_$name.png")
  $g.Dispose(); $bmp.Dispose()
  "$p  ret=$r drew -> ic_$name.png"
}
