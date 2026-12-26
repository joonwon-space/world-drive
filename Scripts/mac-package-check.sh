#!/usr/bin/env bash
# Mac 패키징 점검 (WD-013): 전용 사본에서 실제로 패키징해 보고, 패키지에 들어간 것을 확인한다.
#   ./Scripts/mac-package-check.sh
# Windows 패키징(win-package.bat)을 대신하지 않는다 — 스테이징 설정(Config/DefaultGame.ini)이 뜻대로 동작하는지를
# Mac 에서 미리 본다:
#   1. 비밀 파일: 사본의 Config/Secrets.ini 에 가짜 값(실제 토큰 아님)을 넣고 패키징한다. 스테이징 매니페스트, 낱개 파일,
#      pak 목록, pak 에서 꺼낸 설정 파일의 글자 어디에도 없어야 한다 ([Staging] DisallowedConfigFiles).
#   2. 도로 데이터: Content/WorldData/Roads/ocean_ave_roads.json 이 낱개 파일로 들어가야 한다.
#      (WD-052, TD-40) 실제 지도의 기본 주행면과 그 짝도: santa_monica_surface.json · santa_monica_network.json ·
#      santa_monica_drills.json · 고지(README.md — ODbL·OpenStreetMap) · 시험 표본(Data/Roads/SurfaceCases/*.json 과 Routes/santa_monica_routes.json).
#      낱개 파일로 있고, 비어 있지 않고, 사본의 원본과 같은 바이트여야 한다 (Scripts/Dev/play_map.py check-staged — 단위 시험 test_play_map.py).
#      설정의 기본 주행면([WorldDrive.World] RoadSurface=)이 가리키는 파일이 실렸는지, pak 에서 꺼낸 DefaultGame.ini 의 그 줄이 사본과 같은지도 본다.
#   3. 게임 실행 파일이 만들어져야 한다.
#   4. 패키지된 게임으로 기본 자동화 테스트 전체를 돌린다 (mac-test.sh 와 같은 인자·같은 판정). 렌더링 없는 실행이다.
#      그 가운데 WorldDrive.World.DefaultRoadSurface (WD-052) 가 "옵션 없이 시작하면 패키지에 실린 설정·파일로 어느 주행면이 잡히는가" 를
#      지도 요청 없이 본다 — 성공으로 끝났는지 따로 확인하고 그 줄을 보여 준다. 실제 지도를 여는 확인은 아니다 (그것은 사람이 한다).
#   5. 차량 설정(WD-015)이 패키지에서도 읽히는지: 4의 실행이 설정을 거부하지 않아야 하고, 실행 인자(-ini:)로 토크를
#      바꾼 실행은 그 값이 적용돼야 한다(양성 대조). 사용자 폴더의 Saved/Config 는 건드리지 않는다 — 그 경로의 확인은
#      사람이 따로 한다 (docs/management/DEVELOPMENT_RESULTS.md WD-017).
#   6. (선택) WD_PKG_STREET_CAPTURE=1 이면 거리 견본(WD-076) 15장, WD_PKG_CITY_CAPTURE=1 이면 구역 도시(WD-078) 22장을 같은 패키지에서 화면을 켜고 찍는다. 기본은 하지 않는다.
# 검사 자체가 실패하면(파일을 못 읽음, 목록을 못 만듦 등) "없음" 으로 보지 않고 실패로 끝낸다.
#
# 사본: $TMPDIR/worlddrive-package (고정. 이 스크립트가 만들고 표식 파일로 자기 것임을 확인한 폴더만 쓴다 — 다른 폴더를
#   건드리지 않는다. 약 7 GB, 다시 실행하면 증분으로 돈다). 실행마다 스테이징 폴더와 로그는 사본의 out/ 아래 새 이름으로 만든다
#   (예전 결과를 지우지도, 예전 결과로 통과하지도 않는다. 쌓이면 사본 폴더를 통째로 지우면 된다).
# 실제 Config/Secrets*.ini·환경변수 토큰은 사본에 가져가지 않는다. 패키징은 외부 통신을 막고 돈다(sandbox-exec).
# 4단계의 게임은 sandbox-exec 안에서 시작하지 못한다(패키지 앱이 macOS 앱 샌드박스로 서명돼 있다). 대신 그 앱을 네트워크 권한
#   없는 앱 샌드박스로 다시 서명해(임시 서명) 실행한다 — macOS 가 게임의 외부 통신을 막는다. 서명 결과의 권한을 확인하고 돈다.
# WD_PKG_NO_DENY=1: 음성 대조 — 사본에서 금지 규칙을 지우고 패키징한다. Secrets 가 매니페스트·pak 목록·글자 검색 모두에서
#   "발견돼야" 한다(검사가 살아 있다는 증거). 그 경우 "RESULT: NEGATIVE CONTROL CONFIRMED" 와 종료 코드 0, 아니면 실패.
# 쿡은 앱 안의 실행 파일로 한다: Cesium for Unreal 의 Mac 바이너리는 UnrealEditor-Cmd 에서 의존 라이브러리를 찾지 못한다
#   (rpath 가 .app 안의 실행 파일 기준, KNOWN_ISSUES).
set -uo pipefail
fail() { echo "실패: $*"; echo "RESULT: FAIL"; exit 1; }
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)" || fail "저장소 경로를 알 수 없습니다"
[ -n "$ROOT" ] && [ -f "$ROOT/WorldDrive.uproject" ] || fail "저장소 경로가 올바르지 않습니다: $ROOT"
SB="$ROOT/Scripts/Dev/nonet.sb"
UAT="$UE_ROOT/Engine/Build/BatchFiles/RunUAT.sh"
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
UNREALPAK="$UE_ROOT/Engine/Binaries/Mac/UnrealPak"
PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
[ -x "$UAT" ] && [ -x "$EDITOR" ] && [ -x "$PYTHON" ] || fail "엔진을 찾을 수 없습니다: $UE_ROOT (UE_ROOT 확인)"
[ -x "$UNREALPAK" ] || fail "UnrealPak 이 없습니다: $UNREALPAK (pak 내용을 확인할 수 없음)"

