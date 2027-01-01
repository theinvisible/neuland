@echo off
rem Builds the browser version: tools\build-web.cmd [debug|release] [target]. Needs Emscripten (EMSDK or H:\DEV\tools\emsdk).
rem Result in build\web-<cfg>\web, started with: node tools\serve.mjs. Tests: tools\build-web.cmd release test
setlocal
set CFG=%1
if "%CFG%"=="" set CFG=release
set PRESET=web-%CFG%
if not defined EMSDK if exist "H:\DEV\tools\emsdk\upstream\emscripten" set "EMSDK=H:\DEV\tools\emsdk"
if not defined EMSDK ( echo Emscripten not found - set EMSDK & exit /b 1 )
set "EM_CONFIG=%EMSDK%\.emscripten"
for /d %%d in ("%EMSDK%\python\*") do set "EMSDK_PYTHON=%%d\python.exe"

rem CMake/Ninja: from PATH, otherwise those of Visual Studio.
where cmake >nul 2>nul && where ninja >nul 2>nul && goto :havetools
for /f "usebackq tokens=*" %%i in (`"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -property installationPath`) do set "VSCMAKE=%%i\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%VSCMAKE%\CMake\bin;%VSCMAKE%\Ninja;%PATH%"
where cmake >nul 2>nul && where ninja >nul 2>nul && goto :havetools
echo CMake/Ninja not found: put them into PATH
exit /b 1
:havetools
if not defined NEULAND_CLION_BIN for /d %%d in ("C:\Program Files\JetBrains\CLion*") do set "NEULAND_CLION_BIN=%%d\bin"
if not defined NEULAND_CLION_BIN (
    echo CMake/Ninja not found: put them into PATH or set NEULAND_CLION_BIN to the bin folder of CLion
    exit /b 1
)
set "PATH=%NEULAND_CLION_BIN%\cmake\win\x64\bin;%NEULAND_CLION_BIN%\ninja\win\x64;%PATH%"
:havetools

cd /d "%~dp0.."
cmake --preset %PRESET% || exit /b 1
if "%2"=="test" (
    cmake --build --preset %PRESET% --target sim_tests sim_headless || exit /b 1
    ctest --preset %PRESET% || exit /b 1
) else if not "%2"=="" (
    cmake --build --preset %PRESET% --target %2 || exit /b 1
) else (
    cmake --build --preset %PRESET% || exit /b 1
)
endlocal
