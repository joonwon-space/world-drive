@echo off
REM First run on a Windows PC (ROADMAP S-02): runs the offline steps in order, stops at the first failure and writes
REM everything into one report file to send back. NOT VERIFIED ON WINDOWS - this script itself has never been run.
REM   Scripts\win-first-run.bat
REM Steps: 1 environment facts  2 Git LFS map check  3 vehicle assets  4 editor build  5 automation tests  6 game target build
REM It does NOT install Cesium, does NOT use any map service or token, and does NOT package (run win-package.bat afterwards).
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "ROOT=%~dp0.."
set "STAMP=%DATE:/=%-%TIME::=%"
set "STAMP=%STAMP: =0%"
set "STAMP=%STAMP:.=%"
set "STAMP=%STAMP:,=%"
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"
set "REPORT=%ROOT%\Saved\Logs\win-first-run-%STAMP%.txt"
set "STEP=0 start"

echo WORLD DRIVE - Windows first run report > "%REPORT%"
echo Started: %DATE% %TIME% >> "%REPORT%"
echo UE_ROOT: %UE_ROOT% >> "%REPORT%"

set "STEP=1 environment"
echo [1/6] Environment
echo. >> "%REPORT%"
echo == 1. Environment >> "%REPORT%"
ver >> "%REPORT%" 2>&1
git --version >> "%REPORT%" 2>&1
git lfs version >> "%REPORT%" 2>&1
git -C "%ROOT%" rev-parse HEAD >> "%REPORT%" 2>&1
git -C "%ROOT%" status --short >> "%REPORT%" 2>&1
if exist "%UE_ROOT%\Engine\Build\Build.version" type "%UE_ROOT%\Engine\Build\Build.version" >> "%REPORT%"
echo -- Graphics adapters (name, memory in bytes, driver) >> "%REPORT%"
powershell -NoProfile -Command "Get-CimInstance Win32_VideoController | Format-List Name,AdapterRAM,DriverVersion" >> "%REPORT%" 2>&1
echo -- Visual Studio installations >> "%REPORT%"
if exist "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -all -prerelease -products * -property catalog_productDisplayVersion >> "%REPORT%" 2>&1
if not exist "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" goto :no_engine

set "STEP=2 Git LFS map"
echo [2/6] Git LFS map check
echo. >> "%REPORT%"
echo == 2. Git LFS map >> "%REPORT%"
if not exist "%ROOT%\Content\Maps\TestTrack.umap" goto :no_map
set "MAPSIZE=0"
for %%F in ("%ROOT%\Content\Maps\TestTrack.umap") do set "MAPSIZE=%%~zF"
echo TestTrack.umap size: %MAPSIZE% bytes >> "%REPORT%"
REM A Git LFS pointer file is about 130 bytes of text. The real map is tens of kilobytes.
if %MAPSIZE% LSS 10000 goto :lfs_pointer

set "STEP=3 vehicle assets"
echo [3/6] Vehicle assets
echo. >> "%REPORT%"
echo == 3. import-engine-vehicle.bat >> "%REPORT%"
call "%~dp0import-engine-vehicle.bat" >> "%REPORT%" 2>&1
if errorlevel 1 goto :step_failed

set "STEP=4 editor build"
echo [4/6] Editor build (this can take a long time)
echo. >> "%REPORT%"
echo == 4. win-build.bat >> "%REPORT%"
call "%~dp0win-build.bat" >> "%REPORT%" 2>&1
if errorlevel 1 goto :step_failed

set "STEP=5 automation tests"
echo [5/6] Automation tests
echo. >> "%REPORT%"
echo == 5. win-test.bat >> "%REPORT%"
call "%~dp0win-test.bat" >> "%REPORT%" 2>&1
if errorlevel 1 goto :step_failed

set "STEP=6 game target build"
echo [6/6] Game target build
echo. >> "%REPORT%"
echo == 6. win-build.bat game >> "%REPORT%"
call "%~dp0win-build.bat" game >> "%REPORT%" 2>&1
if errorlevel 1 goto :step_failed

echo. >> "%REPORT%"
echo RESULT: ALL STEPS PASSED >> "%REPORT%"
echo Finished: %DATE% %TIME% >> "%REPORT%"
echo.
echo ALL STEPS PASSED. Please send this file back: %REPORT%
echo Next (by hand): open WorldDrive.uproject and press Play, then Scripts\win-package.bat. See BUILD_WINDOWS.md.
exit /b 0

:no_engine
echo FAILED: engine not found under %UE_ROOT% (set UE_ROOT) >> "%REPORT%"
goto :failed

:no_map
echo FAILED: Content\Maps\TestTrack.umap does not exist >> "%REPORT%"
goto :failed

:lfs_pointer
echo FAILED: TestTrack.umap is a Git LFS pointer, not the real file. Run: git lfs install, then git lfs pull >> "%REPORT%"
goto :failed

:step_failed
echo FAILED: step "%STEP%" returned a non-zero exit code >> "%REPORT%"
goto :failed

:failed
echo RESULT: FAILED AT STEP %STEP% >> "%REPORT%"
echo Finished: %DATE% %TIME% >> "%REPORT%"
echo.
echo FAILED at step %STEP%. Please send this file back: %REPORT%
if exist "%ROOT%\Saved\Logs\automation.log" echo If the failed step is the tests, also send: %ROOT%\Saved\Logs\automation.log
exit /b 1
