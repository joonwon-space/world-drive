#!/usr/bin/env bash
# 직접 만든 거리 견본(WD-076)의 머티리얼(Content/Street/Materials)을 (재)생성한다. 에디터 타깃이 먼저 빌드돼 있어야 한다.
# 원본은 Scripts/Editor/create_street_materials.py. 새로 내려받는 것이 없다 (텍스처는 저장소의 CC0 와 T_WD_Macro).
# 결과 .uasset 은 커밋한다(Git LFS). 맵은 건드리지 않는다. 실패는 0 이 아닌 코드로 끝난다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || { echo "에셋 생성 실패: 엔진 실행 파일이 없습니다: $EDITOR"; exit 1; }
mkdir -p "$ROOT/Saved/Logs" || exit 1
LOG="$ROOT/Saved/Logs/create-street-assets-$(date +%Y%m%d-%H%M%S)-$$.log"
[ -d "$ROOT/Content/Street" ] && find "$ROOT/Content/Street" -name '*.uasset' -exec chmod u+w {} +
"$EDITOR" "$ROOT/WorldDrive.uproject" \
  -ExecutePythonScript="$ROOT/Scripts/Editor/create_street_materials.py" -ExecCmds="Quit" \
  -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -WDIsolatedAutomation -WDRebuildStreetAssets > "$LOG" 2>&1
ENGINE_EXIT=$?
fail() { echo "에셋 생성 실패: $1"; echo "로그: $LOG"; grep -a -E "Error|Traceback" "$LOG" | head -20; exit 1; }
grep -a -q "WORLDDRIVE_STREET_ASSETS_FAILED" "$LOG" && fail "Python 스크립트가 실패했습니다."
grep -a -q "WORLDDRIVE_STREET_ASSETS_CREATED" "$LOG" || fail "완료 표식이 없습니다 (엔진 종료 코드 $ENGINE_EXIT)."
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
for A in Asphalt Paint Concrete Wall Glass Metal RoofTile Lawn Frond Light; do
  [ -s "$ROOT/Content/Street/Materials/M_WD_Street_$A.uasset" ] || fail "에셋이 없습니다: M_WD_Street_$A"
done
echo "에셋 생성 완료: $ROOT/Content/Street"
exit 0
