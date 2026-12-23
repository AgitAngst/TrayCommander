@echo off
setlocal
if "%~1"=="" exit /b 2
if not exist "%~1\" exit /b 2
set "TEMP=%~f1"
set "TMP=%~f1"
if defined VCToolsInstallDir goto build
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:build
cl /nologo /c /Gy /MT /W4 /WX /O1 /utf-8 /std:c++17 /Fo"%TEMP%\visibility-probe.obj" native\probe.cpp
if errorlevel 1 exit /b 1
cl /nologo /Gy /MT /W4 /WX /O1 /utf-8 /std:c++17 /Fo"%TEMP%\visibility.obj" /Fe"%TEMP%\visibility.exe" scripts\check_visibility.cpp "%TEMP%\visibility-probe.obj" /link /opt:ref ntdll.lib ole32.lib oleaut32.lib uuid.lib user32.lib shell32.lib oleacc.lib uiautomationcore.lib gdi32.lib comctl32.lib
