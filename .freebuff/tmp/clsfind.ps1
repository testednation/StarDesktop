Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class CW {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern int GetClassNameW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    public static string Report(uint[] targets) {
        var lines = new System.Collections.Generic.List<string>();
        EnumWindows((h, l) => {
            uint pid; GetWindowThreadProcessId(h, out pid);
            foreach (uint t in targets) if (t == pid) {
                var c = new StringBuilder(128); GetClassNameW(h, c, 128);
                lines.Add(String.Format("pid={0} hwnd=0x{1:X} vis={2} cls={3}", pid, h.ToInt64(), IsWindowVisible(h), c.ToString()));
            }
            return true;
        }, IntPtr.Zero);
        return String.Join("\n", lines);
    }
}
'@
$ids = (Get-Process StarDesktop).Id
[CW]::Report([uint32[]]$ids)
