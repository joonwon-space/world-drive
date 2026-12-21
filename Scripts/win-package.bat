@echo off
REM Windows 패키징(BuildCookRun). (아직 Windows PC 에서 실행 검증 안 됨. 맵이 생기는 Phase 1 이후 의미 있음)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\WorldDrive.uproject
call "%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun -project="%PROJECT%" -platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -archivedirectory="%~dp0..\Build\Win64" -unattended -utf8output
exit /b %ERRORLEVEL%
