#!/usr/bin/env bash
# 테스트 트랙의 텍스처·머티리얼 에셋(Content/Track)을 (재)생성한다 (WD-033). 에디터 타깃이 먼저 빌드돼 있어야 한다.
#   0) (먼저) Scripts/mac-import-thirdparty-assets.sh  → Content/ThirdParty (CC0 사진 텍스처. 노면·건물 머티리얼이 쓴다)
#   1) python3 Scripts/Art/gen_track_textures.py      → Art/Generated/Track/*.png (표준 라이브러리만)
#   2) 에디터 Python Scripts/Editor/create_track_materials.py → Content/Track/{Textures,Materials}/*.uasset
# 두 스크립트가 원본이다. 결과 .uasset 과 .png 는 커밋한다(Git LFS) — 빌드 PC 가 이 스크립트를 돌릴 필요가 없게.
# -WDRebuildTrackAssets: 게임 코드가 이 에셋들을 붙들지 않게 한다 (붙든 채로 그래프를 비우면 에디터가 죽는다).
# 맵(.umap)은 건드리지 않는다. 실패는 0 이 아닌 코드로 끝난다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || { echo "에셋 생성 실패: 엔진 실행 파일이 없습니다: $EDITOR"; exit 1; }
mkdir -p "$ROOT/Saved/Logs" || exit 1
LOG="$ROOT/Saved/Logs/create-track-assets-$(date +%Y%m%d-%H%M%S)-$$.log"
[ -s "$ROOT/Content/ThirdParty/PolyHaven/asphalt_track/T_asphalt_track_D.uasset" ] || { echo "에셋 생성 실패: CC0 텍스처가 없습니다. 먼저 ./Scripts/mac-import-thirdparty-assets.sh"; exit 1; }
python3 "$ROOT/Scripts/Art/gen_track_textures.py" || { echo "에셋 생성 실패: 텍스처 생성기가 실패했습니다."; exit 1; }
# Git LFS 잠금 대상(.uasset)은 잠그기 전에는 읽기 전용일 수 있다 — 에디터가 저장할 수 있게 쓰기를 연다.
[ -d "$ROOT/Content/Track" ] && find "$ROOT/Content/Track" -name '*.uasset' -exec chmod u+w {} +
"$EDITOR" "$ROOT/WorldDrive.uproject" \
  -ExecutePythonScript="$ROOT/Scripts/Editor/create_track_materials.py" -ExecCmds="Quit" \
  -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -WDIsolatedAutomation -WDRebuildTrackAssets > "$LOG" 2>&1
ENGINE_EXIT=$?
fail() { echo "에셋 생성 실패: $1"; echo "로그: $LOG"; grep -a -E "Error|Traceback" "$LOG" | head -20; exit 1; }
grep -a -q "WORLDDRIVE_TRACK_ASSETS_FAILED" "$LOG" && fail "Python 스크립트가 실패했습니다."
grep -a -q "WORLDDRIVE_TRACK_ASSETS_CREATED" "$LOG" || fail "완료 표식이 없습니다 (엔진 종료 코드 $ENGINE_EXIT)."
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
for A in Materials/M_WD_Track Materials/M_WD_Barrier Materials/M_WD_Prop Materials/M_WD_Terrain Materials/M_WD_Ridge Materials/M_WD_Sea Materials/M_WD_Sign Materials/M_WD_ContactShadow Materials/M_WD_Concrete Materials/M_WD_Shutter Materials/M_WD_Roof; do
  [ -s "$ROOT/Content/Track/$A.uasset" ] || fail "에셋이 없습니다: Content/Track/$A.uasset"
done
echo "에셋 생성 완료: $ROOT/Content/Track"
grep -a "WORLDDRIVE_TRACK_ASSET " "$LOG" | sed 's/^.*WORLDDRIVE_TRACK_ASSET /  /'
exit 0
