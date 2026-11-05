Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class IconProbe {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode)]
    public struct SHFILEINFOW {
        public IntPtr hIcon;
        public int iIcon;
        public uint dwAttributes;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=260)] public string szDisplayName;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst=80)] public string szTypeName;
    }
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr SHGetFileInfoW(string path, uint attr, ref SHFILEINFOW sfi, uint cb, uint flags);
    [DllImport("shell32.dll", EntryPoint="SHGetFileInfoW", CharSet=CharSet.Unicode)]
    public static extern IntPtr SHGetFileInfoPidl(IntPtr pidl, uint attr, ref SHFILEINFOW sfi, uint cb, uint flags);
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    public static extern int SHParseDisplayName(string name, IntPtr bc, out IntPtr pidl, uint attr, out uint sfgao);
    [DllImport("shell32.dll")]
    public static extern void ILFree(IntPtr pidl);
    [DllImport("shell32.dll", CharSet=CharSet.Unicode)]
    public static extern IntPtr SHGetDesktopFolder(out IntPtr psf);
    [StructLayout(LayoutKind.Sequential)]
    public struct STRRET { public uint uType; public IntPtr u; }  // simplified
}
'@

$deskPath = [Environment]::GetFolderPath('Desktop')
$items = Get-ChildItem $deskPath | Select-Object -First 8
foreach ($i in $items) {
  $pidl = [IntPtr]::Zero; $sfgao = 0
  $hr = [IconProbe]::SHParseDisplayName($i.FullName, [IntPtr]::Zero, [ref]$pidl, 0, [ref]$sfgao)
  if ($hr -ne 0 -or $pidl -eq [IntPtr]::Zero) { ("{0,-30} PARSE FAIL hr=0x{1:X}" -f $i.Name, $hr); continue }
  $s = New-Object IconProbe+SHFILEINFOW
  $w = [System.Runtime.InteropServices.Marshal]::SizeOf([type][IconProbe+SHFILEINFOW])
  # SafeFileIcon equivalent: SHGFI_PIDL|SHGFI_ICON|SHGFI_LARGEICON = 0x8|0x100|0x0 ; overlay 0x800
  $r = [IconProbe]::SHGetFileInfoPidl($pidl, 0, [ref]$s, $w, (0x8 -bor 0x100 -bor 0x800))
  "{0,-30} ret=0x{1:X} hicon=0x{2:X} (with overlays)" -f $i.Name, $r, $s.hIcon.ToInt64()
  if ($r -eq 0 -or $s.hIcon -eq [IntPtr]::Zero) {
    $s2 = New-Object IconProbe+SHFILEINFOW
    $r2 = [IconProbe]::SHGetFileInfoPidl($pidl, 0, [ref]$s2, $w, (0x8 -bor 0x100))
    "  retry no overlays: ret=0x{0:X} hicon=0x{1:X}" -f $r2, $s2.hIcon.ToInt64()
  }
  [IconProbe]::ILFree($pidl) | Out-Null
}
# This PC / Recycle Bin style virtual items too
foreach ($v in @('::{20D04FE0-3AEA-1069-A2D8-08002B30309D}', '::{645FF040-5081-101B-9F08-00AA002F954E}')) {
  $pidl2 = [IntPtr]::Zero; $sfgao2 = 0
  $hr2 = [IconProbe]::SHParseDisplayName($v, [IntPtr]::Zero, [ref]$pidl2, 0, [ref]$sfgao2)
  if ($hr2 -eq 0 -and $pidl2 -ne [IntPtr]::Zero) {
    $s3 = New-Object IconProbe+SHFILEINFOW
    $w3 = [System.Runtime.InteropServices.Marshal]::SizeOf([type][IconProbe+SHFILEINFOW])
    $r3 = [IconProbe]::SHGetFileInfoPidl($pidl2, 0, [ref]$s3, $w3, (0x8 -bor 0x100))
    ("{0,-30} ret=0x{1:X} hicon=0x{2:X}" -f $v, $r3, $s3.hIcon.ToInt64())
    [IconProbe]::ILFree($pidl2) | Out-Null
  } else {("{0,-30} PARSE FAIL hr=0x{1:X}" -f $v, $hr2)}
}
