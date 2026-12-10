@echo off
setlocal

rem Use the compiler if this terminal already has Visual Studio configured.
where cl >nul 2>nul
if not errorlevel 1 goto build

rem Find the installed Visual Studio C++ tools.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

if not exist "%VSWHERE%" (
    echo Cannot find Visual Studio. Run this script from its Developer Command Prompt.
    exit /b 1
)

set "VSROOT="
for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSROOT=%%I"

if not defined VSROOT (
    echo Visual Studio C++ build tools were not found.
    exit /b 1
)

call "%VSROOT%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1

:build
rem Build from the folder containing this script.
pushd "%~dp0"

cl /nologo /EHsc /std:c++17 /W4 src\server.cpp /Fe:chat_server.exe /link Ws2_32.lib
if errorlevel 1 goto failed

cl /nologo /EHsc /std:c++17 /W4 src\client.cpp /Fe:chat_client.exe /link Ws2_32.lib
if errorlevel 1 goto failed

echo Build successful.
popd
exit /b 0

:failed
echo Build failed.
popd
exit /b 1