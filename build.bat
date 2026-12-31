@echo off
rem Builds window-for-claude.exe. Needs Visual Studio 2022 or its Build Tools (C++), with a Windows 11 SDK (10.0.26100 or later).
rem   build.bat                 -> window-for-claude.exe
rem   build.bat other-name.exe  -> build under another name (while the first one is running)
setlocal
cd /d "%~dp0src"
where cl >nul 2>nul && where fxc >nul 2>nul && goto ready
if not "%WINDOW_TOOLCHAIN%"=="" if exist "%WINDOW_TOOLCHAIN%\env.bat" (call "%WINDOW_TOOLCHAIN%\env.bat" & goto ready)
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if exist "%VSWHERE%" for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl >nul 2>nul || (echo No C++ compiler found. Install "Desktop development with C++" from Visual Studio 2022. & exit /b 1)
:ready
if not exist ..\obj mkdir ..\obj
for %%p in (Back Light) do (fxc /nologo /T ps_5_0 /O3 /E %%p /Vn g_%%p /Fh ..\obj\%%p.h stage.hlsl >..\obj\%%p.log 2>&1 || (type ..\obj\%%p.log & exit /b 1))
for %%n in (0 1 2 3 4 5) do (fxc /nologo /T ps_5_0 /O3 /D FORM=%%n /E Scene /Vn g_Scene%%n /Fh ..\obj\Scene%%n.h stage.hlsl >..\obj\Scene%%n.log 2>&1 || (type ..\obj\Scene%%n.log & exit /b 1))
fxc /nologo /T vs_5_0 /O3 /E Full /Vn g_Full /Fh ..\obj\Full.h stage.hlsl >..\obj\Full.log 2>&1 || (type ..\obj\Full.log & exit /b 1)
copy /b ..\obj\Full.h+..\obj\Back.h+..\obj\Scene0.h+..\obj\Scene1.h+..\obj\Scene2.h+..\obj\Scene3.h+..\obj\Scene4.h+..\obj\Scene5.h+..\obj\Light.h ..\obj\shaders.h >nul
rc /nologo /fo ..\obj\glass.res glass.rc || exit /b 1
set "OUT=%~1"
if "%OUT%"=="" set "OUT=window-for-claude.exe"
cl /nologo /std:c++20 /O2 /GL /MT /EHsc /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE glass.cpp ..\obj\glass.res /Fo..\obj\glass.obj /Fe"..\%OUT%" /link /LTCG /SUBSYSTEM:WINDOWS /MANIFEST:NO user32.lib gdi32.lib shell32.lib ole32.lib d2d1.lib d3d11.lib dxgi.lib dcomp.lib shlwapi.lib dwmapi.lib advapi32.lib windowscodecs.lib runtimeobject.lib windowsapp.lib wtsapi32.lib || exit /b 1
echo built %OUT%
