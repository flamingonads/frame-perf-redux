@echo off
rem Builds the PC helper (build\fpr-helper.exe). Needs Visual Studio 2022 or its Build Tools with
rem "Desktop development with C++" (which brings CMake and Ninja).
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (echo Visual Studio 2022 or its Build Tools are not installed. & exit /b 1)
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (echo No C++ tools found in Visual Studio. & exit /b 1)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
if not exist build cmake -G Ninja -S . -B build -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build build %* || exit /b 1
rem The released installer is the same exe under another name: a name with "installer" makes it install
copy /y build\fpr-helper.exe build\fpr-helper-installer.exe >nul
echo Built build\fpr-helper.exe and build\fpr-helper-installer.exe
