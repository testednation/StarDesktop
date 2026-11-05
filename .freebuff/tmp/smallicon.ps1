Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class SM {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    public struct SHFILEINFOW { public IntPtr hIcon; public int iIcon; public uint dwAttributes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=260)] public string szDisplayName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=80)] public string szTypeName; }
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr SHGetFileInfoW(string path, uint attr, ref SHFILEINFOW sfi, uint cb, uint flags);
    [DllImport("user32.dll")] public static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr ic, int w, int hg, uint st, IntPtr f, uint flags);
}
'@
Add-Type -AssemblyName System.Drawing
$w = [System.Runtime.InteropServices.Marshal]::SizeOf([type][SM+SHFILEINFOW])
# SHGFI_ICON=0x100, SHGFI_SMALLICON=0x1, SHGFI_LARGEICON=0x0
foreach ($p in @('C:\Windows\explorer.exe','C:\Windows\SYSTEM32\cmd.exe','C:\Windows\SYSTEM32\notepad.exe')) {
  $s = New-Object SM+SHFILEINFOW
  $r1 = [SM]::SHGetFileInfoW($p, 0, [ref]$s, $w, (0x100 -bor 0x1))    # small 16px like the pins ask
  $s2 = New-Object SM+SHFILEINFOW
  $r2 = [SM]::SHGetFileInfoW($p, 0, [ref]$s2, $w, 0x100)              # default large 32px
  $nm = [IO.Path]::GetFileNameWithoutExtension($p)
  foreach ($pair in @(@('small',$r1,$s),@('large',$r2,$s2))) {
    $kind = $pair[0]; $r = $pair[1]; $ss = $pair[2]
    if ($r -eq 0 -or $ss.hIcon -eq [IntPtr]::Zero) { "{0} {1}: ret=0 (no icon)" -f $nm, $kind; continue }
    $bmp = New-Object System.Drawing.Bitmap 64,64
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.Clear([System.Drawing.Color]::FromArgb(40,40,40))
    $g.InterpolationMode = 'NearestNeighbor'
    $hdc = $g.GetHdc()
    [SM]::DrawIconEx($hdc, 0, 0, $ss.hIcon, 64, 64, 0, [IntPtr]::Zero, 3) | Out-Null
    $g.ReleaseHdc($hdc)
    $bmp.Save((Join-Path 'C:\Users\Administrator\Documents\StarDesktop\.freebuff\tmp' ("sm_" + $nm + "_" + $kind + ".png")))
    $g.Dispose(); $bmp.Dispose()
    "{0} {1}: ret=1 hicon=0x{2:X} -> rendered" -f $nm, $kind, $ss.hIcon.ToInt64()
  }
}
