#!/usr/bin/env bash
# 엔진에 포함된 Vehicle 템플릿 리소스(SportsCar)를 Content/Vehicles 로 복사한다.
# 이 에셋은 Epic 콘텐츠이므로 저장소에 커밋하지 않는다(.gitignore). 각 PC 에서 이 스크립트로 받는다.
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$UE_ROOT/Templates/TemplateResources/Standard/Vehicles/Content"
DST="$ROOT/Content/Vehicles"
if [ ! -d "$SRC/SportsCar" ]; then
  echo "엔진 템플릿 리소스를 찾을 수 없습니다: $SRC" >&2
  exit 1
fi
mkdir -p "$DST"
rsync -a --exclude "*.FBX" --exclude "*.fbx" "$SRC/SportsCar" "$SRC/PhysicsMaterials" "$DST/"
echo "복사 완료: $DST"
find "$DST" -name "*.uasset" | wc -l | xargs echo "uasset 개수:"
