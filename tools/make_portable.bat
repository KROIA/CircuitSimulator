@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ----------------------------------------------------------------
REM make_portable.bat [<preset>]      (default preset: x64-Release)
REM
REM Builds CircuitSim and CircuitSimCli of the preset and writes the portable folder (I8, T-057):
REM   build\portable\<preset>\CircuitSim-<version>\   and   build\portable\<preset>\CircuitSim-<version>.zip
REM with the programs, the Qt runtime (windeployqt), the MSVC runtime, the "portable" marker and licenses\.
REM The work is done by tools\make_portable.cmake. Works from any folder; needs Visual Studio
REM (found with vswhere, like build.bat) and git (for the commits in licenses\README.txt).
REM ----------------------------------------------------------------

set "preset=%~1"
if "%preset%"=="" set "preset=x64-Release"
pushd "%~dp0.."
set "projectRootPath=%CD%"

where cmake >nul 2>&1
if errorlevel 1 (
    echo ERROR: cmake not found on PATH.
    goto :fail
)

REM Visual Studio environment: ninja, cl, dumpbin and VCToolsRedistDir (MSVC runtime DLLs).
if not defined VCINSTALLDIR (
    set "VS_PATH="
    set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
    if not exist "!VSWHERE!" (
        echo ERROR: vswhere.exe not found. Install Visual Studio or run from a VS Developer Command Prompt.
        goto :fail
    )
    for /f "usebackq tokens=*" %%i in (`"!VSWHERE!" -latest -property installationPath`) do set "VS_PATH=%%i"
    if not defined VS_PATH (
        echo ERROR: vswhere did not return a Visual Studio installation.
        goto :fail
    )
    call "!VS_PATH!\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul
    if errorlevel 1 (
        echo ERROR: vcvarsall.bat failed.
        goto :fail
    )
)

if not exist "%projectRootPath%\build\%preset%\CMakeCache.txt" (
    echo === %preset% : configure ===
    cmake --preset %preset%
    if errorlevel 1 goto :fail
)
REM Profiling presets name the programs <name>_profile.
set "targets=CircuitSim CircuitSimCli"
echo %preset% | findstr /i "Profile" >nul
if not errorlevel 1 set "targets=CircuitSim_profile CircuitSimCli_profile"
echo === %preset% : build %targets% ===
cmake --build --preset %preset% --target %targets%
if errorlevel 1 goto :fail

echo === %preset% : portable folder ===
cmake -DPRESET=%preset% -P "%projectRootPath%\tools\make_portable.cmake"
if errorlevel 1 goto :fail

popd
exit /b 0

:fail
echo Portable folder FAILED.
popd
exit /b 1
