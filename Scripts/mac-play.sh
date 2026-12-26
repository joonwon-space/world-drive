#!/usr/bin/env bash
# 직접 운전해 보기 (WD-018): 빌드를 확인하고 게임 창을 띄운다. 에디터를 열 필요가 없다.
#   ./Scripts/mac-play.sh                 # 오프라인 테스트 트랙 (토큰을 읽지 않는다, 네트워크를 쓰지 않는다)
#   ./Scripts/mac-play.sh map             # 실제 지도 + 다운타운 블록 도로망 (기본 주행면, WD-052 — ?RoadSurface=santa_monica_surface 를 명시해 넘긴다.
#                                         #   한 바퀴 과제 둘(A·B) · Ocean Ave 끝까지 · 자유 주행). Config/Secrets.ini 또는 환경변수의 Cesium ion 토큰 사용 — Google 타일 무료 한도를 쓴다
#   ./Scripts/mac-play.sh network         # map 과 같다 (예전 이름)
#   ./Scripts/mac-play.sh v1              # 실제 지도 + 예전 한 길: Ocean Ave 띠와 드라이브 루트 (?RoadSurface=v1). oceanave 도 같다
#       인자 뜻은 Scripts/win-play-map.bat 과 같다. 다만 여기서는 인자가 없으면 연습 코스다 (지도 요청을 내지 않는 쪽이 기본).
#   ./Scripts/mac-play.sh street          # 직접 만든 거리 견본 (WD-076, ?StreetSample=1): Ocean Ave 다운타운. 오프라인 — 토큰을 읽지 않는다. 건물은 통과하고, 보도에서는 바퀴가 약 15 cm 잠긴다 (KI-58)
#   ./Scripts/mac-play.sh city            # 직접 만든 다운타운 전체 (WD-078, ?CityDistrict=1): 땅·길·건물 껍데기. 오프라인 — 토큰을 읽지 않는다. 건물은 통과하고, 길 밖의 밟는 땅은 보이는 땅과 높이가 다르다 (KI-60)
#   ./Scripts/mac-play.sh --tune MaxTorque=280 --tune EngineBrakeEffect=0.04
#       차량 값을 이번 실행에만 바꿔 본다 (재컴파일 없음). 항목 이름: Source/WorldDriveVehicle/Public/WorldDriveVehicleTuning.h
#       계속 쓸 값은 Config/DefaultGame.ini 의 [/Script/WorldDriveVehicle.WorldDriveVehicleTuning] 에 적는다.
#       배열(기어비·토크 커브)은 --tune 으로 바꾸지 않는다 — 설정 파일에 적는다.
#   옵션: --no-build (빌드 확인 생략)  --fullscreen  --size 1920x1080 (창 크기, 기본 1600x900)
# 결과: 실행마다 새 폴더 Saved/PlayLogs/<시각>-<PID>/ — play.log(게임 로그)와 drive.csv(주행 기록: 매 프레임의 속도·기어·입력과 사건).
#       운전 중 이상한 순간에 M 을 누르면 기록에 표시가 남는다. 끝나면 설정·안내·오류와 주행 기록 요약을 보여 준다.
# 안내서: docs/FIRST_DRIVE.md (무엇을 보면 되는지, 느낀 점을 적는 양식).
# 조작: W/S 액셀·브레이크, A/D 조향, Space 핸드브레이크, C 카메라, R 리셋, Backspace 루트 다시 시작, Esc/P 일시정지·조작 안내.
#       M "여기 이상함" 표시. 끝내기: 창을 닫거나 Cmd+Q.
# 검증용: WD_PLAY_QUIT_AFTER=<초> 를 주면 그 시간 뒤 스스로 끝낸다 (사람이 없는 실행에서 뜨는지만 볼 때).
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd -P)" || { echo "실패: 저장소 경로를 알 수 없습니다"; exit 1; }
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
TUNING_HEADER="$ROOT/Source/WorldDriveVehicle/Public/WorldDriveVehicleTuning.h"
TUNE_SECTION="/Script/WorldDriveVehicle.WorldDriveVehicleTuning"
usage() { sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 2; }

