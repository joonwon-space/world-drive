@echo off
REM Packages the game for Windows (BuildCookRun) into Build\Win64. NOT VERIFIED ON WINDOWS.
REM After a successful run it checks that the executable and the road data (staged as loose files, DefaultGame.ini
REM DirectoriesToAlwaysStageAsNonUFS) are really in the package. The package has no Config\Secrets.ini: the real map
REM needs the environment variable WORLDDRIVE_CESIUM_ION_TOKEN, otherwise the game starts on the test track.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "ROOT=%~dp0.."
set "UAT=%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "OUT=%ROOT%\Build\Win64"
if not exist "%UAT%" goto :no_engine
call "%UAT%" BuildCookRun -project="%ROOT%\WorldDrive.uproject" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :failed
set "FOUND_EXE=0"
for /r "%OUT%" %%F in (WorldDrive*.exe) do set "FOUND_EXE=1"
if "%FOUND_EXE%"=="0" goto :no_exe
set "FOUND_ROADS=0"
for /r "%OUT%" %%F in (*.json) do echo %%F | findstr /I /C:"WorldData\Roads" >nul && set "FOUND_ROADS=1"
if "%FOUND_ROADS%"=="0" goto :no_roads
echo Package OK: %OUT% (executable and road data present)
exit /b 0

:failed
echo FAILED: BuildCookRun ended with exit code %RC%
exit /b %RC%

:no_exe
echo FAILED: no WorldDrive executable under %OUT%
exit /b 1

:no_roads
echo FAILED: road data (Content\WorldData\Roads\*.json) is not in the package - the real map would have no drivable surface
exit /b 1

:no_engine
echo FAILED: engine UAT script not found: %UAT% (set UE_ROOT)
exit /b 1
