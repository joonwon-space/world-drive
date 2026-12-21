#!/usr/bin/env bash
# macOS 에서 WorldDrive 자동화 테스트를 헤드리스로 실행. 실패 시 0 이 아닌 코드로 종료.
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/automation.log"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" \
  -ExecCmds="Automation RunTests WorldDrive; Quit" -unattended -nullrhi -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 || true
grep -E "Test Completed|TEST COMPLETE" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
grep -q "TEST COMPLETE. EXIT CODE: 0" "$LOG"
