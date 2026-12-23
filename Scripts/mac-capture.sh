#!/usr/bin/env bash
# 렌더링을 켠 게임 창으로 TestTrack 을 열어 카메라별 스크린샷을 저장한다.
# 결과: Saved/Screenshots/WorldDrive/<시각>-<모드>/*.png 와 capture.log — 실행마다 새 폴더. 기존 결과를 지우지 않는다 (WD-002).
#   ./Scripts/mac-capture.sh          # 오프라인 테스트 트랙. 지도 서비스 접근을 막는다(-WDIsolatedAutomation) — 토큰이 있어도 읽지 않는다
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium   # Secrets.ini/환경변수의 토큰으로 실제 지도 (Google 루트 요청 1회 소모 — 필요할 때만)
#     실제 지도 서비스에 접속하므로 승인 표시(WD_ALLOW_MAP_CAPTURE=1)가 없으면 거부한다. 타일 로드 실패·시간 초과는 실패다.
#     주행면 (WD-052): 맵 URL 에 RoadSurface 옵션을 주지 않으므로 **게임의 기본 주행면**으로 찍힌다 — 지금은 다운타운 블록 도로망
#     (Config/DefaultGame.ini [WorldDrive.World] RoadSurface=santa_monica_surface). 차는 한 바퀴 과제의 출발선(Ocean Ave, 북서쪽을 봄)에 선다.
#     파일 이름·기대 목록(cesium_01~05)은 그대로다. 기본으로 도로망이 깔리지 않았으면 실패한다 (capture.log 의 "주행면=" · "새 주행면 생성:" 줄).
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-v1   # 예전 한 길(v1, Ocean Ave 띠)의 화면이 필요할 때: ?RoadSurface=v1 로 찍는다.
#     같은 이름(cesium_01~05)으로 새 폴더(…-cesium-v1)에 남는다. v1 이 아닌 면으로 열렸으면 실패한다. Google 루트 요청을 1회 더 쓴다.
#   (WD-052 의 cesium · cesium-v1 변경은 실제 지도로 돌려 보지 않았다 — 지도 요청이 필요하다.)
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-spots   # 자리 지정 캡처 (WD-053): 넓힌 구간·갈림 입구·회전 전 등 약 25곳에 차를 세워
#     추적 시점 + 위에서 내려다본 시점을 한 장씩 (cesium_spot_<번호>_<이름>_chase|top.png). 차는 차로 모델이 고른 "운전자가 실제로 설 자리" 에 선다 (WD-054 —
#     WD-053 과 같은 25곳, 번호·이름 그대로). 대표 6곳(13·15·19·20·21·25)은 차로 모델의 차로 폭만 3.5 / 3.2 / 3.0 m 로 바꾼 자리를 위에서 한 장씩 더
#     (cesium_lanew_<번호>_<차로 폭>_top.png, 18장 — 면은 그대로). 접지 그림자 진단 세 장(WD-053)은 뺐다. 합쳐 68장.
#     시험 WorldDrive.Capture.MapSpots 만 돌린다 (-WDCaptureSpots — 이 인자가 없으면 그 시험은 아무것도 찍지 않으므로 cesium 모드는 길어지지 않는다).
#     실측 207초(Windows, 2026-12-24 — 자리마다 타일을 기다린다). Google 루트 요청을 1회 쓰고, 차를 옮기는 만큼 타일 요청이 더 나간다. 타일셋을 다시 만들지는 않는다 —
#     로드 시작 횟수가 늘거나 요청 폭주 차단기가 발동하면 그 자리에서 실패로 끝난다. 판정: Scripts/Dev/check_spot_capture.py (Windows 도 같은 것).
#     화면 위에 도로 데이터를 그리지 않는다 — 가장자리까지의 거리는 capture.log 의 "[캡처] 자리 NN" 줄에 숫자로 남는다.
#     (실제 지도로는 Windows 에서 에디터 명령으로 돌렸다 — docs/management/SCREEN_REVIEW.md 7.1. 이 스크립트의 cesium-spots 모드 자체는 Mac 에서 실제 지도로 돌려 보지 않았다.)
# 실패(엔진 종료 코드, 테스트 실패, 월드 소스 불일치, 접근 위반, PNG 없음)는 0 이 아닌 코드로 끝난다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FILTER="WorldDrive.Capture"; SPOTS_ARG=""
case "${1:-offline}" in
  offline) MODE=offline; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation" ;;
  cesium|cesium-v1|cesium-spots)
           MODE="$1"; MAP_URL="/Game/Maps/TestTrack"; EXPECT=Map; ACCESS_ARG=""
           [ "$MODE" != "cesium-v1" ] || MAP_URL="/Game/Maps/TestTrack?RoadSurface=v1"
           # 자리 지정 캡처는 그 시험 하나만, 켜는 인자와 함께 (WD-053)
           [ "$MODE" != "cesium-spots" ] || { FILTER="WorldDrive.Capture.MapSpots"; SPOTS_ARG="-WDCaptureSpots"; }
           [ "${WD_ALLOW_MAP_CAPTURE:-0}" = "1" ] || { echo "거부: 실제 지도 캡처는 지도 서비스에 접속합니다. WD_ALLOW_MAP_CAPTURE=1 을 붙여 실행하세요."; exit 2; } ;;
  *) echo "사용법: $0 [cesium|cesium-v1|cesium-spots]"; exit 2 ;;
