@echo off
setlocal EnableExtensions EnableDelayedExpansion

REM ----------------------------------------------------------------
REM make_installer.bat [<preset>]      (default preset: x64-Release)
REM
REM Builds the Windows installer (T-148, D-057):  build\installer\CircuitSim-Setup-<version>.exe
REM and its checksum (T-223):                     build\installer\CircuitSim-Setup-<version>.exe.sha256
REM ("<sha256 hex>  CircuitSim-Setup-<version>.exe"; the release attaches both, the app's update check needs both)
REM and the changelog (T-239):                    build\installer\changelog.json  (a copy of tools\release\changelogs\<version>.json)
REM 1. tools\make_portable.bat <preset> builds the apps and the portable folder build\portable\<preset>\CircuitSim-<version>\
REM 2. the version is LIBRARY_VERSION of CMakeLists.txt
REM 3. Inno Setup 6 (ISCC.exe) compiles tools\installer\CircuitSimulator.iss from the portable folder.
REM ISCC is taken from the environment variable ISCC (full path), else PATH, else the per-user install
REM (%LOCALAPPDATA%\Programs\Inno Setup 6), else Program Files (x86) / Program Files.
REM Install Inno Setup 6:  winget install --id JRSoftware.InnoSetup -e --scope user
REM Works from any folder.
REM ----------------------------------------------------------------

set "preset=%~1"
if "%preset%"=="" set "preset=x64-Release"
set "toolsPath=%~dp0"
pushd "%~dp0.."
set "projectRootPath=%CD%"
popd

REM ---- version: set(LIBRARY_VERSION "x.y.z") ----
set "version="
for /f usebackq^ tokens^=2^ delims^=^" %%v in (`findstr /b /c:"set(LIBRARY_VERSION " "%projectRootPath%\CMakeLists.txt"`) do set "version=%%v"
if not defined version (
    echo ERROR: LIBRARY_VERSION not found in "%projectRootPath%\CMakeLists.txt".
    goto :fail
)
echo Circuit Simulator %version%, preset %preset%

REM ---- Inno Setup compiler ----
if defined ISCC if not exist "%ISCC%" (
    echo ERROR: ISCC is set to "%ISCC%", which does not exist.
    goto :fail
)
if not defined ISCC (
    for /f "delims=" %%i in ('where ISCC.exe 2^>nul') do if not defined ISCC set "ISCC=%%i"
)
if not defined ISCC if exist "%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe" set "ISCC=%LOCALAPPDATA%\Programs\Inno Setup 6\ISCC.exe"
if not defined ISCC if exist "%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe" set "ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
if not defined ISCC if exist "%ProgramFiles%\Inno Setup 6\ISCC.exe" set "ISCC=%ProgramFiles%\Inno Setup 6\ISCC.exe"
if not defined ISCC (
    echo ERROR: Inno Setup 6 ^(ISCC.exe^) not found. Install it:  winget install --id JRSoftware.InnoSetup -e --scope user
    goto :fail
)
echo ISCC: %ISCC%

REM ---- portable folder ----
call "%toolsPath%make_portable.bat" %preset%
if errorlevel 1 goto :fail
set "portableDir=%projectRootPath%\build\portable\%preset%\CircuitSim-%version%"
if not exist "%portableDir%\CircuitSim.exe" (
    echo ERROR: "%portableDir%\CircuitSim.exe" is missing.
    goto :fail
)

REM ---- installer ----
set "outputDir=%projectRootPath%\build\installer"
if not exist "%outputDir%" mkdir "%outputDir%"
echo === installer ===
"%ISCC%" /Q "/DAppVersion=%version%" "/DSourceDir=%portableDir%" "/DOutputDir=%outputDir%" "%toolsPath%installer\CircuitSimulator.iss"
if errorlevel 1 goto :fail
if not exist "%outputDir%\CircuitSim-Setup-%version%.exe" (
    echo ERROR: "%outputDir%\CircuitSim-Setup-%version%.exe" was not written.
    goto :fail
)
REM ---- checksum (T-223): the app's update check verifies the downloaded Setup against this file ----
set "setupFile=%outputDir%\CircuitSim-Setup-%version%.exe"
set "hash="
for /f "skip=1 delims=" %%h in ('certutil -hashfile "%setupFile%" SHA256') do if not defined hash set "hash=%%h"
if not defined hash (
    echo ERROR: certutil could not hash "%setupFile%".
    goto :fail
)
set "hash=%hash: =%"
> "%setupFile%.sha256" echo %hash%  CircuitSim-Setup-%version%.exe
REM ---- changelog (T-239, D-074): the "What's new" dialog of the app reads the release asset changelog.json ----
set "changelogSource=%projectRootPath%\tools\release\changelogs\%version%.json"
if exist "%outputDir%\changelog.json" del /q "%outputDir%\changelog.json"
if exist "%changelogSource%" (
    copy /y "%changelogSource%" "%outputDir%\changelog.json" >nul
    if errorlevel 1 (
        echo ERROR: could not copy "%changelogSource%".
        goto :fail
    )
) else (
    echo WARNING: "%changelogSource%" is missing; the release gets no changelog.json and the app shows its release notes instead.
)
echo Done: %setupFile%
echo       %setupFile%.sha256
if exist "%outputDir%\changelog.json" echo       %outputDir%\changelog.json
exit /b 0

:fail
echo Installer FAILED.
exit /b 1
