@echo off
rem Build and run host-side business tests with MSVC (Visual Studio Build Tools).
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found. Install Visual Studio Build Tools with C++ workload.
    exit /b 1
)

rem Avoid for /f with the "(x86)" path: cmd mis-parses parentheses there.
set "VSPATHFILE=%TEMP%\fob_vs_path.txt"
"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%VSPATHFILE%" 2>nul
set "VSPATH="
set /p VSPATH=<"%VSPATHFILE%"
del "%VSPATHFILE%" >nul 2>nul
if not defined VSPATH (
    echo [ERROR] Visual Studio C++ build tools not found.
    exit /b 1
)

call "%VSPATH%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 exit /b 1

if not exist "%~dp0out" mkdir "%~dp0out"
pushd "%~dp0out"

cl /nologo /std:c11 /utf-8 /W4 /O2 ^
    "%~dp0test_fob_core.c" ^
    "%~dp0..\components\fob_core\src\fob_core.c" ^
    "%~dp0..\components\fob_core\src\fob_key.c" ^
    "%~dp0..\components\fob_core\src\fob_proto.c" ^
    /I "%~dp0..\components\fob_core\include" ^
    /Fe:fob_test.exe

if errorlevel 1 (
    popd
    exit /b 1
)

popd
"%~dp0out\fob_test.exe"
exit /b %errorlevel%