# ── 전용 사본. 이 스크립트가 만든 폴더(표식 파일)만 쓴다.
TMPBASE="$(cd "${TMPDIR:-/tmp}" && pwd -P)" || fail "임시 폴더를 알 수 없습니다"
[ -n "$TMPBASE" ] && [ "$TMPBASE" != "/" ] || fail "임시 폴더가 올바르지 않습니다: $TMPBASE"
ISO="$TMPBASE/worlddrive-package"
MARK="$ISO/.worlddrive-package-copy"
case "$ISO" in "$ROOT"|"$ROOT"/*) fail "사본 폴더가 저장소 안입니다: $ISO";; esac
case "$ROOT" in "$ISO"|"$ISO"/*) fail "저장소가 사본 폴더 안에 있습니다: $ROOT";; esac
if [ -e "$ISO" ] || [ -L "$ISO" ]; then
  [ -d "$ISO" ] && [ ! -L "$ISO" ] && [ -f "$MARK" ] || fail "사본 폴더가 이 스크립트가 만든 것이 아닙니다(표식 없음): $ISO — 직접 확인하고 치운 뒤 다시 실행하십시오"
else
  mkdir "$ISO" && : > "$MARK" || fail "사본 폴더를 만들 수 없습니다: $ISO"
fi
# 한 번에 하나만: 정상 실행과 음성 대조가 같은 사본의 설정·쿡·빌드를 바꾼다. mkdir 은 원자적이다.
LOCK="$ISO/.worlddrive-package-lock"
mkdir "$LOCK" 2>/dev/null || fail "다른 실행이 사본을 쓰고 있습니다(또는 중단된 실행의 잠금이 남았습니다): $LOCK — 실행 중인 것이 없으면 그 빈 폴더를 지우고 다시 실행하십시오"
trap 'rmdir "$LOCK" 2>/dev/null' EXIT
# 이 스크립트가 쓰는 자리에 심볼릭 링크가 있으면 사본 밖을 건드릴 수 있다. 복사 전과 복사 뒤에 모두 본다.
check_links() {
  local L
  # Content/... 는 빌드 표시(WD-025)를 써 넣는 경로다: 요소 하나라도 링크면 사본 밖에 쓰게 된다.
  for L in Saved Config Config/Secrets.ini Config/DefaultGame.ini Config/DefaultGame.ini.tmp out Binaries Intermediate \
    Content Content/WorldData Content/WorldData/BuildInfo Content/WorldData/BuildInfo/build.txt; do
    [ ! -L "$ISO/$L" ] || fail "사본 안에 심볼릭 링크가 있습니다: $ISO/$L"
  done
  if [ -d "$ISO/Config" ]; then
    L="$(find "$ISO/Config" -type l)" || fail "사본의 Config 를 살펴보지 못했습니다"
    [ -z "$L" ] || fail "사본의 Config 안에 심볼릭 링크가 있습니다: $L"
  fi
}
check_links
# 저장소 → 사본. --delete 는 표식을 확인한 전용 사본 안에서만 쓴다. 비밀 파일은 어느 폴더에 있든 가져가지 않는다.
rsync -a --delete --exclude .git --exclude Intermediate --exclude Saved --exclude Binaries --exclude DerivedDataCache --exclude Build \
  --exclude out --exclude .worlddrive-package-copy --exclude .worlddrive-package-lock --exclude 'cesium-request-cache.sqlite*' --exclude 'Secrets*.ini' --exclude 'Content/WorldData/BuildInfo/build.txt' "$ROOT/" "$ISO/" || fail "사본 복사 실패"
check_links
unset WORLDDRIVE_CESIUM_ION_TOKEN WORLDDRIVE_GOOGLE_MAPS_KEY
cd "$ISO" || fail "사본 폴더로 이동할 수 없습니다"
OUT="$ISO/out"; mkdir -p "$OUT" || fail "결과 폴더를 만들 수 없습니다"
STAMP="$(date +%Y%m%d-%H%M%S)-$$"
STAGEBASE="$OUT/stage-$STAMP"
# 빌드 표시 (WD-025): Scripts/Dev/build_label.py 가 "<커밋>[+local] mac <시각>" 을 만든다 (형식·+local 의 뜻·안전 규칙은 그 파일).
# 원본에는 쓰지 않는다 — 전용 사본 안에서만 만들고, 쓰기 전에 경로에 링크가 없는지 이 스크립트와 도구가 각각 본다.
LABEL_FILE="$ISO/Content/WorldData/BuildInfo/build.txt"
check_links
rm -f "$LABEL_FILE" || fail "사본의 이전 빌드 표시를 지울 수 없습니다"
WD_LABEL="$(python3 "$ROOT/Scripts/Dev/build_label.py" make --git-root "$ROOT" --platform mac --out "$LABEL_FILE")" || fail "빌드 표시를 만들지 못했습니다"
[ -n "$WD_LABEL" ] || fail "빌드 표시가 비어 있습니다"
PKG="$STAGEBASE/Mac"
LOG="$OUT/package-$STAMP.log"
[ ! -e "$STAGEBASE" ] || fail "스테이징 폴더가 이미 있습니다: $STAGEBASE"
# 가짜 비밀 파일 (실제 토큰이 아니다). 이 글자가 패키지 어디에도 없어야 한다.
CANARY="WD_PACKAGE_CANARY_NOT_A_TOKEN"
# 사본의 소스 쪽에 비밀 파일이 남아 있으면 안 된다. 이전 실행이 쓴 가짜 파일(가짜 값이 들어 있는 Config/Secrets.ini)만 예외다.
CANARY_FILE="$OUT/canary-expected-$STAMP.ini"
printf '[WorldDrive.Secrets]\n; 패키징 점검용 가짜 값\nPackagingCanary=%s\n' "$CANARY" > "$CANARY_FILE" || fail "가짜 파일 원본을 쓸 수 없습니다"
if [ -e Config/Secrets.ini ]; then
  cmp -s "$CANARY_FILE" Config/Secrets.ini || fail "사본의 Config/Secrets.ini 가 이 스크립트의 가짜 파일과 내용이 다릅니다: $ISO/Config/Secrets.ini"
fi
LEFT="$(find "$ISO/Config" "$ISO/Content" "$ISO/Source" "$ISO/Scripts" -iname 'Secrets*.ini' ! -path "$ISO/Config/Secrets.ini")" || fail "사본을 살펴보지 못했습니다"
if [ -d "$ISO/Platforms" ]; then MORE="$(find "$ISO/Platforms" -iname 'Secrets*.ini')" || fail "사본을 살펴보지 못했습니다"; LEFT="$LEFT$MORE"; fi
[ -z "$LEFT" ] || fail "사본에 비밀 파일이 남아 있습니다: $LEFT"
cp "$CANARY_FILE" Config/Secrets.ini || fail "가짜 Secrets.ini 를 쓸 수 없습니다"
RULE="+DisallowedConfigFiles=WorldDrive/Config/Secrets.ini"
NEGATIVE=0
if [ "${WD_PKG_NO_DENY:-0}" = "1" ]; then
  NEGATIVE=1
  grep -q -x -F -- "$RULE" Config/DefaultGame.ini || fail "음성 대조: 지울 금지 규칙이 처음부터 없습니다"
  NORULE="$OUT/DefaultGame-norule-$STAMP.ini"
  grep -v -F -- "$RULE" Config/DefaultGame.ini > "$NORULE"; [ $? -le 1 ] || fail "금지 규칙을 지우지 못했습니다"
  [ -s "$NORULE" ] || fail "금지 규칙을 지운 설정 파일이 비었습니다"
  cp "$NORULE" Config/DefaultGame.ini || fail "금지 규칙을 지우지 못했습니다"
  grep -q -F -- "DisallowedConfigFiles" Config/DefaultGame.ini && fail "금지 규칙이 사본에 남아 있습니다 (음성 대조를 할 수 없음)"
  echo "음성 대조: 사본에서 금지 규칙을 지웠습니다 (Secrets 가 패키지에 들어가야 정상)."
else
  grep -q -x -F -- "$RULE" Config/DefaultGame.ini || fail "Config/DefaultGame.ini 에 Secrets.ini 금지 규칙이 없습니다"
fi

echo "패키징 중… (로그: $LOG)"
sandbox-exec -f "$SB" "$UAT" BuildCookRun -project="$ISO/WorldDrive.uproject" -platform=Mac -clientconfig=Development \
  -build -cook -stage -stagingdirectory="$STAGEBASE" -pak -unrealexe="$EDITOR" -unattended -utf8output > "$LOG" 2>&1
RC=$?
grep -a -E "BUILD SUCCESSFUL|BUILD FAILED|AutomationTool exiting" "$LOG" | tail -2
grep -a -E "Secrets\.ini" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//' | cut -c1-200 | sort -u | head -5
[ "$RC" = "0" ] || fail "BuildCookRun 종료 코드 $RC (로그: $LOG)"
[ -d "$PKG" ] || fail "스테이징 폴더가 없습니다: $PKG"

APP="$PKG/WorldDrive.app"
[ -d "$APP" ] && [ -x "$APP/Contents/MacOS/WorldDrive" ] || fail "게임 실행 파일이 없습니다: $APP"
ROADS="$APP/Contents/UE/WorldDrive/Content/WorldData/Roads/ocean_ave_roads.json"
[ -s "$ROADS" ] || fail "도로 데이터가 패키지에 없거나 비어 있습니다: $ROADS"
# 새 주행면과 그 짝 (WD-052, TD-40): 낱개 파일로 있고 사본의 원본과 같은 바이트인지, 고지에 출처가 있는지, 설정의 기본 주행면이 실렸는지.
STAGED_OUT="$(python3 -I "$ROOT/Scripts/Dev/play_map.py" check-staged --staged "$APP/Contents/UE/WorldDrive" --source "$ISO" 2>&1)"; STAGED_RC=$?
echo "$STAGED_OUT" | sed 's/^/  스테이징 검사: /'
[ "$STAGED_RC" = "0" ] && [ "${STAGED_OUT%%$'\n'*}" = "OK: staged road data" ] || fail "도로 데이터 스테이징 검사 실패 (위 줄 참고)"
# 패키지에는 이번 실행의 빌드 표시가 그대로 들어 있어야 한다 (없거나 지난 실행의 값이면 실패).
LABEL_IN_PKG="$APP/Contents/UE/WorldDrive/Content/WorldData/BuildInfo/build.txt"
python3 "$ROOT/Scripts/Dev/build_label.py" verify --file "$LABEL_IN_PKG" --label "$WD_LABEL" > /dev/null || fail "패키지의 빌드 표시가 이번 실행의 것($WD_LABEL)이 아닙니다: $LABEL_IN_PKG"

# ── 비밀 파일 검사. contains: 0 = 있음, 1 = 없음, 그 밖 = 검사 실패(→ 스크립트 실패)
contains() { # contains <고정 문자열> <파일…> ; -i 는 3번째 인자로
  grep -a -q -i -F -- "$1" "${@:2}"; local R=$?
  [ $R -le 1 ] || fail "(미확인) 검색에 실패했습니다: ${*:2}"
  return $R
}
FOUND=""
UFS="$PKG/Manifest_UFSFiles_Mac.txt"
[ -s "$UFS" ] || fail "(미확인) 스테이징 매니페스트가 없습니다: $UFS"
contains "DefaultGame.ini" "$UFS" || fail "(미확인) 매니페스트에 DefaultGame.ini 가 없습니다 — 설정 파일 목록으로 볼 수 없습니다"
contains "Secrets" "$UFS" && FOUND="$FOUND 매니페스트"
if [ -e "$PKG/Manifest_NonUFSFiles_Mac.txt" ]; then contains "Secrets" "$PKG/Manifest_NonUFSFiles_Mac.txt" && FOUND="$FOUND 낱개목록"; fi
LOOSE="$(find "$PKG" -iname 'Secrets*.ini')" || fail "(미확인) 스테이징 폴더를 살펴보지 못했습니다"
[ -z "$LOOSE" ] || FOUND="$FOUND 낱개파일"

PAKFILES="$OUT/pak-files-$STAMP.txt"
find "$PKG" -name "*.pak" -type f > "$PAKFILES" || fail "(미확인) pak 파일을 찾지 못했습니다"
PAKS="$(wc -l < "$PAKFILES" | tr -d ' ')"
[ "$PAKS" -gt 0 ] || fail "(미확인) pak 파일이 없습니다"
PAKLIST="$OUT/pak-contents-$STAMP.txt"; : > "$PAKLIST" || fail "(미확인) 목록 파일을 쓸 수 없습니다"
EXTRACT="$OUT/pak-extract-$STAMP"; mkdir "$EXTRACT" || fail "(미확인) 추출 폴더를 만들 수 없습니다"
N=0
while IFS= read -r PAK; do
  N=$((N + 1))
  ONE="$OUT/pak-contents-$STAMP-$N.txt"; XLOG="$OUT/pak-extract-$STAMP-$N.log"; XDIR="$EXTRACT/$N"
  "$UNREALPAK" "$PAK" -List > "$ONE" 2>&1 || fail "(미확인) pak 목록을 읽지 못했습니다: $PAK"
  contains "FileNamesNotLoaded" "$ONE" && fail "(미확인) pak 목록에서 파일 이름을 읽지 못했습니다: $PAK"
  contains "DefaultGame.ini" "$ONE" || fail "(미확인) pak 목록에 DefaultGame.ini 가 없습니다 — 설정 파일을 담은 목록으로 볼 수 없습니다: $PAK"
  cat "$ONE" >> "$PAKLIST" || fail "(미확인) 목록을 모으지 못했습니다"
  # 글자 검색을 위해 설정 파일을 꺼낸다. UnrealPak 은 일부를 못 꺼내도 0 으로 끝날 수 있어 로그의 오류와 개수를 따로 본다.
  "$UNREALPAK" "$PAK" -Extract "$XDIR" -Filter="*.ini" > "$XLOG" 2>&1 || fail "(미확인) pak 에서 설정 파일을 꺼내지 못했습니다: $PAK"
  contains "Error:" "$XLOG" && fail "(미확인) pak 추출 로그에 오류가 있습니다: $XLOG"
  # 꺼낸 것이 목록과 같은지: 목록에 있는 모든 .ini 가 같은 경로에 있고, 목록에 없는 .ini 는 없어야 한다.
  # (UnrealPak 의 "Extracted" 로그는 풀기에 실패해도 찍힐 수 있어 믿지 않는다. 내용이 온전한지까지는 보지 못한다 —
  #  비밀 파일은 이름으로 먼저 걸리고, 글자 검색은 그 위의 추가 확인이다.)
  "$PYTHON" - "$ONE" "$XDIR" <<'PY' || fail "(미확인) pak 에서 꺼낸 설정 파일이 목록과 다릅니다: $PAK"
import os, re, sys
listed = set()
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    m = re.search(r'"([^"]+\.ini)" offset: \d+, size: (\d+) bytes', line)
    if m:
        listed.add(m.group(1))
got = set()
for base, _, files in os.walk(sys.argv[2]):
    for f in files:
        if f.lower().endswith(".ini"):
            got.add(os.path.relpath(os.path.join(base, f), sys.argv[2]).replace(os.sep, "/"))
missing, extra = sorted(listed - got), sorted(got - listed)
if not listed or missing or extra:
    print("listed=%d extracted=%d missing=%s extra=%s" % (len(listed), len(got), missing[:5], extra[:5]))
    sys.exit(1)
PY
  [ -s "$XDIR/WorldDrive/Config/DefaultGame.ini" ] || fail "(미확인) 꺼낸 것에 DefaultGame.ini 가 없거나 비었습니다: $XDIR"
done < "$PAKFILES"
[ "$N" = "$PAKS" ] || fail "(미확인) pak ${PAKS}개 중 ${N}개만 조사했습니다"
contains "Secrets" "$PAKLIST" && FOUND="$FOUND pak목록"
# 가짜 값의 글자: 스테이징 폴더의 모든 파일과, pak 에서 꺼낸 설정 파일
HITS="$(grep -a -r -l -F -- "$CANARY" "$PKG" "$EXTRACT")"; R=$?
[ $R -le 1 ] || fail "(미확인) 가짜 값 글자를 검색하지 못했습니다"
[ -z "$HITS" ] || FOUND="$FOUND 가짜값글자"

echo "스테이징 폴더: $PKG"
echo "  빌드 표시: $WD_LABEL"
echo "  도로 데이터: ${ROADS#"$PKG"/} ($(wc -c < "$ROADS" | tr -d ' ') 바이트)"
echo "  pak ${PAKS}개, 목록 $(wc -l < "$PAKLIST" | tr -d ' ')줄: $PAKLIST"
if [ "$NEGATIVE" = "1" ]; then
  echo "  음성 대조에서 발견된 곳:${FOUND:- 없음}"
  for NEED in "매니페스트" "pak목록" "가짜값글자"; do
    case "$FOUND" in *" $NEED"*) ;; *) fail "음성 대조: 금지 규칙이 없는데 '$NEED' 검사가 Secrets 를 찾지 못했습니다 — 이 검사를 믿을 수 없습니다";; esac
  done
  echo "  금지 규칙이 없으면 Secrets.ini 와 그 내용이 패키지에 들어가고, 세 검사가 모두 찾아냅니다."
  echo "RESULT: NEGATIVE CONTROL CONFIRMED"
  exit 0
fi
[ -z "$FOUND" ] || fail "비밀 파일이 패키지에 들어 있습니다 (발견:$FOUND). 이 패키지를 공유하지 마십시오: $PKG"
echo "  비밀 파일: 매니페스트·낱개 파일·pak 목록·가짜 값 글자 어디에도 없음"
# 기본 주행면 설정 (WD-052): pak 에서 꺼낸 DefaultGame.ini 의 [WorldDrive.World] RoadSurface= 가 사본의 것과 같아야 한다 (없으면 둘 다 없어야 한다).
surface_default() { # surface_default <ini> → 주석이 아닌 RoadSurface= 줄의 값 (없으면 빈 값). 구역은 가리지 않는다 — 이 키는 한 구역에만 있다.
  sed -n 's/^[[:space:]]*RoadSurface[[:space:]]*=[[:space:]]*//p' "$1" | tr -d '\r' | head -1
}
PKG_INI="$(find "$EXTRACT" -path '*/WorldDrive/Config/DefaultGame.ini' -type f | head -1)"
[ -n "$PKG_INI" ] && [ -s "$PKG_INI" ] || fail "(미확인) pak 에서 꺼낸 DefaultGame.ini 를 찾지 못했습니다"
SRC_SURFACE="$(surface_default "$ISO/Config/DefaultGame.ini")"; PKG_SURFACE="$(surface_default "$PKG_INI")"
[ "$SRC_SURFACE" = "$PKG_SURFACE" ] || fail "패키지의 기본 주행면 설정(\"$PKG_SURFACE\")이 원본(\"$SRC_SURFACE\")과 다릅니다"
echo "  기본 주행면 설정: \"${PKG_SURFACE:-(없음 = v1)}\" (pak 의 DefaultGame.ini 가 원본과 같음)"

