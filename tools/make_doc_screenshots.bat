@echo off
setlocal EnableExtensions

REM ----------------------------------------------------------------
REM make_doc_screenshots.bat <docs repo path>
REM
REM Regenerates the screenshots and the tutorial videos of the documentation site (T-150, T-151):
REM runs the GuiTests suites TST_docScreenshots and TST_docAnimations of the x64-Release build with
REM CS_DOC_SCREENSHOTS set to a fresh temporary folder, copies the PNG files to
REM <docs repo>\docs\assets\screenshots\ (same file names as SHOTLIST.md; installer-data-folder.png
REM is not generated and stays as it is), then turns the frame folders anim\<scene>\ into
REM <docs repo>\docs\assets\videos\<scene>.mp4, .webm and -poster.png with the docs repo's
REM tools\make_videos.py (Python 3 with imageio-ffmpeg: python -m pip install --user -r
REM <docs repo>\tools\requirements-media.txt). Without that script or Python the videos are skipped.
REM Build first:  build.bat x64-Release
REM The suites open windows and send synthetic input to them: do not use mouse or keyboard while they run.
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
"%tests%" TST_docScreenshots TST_docAnimations
set "result=%ERRORLEVEL%"
set "CS_DOC_SCREENSHOTS="
if not "%result%"=="0" (
    echo ERROR: TST_docScreenshots or TST_docAnimations failed ^(%result%^); nothing copied. The images so far are in "%out%".
    exit /b 1
)

copy /y "%out%\*.png" "%docs%\docs\assets\screenshots\" >nul
if errorlevel 1 (
    echo ERROR: copying to "%docs%\docs\assets\screenshots" failed.
    exit /b 1
)
echo Screenshots copied to "%docs%\docs\assets\screenshots".

set "videos=%docs%\tools\make_videos.py"
if not exist "%videos%" (
    echo "%videos%" not found: no videos made. The frames are in "%out%\anim".
    exit /b 0
)
where python >nul 2>&1
if errorlevel 1 (
    echo Python not found on PATH: no videos made. The frames are in "%out%\anim".
    exit /b 0
)
python "%videos%" "%out%\anim" "%docs%\docs\assets\videos"
if errorlevel 1 (
    echo ERROR: make_videos.py failed. The frames are in "%out%\anim".
    exit /b 1
)
echo Videos written to "%docs%\docs\assets\videos".
exit /b 0
