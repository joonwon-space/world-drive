#!/usr/bin/env bash
# 테스트 트랙 맵을 Python 스크립트로 (재)생성한다. 에디터 타깃이 먼저 빌드돼 있어야 한다.
# 기존 맵을 먼저 지우지 않는다 (WD-002): Python 이 마지막 저장에서만 파일을 바꾸고,
# 이 스크립트는 실행 전 사본을 Saved/Backup/Maps/ 에 남겨 실패하면 되돌린다. 로그도 실행마다 새 파일이다.
# 실패(엔진 없음·엔진 종료 코드·Python 예외·맵 파일 없음)는 0 이 아닌 코드로 끝나고 기존 맵은 그대로다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MAP="$ROOT/Content/Maps/TestTrack.umap"
STAMP="$(date +%Y%m%d-%H%M%S)-$$"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || { echo "맵 생성 실패: 엔진 실행 파일이 없습니다: $EDITOR. 아무것도 바꾸지 않았습니다."; exit 1; }
mkdir -p "$ROOT/Saved/Logs" "$ROOT/Saved/Backup/Maps" || exit 1
LOG="$ROOT/Saved/Logs/create-map-$STAMP.log"
BACKUP=""
if [ -f "$MAP" ]; then
  BACKUP="$ROOT/Saved/Backup/Maps/TestTrack-$STAMP.umap"
  cp -p "$MAP" "$BACKUP" || { echo "맵 생성 실패: 기존 맵을 백업하지 못했습니다. 아무것도 바꾸지 않았습니다."; exit 1; }
  # Git LFS 잠금 대상(.umap)은 잠그기 전에는 읽기 전용이라 에디터가 저장하지 못한다. 사본을 남긴 뒤에만 쓰기를 연다.
  # 실패하면 아래 fail 이 사본을 권한까지(cp -p) 되돌린다. 공유 저장소에 올릴 맵이면 먼저 git lfs lock.
  chmod u+w "$MAP" || { echo "맵 생성 실패: 기존 맵에 쓰기 권한을 줄 수 없습니다. 아무것도 바꾸지 않았습니다."; exit 1; }
fi
fail() {
  echo "맵 생성 실패: $1"
  if [ -n "$BACKUP" ]; then
    if cmp -s "$BACKUP" "$MAP" && chmod "$(stat -f %Lp "$BACKUP")" "$MAP"; then echo "기존 맵은 그대로입니다."
    elif cp -p "$BACKUP" "$MAP.restore.$$" && mv -f "$MAP.restore.$$" "$MAP"; then echo "기존 맵을 되돌렸습니다."
    else echo "기존 맵을 되돌리지 못했습니다. 사본: $BACKUP"; fi
  fi
  echo "로그: $LOG"
  [ -f "$LOG" ] && grep -a -E "Error|Traceback" "$LOG" | head -20
  exit 1
}
# Ctrl-C·종료 신호로 끊겨도 기존 맵(내용·권한)을 되돌린다. 에디터가 완전히 끝난 뒤에 되돌린다 —
# 살아 있는 에디터가 복원 뒤에 맵을 다시 쓰지 못하게. UE 는 TERM 에 바로 끝나지 않을 수 있어 5초 뒤 강제 종료한다.
stop_editor() {
  [ -n "${EDITOR_PID:-}" ] || return 0
  kill "$EDITOR_PID" 2>/dev/null
  for _ in 1 2 3 4 5 6 7 8 9 10; do kill -0 "$EDITOR_PID" 2>/dev/null || break; sleep 0.5; done
  kill -9 "$EDITOR_PID" 2>/dev/null
  wait "$EDITOR_PID" 2>/dev/null
  EDITOR_PID=""
}
trap 'trap - INT TERM HUP; stop_editor; fail "중단됐습니다."' INT TERM HUP
"$EDITOR" "$ROOT/WorldDrive.uproject" \
  -ExecutePythonScript="$ROOT/Scripts/Editor/create_test_track_map.py" -ExecCmds="Quit" \
  -unattended -nullrhi -nosplash -nosound -NoP4 -stdout -WDIsolatedAutomation > "$LOG" 2>&1 &
EDITOR_PID=$!
wait "$EDITOR_PID"
ENGINE_EXIT=$?
EDITOR_PID=""
grep -a -q "WORLDDRIVE_MAP_FAILED" "$LOG" && fail "Python 스크립트가 실패했습니다."
grep -a -q "WORLDDRIVE_MAP_CREATED" "$LOG" || fail "완료 표식이 없습니다 (엔진 종료 코드 $ENGINE_EXIT)."
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
[ -s "$MAP" ] || fail "맵 파일이 없거나 비어 있습니다."
[ -n "$BACKUP" ] && cmp -s "$BACKUP" "$MAP" && fail "맵 파일이 바뀌지 않았습니다 (저장되지 않음)."
trap - INT TERM HUP
echo "맵 생성 완료: $MAP"
[ -n "$BACKUP" ] && echo "이전 맵 사본: $BACKUP"
exit 0