esac
EDITOR="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"
[ -x "$EDITOR" ] || { echo "실패: 엔진 실행 파일이 없습니다: $EDITOR"; exit 1; }
mkdir -p "$ROOT/Saved/Screenshots/WorldDrive" || exit 1
RUN="$ROOT/Saved/Screenshots/WorldDrive/$(date +%Y%m%d-%H%M%S)-$$-$MODE"
# -p 없이 만든다: 이미 있으면 실패한다 (같은 초의 동시 실행이 한 폴더를 나눠 쓰지 않게).
mkdir "$RUN" || { echo "실패: 출력 폴더를 새로 만들 수 없습니다 (덮어쓰지 않음): $RUN"; exit 1; }
LOG="$RUN/capture.log"
fail() { echo "실패: $1"; echo "로그: $LOG"; exit 1; }
"$EDITOR" "$ROOT/WorldDrive.uproject" "$MAP_URL" \
  -game -windowed -ResX=1280 -ResY=720 -ExecCmds="Automation RunTests $FILTER; Quit" -unattended -nosplash -nosound -NoP4 -stdout \
  "-WDCaptureDir=$RUN" "-WDCaptureExpect=$EXPECT" $ACCESS_ARG $SPOTS_ARG > "$LOG" 2>&1
ENGINE_EXIT=$?
grep -a -E "Test Completed|TEST COMPLETE|\[캡처\] (월드 소스|타일|파일|프리셋 판|자리 캡처)|LogWorldDrive: Display: 주행면=" "$LOG" | grep -a -v "LogAutomationController" | sed 's/^\[[^]]*\]\[[^]]*\]//'
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
grep -a -q "TEST COMPLETE. EXIT CODE: 0" "$LOG" || fail "캡처 테스트가 성공으로 끝나지 않았습니다."
grep -a -q "WD_MAP_SERVICE_ACCESS_VIOLATION" "$LOG" && fail "지도 서비스 접근 위반이 기록됐습니다."
# 머티리얼 컴파일 실패는 화면 없는 자동화(-nullrhi)에 잡히지 않고, 기본 머티리얼로 그린 PNG 도 파일로는 멀쩡하다 (WD-040).
if grep -a -q "Failed to compile Material" "$LOG"; then grep -a -A1 "Failed to compile Material" "$LOG" | cut -c1-300 | head -12; fail "머티리얼 컴파일 실패가 기록됐습니다 (기본 머티리얼로 그려졌습니다)."; fi
if [ "$MODE" = "offline" ]; then
  grep -a -q "\[캡처\] 월드 소스 OfflineTestTrack" "$LOG" || fail "오프라인을 요청했는데 월드 소스가 다릅니다."
