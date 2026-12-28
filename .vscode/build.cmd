@echo off
setlocal
cd /d "%~dp0.."
set "VSROOT="
for /f "delims=" %%I in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 Microsoft.VisualStudio.Component.VC.CMake.Project -property installationPath') do set "VSROOT=%%I"
if not defined VSROOT (
    echo Visual Studio C++ and CMake tools were not found.
    exit /b 1
)
call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo || exit /b 1
set "PRESET=win-release"
if exist CMakeUserPresets.json set "PRESET=win-release-local"
if not exist "out\build\build.ninja" (
    cmake --preset %PRESET% || exit /b 1
)
cmake --build out/build --parallel 4
