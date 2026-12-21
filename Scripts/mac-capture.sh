#!/usr/bin/env bash
# 렌더링을 켠 게임 창으로 TestTrack 을 열어 카메라별 스크린샷을 저장한다.
# 결과: Saved/Screenshots/WorldDrive/*.png
#   ./Scripts/mac-capture.sh          # 오프라인 테스트 트랙 (토큰이 있어도 쓰지 않음)
#   ./Scripts/mac-capture.sh cesium   # Secrets.ini/환경변수의 토큰으로 실제 지도 (Google 루트 요청 1회 소모)
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/Saved/Logs"
LOG="$ROOT/Saved/Logs/capture.log"
MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"
[ "${1:-}" = "cesium" ] && MAP_URL="/Game/Maps/TestTrack"
rm -rf "$ROOT/Saved/Screenshots/WorldDrive"
"$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor" "$ROOT/WorldDrive.uproject" "$MAP_URL" \
  -game -windowed -ResX=1280 -ResY=720 -ExecCmds="Automation RunTests WorldDrive.Capture; Quit" -unattended -nosplash -nosound -NoP4 -stdout > "$LOG" 2>&1 || true
grep -E "Test Completed|TEST COMPLETE|\[캡처\] (월드 소스|타일)" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//'
ls "$ROOT/Saved/Screenshots/WorldDrive/"
