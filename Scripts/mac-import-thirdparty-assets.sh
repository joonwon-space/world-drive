#!/usr/bin/env bash
# CC0 공개 에셋(Art/ThirdParty, 목록은 Art/ThirdParty/MANIFEST.md)을 Content/ThirdParty 로 (다시) 임포트한다 (WD-040).
# 에디터 타깃이 먼저 빌드돼 있어야 한다. 원본은 저장소에 있다 — 이 스크립트는 아무것도 내려받지 않는다.
#   에디터 Python Scripts/Editor/import_thirdparty_assets.py → Content/ThirdParty/**/*.uasset
# 결과 .uasset 은 커밋한다(Git LFS) — 빌드 PC 가 이 스크립트를 돌릴 필요가 없게.
# 노면·건물 머티리얼(Content/Track)이 이 텍스처를 쓴다: 텍스처를 바꿨으면 이어서 ./Scripts/mac-create-track-assets.sh.
# -WDRebuildTrackAssets: 게임 코드가 이 에셋들을 붙들지 않게 한다. 맵(.umap)은 건드리지 않는다. 실패는 0 이 아닌 코드로 끝난다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || { echo "임포트 실패: 엔진 실행 파일이 없습니다: $EDITOR"; exit 1; }
[ -s "$ROOT/Art/ThirdParty/MANIFEST.md" ] || { echo "임포트 실패: Art/ThirdParty/MANIFEST.md 가 없습니다 (git lfs pull 을 했는지 확인)."; exit 1; }
mkdir -p "$ROOT/Saved/Logs" || exit 1
LOG="$ROOT/Saved/Logs/import-thirdparty-$(date +%Y%m%d-%H%M%S)-$$.log"
[ -d "$ROOT/Content/ThirdParty" ] && find "$ROOT/Content/ThirdParty" -name '*.uasset' -exec chmod u+w {} +
"$EDITOR" "$ROOT/WorldDrive.uproject" \
  -ExecutePythonScript="$ROOT/Scripts/Editor/import_thirdparty_assets.py" -ExecCmds="Quit" \
  -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -WDIsolatedAutomation -WDRebuildTrackAssets > "$LOG" 2>&1
ENGINE_EXIT=$?
fail() { echo "임포트 실패: $1"; echo "로그: $LOG"; grep -a -E "Error|Traceback" "$LOG" | head -20; exit 1; }
grep -a -q "WORLDDRIVE_THIRDPARTY_ASSETS_FAILED" "$LOG" && fail "Python 스크립트가 실패했습니다."
grep -a -q "WORLDDRIVE_THIRDPARTY_ASSETS_CREATED" "$LOG" || fail "완료 표식이 없습니다 (엔진 종료 코드 $ENGINE_EXIT)."
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
# 임시 폴더가 남지 않았는지
if find "$ROOT/Content/ThirdParty" -type d \( -name '_Import_*' -o -name '_Pipeline' \) | grep -q .; then fail "임시 폴더가 남았습니다."; fi
echo "임포트 완료: $ROOT/Content/ThirdParty"
grep -a "WORLDDRIVE_THIRDPARTY_ASSET " "$LOG" | sed 's/^.*WORLDDRIVE_THIRDPARTY_ASSET /  /'
exit 0
