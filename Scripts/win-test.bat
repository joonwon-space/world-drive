@echo off
REM Windows automation tests: opens the TestTrack map in game mode (no rendering) and runs WorldDrive.*. NOT VERIFIED ON WINDOWS.
REM   Scripts\win-test.bat [filter]        default filter: WorldDrive (everything)
REM Same conditions and same verdict as Scripts/mac-test.sh (WD-004, CR-05):
REM   -UseFixedTimeStep -FPS=60   same time step as the Mac run
REM   -WDIsolatedAutomation       map service access is blocked (WD-001)
REM   Scripts\Dev\check_automation_log.py decides pass/fail: completion marker, engine exit code, found = completed > 0,
REM   no failed test, no access violation, and for the default filter the test names must equal Scripts\Dev\expected-tests.txt.
REM Messages are ASCII on purpose: UTF-8 Korean inside a batch file can break parsing on a CP949 console.
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "ROOT=%~dp0.."
set "FILTER=%~1"
if "%FILTER%"=="" set "FILTER=WorldDrive"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
set "LOG=%ROOT%\Saved\Logs\automation.log"

if not exist "%EDITOR%" goto :no_engine
if not exist "%PYTHON%" goto :no_python
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"

"%EDITOR%" "%ROOT%\WorldDrive.uproject" "/Game/Maps/TestTrack?WorldSource=Offline" -game -ExecCmds="Automation RunTests %FILTER%; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation > "%LOG%" 2>&1
set "ENGINE_EXIT=%ERRORLEVEL%"
findstr /C:"Test Completed" /C:"TEST COMPLETE" "%LOG%"
"%PYTHON%" "%ROOT%\Scripts\Dev\check_automation_log.py" "%LOG%" --filter "%FILTER%" --engine-exit %ENGINE_EXIT%
set "VERDICT=%ERRORLEVEL%"
echo Log: %LOG%
exit /b %VERDICT%

:no_engine
echo FAILED: engine executable not found: %EDITOR% (set UE_ROOT)
exit /b 1

:no_python
echo FAILED: the Python bundled with the engine was not found: %PYTHON%
exit /b 1