# ── 4. 패키지된 게임으로 자동화 테스트. 네트워크 권한 없는 앱 샌드박스로 다시 서명해 macOS 가 외부 통신을 막게 한다.
ENT="$OUT/no-network-$STAMP.entitlements"
cat > "$ENT" <<'PLIST' || fail "권한 파일을 쓸 수 없습니다"
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict><key>com.apple.security.app-sandbox</key><true/></dict></plist>
PLIST
codesign --force --sign - --entitlements "$ENT" "$APP" > "$OUT/codesign-$STAMP.log" 2>&1 || fail "앱을 다시 서명하지 못했습니다 (로그: $OUT/codesign-$STAMP.log)"
SIGNED="$(codesign -d --entitlements - "$APP" 2>/dev/null)" || fail "서명된 권한을 읽지 못했습니다"
echo "$SIGNED" | grep -q "com.apple.security.app-sandbox" || fail "다시 서명한 앱에 앱 샌드박스 권한이 없습니다"
echo "$SIGNED" | grep -q "com.apple.security.network" && fail "다시 서명한 앱에 네트워크 권한이 남아 있습니다"
GAME="$APP/Contents/MacOS/WorldDrive"
# 패키지된 게임을 한 번 띄운다: run_game <로그> <인자…>. 게임의 종료 코드를 돌려준다.
# 엔진 시작의 경합(KI-62)으로 죽은 것만 한 번 다시 띄운다: 로그가 0 바이트이고, 그동안 생긴 크래시 보고서에 FLLMTracker 가 있을 때. 둘 중 하나라도 아니면 그대로 실패다.
run_game() {
  local LOG="$1" MARK RC REPORT="" I; shift
  MARK="$LOG.start"; : > "$MARK"
  "$GAME" "$@" > "$LOG" 2>&1; RC=$?
  if [ "$RC" != "0" ] && [ ! -s "$LOG" ]; then
    for I in 1 2 3 4 5 6 7 8 9 10; do   # 보고서는 죽고 몇 초 뒤에 쓰인다
      REPORT="$(find "$HOME/Library/Logs/DiagnosticReports" -maxdepth 1 -name "WorldDrive-*.ips" -newer "$MARK" -exec grep -l "FLLMTracker" {} + 2>/dev/null | head -1)"
      [ -z "$REPORT" ] || break
      sleep 2
    done
    if [ -n "$REPORT" ]; then
      cp "$REPORT" "$OUT/"
      echo "  주의: 게임이 엔진 시작의 경합(KI-62, FLLMTracker)으로 로그 없이 죽어 한 번 다시 띄웁니다 (종료 코드 $RC, 보고서: $OUT/$(basename "$REPORT"))"
      "$GAME" "$@" > "$LOG" 2>&1; RC=$?
    fi
  fi
  rm -f "$MARK"
  return "$RC"
}
GAMELOG="$OUT/packaged-game-tests-$STAMP.log"
echo "패키지된 게임으로 테스트 중… (앱 샌드박스, 네트워크 권한 없음. 로그: $GAMELOG)"
run_game "$GAMELOG" "/Game/Maps/TestTrack?WorldSource=Offline" -ExecCmds="Automation RunTests WorldDrive; Quit" \
  -unattended -nullrhi -nosplash -nosound -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation
