@echo off
REM First run on a Windows PC (ROADMAP S-02): runs the offline steps in order, stops at the first failure and writes
REM everything into ONE report file to send back. First run on a real Windows PC: 2026-12-22 (WD-020).
REM   Scripts\win-first-run.bat
REM Steps: 1 environment facts  2 Git LFS map check  3 vehicle assets  4 editor build  5 automation tests  6 game target build
REM Cesium for Unreal must be installed first (Scripts\install-cesium.bat): it is a required plugin since WD-023, the
REM build fails without it. This script does NOT download it, does NOT use any map service or token, and does NOT
REM package (run win-package.bat afterwards).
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
set "WD_ALLOW_SKIPS="
set "CESIUM_UPLUGIN=%UE_ROOT%\Engine\Plugins\Marketplace\CesiumForUnreal\CesiumForUnreal.uplugin"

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
if exist "%CESIUM_UPLUGIN%" findstr /C:"VersionName" "%CESIUM_UPLUGIN%" >> "%REPORT%" 2>&1
if not exist "%CESIUM_UPLUGIN%" goto :no_cesium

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
call :run_step 3 import-engine-vehicle.bat
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=4 editor build"
echo [4/6] Editor build (this can take a long time)
echo. >> "%REPORT%"
echo == 4. win-build.bat >> "%REPORT%"
call :run_step 4 win-build.bat
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=5 automation tests"
echo [5/6] Automation tests
echo. >> "%REPORT%"
echo == 5. win-test.bat >> "%REPORT%"
call :run_step 5 win-test.bat
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

set "STEP=6 game target build"
echo [6/6] Game target build
echo. >> "%REPORT%"
echo == 6. win-build.bat game >> "%REPORT%"
call :run_step 6 win-build.bat game
if defined APPEND_FAIL goto :append_failed
if not "%RC%"=="0" goto :step_failed

REM Completeness before the verdict: the first line of this run and the output of every step must still be in the
REM report (a report that was moved, emptied or recreated during the run must not end with a pass).
set "MISSING="
findstr /B /C:"WORLD DRIVE - Windows first run report" "%REPORT%" >nul 2>&1
if errorlevel 1 set "MISSING=header"
for %%N in (3 4 5 6) do call :need_step %%N
if defined MISSING goto :report_incomplete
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

REM :run_step <n> <script> [argument] - runs one step script with its output in "<report>.step<n>.log" and adds that
REM file to the report. APPEND_FAIL is set when the step did not really run or its output is not in the report: a report
REM without the output of a step must never end with "ALL STEPS PASSED" (CONSULT-023).
REM Facts from the first real run that shaped this:
REM   - a helper process started by the engine keeps the redirection handle open after the step, so the step file is
REM     written through ONE redirection only and is never opened for writing again
REM   - a failed redirection skips the command and does not reliably set an exit code, so "the step ran" is proven by
REM     STEP_DONE, which only the inner routine sets
REM   - the copy into the report is done by PowerShell, which reports a failed read or a failed write with an exit code.
REM     The report is opened as an EXISTING file: a report that vanished must not be recreated with one step in it
:run_step
set "APPEND_FAIL="
set "STEP_DONE="
set "RC=1"
call :run_step_inner %* > "%REPORT%.step%~1.log" 2>&1
if not defined STEP_DONE set "RC=not executed"
if not defined STEP_DONE set "APPEND_FAIL=step %~1 did not run (its output file could not be written)"
if defined APPEND_FAIL exit /b 0
set "WD_STEP_FILE=%REPORT%.step%~1.log"
set "WD_REPORT_FILE=%REPORT%"
powershell -NoProfile -Command "try { $i=[IO.File]::Open($env:WD_STEP_FILE,'Open','Read','ReadWrite'); $o=[IO.File]::Open($env:WD_REPORT_FILE,'Open','Write','Read'); [void]$o.Seek(0,'End'); $i.CopyTo($o); $o.Close(); $i.Close(); exit 0 } catch { Write-Output $_.Exception.Message; exit 1 }"
if not "%ERRORLEVEL%"=="0" set "APPEND_FAIL=the output of step %~1 could not be added to the report"
exit /b 0

:run_step_inner
echo -- step %~1 output
call "%~dp0%~2" %~3
set "RC=%ERRORLEVEL%"
set "STEP_DONE=1"
exit /b 0

:need_step
findstr /B /C:"-- step %~1 output" "%REPORT%" >nul 2>&1
if errorlevel 1 set "MISSING=%MISSING% step%~1"
exit /b 0

:append_failed
echo.
echo FAILED at step %STEP%: %APPEND_FAIL% (exit code of the step itself: %RC%).
echo The step output files "%REPORT%.step*.log" are kept. Report: "%REPORT%"
echo FAILED: step "%STEP%": %APPEND_FAIL% (exit code of the step itself: %RC%) >> "%REPORT%" 2>nul
echo RESULT: FAILED AT STEP %STEP% >> "%REPORT%" 2>nul
exit /b 1

:no_report
echo FAILED: cannot write the report file: "%REPORT%"
exit /b 1

:report_incomplete
echo FAILED: all steps ran, but the report file is incomplete (missing:%MISSING%; disk full, or the file was changed during the run?): "%REPORT%"
exit /b 1

:no_engine
echo FAILED: engine not found under "%UE_ROOT%" (set UE_ROOT) >> "%REPORT%"
goto :failed

:no_cesium
echo FAILED: Cesium for Unreal is not installed ("%CESIUM_UPLUGIN%"). Run Scripts\install-cesium.bat first (about 1.2 GB, administrator prompt). >> "%REPORT%"
echo Cesium for Unreal is not installed. Run Scripts\install-cesium.bat first (about 1.2 GB download), then run this again.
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
