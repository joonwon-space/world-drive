@echo off
REM Map detail comparison on Windows (WD-069, WD-071): three screen-space errors at 2560x1440 in ONE session.
REM The values are chosen by the NAME of a set only (no other values are accepted):
REM   fine   = 16 (now) / 8 / 11    finer candidates, WD-069 (default)
REM   coarse = 16 (now) / 24 / 32   coarser candidates, WD-071
REM The set "fine" was run on the real map once (2026-12-25, WD-069). The set "coarse" HAS NOT BEEN RUN ON WINDOWS YET.
REM   Scripts\win-capture-detail.bat                    REHEARSAL (default) of "fine": no network, the same 42 shots and six drives on the test track
REM   Scripts\win-capture-detail.bat rehearsal coarse   the same for "coarse"
REM   set WD_ALLOW_MAP_CAPTURE=1
REM   Scripts\win-capture-detail.bat map                THE REAL MAP: real requests to Cesium ion and Google (free quota)
REM   Scripts\win-capture-detail.bat map coarse         the same for "coarse"
REM Both the word "map" and WD_ALLOW_MAP_CAPTURE=1 are needed for the real map. Run it only after the PO approved it,
REM and only after the rehearsal OF THE SAME SET passed on this PC with this build.
REM RIGHT BEFORE THE REAL MAP: run Scripts\win-build.bat, then the rehearsal, then the map run - the SAME build, nothing in
REM between. An older executable has neither the argument gate nor this test: it would only open the map.
REM SLEEP: the PC must not go to sleep during the run (coarse: up to about 85 minutes, fine: 75). Look, this script changes no setting:
REM   powercfg /query SCHEME_CURRENT SUB_SLEEP STANDBYIDLE     "Current AC Power Setting Index: 0x00000000" = never sleeps
REM   powercfg /query SCHEME_CURRENT SUB_SLEEP HIBERNATEIDLE   the same for hibernation
REM   powercfg /requests                                      what keeps the PC awake now (needs an administrator prompt)
REM The index is in seconds, in hex: 0x00000708 = 30 minutes. If it is shorter than the run, the owner of the PC decides.
REM The real map run is NEVER repeated automatically. If it fails, read the CRITERIA lines first and ask before a new run:
REM one failed spot or drive does not throw the rest away. If no map tile is on screen after 300 s, the run stops by itself.
REM What it makes: a NEW folder Saved\Screenshots\WorldDrive\<time>-<random>-detail-<rehearsal or map>-<set> with 42 PNG files,
REM six or more detail-drive-*.csv and capture.log, then the verdict on the criteria (Scripts\Dev\check_spot_capture.py --detail).
REM coarse starts with 19 ARRIVALS: the car is put on 6 groups of 3 nearby spots (after one spot that is thrown away), one
REM value each, and only the time to fill the screen is measured (no picture, 45 s at most each).
REM Drives on the first 800 m of the default drill: fine = b (preparation, not judged), a, b2, c;
REM coarse = a (preparation, not judged), b, a2, c. Then on a road this session has not seen: b_new (400 m) and a_new (the
REM next 400 m). The rehearsal drives the same six in the same order.
REM Time (estimate): fine about 15 minutes, up to about 75 when the map is slow; coarse about 20, up to about 85.
REM CESIUM REQUEST CACHE (tiles saved by earlier runs of this checkout, %ROOT%\cesium-request-cache.sqlite*): "map coarse"
REM writes what was there (size, time) to cache-before.txt in the result folder and DELETES it right before the run, like
REM win-map-check.bat, so that the first value does not live on saved tiles. If it cannot be deleted the run does not start.
REM A rehearsal of coarse only writes what is there. fine does not touch it.
REM From a Mac over SSH keep both ends awake, for example:
REM   caffeinate -is ssh -o ServerAliveInterval=30 -o ServerAliveCountMax=10 <user>@<pc> "cd /d <checkout> && Scripts\win-capture-detail.bat"
REM The token comes from Config\Secrets.ini or the environment as in the game. This script does not read or print it.
REM The log can contain the token (KI-40) - do not share it.
REM -RenderOffscreen: no window is opened, so this also works from an SSH session (see win-capture.bat).
REM The game checks the arguments BEFORE it opens the map and quits without a map request when one is wrong.
REM Uses the editor executable of this checkout: run Scripts\win-build.bat first after code changes.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal EnableExtensions DisableDelayedExpansion
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
if not "%~3"=="" goto :bad_mode
set "SET_NAME=%~2"
if "%~2"=="" set "SET_NAME=fine"
if /i "%SET_NAME%"=="fine" goto :set_fine
if /i "%SET_NAME%"=="coarse" goto :set_coarse
goto :bad_mode

:set_fine
set "SET_NAME=fine"
goto :set_done

:set_coarse
set "SET_NAME=coarse"

:set_done
if "%~1"=="" goto :mode_rehearsal
if /i "%~1"=="rehearsal" goto :mode_rehearsal
if /i "%~1"=="map" goto :mode_map
goto :bad_mode

:mode_rehearsal
set "MODE=rehearsal"
set "MAP_URL=/Game/Maps/TestTrack?WorldSource=Offline"
set "TEST=WorldDrive.Functional.MapSpots.DetailDryRun"
set "MODE_ARGS=-WDIsolatedAutomation -WDCaptureDetailRehearsal -WDCaptureExpect=Offline"
goto :mode_done