GAME_EXIT=$?
"$PYTHON" "$ROOT/Scripts/Dev/check_automation_log.py" "$GAMELOG" --engine-exit "$GAME_EXIT" --packaged-headless \
  | grep -E "^(요약|  건너뜀|패키지에서만 건너뜀|FAIL|RESULT)" | sed 's/^RESULT:/  패키지 게임 테스트:/'
[ "${PIPESTATUS[0]}" = "0" ] || fail "패키지된 게임의 자동화 테스트가 실패했습니다 (로그: $GAMELOG)"

# ── 5. 차량 설정. 4의 실행이 설정을 거부하지 않았고 "차량 설정:" 줄을 한 번 남겼는지 보고, 어떤 값으로 시작했는지 알린다.
#    (DefaultGame.ini 에 값을 적어 둔 경우와 아닌 경우를 가르지 않는다 — 적용 여부는 아래 양성 대조가 본다.)
TUNE_SECTION="/Script/WorldDriveVehicle.WorldDriveVehicleTuning"
count_lines() { # count_lines <고정 문자열> <파일> → 줄 수. 검색 실패는 빈 값(호출 쪽 비교가 실패한다).
  local N; N="$(grep -a -c -F -- "$1" "$2")"; [ $? -le 1 ] || return 2; echo "$N"
}
# 기본 주행면 (WD-052): 패키지 게임 안에서 "옵션 없이 시작하면 어느 주행면인가" 를 본 시험이 성공으로 끝났는지, 그리고 그 결정.
[ "$(count_lines "Test Completed. Result={Success} Name={DefaultRoadSurface} Path={WorldDrive.World.DefaultRoadSurface}" "$GAMELOG")" = "1" ] \
  || fail "패키지된 게임에서 기본 주행면 시험(WorldDrive.World.DefaultRoadSurface)이 성공으로 끝나지 않았습니다 (로그: $GAMELOG)"
