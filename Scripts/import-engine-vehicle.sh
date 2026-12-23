#!/usr/bin/env bash
# 엔진에 포함된 Vehicle 템플릿 리소스(SportsCar)를 Content/Vehicles 로, 나무(ArchVis HillTree_02)를 Content/ArchVis 로 복사한다.
# 이 에셋은 Epic 콘텐츠이므로 저장소에 커밋하지 않는다(.gitignore). 각 PC 에서 이 스크립트로 받는다.
# WD-004 (CR-04): 복사가 실패하거나 일부만 되면 0 이 아닌 코드로 끝난다. import-engine-vehicle.bat 과 같은 기준:
#   - 차량이 이름으로 불러오는 에셋(WorldDriveVehiclePawn.cpp)과 물리 재질 둘이 엔진 폴더에 있어야 한다
#     (예전에 복사해 둔 파일이 남아 있다고 통과하지 않는다)
#   - 엔진 폴더의 모든 파일(FBX 제외)이 대상에 같은 크기로 있어야 한다
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$UE_ROOT/Templates/TemplateResources/Standard/Vehicles/Content"
DST="${WD_VEHICLE_DST:-$ROOT/Content/Vehicles}"   # WD_VEHICLE_DST: 검증용(다른 폴더로 복사해 보기)
if [ ! -d "$SRC/SportsCar" ] || [ ! -d "$SRC/PhysicsMaterials" ]; then
  echo "실패: 엔진 템플릿 리소스를 찾을 수 없습니다: $SRC (UE_ROOT 확인)" >&2
  exit 1
fi
for REL in SportsCar/SKM_SportsCar SportsCar/ABP_SportsCar SportsCar/SM_SportsCar SportsCar/SM_SportsCar_Glass SportsCar/SM_SportsCar_Wheel \
           PhysicsMaterials/NonSlippery PhysicsMaterials/Slippery; do
  [ -s "$SRC/$REL.uasset" ] || { echo "실패: 엔진 폴더에 필수 에셋이 없거나 비어 있습니다: $SRC/$REL.uasset" >&2; exit 1; }
done
mkdir -p "$DST" || { echo "실패: 대상 폴더를 만들 수 없습니다: $DST" >&2; exit 1; }
rsync -a --exclude "*.FBX" --exclude "*.fbx" "$SRC/SportsCar" "$SRC/PhysicsMaterials" "$DST/" \
  || { echo "실패: 복사 중 오류 (대상 폴더에 쓸 수 있는지 확인): $DST" >&2; exit 1; }
COUNT=0
while IFS= read -r -d '' FILE; do
  REL="${FILE#"$SRC"/}"
  [ -f "$DST/$REL" ] || { echo "실패: 복사 뒤 파일이 없습니다: $DST/$REL" >&2; exit 1; }
  [ "$(wc -c < "$FILE" | tr -d ' ')" = "$(wc -c < "$DST/$REL" | tr -d ' ')" ] || { echo "실패: 크기가 원본과 다릅니다: $DST/$REL" >&2; exit 1; }
  COUNT=$((COUNT + 1))
done < <(find "$SRC/SportsCar" "$SRC/PhysicsMaterials" -type f ! -iname "*.fbx" -print0)
echo "복사 완료: $DST (원본과 대조한 파일 ${COUNT}개)"

# --- 트랙 주변 장식용 나무 (WD-036): ArchVis 템플릿의 HillTree_02 (약 29 MB). 이것도 Epic 콘텐츠라 커밋하지 않는다.
# 에셋 안에 /Game/ArchVis/SampleScene/Tree/... 경로가 박혀 있어 같은 상대 경로로 복사해야 한다.
# 차량과 달리 선택 사항이다: 없으면 게임은 나무 없이 돌고 시작 로그에 한 줄 남긴다. 그래서 엔진 폴더에 없을 때는
# 경고만 하고 성공으로 끝낸다. 엔진 폴더에 있는데 복사가 깨지면 실패다.
TREE_SRC="$UE_ROOT/Templates/TemplateResources/Standard/ArchVis/Content/SampleScene/Tree"
TREE_DST="${WD_SCENERY_DST:-$ROOT/Content/ArchVis/SampleScene}/Tree"
if [ ! -s "$TREE_SRC/HillTree_02.uasset" ]; then
  echo "경고: 엔진 폴더에 나무 에셋이 없습니다: $TREE_SRC/HillTree_02.uasset — 연습 코스에 나무가 나오지 않습니다 (나머지는 정상)."
  exit 0
fi
mkdir -p "$TREE_DST" || { echo "실패: 대상 폴더를 만들 수 없습니다: $TREE_DST" >&2; exit 1; }
rsync -a "$TREE_SRC/" "$TREE_DST/" || { echo "실패: 나무 에셋 복사 중 오류: $TREE_DST" >&2; exit 1; }
TREE_COUNT=0
while IFS= read -r -d '' FILE; do
  REL="${FILE#"$TREE_SRC"/}"
  [ -f "$TREE_DST/$REL" ] || { echo "실패: 복사 뒤 파일이 없습니다: $TREE_DST/$REL" >&2; exit 1; }
  [ "$(wc -c < "$FILE" | tr -d ' ')" = "$(wc -c < "$TREE_DST/$REL" | tr -d ' ')" ] || { echo "실패: 크기가 원본과 다릅니다: $TREE_DST/$REL" >&2; exit 1; }
  TREE_COUNT=$((TREE_COUNT + 1))
done < <(find "$TREE_SRC" -type f -print0)
echo "나무 에셋 복사 완료: $TREE_DST (원본과 대조한 파일 ${TREE_COUNT}개)"