MODE=offline; SURFACE=""; BUILD=1; WINDOW="-windowed"; RESX=1600; RESY=900
TUNE_ARGS=(); TUNE_TEXT=""; TUNE_KEYS=""
while [ $# -gt 0 ]; do
  case "$1" in
    map|network) MODE=map; SURFACE=santa_monica_surface ;;
    v1|oceanave) MODE=map; SURFACE=v1 ;;
    street) MODE=street; SURFACE="" ;;
    city) MODE=city; SURFACE="" ;;
    offline) MODE=offline; SURFACE="" ;;
    --no-build) BUILD=0 ;;
    --fullscreen) WINDOW="-fullscreen" ;;
    --size)
      [ $# -ge 2 ] || usage
      case "$2" in
        [1-9]*x[1-9]*) RESX="${2%%x*}"; RESY="${2##*x}" ;;
        *) echo "실패: --size 는 1920x1080 꼴로 적습니다: $2"; exit 2 ;;
      esac
      case "${RESX}${RESY}" in *[!0-9]*) echo "실패: --size 는 1920x1080 꼴로 적습니다: $2"; exit 2 ;; esac
      shift ;;
    --tune)
      [ $# -ge 2 ] || usage
      KEY="${2%%=*}"; VALUE="${2#*=}"
      [ "$KEY" != "$2" ] && [ -n "$KEY" ] && [ -n "$VALUE" ] || { echo "실패: --tune 은 이름=값 꼴로 적습니다: $2"; exit 2; }
      case "$KEY" in *[!A-Za-z]*) echo "실패: 차량 값 이름이 올바르지 않습니다: $KEY"; exit 2 ;; esac
      # 숫자만 받는다: 게임도 걸러 내지만(전체 기본값으로 되돌림) 띄우기 전에 알려 준다. 배열 항목은 여기서 바꾸지 않는다.
      case "$VALUE" in ""|*[!0-9.-]*) echo "실패: --tune 의 값은 숫자여야 합니다: $2"; exit 2 ;; esac
      grep -q -E "^[[:space:]]*UPROPERTY\(Config\) float ${KEY};" "$TUNING_HEADER" \
        || { echo "실패: 그런 차량 값이 없습니다(또는 배열 항목입니다): $KEY — 이름은 $TUNING_HEADER 참고"; exit 2; }
      TUNE_ARGS+=("-ini:Game:[$TUNE_SECTION]:$KEY=$VALUE"); TUNE_TEXT="$TUNE_TEXT $KEY=$VALUE"; TUNE_KEYS="$TUNE_KEYS $KEY"
      shift ;;
    -h|--help) usage ;;
    *) echo "모르는 인자: $1"; usage ;;
  esac
  shift
done
[ -x "$EDITOR" ] || { echo "실패: 엔진 실행 파일이 없습니다: $EDITOR (UE_ROOT 확인)"; exit 1; }
[ -f "$ROOT/Content/Vehicles/SportsCar/SKM_SportsCar.uasset" ] \
  || { echo "실패: 차량 에셋이 없습니다. 먼저 ./Scripts/import-engine-vehicle.sh 를 실행하세요."; exit 1; }

if [ "$MODE" = "map" ]; then
  # 주행면은 늘 명시한다 (설정의 기본값에 맡기지 않는다 — 요청한 면으로 열린다)
  MAP_URL="/Game/Maps/TestTrack?RoadSurface=$SURFACE"
  if [ "$SURFACE" = "v1" ]; then
    echo "주행면: v1 (예전 한 길 — Ocean Ave 띠와 드라이브 루트)"
  else
    echo "주행면: $SURFACE (다운타운 블록 도로망 — 한 바퀴 과제 둘(A·B) · Ocean Ave 끝까지 · 자유 주행. 데이터를 준비하지 못하면 예전 한 길로 바꾸지 않고 연습 코스로 갑니다)"
  fi
  echo "실제 지도 모드: Cesium ion 토큰으로 Google 3D Tiles 를 불러옵니다 (무료 한도 사용). 토큰이 없거나 실패하면 테스트 트랙으로 열립니다."
elif [ "$MODE" = "street" ]; then
  MAP_URL="/Game/Maps/TestTrack?StreetSample=1"
elif [ "$MODE" = "city" ]; then
  MAP_URL="/Game/Maps/TestTrack?CityDistrict=1"
else
  MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"
fi

mkdir -p "$ROOT/Saved/PlayLogs" || exit 1
RUN="$ROOT/Saved/PlayLogs/$(date +%Y%m%d-%H%M%S)-$$"
mkdir "$RUN" || { echo "실패: 로그 폴더를 새로 만들 수 없습니다: $RUN"; exit 1; }
LOG="$RUN/play.log"

if [ "$BUILD" = "1" ]; then
  echo "빌드 확인 중… (바뀐 것이 없으면 금방 끝납니다)"
  "$ROOT/Scripts/mac-build.sh" > "$RUN/build.log" 2>&1 \
    || { echo "실패: 빌드가 실패했습니다. 로그: $RUN/build.log"; grep -E "error" "$RUN/build.log" | head -10; exit 1; }
fi

