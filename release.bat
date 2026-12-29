@echo off
set "GAME_EXE=PoPWW"
cd /d "%~dp0"
set "OUT=out\build\release"
rem release.bat [version]: the zip is named for what it is, WarriorWithin-Recompiled-v1.2.0-Windows-x64.zip
rem the version is the one in the VERSION file, which the build writes into the log; an argument must agree with it
set /p VERSION=<VERSION
if not "%~1"=="" if not "%~1"=="%VERSION%" (echo VERSION says %VERSION%, not %~1: set it there and build again & exit /b 1)
set "ZIP=WarriorWithin-Recompiled-v%VERSION%-Windows-x64.zip"
rem 7-Zip from the PATH, else from where its installer puts it
set "SEVENZIP=7z"
where 7z >nul 2>nul || set "SEVENZIP=%ProgramFiles%\7-Zip\7z.exe"
"%SEVENZIP%" >nul 2>nul || (echo 7-Zip not found: install it from https://www.7-zip.org & exit /b 1)
rem the Visual C++ runtime beside the executable, so a fresh Windows install needs nothing more
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -property installationPath`) do set "VSDIR=%%i"
for /d %%v in ("%VSDIR%\VC\Redist\MSVC\1*") do for /d %%c in ("%%v\x64\Microsoft.VC*.CRT") do set "VCRUNTIME=%%c"
if not exist "%VCRUNTIME%\vcruntime140.dll" (echo Visual C++ runtime not found: install Visual Studio with the C++ workload & exit /b 1)
if not exist "%OUT%\%GAME_EXE%.exe" call build.bat || exit /b 1
rem the configure step writes where the SDK is
if not exist "%OUT%\sdk_dir.txt" cmake --preset release >nul || exit /b 1
if not exist "%OUT%\sdk_dir.txt" echo %OUT%\sdk_dir.txt was not written, update the SDK. && exit /b 1
set /p SDK=<out\build\release\sdk_dir.txt
del /q "%ZIP%" 2>nul
rem an empty assets folder beside the exe, where the game (files or .iso) goes
rd /s /q "%OUT%\release" 2>nul
mkdir "%OUT%\release\assets"
rem only the runtime DLLs the executables import; xbe_recomp.exe needs its own copy, Windows only looks beside the
rem exe it starts
del /q "%OUT%\compiler\*.dll" 2>nul
for %%f in (msvcp140 vcruntime140 vcruntime140_1) do copy /y "%VCRUNTIME%\%%f.dll" "%OUT%\compiler\" >nul
rem the compiler folder without its work folder: no game code goes in the zip, the first start builds it
rem recomplauncher.json at the top of the zip tells RecompLauncher how to set the game up and start it; no settings
rem file goes in, a release would overwrite the player's
rem the shader seed, when one was recorded (seed\shaders.seed and seed\pipelines.seed, see the README): beside the
rem executable, where a new install reads the compiled shaders and pipeline list from
set "SEED="
if exist seed\shaders.seed if exist seed\pipelines.seed set "SEED=.\seed\shaders.seed .\seed\pipelines.seed"
rem the mods folder, for the menu's Mods page
"%SEVENZIP%" a "%ZIP%" %SEED% .\mods ".\%OUT%\%GAME_EXE%.exe" .\recomplauncher.json ".\%OUT%\release\assets" ".\%OUT%\compiler" ".\%OUT%\dxcompiler.dll" ".\%OUT%\dxil.dll" .\README.md .\LICENSE "%SDK%\THIRD_PARTY.txt" "%VCRUNTIME%\msvcp140.dll" "%VCRUNTIME%\vcruntime140.dll" "%VCRUNTIME%\vcruntime140_1.dll" -xr!work
