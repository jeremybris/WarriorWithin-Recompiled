# Saves a PNG of the game window only (not the desktop):  tools\shot.ps1 out.png [-Name PoPWW]
param([Parameter(Mandatory)][string]$Path, [string]$Name = 'PoPWW', [switch]$Screen)
Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class Shot {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
}
'@
[void][Shot]::SetProcessDPIAware()  # real pixels, not the scaled size
$p = Get-Process $Name -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { throw "$Name has no window" }
$r = New-Object Shot+RECT
[void][Shot]::GetClientRect($p.MainWindowHandle, [ref]$r)
$bmp = New-Object System.Drawing.Bitmap ([Math]::Max($r.R, 1)), ([Math]::Max($r.B, 1))
$g = [System.Drawing.Graphics]::FromImage($bmp)
if ($Screen) {
    # what is on screen where the window's client area is (the window must be visible and uncovered)
    $pt = New-Object Shot+POINT
    [void][Shot]::ClientToScreen($p.MainWindowHandle, [ref]$pt)
    $g.CopyFromScreen($pt.X, $pt.Y, 0, 0, $bmp.Size)
} else {
    $dc = $g.GetHdc()
    # 1 = client area only, 2 = render full content (needed for Direct3D swap chains)
    [void][Shot]::PrintWindow($p.MainWindowHandle, $dc, 3)
    $g.ReleaseHdc($dc)
}
$g.Dispose()
$bmp.Save($Path, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
"$Path  $($r.R)x$($r.B)"
