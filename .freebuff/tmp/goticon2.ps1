Add-Type @'
using System;
using System.Text;
using System.Runtime.InteropServices;
public class GI2 {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern int GetWindowTextW(IntPtr h, [MarshalAs(UnmanagedType.LPWStr)] StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr SendMessageTimeoutW(IntPtr h, uint msg, uint wp, uint lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll", EntryPoint="GetClassLongPtrW")] public static extern IntPtr GetClassLongPtrW(IntPtr h, int i);

    public static string Scan() {
        var hits = new StringBuilder();
        EnumWindows((h, l) => {
            if (!IsWindowVisible(h)) return true;
            var t = new StringBuilder(256); GetWindowTextW(h, t, 256);
            string txt = t.ToString();
            bool want = false; string tag = "";
            if (txt.StartsWith("StarDesktop (Documents")) { want = true; tag = "fpilot_star"; }
            else if (txt.StartsWith("Control - File Explorer")) { want = true; tag = "explorer_filex"; }
            else if (txt.StartsWith("Cmder")) { want = true; tag = "conemu"; }
            if (!want) return true;
            uint pid; GetWindowThreadProcessId(h, out pid);
            IntPtr r = IntPtr.Zero, big = IntPtr.Zero;
            SendMessageTimeoutW(h, 0x7F, 2, 0, 0x2, 50, out r);
            SendMessageTimeoutW(h, 0x7F, 1, 0, 0x2, 50, out big);
            IntPtr clsS = GetClassLongPtrW(h, -34), clsB = GetClassLongPtrW(h, -14);
            hits.Append(String.Format("{0}|pid={1}|s2=0x{2:X}|big=0x{3:X}|clsS=0x{4:X}|clsB=0x{5:X}|{6}\n", tag, pid, r.ToInt64(), big.ToInt64(), clsS.ToInt64(), clsB.ToInt64(), txt.Substring(0, Math.Min(40, txt.Length))));
            return true;
        }, IntPtr.Zero);
        return hits.ToString();
    }
}
'@
$lines = [GI2]::Scan() -split "`n" | Where-Object { $_ }
Add-Type @'
using System;using System.Runtime.InteropServices;
public class RA { [DllImport("user32.dll")] public static extern bool DrawIconEx(IntPtr hdc, int x, int y, IntPtr ic, int w, int hg, uint st, IntPtr f, uint flags); }
'@
Add-Type -AssemblyName System.Drawing
foreach ($l in $lines) {
  $parts = $l -split '\|'
  $tag = $parts[0]
  if (-not $tag) { continue }
  "RAW: $l"
  foreach ($i in @(2,3,4,5)) {
    $hex = ($parts[$i] -split '=')[1]
    $val = [int64]$hex
    if ($val -ne 0) {
      $idx = $i - 2
      $nm = @('small2','big','clsS','clsB')[$idx]
      $bmp = New-Object System.Drawing.Bitmap 48,48
      $g = [System.Drawing.Graphics]::FromImage($bmp)
      $g.Clear([System.Drawing.Color]::FromArgb(40,40,40))
      $hdc = $g.GetHdc()
      $ok2 = [RA]::DrawIconEx($hdc, 0, 0, [IntPtr]$val, 48, 48, 0, [IntPtr]::Zero, 3)
      $g.ReleaseHdc($hdc)
      $bmp.Save("C:\Users\Administrator\Documents\StarDesktop\.freebuff\tmp\got_${tag}_$nm.png")
      $g.Dispose(); $bmp.Dispose()
      ("  " + $tag + "/" + $nm + " handle=0x{0:X} drew=" + $ok2) -f $val
    }
  }
}
'done'
