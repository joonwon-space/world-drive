@echo off
REM Rendered screenshots of the test track on Windows (offline only): runs WorldDrive.Capture.* with the GPU and
REM writes the PNG files and capture.log into a NEW folder Saved\Screenshots\WorldDrive\<time>-<random>-offline.
REM First run on a real Windows PC: 2026-12-22 (WD-022).
REM   Scripts\win-capture.bat
REM   Scripts\win-capture.bat city [WIDTHxHEIGHT]        the self-made downtown (WD-078, ?CityDistrict=1): 13 pictures and the frame cost
REM   Scripts\win-capture.bat city-cost [WIDTHxHEIGHT]   the frame cost only: 8 street views, median and 95 percent, material and shadow share
REM   Scripts\win-capture.bat gpu-cost [WIDTHxHEIGHT]    where the GPU time goes (WD-079): per-pass times and one-setting-changed runs, city and
REM                                                      street sample. gpu-cost.csv and gpu-passes.csv. Run on the RX 590 PC 2026-12-26
REM     Default: 1 city view + 1 street view, 7 settings (3 of them unchanged = the noise), about 5 minutes. To choose, set
REM     these first (names joined with +, "all" = everything, unknown names fail before measuring; about 12 seconds for each
REM     view and setting):
REM       set WD_GPU_MAPS=city     set WD_GPU_SPOTS=pico+city_06     set WD_GPU_SWITCHES=cloud+bloom
REM     Maps: city street. Spots: part of a view name. Switches: cloud cloud_34 cloud_24 cloud_dist cloud_half sky_capture
REM     sky_slice sky_cloud_4 cloud_sky ssr dfao ssao df_shadow csm_2 csm_1024 csm_both no_shadow tsr_update_1 tsr_update_0
REM     tsr_flicker_0 tsr_field_0 tsr_resurrect_0 tsr_0 tsr_1 tsr_2 taa taa_q2 taa_80 taa_100 no_aa res_50 vol_fog fog bloom
REM     motion_blur local_exposure contact res_100 sharpen_0 no_specular no_env road_plain all_plain (base is always measured, three times). A setting that already has
REM     the current value is skipped. tsr_0, tsr_1, tsr_2 = the TSR values of that engine level (Low is 1, Medium is 2).
REM     Everything (spots and switches = all) takes about 100 minutes.
REM     AMD runs part of the frame on the async compute queue, which the per-pass table does not show. Run once as it is (use
REM     the differences of this run to decide), then once with   set WD_GPU_NO_ASYNC=1   to get a complete per-pass table.
REM     No watchdog here: a crashed engine that stays open keeps this script waiting. Over SSH put a time limit around it, for
REM     example 30 minutes for the default, and end only the process whose command line has this run's folder.
REM   Scripts\win-capture.bat gpu-quality [WIDTHxHEIGHT] pictures of the same settings, nothing is measured: 4 frames in a row standing
REM                                                      still and 4 while moving at 50 km/h. 3 views.
REM                                                      WD_GPU_* choose as above. Run on the RX 590 PC 2026-12-26
REM   Scripts\win-capture.bat gpu-motion [WIDTHxHEIGHT]  64 frames in a row for the old and the new TSR values: 3 camera views and the chase
REM                                                      camera of a car that really drives (street sample, and the practice
REM                                                      track: a fast straight, a curve and a standing car; only the track: WD_GPU_MAPS=track). Cropped PNG files and gpu-motion.csv
REM                                                      (brightness change between frames). Videos: copy the folder to the Mac and
REM                                                      run Scripts/Dev/motion_videos.sh on it. Run on the RX 590 PC 2026-12-27
REM     set WD_GPU_FPS=30        fixed step of gpu-quality and gpu-motion (default 60).   set WD_GPU_KMH=5   camera speed (default 50)
REM     set WD_GPU_QUALITY=low   runs the three gpu modes at another quality level (default medium).
REM   Default size of the city, gpu-cost, gpu-quality and gpu-motion modes: 2560x1440. Offline as well.
REM -RenderOffscreen: no window is opened, so this also works from an SSH session (a normal window fails there with
REM DXGI_ERROR_NOT_CURRENTLY_AVAILABLE because the session has no desktop). The pictures are what the GPU rendered.
REM No map service is used (-WDIsolatedAutomation, ?WorldSource=Offline). The real map is NOT captured by this script.
REM Uses the editor executable of this checkout: run Scripts\win-build.bat first after code changes.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "EDITOR=%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
set "MODE=offline"
set "SIZE=1280x720"
set "URL=/Game/Maps/TestTrack?WorldSource=Offline"
set "FILTER=WorldDrive.Capture"
set "EXTRA="
set "MODE_TAG="
if "%~1"=="" goto :mode_ready
if /I "%~1"=="city" goto :mode_city
if /I "%~1"=="city-cost" goto :mode_cost
if /I "%~1"=="gpu-cost" goto :mode_gpu
if /I "%~1"=="gpu-quality" goto :mode_gpu
if /I "%~1"=="gpu-motion" goto :mode_gpu
goto :usage
:mode_gpu
set "MODE=gpu-cost"
if /I "%~1"=="gpu-quality" set "MODE=gpu-quality"
if /I "%~1"=="gpu-motion" set "MODE=gpu-motion"
set "SIZE=2560x1440"
if not "%~2"=="" set "SIZE=%~2"
set "URL=/Game/Maps/TestTrack?CityDistrict=1"
set "FILTER=WorldDrive.Capture.GpuCost"
if not defined WD_GPU_QUALITY set "WD_GPU_QUALITY=medium"
set "EXTRA=-WDCaptureGpuCost -ForceRes"
if "%MODE%"=="gpu-quality" set "EXTRA=%EXTRA% -WDGpuPictures"
if "%MODE%"=="gpu-motion" set "EXTRA=%EXTRA% -WDGpuMotion"
REM Names only: letters, digits, _ and + (checked in PowerShell from the environment, so nothing in the value is executed)
powershell -NoProfile -Command "foreach ($v in $env:WD_GPU_MAPS, $env:WD_GPU_SPOTS, $env:WD_GPU_SWITCHES, $env:WD_GPU_QUALITY) { if ($v -and $v -cnotmatch '\A[a-z0-9_+]+\z') { exit 1 } }; foreach ($v in $env:WD_GPU_FPS, $env:WD_GPU_KMH) { if ($v -and $v -notmatch '\A[0-9]+\z') { exit 1 } }; if ($env:WD_GPU_QUALITY -cnotin 'low', 'medium', 'high') { exit 1 }; exit 0"
if errorlevel 1 goto :bad_gpu
set "EXTRA=%EXTRA% -WDGraphics=%WD_GPU_QUALITY%"
if defined WD_GPU_FPS set "EXTRA=%EXTRA% -WDGpuFps=%WD_GPU_FPS%"
if defined WD_GPU_KMH set "EXTRA=%EXTRA% -WDGpuKmh=%WD_GPU_KMH%"
if defined WD_GPU_MAPS set "EXTRA=%EXTRA% -WDGpuCostMaps=%WD_GPU_MAPS%"
if defined WD_GPU_SPOTS set "EXTRA=%EXTRA% -WDGpuCostSpots=%WD_GPU_SPOTS%"
if defined WD_GPU_SWITCHES set "EXTRA=%EXTRA% -WDGpuCostSwitches=%WD_GPU_SWITCHES%"
if "%WD_GPU_NO_ASYNC%"=="1" set "EXTRA=%EXTRA% -DisableAsyncCompute"
if "%WD_GPU_NO_ASYNC%"=="1" set "MODE_TAG=-noasync"
goto :mode_ready
:mode_cost
set "EXTRA=-WDCityCostOnly"
:mode_city
set "MODE=city"
if defined EXTRA set "MODE=city-cost"
set "SIZE=2560x1440"
if not "%~2"=="" set "SIZE=%~2"
set "URL=/Game/Maps/TestTrack?CityDistrict=1"
set "FILTER=WorldDrive.Capture.CityDistrict"
set "EXTRA=-WDCaptureCity -WDGraphics=medium -ForceRes %EXTRA%"
:mode_ready
set "RESX="
set "RESY="
for /f "tokens=1,2 delims=x" %%A in ("%SIZE%") do set "RESX=%%A"& set "RESY=%%B"
if not "%RESX%x%RESY%"=="%SIZE%" goto :usage
echo %RESX%%RESY%| findstr /R "^[1-9][0-9][0-9][0-9]*$" >nul
if errorlevel 1 goto :usage
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "RUN=%ROOT%\Saved\Screenshots\WorldDrive\%STAMP%-%RANDOM%-%MODE%%MODE_TAG%"
if not exist "%EDITOR%" goto :no_engine
if exist "%RUN%" goto :run_exists
mkdir "%RUN%"
if not exist "%RUN%\" goto :no_folder
"%EDITOR%" "%ROOT%\WorldDrive.uproject" "%URL%" -game -RenderOffscreen -ResX=%RESX% -ResY=%RESY% -ExecCmds="Automation RunTests %FILTER%; Quit" -unattended -nosplash -nosound -NoP4 -WDIsolatedAutomation "-WDCaptureDir=%RUN%" "-WDCaptureExpect=Offline" %EXTRA% -FORCELOGFLUSH "-abslog=%RUN%\capture.log" >nul 2>&1
set "RC=%ERRORLEVEL%"
if not exist "%RUN%\capture.log" goto :no_log
if not "%RC%"=="0" goto :engine_failed
findstr /C:"TEST COMPLETE. EXIT CODE: 0" "%RUN%\capture.log" >nul 2>&1
if errorlevel 1 goto :tests_failed
set "MISSING="
if "%MODE%"=="city-cost" goto :cost_lines
if "%MODE%"=="gpu-cost" goto :gpu_files
if "%MODE%"=="gpu-quality" goto :gpu_pictures
if "%MODE%"=="gpu-motion" goto :gpu_motion
if "%MODE%"=="city" goto :city_names
for %%N in (01_chase 02_driver 03_route_checkpoint 04_route_arrived 05_pause 06_notice 07_vehicle_side 08_vehicle_front34 09_vehicle_rear34 10_steer_left 11_driving_chase 12_driving_driver 13_curve_chase 14_steer_front 15_steer_right 16_driving_side 17_braking_rear 18_coasting_rear 19_reverse 20_lap_arrived 21_stopline_result 22_stopline_overrun 23_stopline_approach 24_stopline_driver 25_attribution_layout 26_network_hud 27_network_end_warning 28_network_loop_arrived 30_network_lap_voided 31_network_left_turn 32_network_open_drill 33_network_open_arrived 34_network_stuck_notice 35_network_missed_checkpoint 36_network_missed_turn 37_map_loading 38_map_no_response 39_settings_default 40_settings_changed 41_settings_volume_zero 42_settings_start_view 43_settings_save_failed 44_minimap 45_full_map 46_full_map_zoom 47_full_map_network 48_lincoln_minimap_wilshire 49_lincoln_minimap_santamonica 50_lincoln_full_map 51_lincoln_full_map_network) do call :need %%N
REM 29_map_look_preset (WD-049): the real-map lighting preset previewed on the test track (marked in capture.log)
for %%N in (29_map_look_preset) do call :need %%N
if defined MISSING goto :missing
echo Screenshots: "%RUN%"
echo RESULT: PASS
exit /b 0

