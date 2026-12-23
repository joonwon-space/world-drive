@echo off
REM DRAFT - NOT RUN ON WINDOWS YET (WD-038, 2026-12-23). Read it before the first run.
REM Opens the REAL map (Google Photorealistic 3D Tiles via Cesium ion) ONCE with the PACKAGED game and checks the log.
REM This script MAKES REAL REQUESTS to Cesium ion and Google (free quota). Run it only after the PO approved the run.
REM   set WD_ALLOW_MAP_SERVICE_TESTS=1
REM   set WORLDDRIVE_CESIUM_ION_TOKEN=<token>          (environment variable only - never copy Secrets.ini into a package)
REM   Scripts\win-map-check.bat                        uses the most recently changed Build\Win64-* folder from win-package.bat
REM   Scripts\win-map-check.bat <folder>               uses that package folder
REM   set WD_MAP_CHECK_SECONDS=60                      hard time limit for the game process (default 60, 30..300)
REM   set WD_MAP_CHECK_SURFACE=v1                      check the old single road (Ocean Ave strip) instead: ?RoadSurface=v1
REM What is checked about the driving surface (WD-052 - NOT RUN ON WINDOWS YET): the game is started WITHOUT a RoadSurface
REM option, so the packaged default decides. Since WD-052 that default is the downtown block network
REM (Config\DefaultGame.ini [WorldDrive.World] RoadSurface=santa_monica_surface). The summary prints the surface, who chose it
REM (default from config / URL option) and whether it was built; the check FAILS when the default run did not start on
REM the network surface. A package without the current network surface is refused before the token is used
REM (play_map.py check-package --mode map). With WD_MAP_CHECK_SURFACE=v1 the run asks for v1 and must start on v1.
REM Expected request count for a healthy run (estimate, not measured): 1 Cesium ion endpoint request + 1 Google root
REM request + the tile requests for the start view. The request storm breaker (WD-038) stops the tileset after
REM 5 load starts in 60 s (the WD-034 shape: 2 inside spawning, then 1 per tick - stopped on the 3rd tick), so a broken
REM package costs at most about 5 root requests. The credit system pre-check stops the WD-034 cause with 0 requests.
REM After the run: the summary (counts only, no log lines), and the plugin request cache in the package folder
REM (cesium-request-cache.sqlite*) is deleted BEFORE and after the run (so no answer comes from an old cache).
REM The log can contain the token (KI-40) - do not share it.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if not "%WD_ALLOW_MAP_SERVICE_TESTS%"=="1" goto :not_allowed
if "%WORLDDRIVE_CESIUM_ION_TOKEN%"=="" goto :no_token
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
set "LIMIT=60"
if not "%WD_MAP_CHECK_SECONDS%"=="" set "LIMIT=%WD_MAP_CHECK_SECONDS%"
set /a LIMIT_NUM=%LIMIT% 2>nul
if "%LIMIT_NUM%"=="" goto :bad_limit
if %LIMIT_NUM% LSS 30 goto :bad_limit
if %LIMIT_NUM% GTR 300 goto :bad_limit
REM The start watchdog logs "root tileset arrived (N s)" - it ends 15 s before the hard limit.
set /a WATCH=%LIMIT_NUM%-15
set "CHECK_MODE=map"
set "SURFACE_URL="
set "SURFACE_EXPECT=network"
if "%WD_MAP_CHECK_SURFACE%"=="" goto :surface_done
if /i not "%WD_MAP_CHECK_SURFACE%"=="v1" goto :bad_surface
set "CHECK_MODE=v1"
set "SURFACE_URL=?RoadSurface=v1"
set "SURFACE_EXPECT=v1"
:surface_done
set "PKG="
if not "%~1"=="" set "PKG=%~f1"
if not "%PKG%"=="" goto :have_pkg
for /f "delims=" %%D in ('dir /b /ad /o-d "%ROOT%\Build\Win64-*" 2^>nul') do if not defined PKG if exist "%ROOT%\Build\%%D\worlddrive-package-ok.txt" set "PKG=%ROOT%\Build\%%D"
:have_pkg
if "%PKG%"=="" goto :no_pkg
if not exist "%PKG%\worlddrive-package-ok.txt" goto :no_marker
set "GAME=%PKG%\WorldDrive\Binaries\Win64\WorldDrive.exe"
if not exist "%GAME%" goto :no_game
if not exist "%PYTHON%" goto :no_python
REM A token file inside the package would be read in addition to the environment variable - refuse.
if exist "%PKG%\WorldDrive\Config\Secrets.ini" goto :secrets_in_pkg
REM A package older than the request storm breaker must not get the token (WD-049, CONSULT-043 CR-043-01).
REM Fail closed (CONSULT-043, 2nd review): go on ONLY when the checker returned exactly 0 AND its first line starts with
REM "OK: ". A crash (negative or large exception code), a missing answer or any other code refuses. "if errorlevel 1"
REM would let negative codes through. Same rule as play_map.py gate_passed (unit tested).
set "CHECK_OUT=%TEMP%\wd-map-check-%RANDOM%%RANDOM%.txt"
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" check-package --package "%PKG%" --mode %CHECK_MODE% > "%CHECK_OUT%" 2>&1
set "CHECK_RC=%ERRORLEVEL%"
type "%CHECK_OUT%" 2>nul
set "CHECK_LINE="
if exist "%CHECK_OUT%" set /p CHECK_LINE=<"%CHECK_OUT%"
if exist "%CHECK_OUT%" del /f /q "%CHECK_OUT%" >nul 2>&1
if not "%CHECK_RC%"=="0" goto :not_map_safe
if not defined CHECK_LINE goto :not_map_safe
if not "%CHECK_LINE:~0,4%"=="OK: " goto :not_map_safe
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "LOG=%PKG%\map-check-%STAMP%-%RANDOM%%RANDOM%.log"
if exist "%LOG%" goto :log_exists
set "WORLDDRIVE_GOOGLE_MAPS_KEY="
call :delete_cache
REM No world source option: the game chooses the real map because the token variable is set.
REM No RoadSurface option either (unless WD_MAP_CHECK_SURFACE=v1): the packaged default picks the driving surface.
REM -RenderOffscreen: no window (works from SSH). -WDMapConnectTimeout: start watchdog on for this run only.
set "WD_GAME=%GAME%"
set "WD_ARGS=/Game/Maps/TestTrack%SURFACE_URL% -RenderOffscreen -ResX=1280 -ResY=720 -unattended -nosplash -nosound -WDMapConnectTimeout=%WATCH% -abslog="%LOG%""
set "WD_LIMIT_MS=%LIMIT_NUM%000"
echo Package: "%PKG%"
echo Time limit: %LIMIT_NUM% s (start watchdog %WATCH% s)
echo Driving surface expected: %SURFACE_EXPECT% (network = the packaged default, v1 = old single road asked by URL option)
REM Start-Process + WaitForExit(limit): the game does not quit by itself, so reaching the limit is the NORMAL end of
REM this check - the game is killed then (exit code 124 from this step). The last second of the log can be lost.
powershell -NoProfile -Command "$p = Start-Process -FilePath $env:WD_GAME -ArgumentList $env:WD_ARGS -PassThru; if (-not $p.WaitForExit([int]$env:WD_LIMIT_MS)) { Stop-Process -Id $p.Id -Force; $p.WaitForExit(); exit 124 }; exit $p.ExitCode"
set "GAME_EXIT=%ERRORLEVEL%"
set "WORLDDRIVE_CESIUM_ION_TOKEN="
set "TIMED_OUT_ARG="
if "%GAME_EXIT%"=="124" set "TIMED_OUT_ARG=--timed-out"
call :delete_cache
echo Log: "%LOG%"
if not exist "%LOG%" goto :no_log
"%PYTHON%" -I "%ROOT%\Scripts\Dev\summarize_map_check.py" "%LOG%" --engine-exit %GAME_EXIT% %TIMED_OUT_ARG% --expect-surface %SURFACE_EXPECT%
set "VERDICT=%ERRORLEVEL%"
echo NOTE: the log can contain the token (KI-40). Do not share it; delete it when the result is recorded.
if "%VERDICT%"=="0" exit /b 0
exit /b 1

