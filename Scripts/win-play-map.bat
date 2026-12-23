@echo off
REM DRAFT - NOT RUN ON WINDOWS YET (WD-049)
REM Play WORLD DRIVE on the REAL map with the PACKAGED game, in a window (for a person driving - no -RenderOffscreen).
REM   Scripts\win-play-map.bat                     real map + the default driving surface (Ocean Ave strip)
REM   Scripts\win-play-map.bat network             real map + the downtown block network (?RoadSurface=santa_monica_surface,
REM                                                free driving only - no route, drills or best times on that surface)
REM   Scripts\win-play-map.bat offline             the test track (no token is read, no map service is used)
REM   Scripts\win-play-map.bat <mode> <folder>     mode = map, network or offline; use that package folder instead of
REM                                                the newest Build\Win64-* folder that win-package.bat finished
REM   set WD_PLAY_MAP_YES=1                        do not ask before opening the real map
REM Why this script: a package never holds Secrets.ini (WD-004), so a plain WorldDrive.exe has no token and starts on the
REM test track. This script reads the Cesium ion token from THIS checkout's Config\Secrets.ini ([WorldDrive.Secrets]
REM CesiumIonToken=...) and hands it ONLY to the game process it starts, as the environment variable
REM WORLDDRIVE_CESIUM_ION_TOKEN. The token is read by PowerShell and never passes through a cmd variable, is never
REM echoed, never written to a file, never copied into the package, and the user/system environment is not changed (no setx).
REM Each real-map run uses the free Google/Cesium quota (one session = one root request plus the tiles you drive past).
REM The map start watchdog (-WDMapConnectTimeout) is NOT turned on: Config\DefaultGame.ini keeps it off until the root
REM arrival time was measured on a real network (win-map-check.bat turns it on only for its timed check).
REM The plugin request cache (cesium-request-cache.sqlite*) is left alone (Cesium default cache behaviour only).
REM Logs: Saved\PlayLogs\<time>-<random>-<mode>\play.log and drive*.csv (press M while driving to mark a moment).
REM The log can contain the token if the token is rejected (KI-40) - do not share it.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "MODE=map"
set "SURFACE_OPT="
if /i "%~1"=="map" goto :mode_map
if /i "%~1"=="network" goto :mode_network
if /i "%~1"=="offline" goto :mode_offline
goto :mode_done
:mode_map
shift
goto :mode_done
:mode_network
set "MODE=network"
set "SURFACE_OPT=?RoadSurface=santa_monica_surface"
shift
goto :mode_done
:mode_offline
set "MODE=offline"
shift
:mode_done
set "PKG="
if not "%~1"=="" set "PKG=%~f1"
if not "%PKG%"=="" goto :have_pkg
for /f "delims=" %%D in ('dir /b /ad /o-d "%ROOT%\Build\Win64-*" 2^>nul') do if not defined PKG if exist "%ROOT%\Build\%%D\worlddrive-package-ok.txt" set "PKG=%ROOT%\Build\%%D"
:have_pkg
if "%PKG%"=="" goto :no_pkg
if not exist "%PKG%\worlddrive-package-ok.txt" goto :no_marker
set "GAME=%PKG%\WorldDrive\Binaries\Win64\WorldDrive.exe"
if not exist "%GAME%" goto :no_game
REM A token file inside the package would be read by the game too - refuse (the rule is: token only from the environment).
if exist "%PKG%\WorldDrive\Config\Secrets.ini" goto :secrets_in_pkg
set "WD_SECRETS=%ROOT%\Config\Secrets.ini"
if "%MODE%"=="offline" goto :ready
if not exist "%WD_SECRETS%" goto :no_secrets
REM Check that the token line has a value (exit 0) - prints nothing. Same rule as the game: section [WorldDrive.Secrets],
REM key CesiumIonToken (any case), first match, spaces and surrounding double quotes removed.
powershell -NoProfile -Command "$t=''; $in=$false; foreach ($l in [IO.File]::ReadAllLines($env:WD_SECRETS)) { $s=$l.Trim(); if ($s -eq '' -or $s.StartsWith(';') -or $s.StartsWith('#')) { continue }; if ($s.StartsWith('[')) { $in = ($s -ieq '[WorldDrive.Secrets]'); continue }; $i=$s.IndexOf('='); if ($in -and $i -gt 0 -and $s.Substring(0,$i).Trim() -ieq 'CesiumIonToken') { $t=$s.Substring($i+1).Trim().Trim([char]34).Trim(); break } }; if ($t -eq '') { exit 3 }; exit 0"
set "TOKEN_CHECK=%ERRORLEVEL%"
if "%TOKEN_CHECK%"=="3" goto :empty_token
if not "%TOKEN_CHECK%"=="0" goto :token_read_failed
if "%WD_PLAY_MAP_YES%"=="1" goto :ready
choice /C YN /N /M "This run opens the real map and uses the free Google/Cesium quota (1 session). Continue? [Y/N]"
if errorlevel 2 goto :cancelled
if errorlevel 1 goto :ready
goto :cancelled

