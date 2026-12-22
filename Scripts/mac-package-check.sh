#!/usr/bin/env bash
# Mac 패키징 점검 (WD-013): 격리 사본에서 실제로 패키징해 보고, 패키지에 들어간 것을 확인한다.
#   ./Scripts/mac-package-check.sh
# Windows 패키징(win-package.bat)을 대신하지 않는다 — 스테이징 설정(Config/DefaultGame.ini)이 플랫폼과 무관하게
# 뜻대로 동작하는지를 Mac 에서 미리 본다:
#   1. 비밀 파일: 사본의 Config/Secrets.ini 에 가짜 값(실제 토큰 아님)을 넣고 패키징한다. 패키지의 매니페스트·pak 목록·
#      폴더 어디에도 Secrets 가 없어야 한다 ([Staging] DisallowedConfigFiles).
#   2. 도로 데이터: Content/WorldData/Roads/ocean_ave_roads.json 이 패키지에 낱개 파일로 들어가야 한다.
#   3. 게임 실행 파일이 만들어져야 한다.
#   4. 패키지된 게임으로 기본 자동화 테스트 전체를 돌린다 (mac-test.sh 와 같은 인자·같은 판정). 쿡된 내용과 게임 타깃으로
#      실제로 도는지, 도로 데이터를 패키지에서 읽는지를 본다. 렌더링 없는 실행이다 — 화면은 확인하지 않는다.
#      이 단계만 통신 차단 샌드박스 밖에서 돈다: 패키지된 앱은 macOS 앱 샌드박스로 서명돼 있어 다른 샌드박스 안에서는
#      시작하지 못한다. 토큰이 없는 패키지이고(위 1), 환경변수를 비우고, 지도 접근 차단 인자(-WDIsolatedAutomation)를 준다.
# 실제 Config/Secrets.ini·환경변수 토큰은 사본에 가져가지 않고, 외부 통신을 막는다 (mac-isolated-test.sh 와 같은 방식).
# 처음 실행은 셰이더 컴파일 때문에 수십 분 걸릴 수 있다. 사본: $WD_PKG_DIR (기본 $TMPDIR/worlddrive-package), 로그: 사본의 out/.
# 확인 대상은 사본의 Saved/StagedBuilds/Mac (스테이징 폴더) 이다. Mac 의 보관(-archive) 폴더에는 껍데기 .app 만 놓이고
# 내용 전체는 스테이징 폴더에 있다. 실행 전에 사본의 이전 스테이징 폴더를 지운다 (예전 결과로 통과하지 않게. 임시 사본 안이다).
# WD_PKG_NO_DENY=1: 검증용 음성 대조 — 사본에서 금지 규칙을 지우고 패키징한다. 이때는 Secrets 가 "들어가야" 하고(검사가 살아
#   있다는 증거), 스크립트는 실패로 끝난다.
# 쿡은 앱 안의 실행 파일로 한다: Cesium for Unreal 의 Mac 바이너리는 UnrealEditor-Cmd 에서 의존 라이브러리를 찾지 못한다
#   (rpath 가 .app 안의 실행 파일 기준, KNOWN_ISSUES).
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ISO="${WD_PKG_DIR:-${TMPDIR:-/tmp}/worlddrive-package}"
SB="$ROOT/Scripts/Dev/nonet.sb"
UAT="$UE_ROOT/Engine/Build/BatchFiles/RunUAT.sh"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
UNREALPAK="$UE_ROOT/Engine/Binaries/Mac/UnrealPak"
fail() { echo "실패: $*"; echo "RESULT: FAIL"; exit 1; }
[ -x "$UAT" ] && [ -x "$EDITOR" ] || fail "엔진을 찾을 수 없습니다: $UE_ROOT (UE_ROOT 확인)"
[ -x "$UNREALPAK" ] || fail "UnrealPak 이 없습니다: $UNREALPAK (pak 내용을 확인할 수 없음)"
mkdir -p "$ISO" || fail "사본 폴더를 만들 수 없습니다: $ISO"
ISO="$(cd "$ISO" && pwd -P)"
OUT="$ISO/out"; mkdir -p "$OUT"
STAMP="$(date +%Y%m%d-%H%M%S)-$$"
PKG="$ISO/Saved/StagedBuilds/Mac"
LOG="$OUT/package-$STAMP.log"
rsync -a --delete --exclude .git --exclude Intermediate --exclude Saved --exclude Binaries --exclude DerivedDataCache --exclude Build \
  --exclude out --exclude 'cesium-request-cache.sqlite*' --exclude 'Config/Secrets*.ini' "$ROOT/" "$ISO/" || fail "사본 복사 실패"
