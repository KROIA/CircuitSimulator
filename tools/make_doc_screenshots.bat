@echo off
setlocal EnableExtensions

REM ----------------------------------------------------------------
REM make_doc_screenshots.bat <docs repo path>
REM
REM Regenerates the screenshots of the documentation site (T-150): runs the GuiTests suite
REM TST_docScreenshots of the x64-Release build with CS_DOC_SCREENSHOTS set to a fresh temporary
REM folder, then copies the PNG files it wrote to <docs repo>\docs\assets\screenshots\ (same file
REM names as SHOTLIST.md; installer-data-folder.png is not generated and stays as it is).
REM Build first:  build.bat x64-Release
REM The suite opens windows and sends synthetic input to them: do not use mouse or keyboard while it runs.
REM ----------------------------------------------------------------

set "docs=%~1"
if "%docs%"=="" (
    echo Usage: make_doc_screenshots.bat ^<docs repo path^>
    exit /b 2
)
if not exist "%docs%\docs\assets\screenshots\" (
    echo ERROR: "%docs%\docs\assets\screenshots" not found.
    exit /b 2
)

pushd "%~dp0.."
set "tests=%CD%\installation\bin\GuiTests.exe"
popd
if not exist "%tests%" (
    echo ERROR: "%tests%" not found. Build first: build.bat x64-Release
    exit /b 2
)

set "out=%TEMP%\cs_doc_screenshots"
if exist "%out%\" rmdir /s /q "%out%"
mkdir "%out%"

set "CS_DOC_SCREENSHOTS=%out%"
"%tests%" TST_docScreenshots
set "result=%ERRORLEVEL%"
set "CS_DOC_SCREENSHOTS="
if not "%result%"=="0" (
    echo ERROR: TST_docScreenshots failed ^(%result%^); nothing copied. The images so far are in "%out%".
    exit /b 1
)

copy /y "%out%\*.png" "%docs%\docs\assets\screenshots\" >nul
if errorlevel 1 (
    echo ERROR: copying to "%docs%\docs\assets\screenshots" failed.
    exit /b 1
)
echo Screenshots copied to "%docs%\docs\assets\screenshots".
exit /b 0