echo "  기본 주행면: $(grep -a -F -- "옵션 없이 시작했을 때: " "$GAMELOG" | grep -a -v -F "LogAutomationController" | sed 's/.*옵션 없이 시작했을 때: //' | cut -c1-200 | head -1)"
[ "$(count_lines "차량 설정: 설정 파일 값이 틀려" "$GAMELOG")" = "0" ] || fail "패키지된 게임이 차량 설정을 거부했습니다(또는 로그를 읽지 못했습니다): $GAMELOG"
[ "$(count_lines "LogWorldDrive: Display: 차량 설정: " "$GAMELOG")" = "1" ] || fail "패키지된 게임 로그에 \"차량 설정:\" 줄이 한 번 있어야 합니다: $GAMELOG"
base_torque() { # 로그의 "차량 설정:" 줄에서 MaxTorque 값 (적힌 그대로). 못 읽으면 빈 값.
  grep -a -F -- "LogWorldDrive: Display: 차량 설정: " "$1" | sed -n 's/.* MaxTorque=\([0-9.][0-9.]*\) .*/\1/p' | head -1
}
BASE_TORQUE="$(base_torque "$GAMELOG")"
[ -n "$BASE_TORQUE" ] || fail "(미확인) 패키지된 게임 로그에서 MaxTorque 를 읽지 못했습니다: $GAMELOG"
if [ "$(count_lines "차량 설정: 코드 기본값" "$GAMELOG")" = "1" ]; then
  echo "  차량 설정: 패키지 게임이 코드 기본값으로 시작 (MaxTorque=${BASE_TORQUE})"
