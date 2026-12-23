@echo off
REM Packages the game for Windows (BuildCookRun). First run on a real Windows PC: 2026-12-22 (WD-020).
REM Every run archives into a new folder Build\Win64-<time>, so an older package can never make this run look good.
REM After a successful run it checks, in that folder:
REM   - WorldDrive.exe exists
REM   - the road data WorldDrive\Content\WorldData\Roads\ocean_ave_roads.json exists (staged as a loose file,
REM     DefaultGame.ini DirectoriesToAlwaysStageAsNonUFS) - without it the real map has no drivable surface
REM   - no "Secrets" file is listed in the staging manifests and no Secrets*.ini lies in the package
REM   - (WD-052, TD-40 - NOT RUN ON WINDOWS YET) the default driving surface of the real map and what belongs to it are
REM     staged as loose files, not empty and byte-identical to the checkout: santa_monica_surface.json,
REM     santa_monica_network.json, santa_monica_drills.json, the data notice README.md (ODbL / OpenStreetMap) and the
REM     test samples Data\Roads\SurfaceCases (with Routes\santa_monica_routes.json). Done by
REM     Scripts\Dev\play_map.py check-staged (unit tests: Scripts\Dev\test_play_map.py). The default itself
REM     (Config\DefaultGame.ini [WorldDrive.World] RoadSurface=) is checked inside the packaged game by the test
REM     WorldDrive.World.DefaultRoadSurface (Scripts\win-package-test.bat).
REM SECRETS: Config\Secrets.ini must never be packaged. It is excluded by [Staging] DisallowedConfigFiles in
REM DefaultGame.ini; this script refuses to run if a Secrets*.ini with another name exists (it would be packaged).
REM A package has no token: the real map needs the environment variable WORLDDRIVE_CESIUM_ION_TOKEN,
REM otherwise the game starts on the test track.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
REM A variable named ERRORLEVEL in the caller's environment would hide the real exit codes.
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
REM Normalised absolute path (no "Scripts\.."): it is compared with the paths that "for /r" yields.
for %%I in ("%~dp0..") do set "ROOT=%%~fI"
set "UAT=%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "OUT=%ROOT%\Build\Win64-%STAMP%-%RANDOM%"
set "ROADS=%OUT%\WorldDrive\Content\WorldData\Roads\ocean_ave_roads.json"

if not exist "%UAT%" goto :no_engine
if exist "%OUT%" goto :out_exists
REM UE stages every .ini under Config (subfolders too) and under Platforms\*\Config unless it is on the deny list,
REM and the deny list holds exactly one path: WorldDrive/Config/Secrets.ini.
set "UNLISTED="
for /r "%ROOT%\Config" %%F in (Secrets*.ini) do if /i not "%%~fF"=="%ROOT%\Config\Secrets.ini" set "UNLISTED=%%~fF"
if not exist "%ROOT%\Platforms" goto :platforms_checked
for /r "%ROOT%\Platforms" %%F in (Secrets*.ini) do set "UNLISTED=%%~fF"
:platforms_checked
if defined UNLISTED goto :unlisted_secret
findstr /C:"+DisallowedConfigFiles=WorldDrive/Config/Secrets.ini" "%ROOT%\Config\DefaultGame.ini" >nul
if errorlevel 1 goto :no_deny_rule

