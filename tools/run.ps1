# Test run: start the game, wait, save a picture of its window, close it politely (so the log is flushed).
#   tools\run.ps1 -Seconds 20 -Shot out.png [-Keep]     -Keep leaves the game running
param([int]$Seconds = 20, [string]$Shot = '', [switch]$Keep, [string]$Drive = 'W:')
$dir = "$Drive\out\build\release"
Get-Process PoPWW -ErrorAction SilentlyContinue | Stop-Process -Force
$p = Start-Process -FilePath "$dir\PoPWW.exe" -WorkingDirectory $dir -PassThru
Start-Sleep -Seconds $Seconds
$p.Refresh()
if ($p.HasExited) { "exited early, code $($p.ExitCode)" }
else {
    "running: cpu $([math]::Round($p.TotalProcessorTime.TotalSeconds,1))s, $([math]::Round($p.WorkingSet64/1MB)) MB, $($p.Threads.Count) threads"
    if ($Shot) { & "$PSScriptRoot\shot.ps1" $Shot }
    if (-not $Keep) {
        [void]$p.CloseMainWindow()
        if (-not $p.WaitForExit(5000)) { 'did not close, killing'; $p.Kill() }
    }
}
Get-ChildItem "$dir\CrashDumps" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1 | ForEach-Object { "crash dump: $($_.Name)" }
