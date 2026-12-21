#!/usr/bin/env bash
# 테스트 트랙 맵을 Python 스크립트로 (재)생성한다. 에디터 타깃이 먼저 빌드돼 있어야 한다.
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/create-map.log"
rm -f "$ROOT/Content/Maps/TestTrack.umap"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" \
  -ExecutePythonScript="$ROOT/Scripts/Editor/create_test_track_map.py" -ExecCmds="Quit" \
  -unattended -nullrhi -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 || true
grep -q "WORLDDRIVE_MAP_CREATED" "$LOG" && echo "맵 생성 완료" || { echo "맵 생성 실패. 로그: $LOG"; grep -E "Error|Traceback" "$LOG" | head -20; exit 1; }