else
  echo "  차량 설정: 패키지 게임이 설정 파일로 바뀐 값으로 시작 (MaxTorque=${BASE_TORQUE})"
fi
# 양성 대조: 기본 실행과 다른 토크를 실행 인자로 넣으면 그 값으로 시작해야 한다 (Development 패키지. Shipping 은 -ini: 를 받지 않는다).
PROBE_TORQUE=317
[ "$BASE_TORQUE" != "$PROBE_TORQUE" ] || PROBE_TORQUE=318
TUNE_FILTER="WorldDrive.Vehicle.Tuning"
TUNELOG="$OUT/packaged-game-tuning-$STAMP.log"
run_game "$TUNELOG" "/Game/Maps/TestTrack?WorldSource=Offline" -ExecCmds="Automation RunTests $TUNE_FILTER; Quit" \
  -unattended -nullrhi -nosplash -nosound -stdout -UseFixedTimeStep -FPS=60 -WDIsolatedAutomation \
  "-ini:Game:[$TUNE_SECTION]:MaxTorque=$PROBE_TORQUE"
TUNE_EXIT=$?
# 판정은 4단계와 같은 도구로: 완료 표식, 종료 코드, 시작만 하고 끝나지 않은 시험, 실패 없음.
"$PYTHON" "$ROOT/Scripts/Dev/check_automation_log.py" "$TUNELOG" --filter "$TUNE_FILTER" --engine-exit "$TUNE_EXIT" > "$OUT/packaged-game-tuning-verdict-$STAMP.txt" 2>&1 \
  || fail "차량 설정 양성 대조 실행이 실패했습니다 (판정: $OUT/packaged-game-tuning-verdict-$STAMP.txt, 로그: $TUNELOG)"
