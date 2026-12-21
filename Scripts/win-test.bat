@echo off
REM Windows 에서 WorldDrive 자동화 테스트 실행. (아직 Windows PC 에서 실행 검증 안 됨)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\WorldDrive.uproject
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%PROJECT%" -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -log
exit /b %ERRORLEVEL%
