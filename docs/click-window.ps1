param(
    [string]$TitlePart = "备份与恢复",
    [int]$X = 0,
    [int]$Y = 0,
    [int]$Wheel = 0,
    [switch]$NoClick,
    [switch]$NoMove
)

Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class U {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
  [DllImport("user32.dll")] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint dx, uint dy, int d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h, int x, int y, int w, int hh, bool repaint);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
}
"@

[U]::SetProcessDPIAware() | Out-Null

$global:found = [IntPtr]::Zero
$cb = [U+EnumProc]{
    param($h, $l)
    if (-not [U]::IsWindowVisible($h)) { return $true }
    $sb = New-Object System.Text.StringBuilder 512
    [U]::GetWindowText($h, $sb, 512) | Out-Null
    if ($sb.ToString().Contains($TitlePart)) { $global:found = $h; return $false }
    return $true
}
[U]::EnumWindows($cb, [IntPtr]::Zero) | Out-Null

if ($global:found -eq [IntPtr]::Zero) { "not found: $TitlePart"; exit 1 }

[U]::ShowWindow($global:found, 9) | Out-Null
if (-not $NoMove) {
    [U]::MoveWindow($global:found, 40, 30, 1202, 816, $true) | Out-Null
}
[U]::SetForegroundWindow($global:found) | Out-Null
Start-Sleep -Milliseconds 500

$r = New-Object U+RECT
[U]::GetWindowRect($global:found, [ref]$r) | Out-Null
"sx=$($r.L) sy=$($r.T) w=$($r.R - $r.L) h=$($r.B - $r.T)"

if ($Wheel -ne 0) {
    $px = $r.L + $X
    $py = $r.T + $Y
    [U]::SetCursorPos($px, $py) | Out-Null
    Start-Sleep -Milliseconds 120
    [U]::mouse_event(0x0800, 0, 0, $Wheel, [IntPtr]::Zero)
    "wheel $Wheel at $px,$py"
}

if (-not $NoClick) {
    $px = $r.L + $X
    $py = $r.T + $Y
    [U]::SetCursorPos($px, $py) | Out-Null
    Start-Sleep -Milliseconds 150
    [U]::mouse_event(0x0002, 0, 0, 0, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 60
    [U]::mouse_event(0x0004, 0, 0, 0, [IntPtr]::Zero)
    "clicked $px,$py"
}