[ "$(count_lines "Test Completed. Result={Success} Name={Applied} Path={WorldDrive.Vehicle.Tuning.Applied}" "$TUNELOG")" = "1" ] \
  || fail "차량 설정 양성 대조에서 적용 확인 시험(Applied)이 성공으로 끝나지 않았습니다 (로그: $TUNELOG)"
[ "$(count_lines "차량 설정: 설정 파일로 바뀐 값 있음" "$TUNELOG")" = "1" ] && [ "$(base_torque "$TUNELOG")" = "$PROBE_TORQUE" ] \
  || fail "실행 인자로 준 차량 값(MaxTorque=${PROBE_TORQUE})이 패키지된 게임에 적용되지 않았습니다 (로그: $TUNELOG)"
echo "  차량 설정: 실행 인자로 바꾼 값(MaxTorque=${PROBE_TORQUE})이 패키지 게임에 적용됨"
# ── 6. (선택, WD_PKG_STREET_CAPTURE=1) 직접 만든 거리 견본을 패키지에서 그려 본다 (WD-076). 쿡에서 빠진 재질·건물 파일은 화면 없는 시험이 못 본다.
#    화면을 켜고 창을 띄운다. 네트워크 권한은 여전히 없고, 사진을 쓸 폴더 하나만 더 연다.
#    $1 이름(폴더·파일 앞글자)  $2 말  $3 맵 옵션  $4 시험  $5 실행 인자  $6 사진 수  $7 시작 로그의 앞 글자
capture_scene() {
  local SHOTS ENT_SHOT SIGNED SHOT_EXIT SHOT_COUNT BAD ENSURES
  SHOTS="$OUT/packaged-$1-$STAMP"; mkdir "$SHOTS" || fail "사진 폴더를 만들 수 없습니다: $SHOTS"
  SHOTS="$(cd "$SHOTS" && pwd -P)"
  ENT_SHOT="$OUT/no-network-$1-$STAMP.entitlements"
  sed "s#<true/></dict>#<true/><key>com.apple.security.temporary-exception.files.absolute-path.read-write</key><array><string>$SHOTS/</string></array></dict>#" "$ENT" > "$ENT_SHOT"
  codesign --force --sign - --entitlements "$ENT_SHOT" "$APP" >> "$OUT/codesign-$STAMP.log" 2>&1 || fail "사진용으로 다시 서명하지 못했습니다 (로그: $OUT/codesign-$STAMP.log)"
  SIGNED="$(codesign -d --entitlements - "$APP" 2>/dev/null)" || fail "서명된 권한을 읽지 못했습니다"
  echo "$SIGNED" | grep -q "com.apple.security.app-sandbox" || fail "사진용 서명에 앱 샌드박스 권한이 없습니다"
  echo "$SIGNED" | grep -q "com.apple.security.network" && fail "사진용 서명에 네트워크 권한이 있습니다"
  echo "패키지에서 $2 을(를) 찍는 중… ($SHOTS)"
  # shellcheck disable=SC2086  # $5 는 여러 인자다
  run_game "$SHOTS/capture.log" "/Game/Maps/TestTrack?$3" -ExecCmds="Automation RunTests $4; Quit" \
    -unattended -nosplash -nosound -stdout -windowed -ResX=1920 -ResY=1080 -ForceRes -WDIsolatedAutomation \
    $5 "-WDCaptureDir=$SHOTS"
  SHOT_EXIT=$?
  "$PYTHON" "$ROOT/Scripts/Dev/check_automation_log.py" "$SHOTS/capture.log" --filter "$4" --engine-exit "$SHOT_EXIT" > "$SHOTS/verdict.txt" 2>&1 \
    || fail "패키지의 $2 캡처가 실패했습니다 (판정: $SHOTS/verdict.txt, 로그: $SHOTS/capture.log)"
  SHOT_COUNT="$(find "$SHOTS" -name "$1_*.png" -size +0 | wc -l | tr -d ' ')"
  [ "$SHOT_COUNT" = "$6" ] || fail "패키지의 $2 사진이 $6장이 아닙니다: $SHOT_COUNT ($SHOTS)"
  BAD="$(grep -a -c -E "Failed to compile Material|Missing cached shader|거리 견본: 재질이 없습니다|구역 도시의 재질이 없습니다|배경의 재질이 없어" "$SHOTS/capture.log")"; [ "$BAD" = "0" ] || fail "패키지의 $2 에 재질 문제가 기록됐습니다: $SHOTS/capture.log"
  # 엔진 ensure 는 시험이 시작되기 전(첫 프레임)에도 난다 — 시험의 판정이 보지 못한다 (CONSULT-071 N1)
  ENSURES="$(grep -a -c -i "Handled ensure" "$SHOTS/capture.log")"; [ "$ENSURES" = "0" ] || fail "패키지의 $2 에서 엔진 ensure ${ENSURES}건: $SHOTS/capture.log"
  grep -a -q "맵 표시: 실제 지도" "$SHOTS/capture.log" && fail "$2 의 로그가 실제 지도라고 말합니다: $SHOTS/capture.log"
  grep -a -q "$7" "$SHOTS/capture.log" || fail "$2 을(를) 만들었다는 줄이 로그에 없습니다: $SHOTS/capture.log"
  grep -a "$7" "$SHOTS/capture.log" | head -1 | cut -c1-600
  echo "  $2: 패키지에서 사진 ${SHOT_COUNT}장, 엔진 ensure 0건 ($SHOTS)"
}
[ "${WD_PKG_STREET_CAPTURE:-0}" != "1" ] || capture_scene street "거리 견본" "StreetSample=1" WorldDrive.Capture.StreetSample "-WDCaptureStreet" 15 "거리 견본 (WD-076)"
[ "${WD_PKG_CITY_CAPTURE:-0}" != "1" ] || capture_scene city "구역 도시" "CityDistrict=1" WorldDrive.Capture.CityDistrict "-WDCaptureCity -WDCityNoCost" 22 "구역 도시 (WD-078)"
echo "RESULT: PASS"
