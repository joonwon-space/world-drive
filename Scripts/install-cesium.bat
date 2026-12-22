@echo off
REM Downloads Cesium for Unreal v2.32.0 (UE 5.8, about 1.2 GB), checks its SHA-256 and installs it into the engine's
REM Engine\Plugins\Marketplace\CesiumForUnreal (the same place Fab / the launcher uses). First run on a real Windows PC: 2026-12-22 (WD-021).
REM An engine under Program Files may need an administrator command prompt. Installing through Fab works too.
REM Uses curl, tar and certutil, which ship with Windows 10 and later.
REM The archive is extracted into a temporary folder first and copied only when complete. While the copy runs a marker
REM file "worlddrive-install-incomplete" lies in the target, so an interrupted install is not reported as installed.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
set "VERSION=v2.32.0"
set "ASSET=CesiumForUnreal-58-%VERSION%.zip"
set "SHA256=9d87774452fa89e4a024958eb8d06a0ffcbeb31f03d66ba9dddcb208d7d58885"
set "URL=https://github.com/CesiumGS/cesium-unreal/releases/download/%VERSION%/%ASSET%"
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "INSTALL_DIR=%UE_ROOT%\Engine\Plugins\Marketplace"
set "DST=%INSTALL_DIR%\CesiumForUnreal"
set "MARKER=%DST%\worlddrive-install-incomplete"
set "TMPZIP=%TEMP%\%ASSET%"
set "TMPDIR=%TEMP%\worlddrive-cesium-%RANDOM%%RANDOM%"
set "GOT="

if not exist "%UE_ROOT%\Engine" goto :no_engine
if exist "%MARKER%" goto :download
if exist "%DST%\CesiumForUnreal.uplugin" goto :check_existing

:download
curl -fL --retry 3 -o "%TMPZIP%" "%URL%"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :download_failed
for /f "skip=1 tokens=* delims=" %%h in ('certutil -hashfile "%TMPZIP%" SHA256') do if not defined GOT set "GOT=%%h"
if not defined GOT goto :hash_failed
set "GOT=%GOT: =%"
if /i not "%GOT%"=="%SHA256%" goto :hash_mismatch
if exist "%TMPDIR%" goto :tmp_exists
mkdir "%TMPDIR%"
if not exist "%TMPDIR%" goto :extract_failed
tar -xf "%TMPZIP%" -C "%TMPDIR%"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :extract_failed
if not exist "%TMPDIR%\CesiumForUnreal\CesiumForUnreal.uplugin" goto :extract_failed
if not exist "%TMPDIR%\CesiumForUnreal\Binaries\Win64\UnrealEditor-CesiumRuntime.dll" goto :extract_failed
if not exist "%DST%" mkdir "%DST%"
if not exist "%DST%" goto :install_failed
echo incomplete > "%MARKER%"
if not exist "%MARKER%" goto :install_failed
robocopy "%TMPDIR%\CesiumForUnreal" "%DST%" /E >nul
if errorlevel 8 goto :install_failed
if not exist "%DST%\CesiumForUnreal.uplugin" goto :install_failed
if not exist "%DST%\Binaries\Win64\UnrealEditor-CesiumRuntime.dll" goto :install_failed
del "%MARKER%"
if exist "%MARKER%" goto :install_failed
rmdir /s /q "%TMPDIR%"
del "%TMPZIP%"
echo Installed: "%DST%"
exit /b 0

:check_existing
REM An existing install (this script or Fab) counts only if it is the expected version and has the Win64 runtime module.
REM The path is read from the environment inside PowerShell, so quotes in the path cannot break the command.
set "WD_UPLUGIN=%DST%\CesiumForUnreal.uplugin"
powershell -NoProfile -Command "if ((Get-Content -Raw -LiteralPath $env:WD_UPLUGIN | ConvertFrom-Json).VersionName -eq '%VERSION:~1%') { exit 0 } else { exit 1 }"
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto :other_version
if not exist "%DST%\Binaries\Win64\UnrealEditor-CesiumRuntime.dll" goto :existing_broken
echo Already installed: "%DST%" (%VERSION%)
exit /b 0

:other_version
echo FAILED: "%DST%" holds another version than %VERSION% (see VersionName in CesiumForUnreal.uplugin). Remove or update it by hand.
exit /b 1

:existing_broken
echo FAILED: "%DST%" has no Binaries\Win64\UnrealEditor-CesiumRuntime.dll. Remove the folder by hand and run again.
exit /b 1

:no_engine
echo FAILED: engine not found: "%UE_ROOT%" (set UE_ROOT)
exit /b 1

:download_failed
echo FAILED: download failed: %URL%
exit /b 1

:hash_failed
echo FAILED: could not compute the SHA-256 of "%TMPZIP%"
exit /b 1

:hash_mismatch
echo FAILED: SHA-256 mismatch. Expected %SHA256%, got %GOT%
del "%TMPZIP%"
exit /b 1

:tmp_exists
echo FAILED: temporary folder already exists, run again: "%TMPDIR%"
exit /b 1

:extract_failed
echo FAILED: could not extract the archive or it has no CesiumForUnreal\Binaries\Win64\UnrealEditor-CesiumRuntime.dll. The download is kept: "%TMPZIP%"
exit /b 1

:install_failed
echo FAILED: could not copy into "%DST%" (administrator rights may be needed). Run again to retry. The download is kept: "%TMPZIP%"
exit /b 1