else
  grep -a -E "\[캡처\] 월드 소스 (CesiumIonGoogleTiles|GoogleTilesDirect)" "$LOG" > /dev/null || fail "실제 지도를 요청했는데 월드 소스가 다릅니다."
  grep -a -q "오프라인 테스트 트랙으로 다시 엽니다" "$LOG" && fail "실행 중 오프라인으로 다시 열렸습니다."
  # 주행면 (WD-052): cesium 은 게임의 기본(다운타운 블록 도로망)으로, cesium-v1 은 예전 한 길로 열렸어야 한다.
  if [ "$MODE" != "cesium-v1" ]; then
    # (-q 를 파이프 가운데 쓰지 않는다: 먼저 끝나면 앞 단계가 SIGPIPE 로 실패해 pipefail 이 거짓 실패를 낸다)
    SURFACE_LINES="$(grep -a -F "LogWorldDrive: Display: 주행면=새 주행면 " "$LOG" | grep -a -v -F "LogAutomationController" | grep -a -v -c -F "주행면=새 주행면 요청")"
    [ "${SURFACE_LINES:-0}" -ge 1 ] || fail "기본 주행면이 다운타운 블록 도로망이 아닙니다 (capture.log 의 \"주행면=\" 줄)."
    grep -a -q -F "새 주행면 생성:" "$LOG" || fail "도로망 주행면이 만들어지지 않았습니다."
  else
    grep -a -q -F "LogWorldDrive: Display: 주행면=v1 " "$LOG" || fail "v1 을 요청했는데 주행면이 다릅니다."
    grep -a -q -F "새 주행면 생성:" "$LOG" && fail "v1 을 요청했는데 도로망 주행면이 만들어졌습니다."
  fi
fi
# 자리 지정 캡처 (WD-053): 파일 이름은 자리 목록(주행면·경로 목록에서 런타임에 뽑는다)에서 나오므로 로그의 "[캡처] 자리 NN" 줄로 대조한다.
if [ "$MODE" = "cesium-spots" ]; then
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --min-spots 25 --lane-width-shots 18 || fail "자리 지정 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "자리 지정 캡처: $RUN"
  exit 0
fi
# 개수가 아니라 이름으로 확인한다 (다른 장면이 그 자리를 채우지 않게).
if [ "$MODE" = "offline" ]; then NAMES="01_chase 02_driver 03_route_checkpoint 04_route_arrived 05_pause 06_notice 07_vehicle_side 08_vehicle_front34 09_vehicle_rear34 10_steer_left 11_driving_chase 12_driving_driver 13_curve_chase 14_steer_front 15_steer_right 16_driving_side 17_braking_rear 18_coasting_rear 19_reverse 20_lap_arrived 21_stopline_result 22_stopline_overrun 23_stopline_approach 24_stopline_driver 25_attribution_layout 26_network_hud 27_network_end_warning 28_network_loop_arrived"; else NAMES="cesium_01_chase cesium_02_driver cesium_03_look_off cesium_04_look_v1 cesium_05_look_v2"; fi
# cesium_03~05 (WD-051): 같은 자리에서 실제 지도 화면 프리셋 off·v1·v2 를 차례로 찍은 것 (capture.log 의 "[캡처] 프리셋 판" 줄)
# 29_map_look_preset (WD-049): 실제 지도 화면 프리셋의 빛을 연습 코스에서 미리 본 것 (capture.log 의 "[캡처] 29_map_look_preset" 줄)
[ "$MODE" = "offline" ] && NAMES="$NAMES 29_map_look_preset"
COUNT=0
for N in $NAMES; do
  [ -s "$RUN/$N.png" ] || fail "스크린샷이 없습니다: $N.png"
  COUNT=$((COUNT + 1))
done
echo "캡처 ${COUNT}개: $RUN"
ls "$RUN"
