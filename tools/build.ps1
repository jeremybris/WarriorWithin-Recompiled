# Non-interactive build. Maps the project to a short drive letter first, because the
# toolchain cannot cope with paths over 260 characters.
#   tools\build.ps1 configure | symbols | recomp | game | all
# -Deps: where CMake clones third-party sources. git sees through the drive mapping, so
#        this must be a short real path.
param([string]$Stage = 'all', [string]$Drive = 'W:', [int]$Jobs = 0,
      [string]$Deps = (Join-Path $env:TEMP 'claude\s\333982136051\scratchpad\deps'))
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

$mapped = (cmd /c subst) | Where-Object { $_ -like "$Drive\:*" }
if ($root.TrimEnd('\') -ieq $Drive) { }  # started from the mapped drive itself
elseif (-not $mapped) { cmd /c subst $Drive "$root" | Out-Null }
elseif ($mapped -notlike "*=> $root") { throw "$Drive is already mapped elsewhere: $mapped" }
Set-Location "$Drive\"

# Visual Studio environment (MSVC libraries, Windows SDK) plus its bundled Clang
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'Visual Studio C++ tools not found' }
cmd /c "`"$vs\Common7\Tools\VsDevCmd.bat`" -arch=amd64 -host_arch=amd64 >nul 2>&1 && set" | ForEach-Object {
    if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($Matches[1])" -Value $Matches[2] }
}
$env:PATH = "$vs\VC\Tools\Llvm\x64\bin;$env:PATH"
# dependencies are cloned by CMake; let git write long paths
$env:GIT_CONFIG_COUNT = '1'; $env:GIT_CONFIG_KEY_0 = 'core.longpaths'; $env:GIT_CONFIG_VALUE_0 = 'true'

$out = 'out\build\release'
$exe = 'PoPWW'
$jobArgs = @(); if ($Jobs -gt 0) { $jobArgs = @('-j', "$Jobs") }
# tools write progress to stderr, which must not count as a failure: the exit code decides
function Run {
    param([string]$What)
    $cmd = $args[0]; $rest = @($args | Select-Object -Skip 1)
    $ErrorActionPreference = 'Continue'
    & $cmd @rest 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE) { throw "$What failed ($LASTEXITCODE)" }
}

if ($Stage -in 'configure', 'all') {
    Run configure cmake --preset release "-DFETCHCONTENT_BASE_DIR=$($Deps.Replace('\','/'))"
}
if ($Stage -in 'symbols', 'all') {
    Run 'build xbe_symbols' cmake --build $out --target xbe_symbols @jobArgs
    $sdk = (Get-Content "$out\sdk_dir.txt" -TotalCount 1).Trim()
    # the config also holds hand-made fixes: write it only when it has no [symbols] yet
    if (Select-String -Path config\game.toml -Pattern '^\[symbols\]' -Quiet) { 'config\game.toml already written'; return }
    Run xbe_symbols "$out\xbe_symbols.exe" assets\default.xbe "$sdk\xdk" --library "$exe.dll" --out config\game.toml
}
if ($Stage -in 'recomp', 'all') {
    Run recompile cmake --build $out --target "recompile_$exe" @jobArgs
}
if ($Stage -in 'game', 'all') {
    Run build cmake --build $out @jobArgs
    # The executable treats a code DLL older than itself as stale and recompiles the game on start. A runtime-only
    # change relinks the exe alone, so keep the DLL the newer of the two.
    $dll = Get-Item "$out\$exe.dll"; $bin = Get-Item "$out\$exe.exe"
    if ($dll.LastWriteTime -le $bin.LastWriteTime) { $dll.LastWriteTime = $bin.LastWriteTime.AddSeconds(2) }
}
