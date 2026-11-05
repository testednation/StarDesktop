Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
using System.Collections.Generic;

public class WinEnum {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern int GetClassNameW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, uint wp, uint lp, uint flags, uint timeout, out IntPtr result);

    public static string Report() {
        var outp = new List<string>();
        EnumWindows((h, l) => {
            if (!IsWindowVisible(h)) return true;
            var t = new StringBuilder(256); GetWindowTextW(h, t, 256);
            if (t.Length == 0) return true;
            var c = new StringBuilder(256); GetClassNameW(h, c, 256);
            uint pid; GetWindowThreadProcessId(h, out pid);
            // owner check: owned windows (dialogs) sit above their owner
            IntPtr ow = GetWindow(h, 4); // GWL_HWNDOWNER is -8 via GetWindowLong; use GetWindow(GW_OWNER=4)
            bool topOwner = ow == IntPtr.Zero;
            // WM_GETICON probe like WindowIcon(): ICON_SMALL2=2, ICON_BIG=1
            IntPtr r;
            bool hasIcon2 = SendMessageTimeoutW(h, 0x7F, 2, 0, 0x2, 40, out r) != IntPtr.Zero && r != IntPtr.Zero;
            bool hasIcon1 = SendMessageTimeoutW(h, 0x7F, 1, 0, 0x2, 40, out r) != IntPtr.Zero && r != IntPtr.Zero;
            outp.Add(String.Format("pid={0,6} cls={1,-28} icon:{2}{3} owner={4} text={5}", pid, c, hasIcon2 ? "S2" : "--", hasIcon1 ? "/BIG" : "/---", topOwner ? "none" : "owned", t.ToString().Substring(0, Math.Min(60, t.Length))));
            return true;
        }, IntPtr.Zero);
        return String.Join("\n", outp);
    }
}
'@

[System.Reflection.Assembly]::LoadWithPartialName('System.Diagnostics') | Out-Null
$procs = @{}
Get-Process | ForEach-Object { $procs[[uint32]$_.Id] = $_.ProcessName }

[WinEnum]::Report() -split "`n" | ForEach-Object {
  if ($_ -match 'pid=\s*(\d+)') {
    $p = [uint32]$Matches[1]
    $n = $procs[$p]
    "$_  [proc=$n]"
  } else { $_ }
} | Sort-Object
