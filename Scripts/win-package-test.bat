@echo off
REM Runs the automation tests with the PACKAGED game (not the editor). NOT VERIFIED ON WINDOWS.
REM   Scripts\win-package-test.bat                 uses the newest Build\Win64-* folder made by win-package.bat
REM   Scripts\win-package-test.bat <folder>        uses that package folder
REM Shows that the cooked content and the game target really run and that the road data is read from the package.
REM Same arguments and same verdict as win-test.bat (no rendering, fixed time step, map service access blocked).
REM The log is written with -abslog because a packaged Windows game has no console to redirect.
REM The package holds no token, and WORLDDRIVE_* token variables are cleared for this run.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
set "PKG=%~1"
if not "%PKG%"=="" goto :have_pkg
for /f "delims=" %%D in ('dir /b /ad /o-n "%ROOT%\Build\Win64-*" 2^>nul') do if not defined PKG set "PKG=%ROOT%\Build\%%D"
:have_pkg
if "%PKG%"=="" goto :no_pkg
set "GAME=%PKG%\WorldDrive\Binaries\Win64\WorldDrive.exe"
set "LOG=%PKG%\packaged-game-tests.log"
if not exist "%GAME%" goto :no_game
if not exist "%PYTHON%" goto :no_python
if exist "%LOG%" del "%LOG%"
set "WORLDDRIVE_CESIUM_ION_TOKEN="
set "WORLDDRIVE_GOOGLE_MAPS_KEY="
echo Package: "%PKG%"
start "" /wait "%GAME%" "/Game/Maps/TestTrack?WorldSource=Offline" -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation -abslog="%LOG%"
set "GAME_EXIT=%ERRORLEVEL%"
echo Log: "%LOG%"
if not exist "%LOG%" goto :no_log
"%PYTHON%" "%ROOT%\Scripts\Dev\check_automation_log.py" "%LOG%" --engine-exit %GAME_EXIT%
set "VERDICT=%ERRORLEVEL%"
if "%VERDICT%"=="0" exit /b 0
exit /b 1

:no_pkg
echo FAILED: no package folder Build\Win64-* found. Run Scripts\win-package.bat first.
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

:no_log
echo FAILED: the game wrote no log (exit code %GAME_EXIT%): "%LOG%"
echo RESULT: FAIL
exit /b 1
