@echo off
REM Windows 자동화 테스트: TestTrack 맵을 게임 모드(렌더링 없음)로 열고 WorldDrive.* 실행. (Windows 미검증)
REM -UseFixedTimeStep -FPS=60: Mac 과 같은 시간 조건 (KNOWN_ISSUES KI-21).
REM -WDIsolatedAutomation: 지도 서비스 접근 차단 (WD-001). 실행 뒤 로그의 위반 표식을 검사한다.
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set PROJECT=%~dp0..\WorldDrive.uproject
set LOGDIR=%~dp0..\Saved\Logs
if not exist "%LOGDIR%" mkdir "%LOGDIR%"
set LOG=%LOGDIR%\automation.log
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%PROJECT%" "/Game/Maps/TestTrack?WorldSource=Offline" -game -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation > "%LOG%" 2>&1
set ENGINE_EXIT=%ERRORLEVEL%
findstr /C:"Test Completed" /C:"TEST COMPLETE" "%LOG%"
findstr /C:"WD_MAP_SERVICE_ACCESS_VIOLATION" "%LOG%" >nul
if %ERRORLEVEL%==0 (
  echo 실패: 지도 서비스 접근 위반이 기록됐습니다.
  exit /b 1
)
if %ERRORLEVEL% GEQ 2 (
  echo 실패: 로그에서 위반 표식을 검색하지 못했습니다: %LOG%
  exit /b 1
)
exit /b %ENGINE_EXIT%