REM Build label (WD-025): Scripts\Dev\build_label.py writes "<commit>[+local] win64 <time>" into the checkout for the
REM duration of the packaging run and removes it afterwards (also when packaging fails). It refuses to overwrite an
REM existing file and to write through a junction or link, and it writes "unknown" when git cannot tell. The same tool
REM then checks that the package holds exactly this label. Only a cooked game reads the file.
set "PYTHON=%UE_ROOT%\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
if not exist "%PYTHON%" goto :no_python
set "WD_LABEL_FILE=%ROOT%\Content\WorldData\BuildInfo\build.txt"
set "WD_LABEL="
for /f "delims=" %%L in ('""%PYTHON%" "%ROOT%\Scripts\Dev\build_label.py" make --git-root "%ROOT%" --platform win64 --out "%WD_LABEL_FILE%""') do set "WD_LABEL=%%L"
if not defined WD_LABEL goto :label_failed
call "%UAT%" BuildCookRun -project="%ROOT%\WorldDrive.uproject" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output
set "RC=%ERRORLEVEL%"
"%PYTHON%" "%ROOT%\Scripts\Dev\build_label.py" remove --file "%WD_LABEL_FILE%" --label "%WD_LABEL%"
if errorlevel 1 goto :label_left_behind
if not "%RC%"=="0" goto :failed
if not exist "%OUT%\WorldDrive.exe" goto :no_exe
REM The package must hold exactly the label of THIS run (the whole file, not just one matching line).
"%PYTHON%" "%ROOT%\Scripts\Dev\build_label.py" verify --file "%OUT%\WorldDrive\Content\WorldData\BuildInfo\build.txt" --label "%WD_LABEL%" >nul
if errorlevel 1 goto :label_not_in_package
if not exist "%ROADS%" goto :no_roads
for %%F in ("%ROADS%") do if "%%~zF"=="0" goto :no_roads
REM findstr: 0 = found, 1 = not found, anything else = the search itself failed (treated as unverified).
if not exist "%OUT%\Manifest_UFSFiles_Win64.txt" goto :no_manifest
findstr /I /C:"Secrets" "%OUT%\Manifest_UFSFiles_Win64.txt" >nul
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" goto :secret_in_package
if not "%RC%"=="1" goto :no_manifest
if not exist "%OUT%\Manifest_NonUFSFiles_Win64.txt" goto :nonufs_checked
findstr /I /C:"Secrets" "%OUT%\Manifest_NonUFSFiles_Win64.txt" >nul
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" goto :secret_in_package
if not "%RC%"=="1" goto :no_manifest
:nonufs_checked
set "LOOSE_SECRET="
for /r "%OUT%" %%F in (Secrets*.ini) do set "LOOSE_SECRET=%%F"
if defined LOOSE_SECRET goto :secret_in_package
REM Best effort: list what is really inside the .pak files. If UnrealPak is missing this check is skipped (said below).
set "UNREALPAK=%UE_ROOT%\Engine\Binaries\Win64\UnrealPak.exe"
set "PAKLIST=%OUT%\pak-contents.txt"
set "PAK_CHECK=skipped (UnrealPak.exe not found)"
if not exist "%UNREALPAK%" goto :pak_checked
set "PAK_COUNT=0"
set "PAK_FAIL="
for /r "%OUT%" %%F in (*.pak) do call :list_pak "%%F"
if defined PAK_FAIL goto :pak_list_failed
set "PAK_CHECK=skipped (no .pak file found)"
if "%PAK_COUNT%"=="0" goto :pak_checked
if not exist "%PAKLIST%" goto :pak_list_failed
REM UnrealPak can exit with 0 although it could not read the file names; it then prints "FileNamesNotLoaded".
set "PAK_FAIL=file names not loaded"
findstr /I /C:"FileNamesNotLoaded" "%PAKLIST%" >nul
set "RC=%ERRORLEVEL%"
if not "%RC%"=="1" goto :pak_list_failed
set "PAK_FAIL=listing unreadable"
findstr /I /C:"Secrets" "%PAKLIST%" >nul
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" goto :secret_in_package
if not "%RC%"=="1" goto :pak_list_failed
set "PAK_CHECK=%PAK_COUNT% pak file(s) listed, no Secrets entry"
:pak_checked
echo Pak content check: %PAK_CHECK%
REM Staged road data (WD-052, TD-40). Fail closed: only an exit code of exactly 0 counts.
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" check-staged --staged "%OUT%\WorldDrive" --source "%ROOT%"
if not "%ERRORLEVEL%"=="0" goto :staged_failed
REM Marker for win-package-test.bat: only a package that passed every check above gets it.
echo package checks passed > "%OUT%\worlddrive-package-ok.txt"
if not exist "%OUT%\worlddrive-package-ok.txt" goto :no_marker
REM Feature marker for real-map runs (WD-049, CONSULT-043): worlddrive-map-safe.txt holds the map safety level of
REM this source (request storm breaker etc.), the network surface level and the build label. Scripts\win-play-map.bat
REM refuses map/network runs with a package that has no marker or a lower level - BEFORE it reads the token.
REM The levels and when to raise them: Scripts\Dev\play_map.py (MAP_SAFETY_LEVEL, NETWORK_SURFACE_LEVEL).
REM Fail closed: only an exit code of exactly 0 counts ("if errorlevel 1" would miss negative crash codes), then the
REM marker must exist and the launcher's own check must accept this package for map runs.
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" mark-package --package "%OUT%"
if not "%ERRORLEVEL%"=="0" goto :no_feature_marker
if not exist "%OUT%\worlddrive-map-safe.txt" goto :no_feature_marker
"%PYTHON%" -I "%ROOT%\Scripts\Dev\play_map.py" check-package --package "%OUT%" --mode map
if not "%ERRORLEVEL%"=="0" goto :no_feature_marker
REM What a person who only gets this folder needs (WD-027): how to play, how to quit, how to send feedback.
copy /y "%ROOT%\Packaging\README_PLAY.txt" "%OUT%\README_PLAY.txt" >nul
if errorlevel 1 goto :no_handout
copy /y "%ROOT%\Packaging\collect-feedback.bat" "%OUT%\collect-feedback.bat" >nul
if errorlevel 1 goto :no_handout
echo Build label: %WD_LABEL%
echo Package OK: "%OUT%" (executable and road data present, no secrets file in the manifests)
echo Next: Scripts\win-package-test.bat runs the automation tests with this packaged game.
exit /b 0

