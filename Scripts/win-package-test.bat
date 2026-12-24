@echo off
REM Runs the automation tests with the PACKAGED game (not the editor). First run on a real Windows PC: 2026-12-22 (WD-020).
REM   Scripts\win-package-test.bat                 uses the most recently changed Build\Win64-* folder that win-package.bat finished
REM                                                (it must hold the marker file worlddrive-package-ok.txt)
REM   Scripts\win-package-test.bat <folder>        uses that package folder
REM Shows that the cooked content and the game target really run and that the road data is read from the package.
REM Same arguments and same verdict as win-test.bat (no rendering, fixed time step, map service access blocked).
REM The log is written with -abslog because a packaged Windows game has no console to redirect. Every run uses a new
REM log file name; only that file counts, so an older successful log can never be taken for this run.
REM The package holds no token, and WORLDDRIVE_* token variables are cleared for this run.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
REM set WD_ALLOW_SKIPS=1 : same meaning as in win-test.bat (a package built without Cesium skips four test bodies).
set "SKIP_ARG="
if "%WD_ALLOW_SKIPS%"=="1" set "SKIP_ARG=--allow-skips"
set "PKG="
if not "%~1"=="" set "PKG=%~f1"
if not "%PKG%"=="" goto :have_pkg
for /f "delims=" %%D in ('dir /b /ad /o-d "%ROOT%\Build\Win64-*" 2^>nul') do if not defined PKG if exist "%ROOT%\Build\%%D\worlddrive-package-ok.txt" set "PKG=%ROOT%\Build\%%D"
:have_pkg
if "%PKG%"=="" goto :no_pkg
REM Also a folder given by hand must be a package that passed win-package.bat's checks.
if not exist "%PKG%\worlddrive-package-ok.txt" goto :no_marker
set "GAME=%PKG%\WorldDrive\Binaries\Win64\WorldDrive.exe"
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "LOG=%PKG%\packaged-game-tests-%STAMP%-%RANDOM%%RANDOM%.log"
if not exist "%GAME%" goto :no_game
if not exist "%PYTHON%" goto :no_python
if exist "%LOG%" goto :log_exists
set "WORLDDRIVE_CESIUM_ION_TOKEN="
set "WORLDDRIVE_GOOGLE_MAPS_KEY="
echo Package: "%PKG%"
start "" /wait "%GAME%" "/Game/Maps/TestTrack?WorldSource=Offline" -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation -FORCELOGFLUSH -abslog="%LOG%"
set "GAME_EXIT=%ERRORLEVEL%"
echo Log: "%LOG%"
if not exist "%LOG%" goto :no_log
"%PYTHON%" "%ROOT%\Scripts\Dev\check_automation_log.py" "%LOG%" --engine-exit %GAME_EXIT% --packaged-headless %SKIP_ARG%
set "VERDICT=%ERRORLEVEL%"
if "%VERDICT%"=="0" exit /b 0
exit /b 1

:no_pkg
echo FAILED: no finished package folder Build\Win64-* (with worlddrive-package-ok.txt) found. Run Scripts\win-package.bat first.
echo RESULT: FAIL
exit /b 1

:no_marker
echo FAILED: "%PKG%" has no worlddrive-package-ok.txt - it is not a package that passed win-package.bat.
echo RESULT: FAIL
exit /b 1

:no_game
echo FAILED: packaged game executable not found: "%GAME%"
echo RESULT: FAIL
exit /b 1

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%"
echo RESULT: FAIL
exit /b 1

:log_exists
echo FAILED: log file already exists, run again: "%LOG%"
echo RESULT: FAIL
exit /b 1

:no_log
echo FAILED: the game wrote no log at the expected path (exit code %GAME_EXIT%): "%LOG%"
echo RESULT: FAIL
exit /b 1
