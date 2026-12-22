@echo off
REM First run on a Windows PC (ROADMAP S-02): runs the offline steps in order, stops at the first failure and writes
REM everything into ONE report file to send back. First run on a real Windows PC: 2026-12-22 (WD-020).
REM   Scripts\win-first-run.bat
REM Steps: 1 environment facts  2 Git LFS map check  3 vehicle assets  4 editor build  5 automation tests  6 game target build
REM It does NOT install Cesium, does NOT use any map service or token, and does NOT package (run win-package.bat afterwards).
REM Tests that need Cesium skip their body in this run; the report lists them (WD_ALLOW_SKIPS=1).
REM The report contains tool versions, paths on this PC and build/test output. It contains no token: the test run is
REM isolated from credentials, and error lines copied from the log are redacted by check_automation_log.py.
REM Any exit code other than 0 (including negative ones) stops the run.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
REM A variable named ERRORLEVEL in the caller's environment would hide the real exit codes.
set "ERRORLEVEL="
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
REM -find matches files, not folders: list every installed compiler (the folder name holds the toolset version).
"%VSWHERE%" -all -prerelease -products * -find "VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe" > "%REPORT%.msvc.log" 2>&1
type "%REPORT%.msvc.log" >> "%REPORT%" 2>&1
findstr /I /C:"cl.exe" "%REPORT%.msvc.log" >nul 2>&1
if errorlevel 1 echo MSVC toolset list: NOT FOUND by vswhere (unverified, the build step shows the toolchain) >> "%REPORT%"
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
echo -- step 3 output > "%REPORT%.step3.log"
call "%~dp0import-engine-vehicle.bat" >> "%REPORT%.step3.log" 2>&1
set "RC=%ERRORLEVEL%"
call :append_step 3
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=4 editor build"
echo [4/6] Editor build (this can take a long time)
echo. >> "%REPORT%"
echo == 4. win-build.bat >> "%REPORT%"
echo -- step 4 output > "%REPORT%.step4.log"
call "%~dp0win-build.bat" >> "%REPORT%.step4.log" 2>&1
set "RC=%ERRORLEVEL%"
call :append_step 4
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=5 automation tests"
echo [5/6] Automation tests
echo. >> "%REPORT%"
echo == 5. win-test.bat (WD_ALLOW_SKIPS=1: tests that need Cesium are listed as skipped) >> "%REPORT%"
echo -- step 5 output > "%REPORT%.step5.log"
call "%~dp0win-test.bat" >> "%REPORT%.step5.log" 2>&1
set "RC=%ERRORLEVEL%"
call :append_step 5
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=6 game target build"
echo [6/6] Game target build
echo. >> "%REPORT%"
echo == 6. win-build.bat game >> "%REPORT%"
echo -- step 6 output > "%REPORT%.step6.log"
call "%~dp0win-build.bat" game >> "%REPORT%.step6.log" 2>&1
set "RC=%ERRORLEVEL%"
call :append_step 6
if defined APPEND_FAIL goto :append_failed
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

REM :append_step <n> - adds the output file of step n to the report. A missing file or a failed append is remembered
REM in APPEND_FAIL: a report without the output of a step must never end with "ALL STEPS PASSED" (CONSULT-023).
:append_step
set "APPEND_FAIL="
REM The first line of the step file is written by this script. If it is not there, the file could not be written
REM (a failed redirection skips the command without a reliable exit code).
findstr /B /C:"-- step %~1 output" "%REPORT%.step%~1.log" >nul 2>&1
if errorlevel 1 set "APPEND_FAIL=the output file of step %~1 could not be written"
if defined APPEND_FAIL exit /b 0
REM The marker goes through the same redirection as the output, and is then looked up: a failed redirection does not
REM reliably set an exit code (seen on the first real run), the missing marker does show it.
(type "%REPORT%.step%~1.log" & echo -- end of step %~1 output) >> "%REPORT%"
findstr /C:"-- end of step %~1 output" "%REPORT%" >nul 2>&1
if errorlevel 1 set "APPEND_FAIL=the output of step %~1 could not be added to the report"
exit /b 0

:append_failed
echo.
echo FAILED at step %STEP%: %APPEND_FAIL% (the step itself returned exit code %RC%).
echo The step output files "%REPORT%.step*.log" are kept. Report: "%REPORT%"
echo FAILED: step "%STEP%": %APPEND_FAIL% (step exit code %RC%) >> "%REPORT%" 2>nul
echo RESULT: FAILED AT STEP %STEP% >> "%REPORT%" 2>nul
exit /b 1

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
