@echo off
setlocal

:: DesktopNameDisplay build script
:: Run from a Visual Studio Developer Command Prompt, or this script
:: will attempt to locate VS Build Tools automatically.

where cl.exe >nul 2>&1
if %errorlevel% equ 0 goto :build

:: Try VS 2022 Community
if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\Community\Common7\Tools\VsDevCmd.bat" -arch=amd64 >nul 2>&1
    goto :build
)

:: Try VS 2022 BuildTools
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" amd64 >nul 2>&1
    goto :build
)

:: Try VS 2019 BuildTools
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" amd64 >nul 2>&1
    goto :build
)

echo Error: Could not find Visual Studio or Build Tools.
echo Install VS Build Tools or run from a Developer Command Prompt.
exit /b 1

:build
echo Building DesktopNameDisplay...
cl.exe /O2 /W4 /EHsc /DUNICODE /D_UNICODE main.cpp /Fe:DesktopNameDisplay.exe /link /SUBSYSTEM:WINDOWS ole32.lib shell32.lib user32.lib gdi32.lib

if %errorlevel% equ 0 (
    echo.
    echo Build successful: DesktopNameDisplay.exe
    if exist main.obj del main.obj
) else (
    echo.
    echo Build failed.
    exit /b 1
)