:city_names
for %%N in (city_01_chase city_02_driver city_03_wilshire_2nd city_04_2nd_broadway city_05_broadway_ocean city_06_ocean_wilshire city_07_ocean_north city_08_pico city_09_top_downtown city_10_top_beach city_11_facade city_12_homes city_13_vicente_homes city_14_pch city_15_incline_top city_16_alley city_17_parking city_18_pier city_19_park_edge city_20_top_coast city_21_bridge_entry city_22_pier_entry city_30_wilshire_lincoln city_31_lincoln_santamonica city_32_top_wilshire_lincoln city_33_top_lincoln_santamonica city_34_santamonica_7th city_35_wilshire_lincoln_100m city_36_wilshire_lincoln_50m city_37_lincoln_santamonica_100m city_38_lincoln_santamonica_50m) do call :need %%N
if defined MISSING goto :missing
echo Screenshots: "%RUN%"
:cost_lines
REM one CITYCOST line per street view and one CITYCOSTALL line are written to the log
findstr /C:"CITYCOSTALL" "%RUN%\capture.log" >nul 2>&1
if errorlevel 1 goto :no_cost
echo Frame cost: search for CITYCOST in "%RUN%\capture.log"
echo RESULT: PASS
exit /b 0

:gpu_files
REM each measured map writes one GPUCOSTALL line; the tables are written after each map
set "GPUMAPS=city street"
if defined WD_GPU_MAPS set "GPUMAPS=%WD_GPU_MAPS:+= %"
if /I "%GPUMAPS%"=="all" set "GPUMAPS=city street"
for %%N in (gpu-cost.csv gpu-passes.csv) do if not exist "%RUN%\%%N" set "MISSING=%MISSING% %%N"
if defined MISSING goto :no_gpu
for %%M in (%GPUMAPS%) do findstr /C:"GPUCOSTALL %%M" "%RUN%\capture.log" >nul 2>&1 || set "MISSING=GPUCOSTALL"
if defined MISSING goto :no_gpu
echo GPU cost: "%RUN%\gpu-cost.csv" and "%RUN%\gpu-passes.csv"
echo RESULT: PASS
exit /b 0

