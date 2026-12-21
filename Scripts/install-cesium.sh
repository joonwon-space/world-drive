#!/usr/bin/env bash
# Cesium for Unreal v2.32.0 (UE 5.8용 미리 빌드된 패키지, 약 1.2 GB 다운로드 / 압축 해제 후 약 5.6 GB)를
# GitHub 공식 릴리스에서 받아 SHA-256 을 확인한 뒤 엔진의 Engine/Plugins/Marketplace/CesiumForUnreal 에 설치한다.
# (프로젝트 Plugins/ 에 두면 Xcode 27 clang 에서 플러그인 소스 재컴파일이 실패한다 — DEVELOPMENT.md)
# 라이선스: Apache-2.0. 플러그인 자체는 무료. 저장소에는 넣지 않는다.
set -euo pipefail
VERSION="v2.32.0"
ASSET="CesiumForUnreal-58-${VERSION}.zip"
SHA256="9d87774452fa89e4a024958eb8d06a0ffcbeb31f03d66ba9dddcb208d7d58885"
URL="https://github.com/CesiumGS/cesium-unreal/releases/download/${VERSION}/${ASSET}"
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
INSTALL_DIR="$UE_ROOT/Engine/Plugins/Marketplace"
DST="$INSTALL_DIR/CesiumForUnreal"

if [ -f "$DST/CesiumForUnreal.uplugin" ]; then
  echo "이미 설치됨: $DST ($(grep -o '"VersionName": *"[^"]*"' "$DST/CesiumForUnreal.uplugin"))"
  echo "다시 설치하려면 폴더를 지운 뒤 실행하세요."
  exit 0
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
echo "다운로드: $URL"
curl -fL --retry 3 -o "$TMP/$ASSET" "$URL"
echo "$SHA256  $TMP/$ASSET" | shasum -a 256 -c -
mkdir -p "$INSTALL_DIR"
unzip -q "$TMP/$ASSET" -d "$INSTALL_DIR/"
echo "설치 완료: $DST"
