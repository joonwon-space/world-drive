#!/usr/bin/env bash
# 엔진에 포함된 Vehicle 템플릿 리소스(SportsCar)를 Content/Vehicles 로 복사한다.
# 이 에셋은 Epic 콘텐츠이므로 저장소에 커밋하지 않는다(.gitignore). 각 PC 에서 이 스크립트로 받는다.
# WD-004 (CR-04): 복사가 실패하거나 일부만 되면 0 이 아닌 코드로 끝난다. 복사 뒤 차량이 이름으로 불러오는 에셋
# (WorldDriveVehiclePawn.cpp)이 모두 있는지, 원본과 파일 수가 같은지 확인한다. import-engine-vehicle.bat 과 같은 기준.
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$UE_ROOT/Templates/TemplateResources/Standard/Vehicles/Content"
DST="${WD_VEHICLE_DST:-$ROOT/Content/Vehicles}"   # WD_VEHICLE_DST: 검증용(다른 폴더로 복사해 보기)
if [ ! -d "$SRC/SportsCar" ] || [ ! -d "$SRC/PhysicsMaterials" ]; then
  echo "실패: 엔진 템플릿 리소스를 찾을 수 없습니다: $SRC (UE_ROOT 확인)" >&2
  exit 1
fi
mkdir -p "$DST" || { echo "실패: 대상 폴더를 만들 수 없습니다: $DST" >&2; exit 1; }
rsync -a --exclude "*.FBX" --exclude "*.fbx" "$SRC/SportsCar" "$SRC/PhysicsMaterials" "$DST/" \
  || { echo "실패: 복사 중 오류 (대상 폴더에 쓸 수 있는지 확인): $DST" >&2; exit 1; }
for NAME in SKM_SportsCar ABP_SportsCar SM_SportsCar SM_SportsCar_Glass SM_SportsCar_Wheel; do
  [ -s "$DST/SportsCar/$NAME.uasset" ] || { echo "실패: 복사 뒤 필수 차량 에셋이 없습니다: $DST/SportsCar/$NAME.uasset" >&2; exit 1; }
done
count() { find "$1" -type f ! -iname "*.fbx" | wc -l | tr -d ' '; }
for DIR in SportsCar PhysicsMaterials; do
  WANT="$(count "$SRC/$DIR")"; GOT="$(count "$DST/$DIR")"
  [ "$WANT" != "0" ] || { echo "실패: 원본 폴더가 비어 있습니다: $SRC/$DIR" >&2; exit 1; }
  [ "$GOT" -ge "$WANT" ] || { echo "실패: $DIR 파일 수가 원본보다 적습니다 ($GOT / $WANT)" >&2; exit 1; }
done
echo "복사 완료: $DST (SportsCar $(count "$DST/SportsCar")개, PhysicsMaterials $(count "$DST/PhysicsMaterials")개)"
