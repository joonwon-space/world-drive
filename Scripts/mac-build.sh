#!/usr/bin/env bash
# macOS 에서 에디터 타깃 컴파일 (개발용 검증)
set -euo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
PROJECT="$(cd "$(dirname "$0")/.." && pwd)/WorldDrive.uproject"
"$UE_ROOT/Engine/Build/BatchFiles/Mac/Build.sh" WorldDriveEditor Mac Development -Project="$PROJECT" -WaitMutex
