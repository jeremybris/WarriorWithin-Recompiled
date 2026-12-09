# Presses keys in the running game's window and takes screenshots, for testing without a person at the keyboard.
#   tools\keys.ps1 -Steps 'ENTER:200','wait:5000','shot:a.png','S:200'
# Each step is KEY:hold-ms, wait:ms, or shot:file. Keys are a letter or digit, or ENTER ESC SPACE BACK TAB SHIFT CTRL F1
# UP DOWN LEFT RIGHT.
param([string[]]$Steps, [string]$Name = 'PoPWW')
$ErrorActionPreference = 'Stop'
Add-Type @'
using System; using System.Runtime.InteropServices;
public class KeyPost { [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l); }
'@
$named = @{ ENTER = 0x0D; ESC = 0x1B; SPACE = 0x20; BACK = 0x08; TAB = 0x09; SHIFT = 0x10; CTRL = 0x11
            F1 = 0x70; F2 = 0x71; F3 = 0x72; UP = 0x26; DOWN = 0x28; LEFT = 0x25; RIGHT = 0x27 }
$p = Get-Process $Name -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 } | Select-Object -First 1
if (-not $p) { throw "$Name has no window" }
foreach ($step in $Steps) {
    $what, $arg = $step -split ':', 2
    if ($what -eq 'wait') { Start-Sleep -Milliseconds ([int]$arg); continue }
    if ($what -eq 'shot') { & "$PSScriptRoot\shot.ps1" $arg | Out-Null; continue }
    $vk = if ($named.ContainsKey($what.ToUpper())) { $named[$what.ToUpper()] } else { [int][char]$what.ToUpper() }
    [KeyPost]::PostMessage($p.MainWindowHandle, 0x100, [IntPtr]$vk, [IntPtr]0) | Out-Null
    Start-Sleep -Milliseconds ([int]$arg)
    [KeyPost]::PostMessage($p.MainWindowHandle, 0x101, [IntPtr]$vk, [IntPtr]0) | Out-Null
    Start-Sleep -Milliseconds 150
}
$p.Refresh()
"alive: $(-not $p.HasExited)"
