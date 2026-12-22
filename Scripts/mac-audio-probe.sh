#!/usr/bin/env bash
# 소리 재생 경로 탐침 (WDAudioProbe.*). 오디오 장치를 열되 소리는 내지 않는다(-muteaudio). 기본 자동화(-nosound)에는 들어가지 않는다.
#   ./Scripts/mac-audio-probe.sh
# 차량 소리 합성기가 실제로 샘플을 만드는지, 일시정지 중에는 멎는지를 프레임 수로 본다. 듣기 좋은지·들리는지는 사람이 판단한다.
# 지도 서비스 접근은 막는다(-WDIsolatedAutomation). 로그는 Saved/Logs/audio-probe.log (automation.log 를 덮어쓰지 않는다).
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
[ -x "$EDITOR" ] || { echo "실패: 엔진 실행 파일이 없습니다: $EDITOR (UE_ROOT 확인)"; exit 1; }
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/audio-probe.log"
"$EDITOR" "$ROOT/WorldDrive.uproject" "/Game/Maps/TestTrack?WorldSource=Offline" \
  -game -ExecCmds="Automation RunTests WDAudioProbe; Quit" -unattended -nullrhi -nosplash -muteaudio -NoP4 -stdout -WDIsolatedAutomation > "$LOG" 2>&1
ENGINE_EXIT=$?
grep -a -E "Test Completed|\[소리\]|LogAutomationController: Error" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
"$PYTHON" "$ROOT/Scripts/Dev/check_automation_log.py" "$LOG" --filter WDAudioProbe --engine-exit "$ENGINE_EXIT"
