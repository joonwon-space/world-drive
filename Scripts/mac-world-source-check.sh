#!/usr/bin/env bash
# 월드 소스 선택·대체 흐름을 실제 게임 실행으로 확인한다 (렌더링 없음, 정해진 시간 후 종료).
#   ./Scripts/mac-world-source-check.sh            # 현재 환경(환경변수/Secrets.ini) 그대로
#   ./Scripts/mac-world-source-check.sh invalid    # 가짜 ion 토큰 → 401 → 오프라인 재시작을 확인
# 결과 로그: Saved/Logs/world-source-check.log (LogWorldDrive 줄만 요약 출력)
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SECONDS_TO_RUN="${SECONDS_TO_RUN:-40}"
LOG="$ROOT/Saved/Logs/world-source-check.log"
mkdir -p "$ROOT/Saved/Logs"
if [ "${1:-}" = "invalid" ]; then
  export WORLDDRIVE_CESIUM_ION_TOKEN="worlddrive-invalid-check-token-0000"
fi
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" /Game/Maps/TestTrack \
  -game -unattended -nullrhi -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 &
PID=$!
sleep "$SECONDS_TO_RUN"
kill "$PID" 2>/dev/null || true
wait "$PID" 2>/dev/null || true
grep -E "LogWorldDrive|LogLoad: .*LoadMap|Browse: " "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
if [ "${1:-}" = "invalid" ]; then
  if grep -q "$WORLDDRIVE_CESIUM_ION_TOKEN" "$LOG"; then
    echo "주의: 로그에 토큰 원문이 남아 있습니다 (출처: $(grep "$WORLDDRIVE_CESIUM_ION_TOKEN" "$LOG" | sed -E 's/.*\]([A-Za-z]+):.*/\1/' | sort -u | tr '\n' ' '))"
  fi
fi
