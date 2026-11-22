@echo off
rem Kompiliert alle shaders\*.hlsl nach shaders\compiled\*.spv (Vulkan) und *.dxil (D3D12).
rem Normalerweise macht das der CMake-Build automatisch, wenn dxc gefunden wird.
setlocal enabledelayedexpansion
rem Offizieller DXC-Release (mit SPIR-V-Codegen) — der Windows-SDK-dxc kann KEIN SPIR-V.
set DXC=
if defined NEULAND_DXC_DIR if exist "%NEULAND_DXC_DIR%\dxc.exe" set "DXC=%NEULAND_DXC_DIR%\dxc.exe"
if not defined DXC if exist "%~dp0dxc\bin\x64\dxc.exe" set "DXC=%~dp0dxc\bin\x64\dxc.exe"
if not defined DXC if exist "H:\DEV\tools\dxc\bin\x64\dxc.exe" set "DXC=H:\DEV\tools\dxc\bin\x64\dxc.exe"
if not defined DXC if defined VULKAN_SDK if exist "%VULKAN_SDK%\Bin\dxc.exe" set "DXC=%VULKAN_SDK%\Bin\dxc.exe"
if not defined DXC ( echo dxc.exe nicht gefunden - Release von github.com/microsoft/DirectXShaderCompiler nach tools\dxc entpacken & exit /b 1 )
echo dxc: %DXC%
cd /d "%~dp0..\shaders"
if not exist compiled mkdir compiled
for %%f in (*.vert.hlsl) do (
    set "n=%%~nf"
    "%DXC%" -T vs_6_0 -E main -spirv -fspv-target-env=vulkan1.1 -Fo "compiled\!n!.spv" "%%f" || exit /b 1
    "%DXC%" -T vs_6_0 -E main -Wno-ignored-attributes -Fo "compiled\!n!.dxil" "%%f" || exit /b 1
    echo   !n!
)
for %%f in (*.frag.hlsl) do (
    set "n=%%~nf"
    "%DXC%" -T ps_6_0 -E main -spirv -fspv-target-env=vulkan1.1 -Fo "compiled\!n!.spv" "%%f" || exit /b 1
    "%DXC%" -T ps_6_0 -E main -Wno-ignored-attributes -Fo "compiled\!n!.dxil" "%%f" || exit /b 1
    echo   !n!
)
endlocal