:gpu_pictures
REM the test itself fails when a picture is missing or a single colour
findstr /C:"GPUSHOTALL" "%RUN%\capture.log" >nul 2>&1
if errorlevel 1 goto :no_gpu
if not exist "%RUN%\*_move_4.png" goto :no_gpu
echo Pictures: "%RUN%"
echo RESULT: PASS
exit /b 0

:gpu_motion
findstr /C:"GPUSHOTALL" "%RUN%\capture.log" >nul 2>&1
if errorlevel 1 goto :no_gpu
if not exist "%RUN%\gpu-motion.csv" goto :no_gpu
if not exist "%RUN%\*_64.png" goto :no_gpu
echo Pictures and gpu-motion.csv: "%RUN%"
echo RESULT: PASS
exit /b 0

:bad_gpu
echo FAILED: WD_GPU_MAPS, WD_GPU_SPOTS and WD_GPU_SWITCHES take lower-case letters, digits, _ and + only. WD_GPU_QUALITY: low, medium or high. WD_GPU_FPS and WD_GPU_KMH: digits
echo RESULT: FAIL
exit /b 2

:no_gpu
echo FAILED: GPU cost results are incomplete - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:no_cost
echo FAILED: no CITYCOSTALL line - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:usage
echo Usage: Scripts\win-capture.bat [city^|city-cost^|gpu-cost^|gpu-quality^|gpu-motion] [WIDTHxHEIGHT]
echo RESULT: FAIL
exit /b 2

:need
if not exist "%RUN%\%~1.png" set "MISSING=%MISSING% %~1.png"
if exist "%RUN%\%~1.png" for %%F in ("%RUN%\%~1.png") do if "%%~zF"=="0" set "MISSING=%MISSING% %~1.png(empty)"
exit /b 0

:missing
echo FAILED: screenshots missing:%MISSING% - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:tests_failed
echo FAILED: the capture tests did not finish with exit code 0 - see "%RUN%\capture.log"
echo RESULT: FAIL
exit /b 1

:engine_failed
echo FAILED: the engine ended with exit code %RC% - see "%RUN%\capture.log"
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

:no_engine
echo FAILED: engine executable not found: "%EDITOR%" (set UE_ROOT)
echo RESULT: FAIL
exit /b 1
