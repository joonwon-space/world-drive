@echo off
REM Map detail comparison on Windows (WD-069): screen-space error 16 (now) / 8 / 11 at 2560x1440 in ONE session.
REM DRAFT - NOT RUN ON WINDOWS YET (2026-12-25). Read it before the first run.
REM   Scripts\win-capture-detail.bat          REHEARSAL (default): no network, the same 42 shots and six drives on the test track
REM   set WD_ALLOW_MAP_CAPTURE=1
REM   Scripts\win-capture-detail.bat map      THE REAL MAP: real requests to Cesium ion and Google (free quota)
REM Both the word "map" and WD_ALLOW_MAP_CAPTURE=1 are needed for the real map. Run it only after the PO approved it,
REM and only after the rehearsal passed on this PC with this build.
REM RIGHT BEFORE THE REAL MAP: run Scripts\win-build.bat, then the rehearsal, then the map run - the SAME build, nothing in
REM between. An older executable has neither the argument gate nor this test: it would only open the map.
REM SLEEP: the PC must not go to sleep during the run (up to about 75 minutes). Look, this script changes no setting:
REM   powercfg /query SCHEME_CURRENT SUB_SLEEP STANDBYIDLE     "Current AC Power Setting Index: 0x00000000" = never sleeps
REM   powercfg /query SCHEME_CURRENT SUB_SLEEP HIBERNATEIDLE   the same for hibernation
REM   powercfg /requests                                      what keeps the PC awake now (needs an administrator prompt)
REM The index is in seconds, in hex: 0x00000708 = 30 minutes. If it is shorter than the run, the owner of the PC decides.
REM The real map run is NEVER repeated automatically. If it fails, read the CRITERIA lines first and ask before a new run:
REM one failed spot or drive does not throw the rest away. If no map tile is on screen after 300 s, the run stops by itself.
REM What it makes: a NEW folder Saved\Screenshots\WorldDrive\<time>-<random>-detail-<rehearsal or map> with 42 PNG files,
REM six or more detail-drive-*.csv and capture.log, then the verdict on criteria 2-6 (Scripts\Dev\check_spot_capture.py --detail).
REM Drives: b (preparation, not judged), a, b2, c on the first 800 m of the default drill, then on a road this session has
REM not seen: b_new (400 m) and a_new (the next 400 m). The rehearsal drives the same six in the same order.
REM Time (estimate, the real map has never been run): about 15 minutes, up to about 75 when the map is slow.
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
if not "%~2"=="" goto :bad_mode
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
set "RUN=%ROOT%\Saved\Screenshots\WorldDrive\%STAMP%-%RANDOM%-detail-%MODE%"
if exist "%RUN%" goto :run_exists
mkdir "%RUN%"
if not exist "%RUN%\" goto :no_folder
echo Mode: %MODE%
echo Folder: "%RUN%"
echo Running - about 15 minutes, up to about 75. Do not start other work on this PC: it changes the frame times.
"%EDITOR%" "%ROOT%\WorldDrive.uproject" "%MAP_URL%" -game -RenderOffscreen -ResX=2560 -ResY=1440 -ForceRes -ExecCmds="Automation RunTests %TEST%; Quit" -unattended -nosplash -nosound -NoP4 %MODE_ARGS% -WDCaptureDetailValues=16,8,11 "-WDCaptureDir=%RUN%" -FORCELOGFLUSH "-abslog=%RUN%\capture.log" >nul 2>&1
set "RC=%ERRORLEVEL%"
if not exist "%RUN%\capture.log" goto :no_log
REM The verdict comes first, also when the test failed: the shots and drives that were made are still judged.
"%PYTHON%" -I "%ROOT%\Scripts\Dev\check_spot_capture.py" "%RUN%" --detail --size 2560x1440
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

:not_allowed
echo REFUSED: "map" sends real requests to the map services. Set WD_ALLOW_MAP_CAPTURE=1 after the PO approved the run.
echo RESULT: FAIL
exit /b 1

:bad_mode
echo REFUSED: use no argument (rehearsal, no network) or the single word map.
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
