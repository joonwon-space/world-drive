@echo off
REM Downloads Cesium for Unreal v2.32.0 (UE 5.8, about 1.2 GB), checks its SHA-256 and installs it into the engine's
REM Engine\Plugins\Marketplace\CesiumForUnreal (the same place Fab / the launcher uses). NOT VERIFIED ON WINDOWS.
REM An engine under Program Files may need an administrator command prompt. Installing through Fab works too.
REM Uses curl, tar and certutil, which ship with Windows 10 and later.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
set "VERSION=v2.32.0"
set "ASSET=CesiumForUnreal-58-%VERSION%.zip"
set "SHA256=9d87774452fa89e4a024958eb8d06a0ffcbeb31f03d66ba9dddcb208d7d58885"
set "URL=https://github.com/CesiumGS/cesium-unreal/releases/download/%VERSION%/%ASSET%"
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "INSTALL_DIR=%UE_ROOT%\Engine\Plugins\Marketplace"
set "DST=%INSTALL_DIR%\CesiumForUnreal"
set "TMPZIP=%TEMP%\%ASSET%"
set "GOT="

if not exist "%UE_ROOT%\Engine" goto :no_engine
if exist "%DST%\CesiumForUnreal.uplugin" goto :already
curl -fL --retry 3 -o "%TMPZIP%" "%URL%"
if errorlevel 1 goto :download_failed
for /f "skip=1 tokens=* delims=" %%h in ('certutil -hashfile "%TMPZIP%" SHA256') do if not defined GOT set "GOT=%%h"
if not defined GOT goto :hash_failed
set "GOT=%GOT: =%"
if /i not "%GOT%"=="%SHA256%" goto :hash_mismatch
if not exist "%INSTALL_DIR%" mkdir "%INSTALL_DIR%"
if not exist "%INSTALL_DIR%" goto :install_failed
tar -xf "%TMPZIP%" -C "%INSTALL_DIR%"
if errorlevel 1 goto :install_failed
if not exist "%DST%\CesiumForUnreal.uplugin" goto :install_failed
del "%TMPZIP%"
echo Installed: %DST%
exit /b 0

:already
echo Already installed: %DST%
exit /b 0

:no_engine
echo FAILED: engine not found: %UE_ROOT% (set UE_ROOT)
exit /b 1

:download_failed
echo FAILED: download failed: %URL%
exit /b 1

:hash_failed
echo FAILED: could not compute the SHA-256 of %TMPZIP%
exit /b 1

:hash_mismatch
echo FAILED: SHA-256 mismatch. Expected %SHA256%, got %GOT%
del "%TMPZIP%"
exit /b 1

:install_failed
echo FAILED: could not extract into %INSTALL_DIR% (administrator rights may be needed). The download is kept: %TMPZIP%
exit /b 1
