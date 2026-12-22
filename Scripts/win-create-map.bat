@echo off
REM 테스트 트랙 맵을 Python 스크립트로 (재)생성. (Windows 미검증 — 맵은 저장소에 있으므로 보통 필요 없음)
REM 기존 맵을 먼저 지우지 않는다 (WD-002): Python 이 마지막 저장에서만 파일을 바꾸고,
REM 실행 전 사본을 Saved\Backup\Maps 에 남겨 실패하면 되돌린다.
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set ROOT=%~dp0..
set MAP=%ROOT%\Content\Maps\TestTrack.umap
set STAMP=%RANDOM%%RANDOM%
set LOG=%ROOT%\Saved\Logs\create-map-%STAMP%.log
set BACKUP=
if not exist "%ROOT%\Saved\Logs" mkdir "%ROOT%\Saved\Logs"
if not exist "%ROOT%\Saved\Backup\Maps" mkdir "%ROOT%\Saved\Backup\Maps"
if exist "%MAP%" (
  set BACKUP=%ROOT%\Saved\Backup\Maps\TestTrack-%STAMP%.umap
  copy /y "%MAP%" "%ROOT%\Saved\Backup\Maps\TestTrack-%STAMP%.umap" >nul
  if errorlevel 1 (
    echo 맵 생성 실패: 기존 맵을 백업하지 못했습니다. 아무것도 바꾸지 않았습니다.
    exit /b 1
  )
  REM Git LFS 잠금 대상은 읽기 전용이라 저장되지 않는다. 사본을 남긴 뒤에만 쓰기를 연다.
  attrib -R "%MAP%"
)
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%ROOT%\WorldDrive.uproject" -ExecutePythonScript="%ROOT%\Scripts\Editor\create_test_track_map.py" -ExecCmds="Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout > "%LOG%" 2>&1
set ENGINE_EXIT=%ERRORLEVEL%
findstr /C:"WORLDDRIVE_MAP_FAILED" "%LOG%" >nul
if not errorlevel 1 goto :failed
findstr /C:"WORLDDRIVE_MAP_CREATED" "%LOG%" >nul
if errorlevel 1 goto :failed
if not "%ENGINE_EXIT%"=="0" goto :failed
if not exist "%MAP%" goto :failed
echo 맵 생성 완료: %MAP%
if defined BACKUP echo 이전 맵 사본: %BACKUP%
exit /b 0

:failed
echo 맵 생성 실패 (엔진 종료 코드 %ENGINE_EXIT%). 로그: %LOG%
if defined BACKUP (
  copy /y "%BACKUP%" "%MAP%" >nul
  if errorlevel 1 (echo 기존 맵을 되돌리지 못했습니다. 사본: %BACKUP%) else (echo 기존 맵을 되돌렸습니다.)
)
exit /b 1
