@echo off
REM Compiles the editor target on Windows. First run on a real Windows PC: 2026-12-22 (WD-020).
REM   Scripts\win-build.bat            WorldDriveEditor Win64 Development
REM   Scripts\win-build.bat game       WorldDrive (game target) Win64 Development - what packaging compiles
REM Any exit code other than 0 (including negative ones from a crashed tool) is a failure.
REM Messages are ASCII on purpose (see win-test.bat).
setlocal
REM A variable named ERRORLEVEL in the caller's environment would hide the real exit codes.
set "ERRORLEVEL="
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.8"
set "PROJECT=%~dp0..\WorldDrive.uproject"
set "BUILD=%UE_ROOT%\Engine\Build\BatchFiles\Build.bat"
set "TARGET=WorldDriveEditor"
if /i "%~1"=="game" set "TARGET=WorldDrive"
if not "%~1"=="" if /i not "%~1"=="game" goto :usage
if not exist "%BUILD%" goto :no_engine
call "%BUILD%" %TARGET% Win64 Development -Project="%PROJECT%" -WaitMutex
set "RC=%ERRORLEVEL%"
if "%RC%"=="0" exit /b 0
echo FAILED: build of %TARGET% ended with exit code %RC%
exit /b 1

:usage
echo Usage: win-build.bat [game]
exit /b 2

:no_engine
echo FAILED: engine build script not found: "%BUILD%" (set UE_ROOT)
exit /b 1
