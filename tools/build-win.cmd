@echo off
rem Konfiguriert und baut das Windows-MSVC-Preset von der Kommandozeile (ohne CLion).
rem Nutzung: tools\build-win.cmd [debug|release]
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=debug
set PRESET=windows-msvc-%CFG%

set CLION=C:\Program Files\JetBrains\CLion 2026.1.1\bin
set PATH=%CLION%\cmake\win\x64\bin;%CLION%\ninja\win\x64;%PATH%

for /f "usebackq tokens=*" %%i in (`"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul || exit /b 1

cd /d "%~dp0.."
cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET% || exit /b 1
endlocal