:ready
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "RUN=%ROOT%\Saved\PlayLogs\%STAMP%-%RANDOM%-%MODE%"
if exist "%RUN%" goto :run_exists
mkdir "%RUN%"
if not exist "%RUN%\" goto :no_folder
set "MAP_URL=/Game/Maps/TestTrack%SURFACE_OPT%"
if "%MODE%"=="offline" set "MAP_URL=/Game/Maps/TestTrack?WorldSource=Offline"
REM -windowed: a person drives. -nosound is NOT given.
set "WD_GAME=%GAME%"
set "WD_ARGS=%MAP_URL% -windowed -ResX=1920 -ResY=1080 -nosplash -abslog="%RUN%\play.log" -WDDriveLogDir="%RUN%""
REM Only the real-map token is passed; a Google direct key is not used (that path is not implemented).
set "WORLDDRIVE_GOOGLE_MAPS_KEY="
echo Package: "%PKG%"
echo Mode: %MODE%
echo Logs: "%RUN%"
echo Close the game window to end. W/S throttle-brake, A/D steer, Space handbrake, C camera, R reset, Esc/P pause, M mark.
if "%MODE%"=="offline" goto :launch_offline
REM The token is read again here and set ONLY in this PowerShell process; the game inherits it. Nothing is printed.
powershell -NoProfile -Command "$t=''; $in=$false; foreach ($l in [IO.File]::ReadAllLines($env:WD_SECRETS)) { $s=$l.Trim(); if ($s -eq '' -or $s.StartsWith(';') -or $s.StartsWith('#')) { continue }; if ($s.StartsWith('[')) { $in = ($s -ieq '[WorldDrive.Secrets]'); continue }; $i=$s.IndexOf('='); if ($in -and $i -gt 0 -and $s.Substring(0,$i).Trim() -ieq 'CesiumIonToken') { $t=$s.Substring($i+1).Trim().Trim([char]34).Trim(); break } }; if ($t -eq '') { exit 3 }; $env:WORLDDRIVE_CESIUM_ION_TOKEN=$t; $t=$null; $p = Start-Process -FilePath $env:WD_GAME -ArgumentList $env:WD_ARGS -PassThru; $null = $p.Handle; $p.WaitForExit(); exit $p.ExitCode"
set "GAME_EXIT=%ERRORLEVEL%"
goto :after_game

:launch_offline
set "WORLDDRIVE_CESIUM_ION_TOKEN="
powershell -NoProfile -Command "$p = Start-Process -FilePath $env:WD_GAME -ArgumentList $env:WD_ARGS -PassThru; $null = $p.Handle; $p.WaitForExit(); exit $p.ExitCode"
set "GAME_EXIT=%ERRORLEVEL%"

:after_game
echo Game ended with exit code %GAME_EXIT% (closing the window can also give a non-zero code).
if not exist "%RUN%\play.log" goto :no_log
REM Log lines are not printed here (the start line shows a masked part of the token). The person reads them if needed.
echo Log: "%RUN%\play.log"
echo If the screen said the real map could not be used, the game fell back to the test track - the reason is in that log.
echo Please note what you saw in docs\FIRST_DRIVE.md (or Packaging\README_PLAY.txt) and tell the folder name above.
exit /b 0

:no_pkg
echo FAILED: no finished package folder Build\Win64-* (with worlddrive-package-ok.txt) found. Run Scripts\win-package.bat first.
exit /b 1

:no_marker
echo FAILED: "%PKG%" has no worlddrive-package-ok.txt - it is not a package that passed win-package.bat.
exit /b 1

:no_game
echo FAILED: packaged game executable not found: "%GAME%"
exit /b 1

:secrets_in_pkg
echo REFUSED: "%PKG%\WorldDrive\Config\Secrets.ini" exists. Delete it - the token must come only from the environment variable.
exit /b 1

:no_secrets
echo FAILED: "%WD_SECRETS%" not found. Copy Config\Secrets.ini.example to Config\Secrets.ini and put the Cesium ion token
echo on the line CesiumIonToken= - or run "Scripts\win-play-map.bat offline" for the test track.
exit /b 2

:empty_token
echo FAILED: the line CesiumIonToken= in "%WD_SECRETS%" is missing or empty (section [WorldDrive.Secrets]).
echo The real map needs a Cesium ion token. Not starting the test track instead - use "Scripts\win-play-map.bat offline" for that.
exit /b 2

:token_read_failed
echo FAILED: could not read "%WD_SECRETS%" (PowerShell exit code %TOKEN_CHECK%).
exit /b 1

:cancelled
echo Cancelled - nothing was started.
exit /b 1

:run_exists
echo FAILED: log folder already exists, run again: "%RUN%"
exit /b 1

:no_folder
echo FAILED: could not create "%RUN%"
exit /b 1

:no_log
echo FAILED: the game wrote no log at "%RUN%\play.log" (it did not start). Exit code %GAME_EXIT%.
exit /b 1
