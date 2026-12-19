@echo off
rem Builds RiftLauncher.exe with MSVC.
rem Usage: build.bat  -> output in build\Release\
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [error] vswhere.exe not found. Install Visual Studio with the C++ workload.
    exit /b 1
)

set "VSDIR="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if "%VSDIR%"=="" (
    echo [error] No Visual Studio C++ toolchain found.
    exit /b 1
)

call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

set "SRC=%~dp0src"
set "OUT=%~dp0build\Release"
if not exist "%OUT%" mkdir "%OUT%"

echo Building RiftLauncher.exe ...
rc /nologo /fo"%OUT%\app.res" "%~dp0app.rc"
if errorlevel 1 (
    echo [error] resource compile failed
    exit /b 1
)
cl /nologo /EHsc /std:c++20 /O2 /MT /utf-8 /W3 /MP /DNDEBUG /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE    /DAPP_VERSION="\"1.2.8\"" ^
   /I"%SRC%" /I"%SRC%\core" /I"%SRC%\ui" /I"%SRC%\ui\glass" /I"%SRC%\ui\app" /I"%SRC%\ui\data" /I"%SRC%\ui\backends" ^
   "%SRC%\main.cpp" ^
   "%SRC%\core\memory.cpp" "%SRC%\core\instances.cpp" "%SRC%\core\offsets.cpp" "%SRC%\core\game.cpp" ^
   "%SRC%\core\input.cpp" "%SRC%\core\config.cpp" "%SRC%\core\discord_webhook.cpp" "%SRC%\core\island.cpp" "%SRC%\core\obstacle_map.cpp" ^
   "%SRC%\core\boat_model.cpp" ^
   "%SRC%\core\navigator.cpp" "%SRC%\core\obstacle_ia.cpp" "%SRC%\core\farm_bot.cpp" "%SRC%\core\sound.cpp" ^
   "%SRC%\core\process.cpp" ^
   "%SRC%\ui\imgui.cpp" "%SRC%\ui\imgui_draw.cpp" "%SRC%\ui\imgui_tables.cpp" "%SRC%\ui\imgui_widgets.cpp" ^
   "%SRC%\ui\backends\imgui_impl_dx11.cpp" "%SRC%\ui\backends\imgui_impl_win32.cpp" ^
   "%SRC%\ui\glass\glass.cpp" "%SRC%\ui\glass\backdrop.cpp" "%SRC%\ui\glass\surfaces.cpp" ^
   "%OUT%\app.res" ^
   /Fo"%OUT%\\" /Fe"%OUT%\RiftLauncher.exe" ^
   /link /SUBSYSTEM:WINDOWS ^
   d3d11.lib dxgi.lib d3dcompiler.lib dwmapi.lib user32.lib gdi32.lib advapi32.lib shell32.lib ole32.lib winmm.lib wininet.lib urlmon.lib windowscodecs.lib

if errorlevel 1 (
    echo [error] build failed
    exit /b 1
)

echo.
echo Build finished:
echo   %OUT%\RiftLauncher.exe
exit /b 0
