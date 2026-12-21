@echo off
REM 테스트 트랙 맵을 Python 스크립트로 (재)생성. (Windows 미검증 — 맵은 저장소에 있으므로 보통 필요 없음)
setlocal
if "%UE_ROOT%"=="" set UE_ROOT=C:\Program Files\Epic Games\UE_5.8
set ROOT=%~dp0..
del /q "%ROOT%\Content\Maps\TestTrack.umap" 2>nul
"%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "%ROOT%\WorldDrive.uproject" -ExecutePythonScript="%ROOT%\Scripts\Editor\create_test_track_map.py" -ExecCmds="Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -log
exit /b %ERRORLEVEL%
