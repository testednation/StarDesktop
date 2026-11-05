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

function Probe($label, $path, $attr, $flags) {
  $s = New-Object IconProbe+SHFILEINFOW
  $r = [IconProbe]::SHGetFileInfoW($path, $attr, [ref]$s, $w, $flags)
  "{0,-28} ret=0x{1:X} hicon=0x{2:X}" -f $label, $r, $s.hIcon.ToInt64()
}

# 2.0 base sanity: notepad again
Probe 'notepad.exe absolute' 'C:\Windows\System32\notepad.exe' 0 (0x100)
Probe 'cmd.exe absolute' 'C:\Windows\System32\cmd.exe' 0 (0x100)

# extension-only variants (what ExtIconFor does): relative vs absolute-existing vs absolute-missing
Probe 'x.txt relative+UFA' 'x.txt' 0x80 (0x100 -bor 0x400)
Probe 'C:\x.txt missing+UFA' 'C:\x.txt' 0x80 (0x100 -bor 0x400)
$probe = Join-Path ([Environment]::GetFolderPath('Desktop')) 'iconprobe-test.txt'
Set-Content -Path $probe -Value 'probe'
Probe 'existing txt absolute' $probe 0 (0x100)
Probe 'existing txt abs+UFA' $probe 0x80 (0x100 -bor 0x400)

# other extensions via UFA on a missing absolute path
Probe '.docx missing+UFA' 'C:\x.docx' 0x80 (0x100 -bor 0x400)
Probe '.png missing+UFA' 'C:\x.png' 0x80 (0x100 -bor 0x400)

# a shortcut on the desktop (lnk target resolution used by the start menu)
$lnk = Get-ChildItem ([Environment]::GetFolderPath('Desktop')) -Filter *.lnk | Select-Object -First 1
if ($lnk) { Probe ('.lnk real: ' + $lnk.Name) $lnk.FullName 0 (0x100) }

# per-user icon HKCR keys present?
$keys = @('.txt','.docx','.png','.lnk','.exe')
foreach ($k in $keys) {
  $ok = (Test-Path ("HKLM:\SOFTWARE\Classes\" + $k)) -and (Test-Path ("HKCU:\SOFTWARE\Classes\" + $k))
  $p1 = (Get-ItemProperty ("HKLM:\SOFTWARE\Classes\" + $k) -ErrorAction SilentlyContinue).'(default)'
  $p2 = (Get-ItemProperty ("HKCU:\SOFTWARE\Classes\" + $k) -ErrorAction SilentlyContinue).'(default)'
  "{0,-6} HKLM def='{1}' HKCU def='{2}'" -f $k, $p1, $p2
}
# user classes shell icons
$shellicons = Get-ItemProperty 'HKCU:\SOFTWARE\Classes\Software\Microsoft\Windows\CurrentVersion\Explorer\Shell Icons' -ErrorAction SilentlyContinue
"ShellIcons overlay present: " + ($null -ne $shellicons)

Remove-Item $probe -ErrorAction SilentlyContinue
