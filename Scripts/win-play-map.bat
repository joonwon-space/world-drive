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
REM   Scripts\win-play-map.bat <mode> <folder>     mode = map, v1 or offline; use that package folder instead of
REM                                                the newest Build\Win64-<time> folder that win-package.bat finished
REM The driving surface is always passed explicitly, so the packaged default does not matter here. A package without the
REM current network surface (older than WD-050) is REFUSED for map - it is not opened on v1 instead. Use "v1" for it.
REM WD-052 changes: only the "offline" path above was run on Windows (2026-12-24). Opening the real map is NOT VERIFIED.
REM   set WD_PLAY_MAP_YES=1                        do not ask before opening the real map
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
if not exist "%PYTHON%" goto :no_python
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" run --root "%ROOT%" %*
exit /b %ERRORLEVEL%

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%" (set UE_ROOT)
exit /b 1