:mode_map
if not "%WD_ALLOW_MAP_CAPTURE%"=="1" goto :not_allowed
set "MODE=map"
set "MAP_URL=/Game/Maps/TestTrack"
set "TEST=WorldDrive.Capture.MapDetail"
set "MODE_ARGS=-WDCaptureDetail -WDCaptureExpect=Map"

:mode_done
if not exist "%EDITOR%" goto :no_engine
if not exist "%PYTHON%" goto :no_python
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "RUN=%ROOT%\Saved\Screenshots\WorldDrive\%STAMP%-%RANDOM%-detail-%MODE%-%SET_NAME%"
if exist "%RUN%" goto :run_exists
mkdir "%RUN%"
if not exist "%RUN%\" goto :no_folder
echo Mode: %MODE%
echo Value set: %SET_NAME%
echo Folder: "%RUN%"
if /i "%SET_NAME%"=="fine" goto :run_fine
call :cache_state
if not "%MODE%"=="map" goto :run_coarse
call :cache_delete
if errorlevel 1 goto :cache_left
:run_coarse
echo Running - about 20 minutes, up to about 85. Do not start other work on this PC: it changes the frame times.
goto :run
:run_fine
echo Running - about 15 minutes, up to about 75. Do not start other work on this PC: it changes the frame times.
:run
"%EDITOR%" "%ROOT%\WorldDrive.uproject" "%MAP_URL%" -game -RenderOffscreen -ResX=2560 -ResY=1440 -ForceRes -ExecCmds="Automation RunTests %TEST%; Quit" -unattended -nosplash -nosound -NoP4 %MODE_ARGS% -WDCaptureDetailSet=%SET_NAME% "-WDCaptureDir=%RUN%" -FORCELOGFLUSH "-abslog=%RUN%\capture.log" >nul 2>&1
set "RC=%ERRORLEVEL%"
if not exist "%RUN%\capture.log" goto :no_log
REM The verdict comes first, also when the test failed: the shots and drives that were made are still judged.
"%PYTHON%" -I "%ROOT%\Scripts\Dev\check_spot_capture.py" "%RUN%" --detail --set %SET_NAME% --size 2560x1440
set "VERDICT=%ERRORLEVEL%"
if not "%RC%"=="0" goto :engine_failed
findstr /C:"TEST COMPLETE. EXIT CODE: 0" "%RUN%\capture.log" >nul 2>&1
if errorlevel 1 goto :tests_failed
if not "%VERDICT%"=="0" goto :verdict_failed
if "%MODE%"=="map" goto :map_source
findstr /C:"WD_MAP_SERVICE_ACCESS_VIOLATION" "%RUN%\capture.log" >nul 2>&1
if not errorlevel 1 goto :violation
:map_source
echo Result folder: "%RUN%"
echo RESULT: PASS
exit /b 0

REM What the request cache of this checkout holds: on the screen and in cache-before.txt.
:cache_state
set "CACHE_FOUND=0"
for %%C in ("%ROOT%\cesium-request-cache.sqlite*") do call :cache_line "%%~nxC" "%%~zC" "%%~tC"
if "%CACHE_FOUND%"=="0" call :cache_say "Request cache before the run: none"
exit /b 0

:cache_line
set "CACHE_FOUND=1"
call :cache_say "Request cache before the run: %~1, %~2 bytes, last written %~3"
exit /b 0

:cache_say
echo %~1
>>"%RUN%\cache-before.txt" echo %~1
exit /b 0

:cache_delete
for %%C in ("%ROOT%\cesium-request-cache.sqlite*") do del /f /q "%%~fC" >nul 2>&1
if exist "%ROOT%\cesium-request-cache.sqlite*" exit /b 1
call :cache_say "Request cache: empty now"
exit /b 0

:cache_left
echo FAILED: could not delete "%ROOT%\cesium-request-cache.sqlite*" - is the game or the editor still open? The map was NOT opened.
echo RESULT: FAIL
exit /b 1

:not_allowed
echo REFUSED: "map" sends real requests to the map services. Set WD_ALLOW_MAP_CAPTURE=1 after the PO approved the run.
echo RESULT: FAIL
exit /b 1

:bad_mode
echo REFUSED: use [rehearsal or map] [fine or coarse]. No argument = rehearsal fine, no network.
echo RESULT: FAIL
exit /b 1

:verdict_failed
echo FAILED: the capture is not complete - see the FAILED line above. Do not run it again without asking.
echo RESULT: FAIL
exit /b 1

:violation
echo FAILED: the rehearsal tried to reach a map service - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:tests_failed
echo FAILED: the capture test did not finish with exit code 0 - see "%RUN%\capture.log". Do not run it again without asking.
echo RESULT: FAIL
exit /b 1

:engine_failed
echo FAILED: the engine ended with exit code %RC% (2 = an argument was refused before the map was opened) - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:no_log
echo FAILED: the engine wrote no log (it did not start): "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:no_folder
echo FAILED: could not create "%RUN%"
echo RESULT: FAIL
exit /b 1

:run_exists
echo FAILED: output folder already exists: "%RUN%"
echo RESULT: FAIL
exit /b 1

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%"
echo RESULT: FAIL
exit /b 1

:no_engine
echo FAILED: engine executable not found: "%EDITOR%" (set UE_ROOT)
echo RESULT: FAIL
exit /b 1
