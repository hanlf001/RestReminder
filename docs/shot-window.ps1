param(
    [string]$TitlePart = "备份与恢复",
    [string]$Out = (Join-Path (Split-Path -Parent $PSScriptRoot) "docs\backup-dialog.png")
)
Add-Type -AssemblyName System.Drawing
$code = @"
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

public class Shot {
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr p);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    delegate bool EnumProc(IntPtr h, IntPtr p);
    struct RECT { public int Left, Top, Right, Bottom; }

    public static string Capture(string titlePart, string outPath) {
        SetProcessDPIAware();   // 关掉 DPI 虚拟化，否则截出来是裁过的
        IntPtr target = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr p) {
            if (!IsWindowVisible(h)) return true;
            var sb = new StringBuilder(512);
            GetWindowTextW(h, sb, 512);
            if (sb.ToString().Contains(titlePart)) { target = h; return false; }
            return true;
        }, IntPtr.Zero);

        if (target == IntPtr.Zero) return "no window";

        RECT r; GetWindowRect(target, out r);
        int w = r.Right - r.Left, hh = r.Bottom - r.Top;
        if (w <= 0 || hh <= 0) return "bad rect";

        using (var bmp = new Bitmap(w, hh, PixelFormat.Format32bppArgb))
        using (var g = Graphics.FromImage(bmp)) {
            IntPtr hdc = g.GetHdc();
            PrintWindow(target, hdc, 2);
            g.ReleaseHdc(hdc);
            bmp.Save(outPath, ImageFormat.Png);
        }
        return string.Format("saved {0} {1}x{2}", outPath, w, hh);
    }
}
"@
Add-Type -TypeDefinition $code -ReferencedAssemblies System.Drawing
Write-Output ([Shot]::Capture($TitlePart, $Out))