echo "게임을 띄웁니다: ${MODE}${TUNE_TEXT:+ (이번 실행의 차량 값:$TUNE_TEXT)}"
echo "조작: W/S 액셀·브레이크  A/D 조향  Space 핸드브레이크  C 카메라  R 리셋  Backspace 루트 다시 시작  Esc/P 일시정지·조작 안내  M 여기 이상함 표시"
QUIT_AFTER="${WD_PLAY_QUIT_AFTER:-}"
SOUND_ARG=""; [ -z "$QUIT_AFTER" ] || SOUND_ARG="-nosound"   # 사람이 없는 검증 실행은 소리를 내지 않는다
"$EDITOR" "$ROOT/WorldDrive.uproject" "$MAP_URL" -game "$WINDOW" "-ResX=$RESX" "-ResY=$RESY" -nosplash -NoP4 $SOUND_ARG \
  "-abslog=$LOG" "-WDDriveLogDir=$RUN" ${TUNE_ARGS[@]+"${TUNE_ARGS[@]}"} > "$RUN/stdout.log" 2>&1 &
GAME_PID=$!
if [ -n "$QUIT_AFTER" ]; then
  case "$QUIT_AFTER" in *[!0-9]*) kill "$GAME_PID" 2>/dev/null; echo "실패: WD_PLAY_QUIT_AFTER 는 초(정수)입니다"; exit 2 ;; esac
  ( sleep "$QUIT_AFTER"; kill -TERM "$GAME_PID" 2>/dev/null ) &
  KILLER_PID=$!
fi
wait "$GAME_PID"; GAME_EXIT=$?
if [ -n "$QUIT_AFTER" ]; then kill "$KILLER_PID" 2>/dev/null; wait "$KILLER_PID" 2>/dev/null; fi

echo
echo "── 실행 요약 ──"
[ -s "$LOG" ] || { echo "실패: 게임 로그가 없습니다 (게임이 뜨지 않았습니다). 종료 코드 $GAME_EXIT, 출력: $RUN/stdout.log"; exit 1; }
show() { grep -a -F -- "$1" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//' | cut -c1-"${2:-300}" | head -"${3:-3}"; }
show "LogWorldDrive: Display: 월드 소스="
show "LogWorldDrive: Display: 주행면="
show "LogWorldDrive: Display: 차량 설정: " 100
for KEY in $TUNE_KEYS; do
  # 실제로 쓴 값 (게임이 값을 거부했으면 기본값이 나온다)
  echo "  적용된 값: $(grep -a -F -- "LogWorldDrive: Display: 차량 설정: " "$LOG" | sed -n "s/.* \(${KEY}=[^ ]*\) .*/\1/p" | head -1)"
done
show "LogWorldDrive: Display: 화면 안내: "
ERRORS="$(grep -a -c -E "LogWorldDrive: (Error|Warning)" "$LOG")"
if [ "${ERRORS:-0}" != "0" ]; then
  echo "경고·오류 ${ERRORS}줄 (앞의 5줄):"
  grep -a -E "LogWorldDrive: (Error|Warning)" "$LOG" | sed 's/^\[[^]]*\]\[[^]]*\]//' | cut -c1-240 | head -5
fi
if ls "$RUN"/drive*.csv > /dev/null 2>&1; then
  # 월드가 다시 열렸으면(실제 지도 실패 뒤 테스트 트랙 등) drive-2.csv … 가 더 있다. 요약 도구가 폴더의 전부를 차례로 본다.
  echo
  python3 "$ROOT/Scripts/Dev/summarize_drive_log.py" "$RUN" || echo "(주행 기록을 요약하지 못했습니다: $RUN)"
  echo
else
  echo "주행 기록(drive.csv)이 없습니다."
fi
echo "로그: $LOG"
echo "느낀 점은 docs/FIRST_DRIVE.md 의 양식대로 적어 주세요. 이 폴더 이름($(basename "$RUN"))을 함께 알려 주면 로그와 맞춰 볼 수 있습니다."
grep -a -q -F "LogWorldDrive: Display: 차량 설정: " "$LOG" || { echo "실패: 차량이 준비되지 않은 채 끝났습니다 (로그에 \"차량 설정:\" 줄 없음)."; exit 1; }
if [ -n "$QUIT_AFTER" ]; then
  echo "(검증 실행: ${QUIT_AFTER}초 뒤 스스로 끝냈습니다. 종료 코드 $GAME_EXIT)"
  exit 0
fi
[ "$GAME_EXIT" = "0" ] || { echo "게임이 코드 $GAME_EXIT 로 끝났습니다 (창을 닫아 끝낸 경우에도 0 이 아닐 수 있습니다)."; }
exit 0
