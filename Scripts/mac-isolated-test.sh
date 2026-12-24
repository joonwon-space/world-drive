#!/usr/bin/env bash
# 격리 검증: 작업 트리를 임시 사본에 복사 → 외부 통신을 막고 빌드 → 자동화 테스트.
# 공유 체크아웃의 Saved/Logs 를 덮어쓰지 않고, 실제 Config/Secrets.ini·환경변수 토큰·Cesium 캐시를 가져가지 않는다.
#   ./Scripts/mac-isolated-test.sh                 # 기본 전체 (필터 WorldDrive)
#   ./Scripts/mac-isolated-test.sh <필터>          # 예: WorldDrive.Functional.TestTrack
#   WD_PHYSICS_ARGS="-UseFixedTimeStep -FPS=30" ./Scripts/mac-isolated-test.sh WorldDrive.Functional.TestTrack   # 프레임률 점검 (30, 120)
# 결과: 요약을 출력하고 로그는 $WD_ISO_DIR/out/ 에 남긴다 (기본 $TMPDIR/worlddrive-isolated). 사본은 다음 실행에서 재사용(증분 빌드).
# 외부 차단은 macOS sandbox-exec (Scripts/Dev/nonet.sb). 차단 확인에 외부 도메인을 쓰지 않는다.
set -uo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ISO="${WD_ISO_DIR:-${TMPDIR:-/tmp}/worlddrive-isolated}"
SB="$ROOT/Scripts/Dev/nonet.sb"
mkdir -p "$ISO"
ISO="$(cd "$ISO" && pwd -P)"   # 심볼릭 링크 경로(/var → /private/var)로는 UE 가 PCH 를 찾지 못한다
OUT="$ISO/out"; mkdir -p "$OUT"
rsync -a --delete --exclude .git --exclude .claude --exclude Intermediate --exclude Saved --exclude Binaries --exclude DerivedDataCache --exclude Build \
  --exclude out --exclude 'cesium-request-cache.sqlite*' --exclude 'Config/Secrets.ini' "$ROOT/" "$ISO/"
unset WORLDDRIVE_CESIUM_ION_TOKEN WORLDDRIVE_GOOGLE_MAPS_KEY
cd "$ISO"
sandbox-exec -f "$SB" ./Scripts/mac-build.sh > "$OUT/build.log" 2>&1
echo "build_exit=$?  $(grep -E 'Result:' "$OUT/build.log" | tail -1)"
grep -q "Result: Succeeded" "$OUT/build.log" || { grep -E "error" "$OUT/build.log" | head -20; exit 1; }
sandbox-exec -f "$SB" ./Scripts/mac-test.sh "$@" > "$OUT/test.log" 2>&1; RC=$?
cp Saved/Logs/automation.log "$OUT/automation.log" 2>/dev/null
echo "test_exit=$RC success=$(grep -c 'Result={Success}' "$OUT/test.log") fail=$(grep -c 'Result={Fail}' "$OUT/test.log")"
grep -a -E "Result=\{Fail|LogAutomationController: Error|^실패|^FAIL:|^요약:|^  건너뜀:" "$OUT/test.log" | sed 's/^\[[^]]*\]\[[^]]*\]//' | cut -c1-240 | head -30
# 판정 줄은 위의 30줄 자르기와 따로 찍는다 (오류가 많으면 잘려 나갔다, WD-070)
grep -a "^RESULT:" "$OUT/test.log" | tail -1 | grep . || echo "RESULT: 없음 — 시험이 판정까지 가지 못했습니다 ($OUT/test.log)"
echo "로그: $OUT"
exit $RC
