Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;

public class TaskMirror {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h, uint cmd);
    [DllImport("user32.dll")] public static extern IntPtr GetWindowLongPtrW(IntPtr h, int i);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, uint wp, uint lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", EntryPoint="GetClassLongPtrW", SetLastError=true)] public static extern IntPtr GetClassLongPtrW(IntPtr h, int i);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr OpenProcess(uint a, bool inh, uint pid);
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] public static extern bool QueryFullProcessImageNameW(IntPtr ph, uint f, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, ref uint n);
    [DllImport("kernel32.dll")] public static extern bool CloseHandle(IntPtr h);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int attr, out int v, int cb);

    public const uint GW_OWNER = 4;
    public const int GWL_EXSTYLE = -20;
    public const int GCLP_HICONSM = -34;
    public const int GCLP_HICON = -14;

    public static string Report() {
        var lines = new System.Collections.Generic.List<string>();
        EnumWindows((h, l) => {
            if (!IsWindowVisible(h)) return true;
            if (GetWindow(h, GW_OWNER) != IntPtr.Zero) return true;
            long ex = GetWindowLongPtrW(h, GWL_EXSTYLE).ToInt64();
            if ((ex & 0x80) != 0) return true;              // WS_EX_TOOLWINDOW
            int cloaked; DwmGetWindowAttribute(h, 14, out cloaked, 4); if (cloaked != 0) return true;
            var t = new StringBuilder(256); GetWindowTextW(h, t, 256);
            if (t.Length < 2) return true;
            uint pid; GetWindowThreadProcessId(h, out pid);
            string exe = "";
            IntPtr ph = OpenProcess(0x1000, false, pid);
            if (ph != IntPtr.Zero) { var b = new System.Text.StringBuilder(1024); uint n = 1024; if (QueryFullProcessImageNameW(ph, 0, b, ref n)) exe = b.ToString(); CloseHandle(ph); }
            IntPtr r;
            bool s2 = SendMessageTimeoutW(h, 0x7F, 2, 0, 0x2, 30, out r) != IntPtr.Zero && r != IntPtr.Zero;
            bool big = SendMessageTimeoutW(h, 0x7F, 1, 0, 0x2, 30, out r) != IntPtr.Zero && r != IntPtr.Zero;
            bool cls = GetClassLongPtrW(h, GCLP_HICONSM) != IntPtr.Zero || GetClassLongPtrW(h, GCLP_HICON) != IntPtr.Zero;
            lines.Add(String.Format("{0,-40} cls={1,-22} S2={2} BIG={3} classIcon={4} text={5}", System.IO.Path.GetFileName(exe), "", s2 ? "Y" : "n", big ? "Y" : "n", cls ? "Y" : "n", t.ToString().Substring(0, Math.Min(46, t.Length))));
            return true;
        }, IntPtr.Zero);
        lines.Sort();
        return String.Join("\n", lines);
    }
}
'@
[TaskMirror]::Report()
