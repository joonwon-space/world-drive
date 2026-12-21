#!/usr/bin/env bash
# macOS 자동화 테스트. TestTrack 맵을 게임 모드(-game, 렌더링 없음)로 열고 WorldDrive.* 전체를 실행한다.
# t.MaxFPS 는 넣지 않는다 (-nullrhi 에서 0 프레임 정지, DEVELOPMENT.md 알려진 문제).
# 단위 테스트 + 실제 차량 주행 테스트(WorldDrive.Functional.*) 포함. 실패 시 0 이 아닌 코드로 종료.
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FILTER="${1:-WorldDrive}"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/automation.log"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" "/Game/Maps/TestTrack?WorldSource=Offline" \
  -game -ExecCmds="Automation RunTests $FILTER; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 || true
grep -E "Test Completed|TEST COMPLETE|LogAutomationController: (Error|Display: .*(km/h|이동))" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
grep -q "TEST COMPLETE. EXIT CODE: 0" "$LOG"