unset WORLDDRIVE_CESIUM_ION_TOKEN WORLDDRIVE_GOOGLE_MAPS_KEY
cd "$ISO" || fail "사본 폴더로 이동할 수 없습니다"
case "$ISO" in "$ROOT"|"$ROOT"/*) fail "사본 폴더가 저장소 안입니다: $ISO";; esac
rm -rf "$ISO/Saved/StagedBuilds"
# 가짜 비밀 파일 (실제 토큰이 아니다). 이 글자가 패키지 어디에도 없어야 한다.
CANARY="WD_PACKAGE_CANARY_NOT_A_TOKEN"
printf '[WorldDrive.Secrets]\n; 패키징 점검용 가짜 값\nPackagingCanary=%s\n' "$CANARY" > Config/Secrets.ini || fail "가짜 Secrets.ini 를 쓸 수 없습니다"
EXPECT_SECRET=0
if [ "${WD_PKG_NO_DENY:-0}" = "1" ]; then
  EXPECT_SECRET=1
  grep -v "DisallowedConfigFiles=WorldDrive/Config/Secrets.ini" Config/DefaultGame.ini > Config/DefaultGame.ini.tmp && mv Config/DefaultGame.ini.tmp Config/DefaultGame.ini
  echo "음성 대조: 사본에서 금지 규칙을 지웠습니다 (Secrets 가 패키지에 들어가야 정상)."
else
  grep -q "^+DisallowedConfigFiles=WorldDrive/Config/Secrets.ini" Config/DefaultGame.ini || fail "Config/DefaultGame.ini 에 Secrets.ini 금지 규칙이 없습니다"
fi
echo "패키징 중… (로그: $LOG)"
sandbox-exec -f "$SB" "$UAT" BuildCookRun -project="$ISO/WorldDrive.uproject" -platform=Mac -clientconfig=Development \
  -build -cook -stage -pak -unrealexe="$EDITOR" -unattended -utf8output > "$LOG" 2>&1
RC=$?
grep -a -E "BUILD SUCCESSFUL|BUILD FAILED|AutomationTool exiting" "$LOG" | tail -2
grep -a -E "Secrets\.ini" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//' | cut -c1-200 | sort -u | head -5
[ "$RC" = "0" ] || fail "BuildCookRun 종료 코드 $RC (로그: $LOG)"
[ -d "$PKG" ] || fail "스테이징 폴더가 없습니다: $PKG"

APP="$(find "$PKG" -maxdepth 3 -name "WorldDrive*.app" -type d | head -1)"
[ -n "$APP" ] || fail "게임 실행 파일(WorldDrive*.app)이 패키지에 없습니다"
ROADS="$(find "$PKG" -path "*WorldData/Roads/ocean_ave_roads.json" -type f | head -1)"
[ -n "$ROADS" ] && [ -s "$ROADS" ] || fail "도로 데이터(ocean_ave_roads.json)가 패키지에 없거나 비어 있습니다"

# 비밀 파일: 매니페스트, 낱개 파일, pak 목록, 그리고 가짜 값의 글자 자체
FOUND=""
MANIFESTS="$(find "$PKG" -maxdepth 1 -name "Manifest_*UFSFiles_*.txt" -type f)"
[ -n "$MANIFESTS" ] || fail "(미확인) 스테이징 매니페스트가 없습니다 — 비밀 파일이 없는지 확인할 수 없습니다"
echo "$MANIFESTS" | while IFS= read -r M; do grep -a -i -l "Secrets" "$M"; done > "$OUT/secret-hits-$STAMP.txt"
[ -s "$OUT/secret-hits-$STAMP.txt" ] && FOUND="매니페스트"
[ -n "$(find "$PKG" -iname "Secrets*.ini" | head -1)" ] && FOUND="$FOUND 낱개파일"
PAKLIST="$OUT/pak-contents-$STAMP.txt"; : > "$PAKLIST"
PAKS=0
while IFS= read -r -d '' PAK; do
  PAKS=$((PAKS + 1))
  "$UNREALPAK" "$PAK" -List >> "$PAKLIST" 2>&1 || fail "(미확인) pak 목록을 읽지 못했습니다: $PAK"
done < <(find "$PKG" -name "*.pak" -type f -print0)
[ "$PAKS" -gt 0 ] || fail "(미확인) pak 파일이 없습니다"
grep -a -q "FileNamesNotLoaded" "$PAKLIST" && fail "(미확인) pak 목록에서 파일 이름을 읽지 못했습니다"
grep -a -q "DefaultGame.ini" "$PAKLIST" || fail "(미확인) pak 목록에 DefaultGame.ini 가 보이지 않습니다 — 목록이 설정 파일을 담고 있는지 알 수 없습니다"
grep -a -i -q "Secrets" "$PAKLIST" && FOUND="$FOUND pak목록"
# 가짜 값의 글자: 낱개 파일과, pak 에서 꺼낸 설정 파일 전체에서 찾는다 (pak 은 압축될 수 있어 그대로 찾으면 놓친다)
EXTRACT="$OUT/pak-extract-$STAMP"; mkdir -p "$EXTRACT"
while IFS= read -r -d '' PAK; do
  "$UNREALPAK" "$PAK" -Extract "$EXTRACT/$(basename "$PAK")" -Filter="*.ini" >> "$OUT/pak-extract-$STAMP.log" 2>&1 || fail "(미확인) pak 에서 설정 파일을 꺼내지 못했습니다: $PAK"
done < <(find "$PKG" -name "*.pak" -type f -print0)
[ -n "$(find "$EXTRACT" -name "DefaultGame.ini" | head -1)" ] || fail "(미확인) pak 에서 꺼낸 것에 DefaultGame.ini 가 없습니다"
grep -a -r -l "$CANARY" "$PKG" "$EXTRACT" > "$OUT/canary-hits-$STAMP.txt" 2>/dev/null
[ -s "$OUT/canary-hits-$STAMP.txt" ] && FOUND="$FOUND 가짜값글자"

echo "스테이징 폴더: $PKG"
echo "  실행 파일: ${APP#"$PKG"/}"
echo "  도로 데이터: ${ROADS#"$PKG"/} ($(wc -c < "$ROADS" | tr -d ' ') 바이트)"
echo "  pak ${PAKS}개, 목록 $(wc -l < "$PAKLIST" | tr -d ' ')줄: $PAKLIST"
if [ "$EXPECT_SECRET" = "1" ]; then
  [ -n "$FOUND" ] && echo "음성 대조 결과: 금지 규칙이 없으면 Secrets 가 패키지에 들어갑니다 (발견:$FOUND) — 검사가 동작합니다."
  [ -n "$FOUND" ] || echo "음성 대조 결과: 금지 규칙이 없는데도 Secrets 가 발견되지 않았습니다 — 검사를 믿을 수 없습니다."
  echo "RESULT: FAIL (음성 대조 실행은 항상 실패로 끝납니다)"
  exit 1
fi
[ -z "$FOUND" ] || fail "비밀 파일이 패키지에 들어 있습니다 (발견:$FOUND). 이 패키지를 공유하지 마십시오: $PKG"
echo "  비밀 파일: 매니페스트·낱개 파일·pak 목록·가짜 값 글자 어디에도 없음"

# 4. 패키지된 게임으로 자동화 테스트
GAME="$APP/Contents/MacOS/WorldDrive"
[ -x "$GAME" ] || fail "패키지된 게임 실행 파일이 없습니다: $GAME"
GAMELOG="$OUT/packaged-game-tests-$STAMP.log"
echo "패키지된 게임으로 테스트 중… (로그: $GAMELOG)"
"$GAME" "/Game/Maps/TestTrack?WorldSource=Offline" -ExecCmds="Automation RunTests WorldDrive; Quit" \
  -unattended -nullrhi -nosplash -nosound -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation > "$GAMELOG" 2>&1
GAME_EXIT=$?
"$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3" "$ROOT/Scripts/Dev/check_automation_log.py" "$GAMELOG" --engine-exit "$GAME_EXIT" \
  | grep -E "^(요약|  건너뜀|FAIL|RESULT)" | sed 's/^RESULT:/  패키지 게임 테스트:/'
[ "${PIPESTATUS[0]}" = "0" ] || fail "패키지된 게임의 자동화 테스트가 실패했습니다 (로그: $GAMELOG)"
echo "RESULT: PASS"
