@echo off
rem Configures, builds and tests Kamil with Visual Studio (or Build Tools), from any command prompt:
rem no "Developer Command Prompt" needed. Used by the Gitea release workflow (.gitea/workflows/release.yml).
rem   tools\ci\build-msvc.cmd [preset]      default: x64-release
rem Needs "Desktop development with C++" and "C++ CMake tools for Windows" (the cmake and ninja of VS).

setlocal
set "PRESET=%~1"
if "%PRESET%"=="" set "PRESET=x64-release"
cd /d "%~dp0..\.." || exit /b 1

rem Visual Studio's environment always, as ARSS does, even when a cl.exe is on PATH already (MSVC
rem in the system PATH, a runner started from a Developer Command Prompt): that PATH may lack
rem Visual Studio's cmake and ninja. Without Visual Studio, the tools on PATH are used.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
set "C_TOOLS=Microsoft.VisualStudio.Component.VC.Tools.x86.x64"
set "C_CMAKE=Microsoft.VisualStudio.Component.VC.CMake.Project"
set "VSDIR="
if not exist "%VSWHERE%" goto :no_vs
rem A release with the C++ and the CMake tools first; then one with the C++ tools only (cmake and
rem ninja must then be on PATH); previews (Insiders) last.
call :find -requires %C_TOOLS% %C_CMAKE%
if not defined VSDIR call :find -requires %C_TOOLS%
if not defined VSDIR call :find -prerelease -requires %C_TOOLS% %C_CMAKE%
if not defined VSDIR call :find -prerelease -requires %C_TOOLS%
if not defined VSDIR goto :no_vs
echo Visual Studio: %VSDIR%
call "%VSDIR%\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo

:tools
for %%t in (cl.exe cmake.exe ninja.exe) do (
    where %%t >nul 2>nul || (set "TOOL=%%t" & goto :missing)
)
where cl.exe cmake.exe ninja.exe

cmake --preset %PRESET% || exit /b 1
cmake --build --preset %PRESET% || exit /b 1
ctest --preset %PRESET% || exit /b 1
exit /b 0

rem Sets VSDIR to the newest Visual Studio that matches the vswhere arguments. "call": a command
rem line that starts with a quote and has "(x86)" in it loses its quotes in for /f.
:find
for /f "usebackq delims=" %%i in (`call "%VSWHERE%" -latest -products * %* -property installationPath`) do if not defined VSDIR set "VSDIR=%%i"
exit /b 0

:missing
echo.
echo %TOOL% was not found.
rem No parentheses around %VSDIR%: the ")" of "Program Files (x86)" would end the block.
if defined VSDIR echo   Visual Studio used: %VSDIR%
if not defined VSDIR echo   No Visual Studio with the x64 C++ tools was found.
echo   Visual Studio installations on this machine:
if exist "%VSWHERE%" call "%VSWHERE%" -all -prerelease -products * -property installationPath
if not exist "%VSWHERE%" echo     none: no vswhere.exe
echo   Install in Visual Studio Installer - Modify - Individual components:
echo     cl.exe: "MSVC ... x64/x86 build tools" ("Desktop development with C++")
echo     cmake.exe, ninja.exe: "C++ CMake tools for Windows"
echo   The runner's user must see them too: restart act_runner after installing.
exit /b 1

:no_vs
echo No Visual Studio with the x64 C++ tools found (vswhere, %C_TOOLS%): using the tools on PATH.
goto :tools
