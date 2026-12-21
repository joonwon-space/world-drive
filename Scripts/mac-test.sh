#!/usr/bin/env bash
# macOS 자동화 테스트. TestTrack 맵을 게임 모드(-game, 렌더링 없음)로 열고 WorldDrive.* 전체를 실행한다.
# t.MaxFPS 는 넣지 않는다 (-nullrhi 에서 0 프레임 정지, DEVELOPMENT.md 알려진 문제).
# 단위 테스트 + 실제 차량 주행 테스트(WorldDrive.Functional.*) 포함. 실패 시 0 이 아닌 코드로 종료.
# 물리 시간 간격: -UseFixedTimeStep -FPS=60 (월드 1/60 s 고정). 렌더링 없는(-nullrhi) 기본 실행은 월드 dt 가 0.0005 s 로
#   실제 게임(60~144 fps)과 너무 달라, 오래 쉰 차량이 액셀에 반응하지 않는 수치 문제가 재현됐다 (DEVELOPMENT.md 알려진 문제).
#   고정 스텝이라 월드 시간이 실제보다 빨리 흐른다 — 테스트는 월드 시간으로 기다린다 (DriveTestUtils.h FWaitWorldSeconds).
# 추가 엔진 인자: WD_EXTRA_ARGS (예: WD_EXTRA_ARGS="-UseFixedTimeStep -FPS=60" ./Scripts/mac-test.sh WorldDrive.Functional.TestTrack.PhysicsBaseline)
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FILTER="${1:-WorldDrive}"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/automation.log"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" "/Game/Maps/TestTrack?WorldSource=Offline" \
  -game -ExecCmds="Automation RunTests $FILTER; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout ${WD_PHYSICS_ARGS--UseFixedTimeStep -FPS=60} ${WD_EXTRA_ARGS:-} > "$LOG" 2>&1 || true
grep -E "Test Completed|TEST COMPLETE|LogAutomationController: (Error|Display: .*(km/h|이동))" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
grep -q "TEST COMPLETE. EXIT CODE: 0" "$LOG"
