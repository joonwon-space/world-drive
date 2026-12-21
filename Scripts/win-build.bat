@echo off
REM Windows 에서 에디터 타깃 컴파일. (아직 Windows PC 에서 실행 검증 안 됨)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\WorldDrive.uproject
call "%UE_ROOT%\Engine\Build\BatchFiles\Build.bat" WorldDriveEditor Win64 Development -Project="%PROJECT%" -WaitMutex
exit /b %ERRORLEVEL%
