#!/usr/bin/env bash
# 렌더링을 켠 게임 창으로 TestTrack 을 열어 카메라별 스크린샷을 저장한다.
# 결과: Saved/Screenshots/WorldDrive/*.png
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/capture.log"
rm -rf "$ROOT/Saved/Screenshots/WorldDrive"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" /Game/Maps/TestTrack \
  -game -windowed -ResX=1280 -ResY=720 -ExecCmds="Automation RunTests WorldDrive.Capture; Quit" -unattended -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 || true
grep -E "Test Completed|TEST COMPLETE" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
ls "$ROOT/Saved/Screenshots/WorldDrive/"