:staged_failed
echo FAILED: the staged road data is incomplete or differs from the checkout (see the lines above). Do not use this package: "%OUT%"
exit /b 1

:no_feature_marker
echo FAILED: could not write the feature marker worlddrive-map-safe.txt into "%OUT%" (see the message above)
exit /b 1

:no_marker
echo FAILED: could not write the marker file into "%OUT%"
exit /b 1

:no_handout
echo FAILED: could not copy README_PLAY.txt / collect-feedback.bat from "%ROOT%\Packaging" into the package.
exit /b 1

:label_failed
echo FAILED: could not create the build label (see the message above). Nothing was packaged.
exit /b 1

:label_left_behind
echo FAILED: the build label file could not be removed from the checkout: "%WD_LABEL_FILE%" - remove it by hand.
exit /b 1

:label_not_in_package
echo FAILED: the package does not hold exactly the build label of this run ("%WD_LABEL%") in WorldDrive\Content\WorldData\BuildInfo\build.txt
exit /b 1

:no_python
echo FAILED: the Python bundled with the engine was not found: "%PYTHON%"
exit /b 1

:failed
echo FAILED: BuildCookRun ended with exit code %RC%
exit /b 1

REM :list_pak <pak file>  - appends the content list of one pak; any non-zero exit code is remembered in PAK_FAIL.
:list_pak
set /a PAK_COUNT+=1
"%UNREALPAK%" "%~1" -List >> "%PAKLIST%" 2>&1
if not "%ERRORLEVEL%"=="0" set "PAK_FAIL=%~1"
exit /b 0

:pak_list_failed
echo FAILED (UNVERIFIED): could not list the pak contents (%PAK_FAIL%) - cannot confirm that no secrets file was packaged. Do not share this package: "%OUT%"
exit /b 1

:no_exe
echo FAILED: "%OUT%\WorldDrive.exe" does not exist
exit /b 1

:no_roads
echo FAILED: road data is missing or empty in the package: "%ROADS%"
exit /b 1

:no_manifest
echo FAILED (UNVERIFIED): staging manifest not found: "%OUT%\Manifest_UFSFiles_Win64.txt" - cannot confirm that no secrets file was packaged. Do not share this package.
exit /b 1

:secret_in_package
echo FAILED: a Secrets file is listed in the package. DO NOT SHARE THIS PACKAGE: "%OUT%"
exit /b 1

:unlisted_secret
echo FAILED: "%UNLISTED%" would be packaged. Add it to [Staging] DisallowedConfigFiles in Config\DefaultGame.ini first.
exit /b 1

:no_deny_rule
echo FAILED: Config\DefaultGame.ini has no DisallowedConfigFiles rule for Secrets.ini - packaging would include the token file.
exit /b 1

:out_exists
echo FAILED: output folder already exists: "%OUT%"
exit /b 1

:no_engine
echo FAILED: engine UAT script not found: "%UAT%" (set UE_ROOT)
exit /b 1
