# quick Windows-side icon extraction probe (no compiler needed)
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
}
'@

$w = [System.Runtime.InteropServices.Marshal]::SizeOf([type][IconProbe+SHFILEINFOW])

$sfi1 = New-Object IconProbe+SHFILEINFOW
$r1 = [IconProbe]::SHGetFileInfoW('x.txt', 0x80, [ref]$sfi1, $w, (0x100 -bor 0x400))
"ext txt (ext-only): ret=0x{0:X} hicon=0x{1:X}" -f $r1, $sfi1.hIcon.ToInt64()

$sfi2 = New-Object IconProbe+SHFILEINFOW
$r2 = [IconProbe]::SHGetFileInfoW('C:\Windows\System32\notepad.exe', 0, [ref]$sfi2, $w, 0x100)
"notepad large: ret=0x{0:X} hicon=0x{1:X}" -f $r2, $sfi2.hIcon.ToInt64()

$sfi3 = New-Object IconProbe+SHFILEINFOW
$r3 = [IconProbe]::SHGetFileInfoW('C:\Program Files\StarDesktop\StarDesktop.exe', 0, [ref]$sfi3, $w, 0x100)
"stardesktop large: ret=0x{0:X} hicon=0x{1:X}" -f $r3, $sfi3.hIcon.ToInt64()

try {
  $ic = [System.Drawing.Icon]::ExtractAssociatedIcon("C:\Windows\System32\notepad.exe")
  if ($ic) { "net extract: ok $($ic.Width)x$($ic.Height)" } else { "net extract: null" }
} catch { "net extract FAILED: $($_.Exception.Message)" }

try { "desktop folder: " + [Environment]::GetFolderPath('Desktop') } catch { "desktop folder FAILED: $($_.Exception.Message)" }

$vf = New-Object -ComObject Shell.Application
try { $n = ($vf.NameSpace([Environment]::GetFolderPath('Desktop'))).Items().Count; "shell desktop items: $n" } catch { "shell COM FAILED: $($_.Exception.Message)" }
