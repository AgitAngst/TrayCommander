@echo off
setlocal
if defined VCToolsInstallDir goto build
for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS exit /b 1
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1
:build
rc /nologo /fo "%OUT_DIR%\icons.res" native\icons.rc
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /utf-8 /W4 /WX /O1 /MT /Fo"%OUT_DIR%\probe.obj" native\probe.cpp
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /utf-8 /W4 /WX /O1 /MT /Gy /Fo"%OUT_DIR%\owners.obj" native\owners.cpp
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /utf-8 /W4 /WX /O1 /MT /Gy /Fo"%OUT_DIR%\fixture.obj" native\fixture.cpp
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /utf-8 /W4 /WX /O1 /MT /Gy /Fo"%OUT_DIR%\panel.obj" native\panel.cpp
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /utf-8 /W4 /WX /O1 /MT /Gy /Fo"%OUT_DIR%\updates.obj" native\updates.cpp
if errorlevel 1 exit /b 1
cl /nologo /c /std:c++17 /EHsc /utf-8 /W4 /WX /O1 /MT /Gy /Fo"%OUT_DIR%\notifications.obj" native\notifications.cpp
if errorlevel 1 exit /b 1
lib /nologo /out:"%OUT_DIR%\probe.lib" "%OUT_DIR%\probe.obj" "%OUT_DIR%\owners.obj" "%OUT_DIR%\fixture.obj" "%OUT_DIR%\panel.obj" "%OUT_DIR%\updates.obj" "%OUT_DIR%\notifications.obj"
