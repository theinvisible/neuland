@echo off
rem Konfiguriert und baut das Windows-MSVC-Preset von der Kommandozeile (ohne CLion).
rem Nutzung: tools\build-win.cmd [debug|release|setup]
rem   setup = release bauen und testen, danach die Setup-EXE (Inno Setup, cmake/Dist.cmake) erzeugen
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=debug
set SETUP=
if /i "%CFG%"=="setup" (
    set SETUP=1
    set CFG=release
)
set PRESET=windows-msvc-%CFG%

rem CMake/Ninja: vorhandene im PATH nehmen, sonst die von CLion mitgelieferten (neueste Installation, per
rem NEULAND_CLION_BIN ueberschreibbar). Frueher stand hier fest "CLion 2026.1.1" - das brach bei jedem CLion-Update.
where cmake >nul 2>nul && where ninja >nul 2>nul && goto :havetools
if not defined NEULAND_CLION_BIN for /d %%d in ("C:\Program Files\JetBrains\CLion*") do set "NEULAND_CLION_BIN=%%d\bin"
if not defined NEULAND_CLION_BIN (
    echo CMake/Ninja nicht gefunden: in den PATH legen oder NEULAND_CLION_BIN auf ein CLion-bin setzen
    exit /b 1
)
set "PATH=%NEULAND_CLION_BIN%\cmake\win\x64\bin;%NEULAND_CLION_BIN%\ninja\win\x64;%PATH%"
:havetools

for /f "usebackq tokens=*" %%i in (`"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set VSDIR=%%i
call "%VSDIR%\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul || exit /b 1

cd /d "%~dp0.."
cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET% || exit /b 1
if defined SETUP cmake --build --preset windows-msvc-setup || exit /b 1
endlocal
