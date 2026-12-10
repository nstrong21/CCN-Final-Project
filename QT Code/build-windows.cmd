@echo off
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio C++ Build Tools were not found.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSINSTALL=%%i"
if not defined VSINSTALL (
  echo Install the Desktop development with C++ workload in Visual Studio Installer.
  exit /b 1
)
call "%VSINSTALL%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64
if errorlevel 1 exit /b 1
set "QT_BIN=C:\Qt\6.12.0\msvc2022_64\bin"
if not exist "%QT_BIN%\qmake.exe" (
  echo Qt not found. Update QT_BIN in this script to match your installation.
  exit /b 1
)
set "PATH=%QT_BIN%;%PATH%"
if not exist build-qmake mkdir build-qmake
cd build-qmake
"%QT_BIN%\qmake.exe" ..\qt-chat.pro -spec win32-msvc "CONFIG+=release" "CONFIG-=debug"
if errorlevel 1 exit /b 1
nmake /f Makefile.Release
if errorlevel 1 exit /b 1
"%QT_BIN%\windeployqt.exe" --release --force release\qt_chat.exe
if errorlevel 1 exit /b 1
echo Build complete. Run .\build-qmake\release\qt_chat.exe from the QT Code folder.
