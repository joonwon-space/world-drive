@echo off
REM Packages the game for Windows (BuildCookRun). NOT VERIFIED ON WINDOWS.
REM Every run archives into a new folder Build\Win64-<time>, so an older package can never make this run look good.
REM After a successful run it checks, in that folder:
REM   - WorldDrive.exe exists
REM   - the road data WorldDrive\Content\WorldData\Roads\ocean_ave_roads.json exists (staged as a loose file,
REM     DefaultGame.ini DirectoriesToAlwaysStageAsNonUFS) - without it the real map has no drivable surface
REM   - no "Secrets" file is listed in the staging manifests and no Secrets*.ini lies in the package
REM SECRETS: Config\Secrets.ini must never be packaged. It is excluded by [Staging] DisallowedConfigFiles in
REM DefaultGame.ini; this script refuses to run if a Secrets*.ini with another name exists (it would be packaged).
REM A package has no token: the real map needs the environment variable WORLDDRIVE_CESIUM_ION_TOKEN,
REM otherwise the game starts on the test track.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "ROOT=%~dp0.."
set "UAT=%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "STAMP="
for /f %%T in ('powershell -NoProfile -Command "Get-Date -Format yyyyMMdd-HHmmss"') do set "STAMP=%%T"
if "%STAMP%"=="" set "STAMP=run"
set "OUT=%ROOT%\Build\Win64-%STAMP%-%RANDOM%"
set "ROADS=%OUT%\WorldDrive\Content\WorldData\Roads\ocean_ave_roads.json"

if not exist "%UAT%" goto :no_engine
if exist "%OUT%" goto :out_exists
set "UNLISTED="
for %%F in ("%ROOT%\Config\Secrets*.ini") do if /i not "%%~nxF"=="Secrets.ini" set "UNLISTED=%%~nxF"
if defined UNLISTED goto :unlisted_secret
findstr /C:"+DisallowedConfigFiles=WorldDrive/Config/Secrets.ini" "%ROOT%\Config\DefaultGame.ini" >nul
if errorlevel 1 goto :no_deny_rule

call "%UAT%" BuildCookRun -project="%ROOT%\WorldDrive.uproject" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%OUT%" -unattended -utf8output
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :failed
if not exist "%OUT%\WorldDrive.exe" goto :no_exe
if not exist "%ROADS%" goto :no_roads
for %%F in ("%ROADS%") do if "%%~zF"=="0" goto :no_roads
if not exist "%OUT%\Manifest_UFSFiles_Win64.txt" goto :no_manifest
findstr /I /C:"Secrets" "%OUT%\Manifest_UFSFiles_Win64.txt" >nul
if not errorlevel 1 goto :secret_in_package
if exist "%OUT%\Manifest_NonUFSFiles_Win64.txt" findstr /I /C:"Secrets" "%OUT%\Manifest_NonUFSFiles_Win64.txt" >nul && goto :secret_in_package
set "LOOSE_SECRET="
for /r "%OUT%" %%F in (Secrets*.ini) do set "LOOSE_SECRET=%%F"
if defined LOOSE_SECRET goto :secret_in_package
echo Package OK: "%OUT%" (executable and road data present, no secrets file listed)
exit /b 0

:failed
echo FAILED: BuildCookRun ended with exit code %RC%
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
echo FAILED: Config\%UNLISTED% would be packaged. Add it to [Staging] DisallowedConfigFiles in Config\DefaultGame.ini first.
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
