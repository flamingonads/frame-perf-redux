@echo off
rem Builds and runs the helper's checks:  run.cmd [reader-fails.log]
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist "%TEMP%\fpr-helper-checks" mkdir "%TEMP%\fpr-helper-checks"
cl /nologo /std:c++17 /EHsc /utf-8 /W4 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /I "%~dp0..\src" "%~dp0helper_checks.cpp" /Fo:"%TEMP%\fpr-helper-checks\\" /Fe:"%TEMP%\fpr-helper-checks\checks.exe" ws2_32.lib || exit /b 1
"%TEMP%\fpr-helper-checks\checks.exe" %1
