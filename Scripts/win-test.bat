@echo off
REM Windows automation tests: opens the TestTrack map in game mode (no rendering) and runs WorldDrive.*. First run on a real Windows PC: 2026-12-22 (WD-020).
REM   Scripts\win-test.bat [filter]        default filter: WorldDrive (everything)
REM Same conditions and same verdict as Scripts/mac-test.sh (WD-004, CR-05):
REM   -UseFixedTimeStep -FPS=60   same time step as the Mac run
REM   -WDIsolatedAutomation       map service access is blocked (WD-001)
REM   Scripts\Dev\check_automation_log.py decides pass/fail: completion marker, engine exit code, found = completed,
REM   no failed test, no access violation, and for the default filter the test names must equal Scripts\Dev\expected-tests.txt.
REM   On failure it prints the error lines and the end of the log, so its output alone shows the cause.
REM   set WD_ALLOW_SKIPS=1  : tests that skip their body (e.g. Cesium is not installed) are listed but do not fail the run.
REM The last line printed is "RESULT: PASS" or "RESULT: FAIL".
REM Messages are ASCII on purpose: UTF-8 Korean inside a batch file can break parsing on a CP949 console.
setlocal
REM A variable named ERRORLEVEL in the caller's environment would hide the real exit codes.
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "FILTER=%~1"
if "%FILTER%"=="" set "FILTER=WorldDrive"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
set "LOG=%ROOT%\Saved\Logs\automation.log"
set "SKIP_ARG="
if "%WD_ALLOW_SKIPS%"=="1" set "SKIP_ARG=--allow-skips"

if not exist "%EDITOR%" goto :no_engine
if not exist "%PYTHON%" goto :no_python
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"
REM An older log must never be judged as this run (a failed redirection can skip the engine without an exit code).
REM A folder of that name is never deleted ("del" would empty it): fail instead.
if exist "%LOG%\" goto :stale_log
if exist "%LOG%" del "%LOG%" >nul 2>&1
if exist "%LOG%" goto :stale_log

"%EDITOR%" "%ROOT%\WorldDrive.uproject" "/Game/Maps/TestTrack?WorldSource=Offline" -game -ExecCmds="Automation RunTests %FILTER%; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation > "%LOG%" 2>&1
set "ENGINE_EXIT=%ERRORLEVEL%"
if not exist "%LOG%" goto :no_log
echo Log: "%LOG%"
"%PYTHON%" "%ROOT%\Scripts\Dev\check_automation_log.py" "%LOG%" --filter "%FILTER%" --engine-exit %ENGINE_EXIT% %SKIP_ARG%
set "VERDICT=%ERRORLEVEL%"
if "%VERDICT%"=="0" exit /b 0
exit /b 1

:stale_log
echo FAILED: the old log could not be removed (is another run still using it?): "%LOG%"
echo RESULT: FAIL
exit /b 1

:no_log
echo FAILED: the engine wrote no log (it did not start): "%LOG%"
echo RESULT: FAIL
exit /b 1

:no_engine
echo FAILED: engine executable not found: "%EDITOR%" (set UE_ROOT)
echo RESULT: FAIL
exit /b 1

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%"
echo RESULT: FAIL
exit /b 1
