#!/usr/bin/env bash
# macOS 자동화 테스트. TestTrack 맵을 게임 모드(-game, 렌더링 없음)로 열고 WorldDrive.* 전체를 실행한다.
# t.MaxFPS 는 넣지 않는다 (-nullrhi 에서 0 프레임 정지, DEVELOPMENT.md 알려진 문제).
# 단위 테스트 + 실제 차량 주행 테스트(WorldDrive.Functional.*) 포함. 실패 시 0 이 아닌 코드로 종료.
# 물리 시간 간격: -UseFixedTimeStep -FPS=60 (월드 1/60 s 고정). 렌더링 없는(-nullrhi) 기본 실행은 월드 dt 가 0.0005 s 로
#   실제 게임(60~144 fps)과 너무 달라, 오래 쉰 차량이 액셀에 반응하지 않는 수치 문제가 재현됐다 (DEVELOPMENT.md 알려진 문제).
#   고정 스텝이라 월드 시간이 실제보다 빨리 흐른다 — 테스트는 월드 시간으로 기다린다 (DriveTestUtils.h FWaitWorldSeconds).
# 추가 엔진 인자: WD_EXTRA_ARGS (예: WD_EXTRA_ARGS="-UseFixedTimeStep -FPS=60" ./Scripts/mac-test.sh WorldDrive.Functional.TestTrack.PhysicsBaseline)
# 판정 (WD-004): Scripts/Dev/check_automation_log.py — Windows(win-test.bat)와 같은 기준. 완료 표식, 엔진 종료 코드,
#   발견 수 = 완료 수 > 0, 실패 0, 접근 위반 0, 기본 전체 실행이면 테스트 이름이 Scripts/Dev/expected-tests.txt 와 같아야 성공.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FILTER="${1:-WorldDrive}"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
[ -x "$EDITOR" ] || { echo "실패: 엔진 실행 파일이 없습니다: $EDITOR (UE_ROOT 확인)"; exit 1; }
[ -x "$PYTHON" ] || { echo "실패: 엔진에 들어 있는 Python 이 없습니다: $PYTHON"; exit 1; }
# 지도 서비스 접근 정책 (Source/WorldDriveWorld/Public/WorldSourceSelection.h MapServiceAccess):
#   기본: 격리 자동화 — 자격(환경변수·Secrets.ini) 읽기와 타일 요청을 모두 막는다.
#   WD_ALLOW_MAP_SERVICE_TESTS=1: 승인된 통합 실행 — 외부 서비스에 요청하는 시험(WDIntegration.*)을 허용한다. PO 승인 뒤에만.
#   WD_MAP_OPTIONS: 맵 URL 옵션 (기본 "?WorldSource=Offline"). 검증용 음성 대조에서만 바꾼다.
ACCESS_ARG="-WDIsolatedAutomation"
[ "${WD_ALLOW_MAP_SERVICE_TESTS:-0}" = "1" ] && ACCESS_ARG="-WDAllowMapServiceTests"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/automation.log"
"$EDITOR" "$ROOT/WorldDrive.uproject" "/Game/Maps/TestTrack${WD_MAP_OPTIONS-?WorldSource=Offline}" \
  -game -ExecCmds="Automation RunTests $FILTER; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout ${WD_PHYSICS_ARGS--UseFixedTimeStep -FPS=60} $ACCESS_ARG ${WD_EXTRA_ARGS:-} > "$LOG" 2>&1
ENGINE_EXIT=$?
grep -a -E "Test Completed|TEST COMPLETE|LogAutomationController: (Error|Display: .*(km/h|이동))" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
# WD_ALLOW_SKIPS=1: 허용 목록 밖의 "본문 건너뜀" 을 실패로 보지 않는다 (Cesium 을 설치하지 않은 PC).
SKIP_ARG=""; [ "${WD_ALLOW_SKIPS:-0}" = "1" ] && SKIP_ARG="--allow-skips"
"$PYTHON" "$ROOT/Scripts/Dev/check_automation_log.py" "$LOG" --filter "$FILTER" --engine-exit "$ENGINE_EXIT" $SKIP_ARG