:delete_cache
REM The plugin writes its request cache next to the game (WD-034: Build\Win64-*\WorldDrive\cesium-request-cache.sqlite).
for %%C in ("%PKG%\WorldDrive\cesium-request-cache.sqlite*") do del /f /q "%%~fC" >nul 2>&1
if exist "%PKG%\WorldDrive\cesium-request-cache.sqlite" echo WARNING: could not delete "%PKG%\WorldDrive\cesium-request-cache.sqlite" - delete it by hand.
exit /b 0

:not_allowed
echo REFUSED: this script sends real requests to the map services. Set WD_ALLOW_MAP_SERVICE_TESTS=1 after the PO approved the run.
echo RESULT: FAIL
exit /b 1

:no_token
echo REFUSED: WORLDDRIVE_CESIUM_ION_TOKEN is not set. Pass the token only as an environment variable.
echo RESULT: FAIL
exit /b 1

:bad_surface
echo FAILED: WD_MAP_CHECK_SURFACE must be empty (the default surface) or v1 (got "%WD_MAP_CHECK_SURFACE%").
echo RESULT: FAIL
exit /b 1

:bad_limit
echo FAILED: WD_MAP_CHECK_SECONDS must be a number from 30 to 300 (got "%LIMIT%").
echo RESULT: FAIL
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

:not_map_safe
echo REFUSED: this package cannot be used for this check (see the line above). Package again with Scripts\win-package.bat.
echo A package without the current network surface can only be checked with WD_MAP_CHECK_SURFACE=v1.
echo RESULT: FAIL
exit /b 1

:secrets_in_pkg
echo REFUSED: "%PKG%\WorldDrive\Config\Secrets.ini" exists. Delete it - the token must come only from the environment variable.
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
