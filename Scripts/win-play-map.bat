@echo off
REM PARTLY RUN ON WINDOWS (WD-049, WD-052). 2026-12-24, over SSH: "offline" was run - finding the package, the marker
REM check, the log folder and the printed guide were confirmed. The game window was NOT created in the SSH session,
REM which has no screen (the game's OWN exit code 3 - not the "3 fell back" result listed below). So the window itself and the real map modes (map / network / v1) are
REM NOT VERIFIED - a person has to check them at the monitor of that PC.
REM Play WORLD DRIVE with the PACKAGED game in a window (a person drives - no -RenderOffscreen).
REM   Scripts\win-play-map.bat                     real map + the downtown block network (the default driving surface since
REM                                                WD-052: ?RoadSurface=santa_monica_surface - two loop drills, A and B, the
REM                                                open drill to the north end of Ocean Ave (WD-062), and free driving)
REM   Scripts\win-play-map.bat map                 the same
REM   Scripts\win-play-map.bat network             the same (old name, kept)
REM   Scripts\win-play-map.bat v1                  real map + the OLD single road: Ocean Ave strip and its route
REM                                                (?RoadSurface=v1). "oceanave" means the same
REM   Scripts\win-play-map.bat offline             the test track (no token is read, no map service is used)
REM   Scripts\win-play-map.bat street              the sample street we built (WD-076, ?StreetSample=1): no token is read, no question,
REM                                                no map service. NOT VERIFIED ON WINDOWS. Double-click: PLAY_STREET.bat
REM   Scripts\win-play-map.bat city                the whole downtown we built (WD-078, ?CityDistrict=1): same rules as street.
REM                                                NOT VERIFIED ON WINDOWS. Double-click: PLAY_CITY.bat
REM   Scripts\win-play-map.bat <mode> <folder>     mode = map, v1, offline, street or city; use that package folder instead of
REM                                                the newest Build\Win64-<time> folder that win-package.bat finished
REM The driving surface is always passed explicitly, so the packaged default does not matter here. A package without the
REM current network surface (older than WD-050) is REFUSED for map - it is not opened on v1 instead. Use "v1" for it.
REM WD-052 changes: only the "offline" path above was run on Windows (2026-12-24). Opening the real map is NOT VERIFIED.
REM   set WD_PLAY_MAP_YES=1                        do not ask before opening the real map
REM   --pause / --no-pause                         keep this window open at the end / do not (among the first four arguments)
REM   set WD_PLAY_MAP_PAUSE=1 (or 0)               the same, for a caller. The argument wins
REM KEEPING THE WINDOW (WD-070, NOT VERIFIED ON WINDOWS). Double-click Scripts\PLAY_REAL_MAP.bat, or this file: the window
REM stays until a key is pressed, so the last line ("==> what happened. NEXT: what to do") can be read. Every way out goes
REM through :finish. Without the switches this file decides by itself:
REM  - Explorer starts a double-clicked file as  cmd.exe /c ""<path>\win-play-map.bat" ", so CMDCMDLINE of that window holds
REM    "/c" and this file's name -> wait. A typed command, or a call from another batch file, does not -> do not wait.
REM  - SSH also uses "cmd /c <this file>", but sets SSH_CONNECTION -> do not wait.
REM  - PowerShell starts a typed .bat file with "cmd.exe /c" as well, so a call typed in PowerShell WAITS for a key too.
REM  - Left over: a scheduled task or a program that runs "cmd /c win-play-map.bat" looks like a double-click. It waits for a
REM    key if it has a console (with input from NUL, pause returns at once). Such callers must pass --no-pause. We chose this
REM    side on purpose: a needless wait costs one key, a closed window loses the only message a person gets.
REM The work is done by Scripts\Dev\play_map.py with the Python bundled with the engine (unit tests:
REM Scripts\Dev\test_play_map.py). This file only finds that Python and passes the arguments on.
REM What it guarantees (CONSULT-043):
REM  - map/v1 only start a package whose worlddrive-map-safe.txt (written by win-package.bat) has the required
REM    safety level - checked BEFORE the token is read. Older packages (before the request storm breaker) are refused.
REM  - The Cesium ion token is read from THIS checkout's Config\Secrets.ini and put ONLY into the environment of the game
REM    process (not into this console, not setx, not into the package, never printed). The game's own child processes
REM    can inherit it, and the Cesium plugin can write it into the game log when the token is rejected (KI-40).
REM  - So play.log is never shared: only the "share" folder of the run (drive*.csv, summary.txt without secrets,
REM    and drive-summary.txt - a Korean summary made from those drive*.csv files only, WD-060).
REM  - The exit code says what happened: 0 started on the requested world without a fallback, 2 no token, 3 fell back to the test track, 4 did not
REM    start on the requested world, 5 real map but not the requested driving surface, 1 refused/cancelled/no log, other = the
REM    game's own exit code (it ended abnormally).
REM The map start watchdog (-WDMapConnectTimeout) is NOT turned on (Config\DefaultGame.ini keeps it off until the root
REM arrival time was measured on a real network). The plugin request cache is left alone (Cesium default behaviour).
REM Messages are ASCII on purpose (see win-test.bat).
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"

REM --- Keep the window at the end? (see KEEPING THE WINDOW above) ---
set "PAUSE_AT_END=0"
setlocal EnableDelayedExpansion
set "HIT=0"
set "CL=!CMDCMDLINE!"
if defined CL (
  set "NO_NAME=!CL:win-play-map.bat=!"
  set "NO_C=!CL:/c=!"
  if not "!NO_NAME!"=="!CL!" if not "!NO_C!"=="!CL!" set "HIT=1"
)
endlocal & set "PAUSE_AT_END=%HIT%"
if defined SSH_CONNECTION set "PAUSE_AT_END=0"
if defined SSH_CLIENT set "PAUSE_AT_END=0"
if "%WD_PLAY_MAP_PAUSE%"=="0" set "PAUSE_AT_END=0"
if "%WD_PLAY_MAP_PAUSE%"=="1" set "PAUSE_AT_END=1"
for %%A in ("%~1" "%~2" "%~3" "%~4") do (
  if /i "%%~A"=="--no-pause" set "PAUSE_AT_END=0"
  if /i "%%~A"=="--pause" set "PAUSE_AT_END=1"
)

if not exist "%PYTHON%" goto :no_python
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" run --root "%ROOT%" %*
set "RC=%ERRORLEVEL%"
goto :finish

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%" (set UE_ROOT)
echo ==^> Nothing was started - Unreal Engine 5.8 was not found. NEXT: install it, or set UE_ROOT to its folder, then start again.
set "RC=1"

:finish
if not "%PAUSE_AT_END%"=="1" exit /b %RC%
echo.
echo (exit code %RC%) This window stays open until you press a key.
pause
exit /b %RC%
