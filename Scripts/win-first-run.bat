@echo off
REM First run on a Windows PC (ROADMAP S-02): runs the offline steps in order, stops at the first failure and writes
REM everything into ONE report file to send back. NOT VERIFIED ON WINDOWS - this script itself has never been run.
REM   Scripts\win-first-run.bat
REM Steps: 1 environment facts  2 Git LFS map check  3 vehicle assets  4 editor build  5 automation tests  6 game target build
REM It does NOT install Cesium, does NOT use any map service or token, and does NOT package (run win-package.bat afterwards).
REM Tests that need Cesium skip their body in this run; the report lists them (WD_ALLOW_SKIPS=1).
REM The report contains tool versions, paths on this PC and build/test output. It contains no token: the test run is
REM isolated from credentials, and error lines copied from the log are redacted by check_automation_log.py.
REM Any exit code other than 0 (including negative ones) stops the run.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"
set "REPORT=%ROOT%\Saved\Logs\win-first-run-%STAMP%-%RANDOM%.txt"
set "STEP=0 start"
REM Each step writes to its own file and the file is appended afterwards: on the first real run a helper process
REM started by the engine kept the report handle open, and the next step could no longer write into the report.
REM One file per step, because the same helper would keep a shared step file open as well.
set "WD_ALLOW_SKIPS=1"

if exist "%REPORT%" goto :no_report
echo WORLD DRIVE - Windows first run report > "%REPORT%"
if not exist "%REPORT%" goto :no_report
echo Started: %DATE% %TIME% >> "%REPORT%"
echo UE_ROOT: "%UE_ROOT%" >> "%REPORT%"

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
echo -- Graphics adapters (AdapterRAM is a 32-bit value and is wrong above 4 GB; see the registry value below) >> "%REPORT%"
powershell -NoProfile -Command "Get-CimInstance Win32_VideoController | Format-List Name,AdapterRAM,DriverVersion" >> "%REPORT%" 2>&1
echo -- Graphics memory from the registry (qwMemorySize, bytes) >> "%REPORT%"
powershell -NoProfile -Command "Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0*' -ErrorAction SilentlyContinue | Format-List DriverDesc,'HardwareInformation.qwMemorySize'" >> "%REPORT%" 2>&1
echo -- Visual Studio installations, MSVC toolsets, Windows SDKs >> "%REPORT%"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto :no_vswhere
"%VSWHERE%" -all -prerelease -products * -property catalog_productDisplayVersion >> "%REPORT%" 2>&1
REM vswhere lists the toolset folders itself. A "for /f" over a quoted path with (x86) broke the parser on the first real run.
"%VSWHERE%" -all -prerelease -products * -find "VC\Tools\MSVC\*" >> "%REPORT%" 2>&1
goto :after_vswhere
:no_vswhere
echo vswhere.exe not found >> "%REPORT%"
:after_vswhere
dir /b "%ProgramFiles(x86)%\Windows Kits\10\Include" >> "%REPORT%" 2>&1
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
call "%~dp0import-engine-vehicle.bat" > "%REPORT%.step3.log" 2>&1
set "RC=%ERRORLEVEL%"
type "%REPORT%.step3.log" >> "%REPORT%"
if not "%RC%"=="0" goto :step_failed

set "STEP=4 editor build"
echo [4/6] Editor build (this can take a long time)
echo. >> "%REPORT%"
echo == 4. win-build.bat >> "%REPORT%"
call "%~dp0win-build.bat" > "%REPORT%.step4.log" 2>&1
set "RC=%ERRORLEVEL%"
type "%REPORT%.step4.log" >> "%REPORT%"
if not "%RC%"=="0" goto :step_failed

set "STEP=5 automation tests"
echo [5/6] Automation tests
echo. >> "%REPORT%"
echo == 5. win-test.bat (WD_ALLOW_SKIPS=1: tests that need Cesium are listed as skipped) >> "%REPORT%"
call "%~dp0win-test.bat" > "%REPORT%.step5.log" 2>&1
set "RC=%ERRORLEVEL%"
type "%REPORT%.step5.log" >> "%REPORT%"
if not "%RC%"=="0" goto :step_failed

set "STEP=6 game target build"
echo [6/6] Game target build
echo. >> "%REPORT%"
echo == 6. win-build.bat game >> "%REPORT%"
call "%~dp0win-build.bat" game > "%REPORT%.step6.log" 2>&1
set "RC=%ERRORLEVEL%"
type "%REPORT%.step6.log" >> "%REPORT%"
if not "%RC%"=="0" goto :step_failed

echo. >> "%REPORT%"
echo RESULT: ALL STEPS PASSED >> "%REPORT%"
echo Finished: %DATE% %TIME% >> "%REPORT%"
REM The report must really hold the final line (a full disk would lose it).
findstr /C:"RESULT: ALL STEPS PASSED" "%REPORT%" >nul
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :report_incomplete
echo.
echo ALL STEPS PASSED. Please send this file back: "%REPORT%"
echo Next (by hand): open WorldDrive.uproject and press Play, then Scripts\win-package.bat. See BUILD_WINDOWS.md.
exit /b 0

:no_report
echo FAILED: cannot write the report file: "%REPORT%"
exit /b 1

:report_incomplete
echo FAILED: all steps ran, but the report file is incomplete (disk full?): "%REPORT%"
exit /b 1

:no_engine
echo FAILED: engine not found under "%UE_ROOT%" (set UE_ROOT) >> "%REPORT%"
goto :failed

:no_map
echo FAILED: Content\Maps\TestTrack.umap does not exist >> "%REPORT%"
goto :failed

:lfs_pointer
echo FAILED: TestTrack.umap is a Git LFS pointer, not the real file. Run: git lfs install, then git lfs pull >> "%REPORT%"
goto :failed

:step_failed
echo FAILED: step "%STEP%" returned exit code %RC% >> "%REPORT%"
goto :failed

:failed
echo RESULT: FAILED AT STEP %STEP% >> "%REPORT%"
echo Finished: %DATE% %TIME% >> "%REPORT%"
echo.
echo FAILED at step %STEP%. Please send this file back: "%REPORT%"
exit /b 1
