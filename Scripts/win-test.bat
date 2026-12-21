@echo off
REM Windows 자동화 테스트: TestTrack 맵을 게임 모드(렌더링 없음)로 열고 WorldDrive.* 실행. (Windows 미검증)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\WorldDrive.uproject
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%PROJECT%" "/Game/Maps/TestTrack?WorldSource=Offline" -game -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -log -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation
REM -UseFixedTimeStep -FPS=60: Mac 과 같은 시간 조건 (KNOWN_ISSUES KI-21). -WDIsolatedAutomation: 지도 서비스 접근 차단 (WD-001). 둘 다 Windows 미검증.
exit /b %ERRORLEVEL%
