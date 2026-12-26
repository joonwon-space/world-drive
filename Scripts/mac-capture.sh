#!/usr/bin/env bash
# 렌더링을 켠 게임 창으로 TestTrack 을 열어 카메라별 스크린샷을 저장한다.
# 결과: Saved/Screenshots/WorldDrive/<시각>-<모드>/*.png 와 capture.log — 실행마다 새 폴더. 기존 결과를 지우지 않는다 (WD-002).
#   ./Scripts/mac-capture.sh          # 오프라인 테스트 트랙. 지도 서비스 접근을 막는다(-WDIsolatedAutomation) — 토큰이 있어도 읽지 않는다
#   WD_CAPTURE_SIZE=2560x1440 ./Scripts/mac-capture.sh map   # 미니맵·전체 지도만 (WD-077, 오프라인, 기본 1920x1080)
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
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-datum   # 수직 기준 비교 (WD-066, D-22): 여섯 자리(자리 캡처의 01·13·15·18·20·24) × 시점 셋(추적 · 위 ·
#     바퀴 높이의 옆) × 판 넷(a 보정 끔 + 데칼 0.9/120, b 보정 + 데칼 끔, c 보정 + 데칼 0.9/120, d 보정 + 데칼 0.5/120) + 자리마다 d 뒤에 a 를 한 번 더
#     (a2, 추적만 — 순서의 영향을 본다) = 78장 (cesium_datum_<자리>_<판>_<시점>.png). 판끼리 카메라가 다르면 실패다. 눈가림 사본: Scripts/Dev/blind_datum_capture.py.
#     시험 WorldDrive.Capture.MapDatum 만 돌린다 (-WDCaptureDatum — 없으면 아무것도 하지 않는다). 실제 지도로 1회 돌렸다(2026-12-24, Windows: 78장, 170초). Google 루트 요청 1회.
#     보정은 지오레퍼런스의 원점 높이로 켜고 끈다 — 타일셋을 다시 만들지 않고, 로드 시작 횟수가 늘면 그 자리에서 실패로 끝난다. 보정값(0.68 m)은 사진을 보고 바꾸지 않는다.
#   ./Scripts/mac-capture.sh datum-rehearsal   # 수직 기준 비교의 화면 켠 연습: 같은 진행기를 연습 코스에서 돌려 78장을 쓴다 — 지도 서비스에 닿지 않는다 (-WDIsolatedAutomation).
#     시험 WorldDrive.Functional.MapSpots.DatumDryRun. 지도가 없어 차가 허공에 있다 — 볼 것은 판끼리 카메라가 같은지와 판정 도구가 진짜 결과 폴더를 읽는지다.
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-contact   # 접지 확인 (WD-066): 게임의 기본 설정(보정 켬, 접지 데칼 끔) 그대로 자리 캡처의 25곳 전부를
#     추적 · 왼쪽 옆 · 오른쪽 옆(바퀴 높이, 좌우 대칭) · 오른쪽 앞 위(오른쪽 두 바퀴를 내려다봄)에서 = 100장 (cesium_contact_<자리>_<chase|left|right|rhigh>.png). 바퀴가 화면의 노면에 묻히는 자리를 눈으로 찾는다.
#     시험 WorldDrive.Capture.MapContact 만 돌린다 (-WDCaptureContact — 없으면 아무것도 하지 않는다). 어림 7 ~ 13분(이 캡처는 아직 실제 지도로 돌리지 않았다). Google 루트 요청 1회.
#     설정이 기본과 다르면 찍지 않는다. 옆 카메라 앞을 타일이 가리는지는 검사하지 않는다(타일을 재지 않는다). 한 장마다 "[캡처] 접지 NN" 줄이 바로 남는다.
#   ./Scripts/mac-capture.sh contact-rehearsal   # 접지 확인의 화면 켠 연습: 연습 코스에서 100장을 쓴다 — 지도 서비스에 닿지 않는다 (-WDIsolatedAutomation).
#     시험 WorldDrive.Functional.MapSpots.ContactDryRun.
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-detail   # 지도 세밀도 비교 (WD-069 · WD-071): 타일의 화면 오차 a(16, 지금) · b · c 를 한 세션에서 견준다. 여섯 자리(Ocean Ave 둘 · 2nd St 둘 ·
#     4th St · 교차로) × 추적 · 운전자 시점 + a · b 가운데 먼저 찍은 값의 추적을 한 번 더 = 42장 (cesium_detail_<자리>_<a|b|c|a2|b2>_<chase|driver>.png. 자리마다 값의 순서가 다르다),
#     이어서 구간 1(과제 A 의 앞 800 m)을 네 번(fine 은 b(준비) → a → b2 → c, coarse 는 a(준비) → b → a2 → c), 안 간 길(Ocean Ave 북쪽)을 b(첫 통과) → a(첫 통과)로 400 m 씩 달린다 (detail-drive-<주행>.csv, 1초 넘는 프레임으로 폐기한 주행의 재주행은 _r).
#     시험 WorldDrive.Capture.MapDetail 만 돌린다 (-WDCaptureDetail — 없으면 아무것도 하지 않는다). 화면 오차를 바꿔도 타일셋을 다시 만들지 않으므로 Google 루트 요청은 1회다(늘면 멈추고 실패).
#     채택 기준은 Windows(RX 590)에서만 판정한다 — 그쪽 명령은 Scripts\win-capture-detail.bat. 어림 15분, 나쁘면 75분(coarse 는 20분, 나쁘면 80분. Mac 에서는 실제 지도로 돌려 본 적이 없다). 실패해도 자동으로 다시 돌리지 않는다.
#     값은 묶음으로만 고른다: WD_CAPTURE_DETAIL_SET=fine (기본, b 8 · c 11 — WD-069) 또는 coarse (b 24 · c 32 — WD-071. 사진보다 먼저 도착만 재는 자리 13곳을 돈다. c 는 참고이고 결정은 b 로만 한다). detail-rehearsal 도 같다. 크기는 2560x1440 이어야 한다 — 인자가 틀리면 맵을 열기 전에 끝난다.
#   ./Scripts/mac-capture.sh detail-rehearsal   # 세밀도 비교의 화면 켠 연습: 연습 코스에서 그림 없는 타원체 타일셋으로 42장과 주행 여섯을 돌린다 — 지도 서비스에 닿지 않는다 (-WDIsolatedAutomation).
#     시험 WorldDrive.Functional.MapSpots.DetailDryRun. 약 10분. 기본 크기 1280x720 (WD_CAPTURE_SIZE=2560x1440 으로 바꾼다). 여기서 나온 로드·프레임 시간은 실제 지도와 무관하다.
#   WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-drive   # 주행 캡처 (WD-055): 시험 전용 운전자가 한 바퀴 과제(다운타운 한 바퀴 A)를 실제로 달리며
#     ① 프레임 시간을 구간별(직선 / 회전 넷 / 전체)로 재고 (capture.log 의 "[캡처] 주행 프레임 | …" 줄, 프레임마다의 값은 drive-frames.csv)
#     ② 회전 넷 × (진입 30 m 앞 · 교차로 안 · 나온 뒤 30 m) 에서 멈추지 않고 추적 카메라로 찍는다 (cesium_drive_<번호>_turn<N>_<before|inside|after>.png, 12장 —
#     넷째 회전의 "나온 뒤" 는 결승선 4 m 앞이다: 결승선을 넘으면 도착 패널이 화면을 가린다).
#     달린 뒤 복귀 자리 확인 장면: 과제 경로에서 달리는 방향이 1차로인 세 구간(Wilshire Blvd 두 조각 · 2nd St 를 거꾸로 가는 조각)의 기본 차로에 차를 놓고
#     추적 + 위 한 장씩 (cesium_drive_lane_<번호>_<길>_<N>_chase|top.png, 6장 — KI-51 의 화면 미검증분). 합쳐 18장 + drive-frames.csv.
#     시험 WorldDrive.Capture.MapDrive 만 돌린다 (-WDCaptureDrive — 이 인자가 없으면 그 시험은 아무것도 하지 않으므로 오프라인·cesium 모드는 길어지지 않는다).
#     출발 전에 출발 자리 위 100 m 의 보이지 않는 평지 패드에서 조향 보정을 한다 (약 1분 반). 달리는 동안에는 타일을 기다리지 않는다 — 그것까지가 재는 대상이다.
#     길이는 어림으로 5 ~ 7분 (실제 지도로 돌려 본 적이 없다). Google 루트 요청을 1회 쓰고, 차가 달리는 만큼 타일 요청이 더 나간다. 타일셋을 다시 만들지는 않는다 —
#     로드 시작 횟수가 늘거나 요청 폭주 차단기가 발동하면 그 자리에서 실패로 끝난다. 운전자가 완주하지 못해도 실패다 (어디서 멈췄는지 capture.log 에 남는다).
#     프레임 시간은 이 창(1280x720)에서 잰 값이다 — 무엇을 잰 것인지는 capture.log 의 "주행 프레임 시간의 뜻" 줄. 판정: Scripts/Dev/check_drive_capture.py (Windows 도 같은 것).
#     화면 위에 도로 데이터를 그리지 않는다. (실제 지도로는 Windows 에서 에디터 명령으로 과제 A·B 를 돌렸다 — SCREEN_REVIEW.md 8절. 이 스크립트의 cesium-drive 모드 자체는 Mac 에서 실제 지도로 돌려 보지 않았다.)
#     과제 고르기 (WD-059): 두 번째 인자로 과제 id — 예: … mac-capture.sh cesium-drive downtown.loop.b (다운타운 한 바퀴 B, 약 2 km, 좌회전 넷. 복귀 자리는 다섯 곳이라
#     장면 12 + 10장). 없으면 A 그대로. 게임에는 -WDCaptureDriveDrill=<id> 로 넘어간다. drive-rehearsal 도 같다.
#     열린 과제 (WD-062): ocean.northbound (Ocean Ave 끝까지, 약 2.7 km) — 회전이 없어 출발 ~ 도착을 고르게 나눈 12곳에서 찍는다 (cesium_drive_<번호>_at_<진행거리>m.png),
#     복귀 자리는 한 곳이라 장면 12 + 2장, 프레임 통계는 전체 · 직선 두 줄. 실제 지도로는 아직 돌려 보지 않았다.
#   ./Scripts/mac-capture.sh drive-rehearsal [과제 id]   # 주행 캡처의 화면 켠 연습 (WD-055): 같은 진행기를 연습 코스에서 돌린다 — 지도 서비스에 닿지 않는다 (-WDIsolatedAutomation).
#     전체 주행면을 연습 코스 위 500 m 에 띄우고 운전자가 한 바퀴를 달린다: 고정 스텝이 아닌 프레임에서 완주하는지, 달리는 중의 스크린샷이 써지는지,
#     판정 도구가 진짜 결과 폴더를 읽는지 본다. 약 5분. 화면에는 볼 것이 없고(차가 허공을 달린다) 프레임 시간은 실제 지도의 성능과 무관하다.
#   ./Scripts/mac-capture.sh street   # 직접 만든 거리 견본 (WD-076, 맵 옵션 ?StreetSample=1): Ocean Ave 약 200 m 를 열 시점에서. 오프라인 — 자격을 읽지 않고 타일을 만들지 않는다. 1920x1080
#   ./Scripts/mac-capture.sh city     # 직접 만든 다운타운 전체 (WD-078, ?CityDistrict=1): 거리 높이 열한 장, 위에서 두 장, 주행면 밖(PCH·비탈길·골목·주차장·부두·공원·해안선·다리와 부두의 입구, WD-081) 아홉 장, 거리 8곳의 프레임·GPU·스레드 시간과 껍데기 재질·그림자의 몫. 오프라인. 1920x1080
#     WD_CAPTURE_SIZE=2560x1440 으로 크기를 바꾼다. 시간만 재려면 'city-cost' (사진을 찍지 않는다)
#   ./Scripts/mac-capture.sh gpu-cost # 화면 고정 비용 (WD-079): 도시·견본의 거리 자리에서 GPU 구간별 시간과 하나씩 끈 차. gpu-cost.csv · gpu-passes.csv. 사진은 없다. WD_CAPTURE_SIZE 를 받는다
#     기본은 도시 1곳·견본 1곳 × 판 7 ("그대로" 셋 포함. 옛 TSR 값과 구름 표본, 약 5분). 바꾸려면(+ 로 잇는다, all = 전부): WD_GPU_MAPS=city  WD_GPU_SPOTS=pico+city_06(이름의 일부)  WD_GPU_SWITCHES=cloud+bloom — 자리 하나 × 판 하나에 약 12초(두 번). "그대로" 는 늘 세 번 잰다. 전부면 도시 약 50분 + 견본 약 30분
# 실패(엔진 종료 코드, 테스트 실패, 월드 소스 불일치, 접근 위반, PNG 없음)는 0 이 아닌 코드로 끝난다.
set -uo pipefail
UE_ROOT="${UE_ROOT:-/Users/Shared/Epic Games/UE_5.8}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FILTER="WorldDrive.Capture"; SPOTS_ARG=""; DRILL="${2:-}"; DRILL_ARG=""; SIZE=1280x720; FORCE_RES=""
case "${1:-offline}" in
  offline) MODE=offline; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation" ;;
  map) MODE=map; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Capture.NetworkMap"; SIZE="${WD_CAPTURE_SIZE:-1920x1080}"; FORCE_RES="-ForceRes"
           [[ "$SIZE" =~ ^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$ ]] || { echo "거부: WD_CAPTURE_SIZE 는 2560x1440 꼴입니다: $SIZE"; exit 2; } ;;
  drive-rehearsal) MODE=drive-rehearsal; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Capture.MapDriveRehearsal"; SPOTS_ARG="-WDCaptureDriveRehearsal" ;;
  datum-rehearsal) MODE=datum-rehearsal; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Functional.MapSpots.DatumDryRun"; SPOTS_ARG="-WDCaptureDatumRehearsal" ;;
  contact-rehearsal) MODE=contact-rehearsal; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Functional.MapSpots.ContactDryRun"; SPOTS_ARG="-WDCaptureContactRehearsal" ;;
  detail-rehearsal) MODE=detail-rehearsal; MAP_URL="/Game/Maps/TestTrack?WorldSource=Offline"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Functional.MapSpots.DetailDryRun"; SPOTS_ARG="-WDCaptureDetailRehearsal" ;;
  street) MODE=street; MAP_URL="/Game/Maps/TestTrack?StreetSample=1"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Capture.StreetSample"; SPOTS_ARG="-WDCaptureStreet"; SIZE=1920x1080; FORCE_RES="-ForceRes" ;;
  city|city-cost) MODE="$1"; MAP_URL="/Game/Maps/TestTrack?CityDistrict=1"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Capture.CityDistrict"; SPOTS_ARG="-WDCaptureCity -WDGraphics=medium"; SIZE="${WD_CAPTURE_SIZE:-1920x1080}"; FORCE_RES="-ForceRes"
           [ "$MODE" != "city-cost" ] || SPOTS_ARG="-WDCaptureCity -WDGraphics=medium -WDCityCostOnly"
           [[ "$SIZE" =~ ^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$ ]] || { echo "거부: WD_CAPTURE_SIZE 는 2560x1440 꼴입니다: $SIZE"; exit 2; } ;;
  # gpu-quality: 재지 않고 같은 판들의 사진 — 멈춘 화면 네 장과 시속 50 km 로 나아가는 화면 네 장 (WD-079). 자리 셋. 고르는 법은 gpu-cost 와 같다
  # WD_GPU_QUALITY=low 로 품질 단계를 바꾼다(셋 모두). TSR 의 판 tsr_0·1·2 는 엔진 단계의 이름이고 낮음은 1, 중간은 2 다
  # gpu-quality·gpu-motion: WD_GPU_FPS=30 고정 걸음(기본 60. TSR 깜박임 억제는 60 아래에서 약해진다), WD_GPU_KMH=5 카메라 자리가 나아가는 빠르기(기본 50)
  # gpu-motion: 이어진 64프레임 — 카메라 자리 셋과 차가 실제로 달리는 추적 카메라(견본, 연습 코스의 빠른 직선과 곡선, 서 있는 차. 연습 코스만은 WD_GPU_MAPS=track). 자른 자리의 그림과 프레임 사이의 밝기 변화(gpu-motion.csv). ffmpeg 가 있으면 영상도 만든다
  gpu-cost|gpu-quality|gpu-motion) MODE="$1"; MAP_URL="/Game/Maps/TestTrack?CityDistrict=1"; EXPECT=Offline; ACCESS_ARG="-WDIsolatedAutomation"
           FILTER="WorldDrive.Capture.GpuCost"; SPOTS_ARG="-WDCaptureGpuCost -WDGraphics=${WD_GPU_QUALITY:-medium}"; SIZE="${WD_CAPTURE_SIZE:-1920x1080}"; FORCE_RES="-ForceRes"
           [ "$MODE" != "gpu-quality" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuPictures"
           [ "$MODE" != "gpu-motion" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuMotion"
           case "${WD_GPU_QUALITY:-medium}" in low|medium|high) ;; *) echo "거부: WD_GPU_QUALITY 는 low·medium·high 입니다: $WD_GPU_QUALITY"; exit 2 ;; esac
           for V in "${WD_GPU_MAPS:-}" "${WD_GPU_SPOTS:-}" "${WD_GPU_SWITCHES:-}"; do case "$V" in *[!a-z0-9_+]*) echo "거부: WD_GPU_* 는 소문자·숫자·_ 를 + 로 잇습니다: $V"; exit 2 ;; esac; done
           for V in "${WD_GPU_FPS:-}" "${WD_GPU_KMH:-}"; do case "$V" in *[!0-9]*) echo "거부: WD_GPU_FPS·WD_GPU_KMH 는 숫자입니다: $V"; exit 2 ;; esac; done
           [ -z "${WD_GPU_FPS:-}" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuFps=$WD_GPU_FPS"
           [ -z "${WD_GPU_KMH:-}" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuKmh=$WD_GPU_KMH"
           [ -z "${WD_GPU_MAPS:-}" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuCostMaps=$WD_GPU_MAPS"
           [ -z "${WD_GPU_SPOTS:-}" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuCostSpots=$WD_GPU_SPOTS"
           [ -z "${WD_GPU_SWITCHES:-}" ] || SPOTS_ARG="$SPOTS_ARG -WDGpuCostSwitches=$WD_GPU_SWITCHES"
           [[ "$SIZE" =~ ^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$ ]] || { echo "거부: WD_CAPTURE_SIZE 는 2560x1440 꼴입니다: $SIZE"; exit 2; } ;;
  cesium|cesium-v1|cesium-spots|cesium-datum|cesium-contact|cesium-detail|cesium-drive)
           MODE="$1"; MAP_URL="/Game/Maps/TestTrack"; EXPECT=Map; ACCESS_ARG=""
           [ "$MODE" != "cesium-v1" ] || MAP_URL="/Game/Maps/TestTrack?RoadSurface=v1"
           # 자리 지정 캡처는 그 시험 하나만, 켜는 인자와 함께 (WD-053)
           [ "$MODE" != "cesium-spots" ] || { FILTER="WorldDrive.Capture.MapSpots"; SPOTS_ARG="-WDCaptureSpots"; }
           # 수직 기준 비교 (WD-066)
           [ "$MODE" != "cesium-datum" ] || { FILTER="WorldDrive.Capture.MapDatum"; SPOTS_ARG="-WDCaptureDatum"; }
           # 접지 확인 (WD-066)
           [ "$MODE" != "cesium-contact" ] || { FILTER="WorldDrive.Capture.MapContact"; SPOTS_ARG="-WDCaptureContact"; }
           # 지도 세밀도 비교 (WD-069)
           [ "$MODE" != "cesium-detail" ] || { FILTER="WorldDrive.Capture.MapDetail"; SPOTS_ARG="-WDCaptureDetail"; SIZE=2560x1440; }
           # 주행 캡처도 그 시험 하나만, 켜는 인자와 함께 (WD-055)
           [ "$MODE" != "cesium-drive" ] || { FILTER="WorldDrive.Capture.MapDrive"; SPOTS_ARG="-WDCaptureDrive"; }
           [ "${WD_ALLOW_MAP_CAPTURE:-0}" = "1" ] || { echo "거부: 실제 지도 캡처는 지도 서비스에 접속합니다. WD_ALLOW_MAP_CAPTURE=1 을 붙여 실행하세요."; exit 2; } ;;
  *) echo "사용법: $0 [street|city|city-cost|gpu-cost|gpu-quality|gpu-motion|map|drive-rehearsal [과제 id]|datum-rehearsal|contact-rehearsal|detail-rehearsal|cesium|cesium-v1|cesium-spots|cesium-datum|cesium-contact|cesium-detail|cesium-drive [과제 id]]"; exit 2 ;;
esac
[ $# -lt 2 ] || [ -n "$DRILL" ] || { echo "거부: 과제 id 가 비어 있습니다."; exit 2; }
if [ -n "$DRILL" ]; then
  case "$MODE" in cesium-drive|drive-rehearsal) ;; *) echo "거부: 과제 id 는 cesium-drive · drive-rehearsal 에서만 고릅니다."; exit 2 ;; esac
  case "$DRILL" in *[!a-z0-9._-]*) echo "거부: 과제 id 의 글자가 다릅니다: $DRILL"; exit 2 ;; esac
  # 엔진을 띄우기 전에 정의 파일에 그 과제가 있는지 본다 — 실제 지도 모드에서 오타로 지도 요청을 버리지 않게 (CONSULT-054 5-2).
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I -c 'import json, sys
ids = [d.get("id") for d in json.load(open(sys.argv[1], encoding="utf-8"))["drills"] if d.get("kind") in ("loop", "point_to_point")]
if sys.argv[2] not in ids:
    print("거부: 과제 정의 파일에 없는 과제입니다: %s (있는 것: %s)" % (sys.argv[2], ", ".join(ids)))
    sys.exit(1)' "$ROOT/Content/WorldData/Roads/santa_monica_drills.json" "$DRILL" || exit 2
  DRILL_ARG="-WDCaptureDriveDrill=$DRILL"
fi
# 세밀도 비교 (WD-069 · WD-071): 값 묶음과 크기를 고른다. 틀린 꼴은 엔진을 띄우기 전에 거부한다 (범위는 게임이 맵을 열기 전에 본다).
case "$MODE" in cesium-detail|detail-rehearsal)
  SIZE="${WD_CAPTURE_SIZE:-$SIZE}"; DETAIL_SET="${WD_CAPTURE_DETAIL_SET:-fine}"; FORCE_RES="-ForceRes"
  [[ "$SIZE" =~ ^[1-9][0-9]{2,3}x[1-9][0-9]{2,3}$ ]] || { echo "거부: WD_CAPTURE_SIZE 는 2560x1440 꼴입니다: $SIZE"; exit 2; }
  [ -z "${WD_CAPTURE_DETAIL_VALUES:-}" ] || { echo "거부: WD_CAPTURE_DETAIL_VALUES 는 쓰지 않습니다. WD_CAPTURE_DETAIL_SET=fine 또는 coarse 로 고릅니다."; exit 2; }
  case "$DETAIL_SET" in fine|coarse) ;; *) echo "거부: WD_CAPTURE_DETAIL_SET 은 fine 또는 coarse 입니다: $DETAIL_SET"; exit 2 ;; esac
  SPOTS_ARG="$SPOTS_ARG -WDCaptureDetailSet=$DETAIL_SET" ;;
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
  -game -windowed "-ResX=${SIZE%x*}" "-ResY=${SIZE#*x}" $FORCE_RES -ExecCmds="Automation RunTests $FILTER; Quit" -unattended -nosplash -nosound -NoP4 -stdout \
  "-WDCaptureDir=$RUN" "-WDCaptureExpect=$EXPECT" $ACCESS_ARG $SPOTS_ARG $DRILL_ARG > "$LOG" 2>&1 &
ENGINE_PID=$!
# 이 스크립트가 띄운 그 프로세스만 끝낸다: 끝내 달라고 하고 10초까지 기다린 뒤, 그래도 있으면 강제로. (바로 나가면 남은 엔진이 다음 측정과 GPU 를 나눠 쓴다)
stop_engine() {
  kill "$ENGINE_PID" 2>/dev/null || return 0
  for _ in 1 2 3 4 5 6 7 8 9 10; do kill -0 "$ENGINE_PID" 2>/dev/null || return 0; sleep 1; done
  kill -9 "$ENGINE_PID" 2>/dev/null
}
trap 'trap "" INT TERM; stop_engine; exit 130' INT TERM
# 엔진이 단언으로 죽고도 프로세스가 끝나지 않는 일이 있었다 (WD-079: 7분 넘게 멈춤). 그 줄이 나온 뒤 30초를 주고, 그래도 떠 있으면 이 스크립트가 띄운 그 프로세스만 끝낸다.
CRASHED=0
while kill -0 "$ENGINE_PID" 2>/dev/null; do
  sleep "${WD_CAPTURE_POLL:-5}"
  if grep -a -q -E "appError called:|Error: === Critical error: ===" "$LOG"; then
    CRASHED=1
    for _ in $(seq 1 "${WD_CAPTURE_CRASH_WAIT:-30}"); do kill -0 "$ENGINE_PID" 2>/dev/null || break; sleep 1; done
    stop_engine
    break
  fi
done
wait "$ENGINE_PID"
ENGINE_EXIT=$?
trap - INT TERM
if [ "$CRASHED" = "1" ]; then
  grep -a -E "appError called:|GPUSTEP" "$LOG" | tail -2 | cut -c1-300
  fail "엔진이 단언이나 치명적 오류로 죽었습니다 (종료 코드 $ENGINE_EXIT)."
fi
# 새 실행이므로 실제 지도 캡처에는 "[캡처] 받지 못한 타일" 요약 줄이 있어야 한다 (WD-074). 지도가 없는 연습에는 그 줄이 없다.
LOST_ARG=""; case "$MODE" in cesium-*) LOST_ARG="--require-lost-summary" ;; esac
grep -a -E "Test Completed|TEST COMPLETE|\[캡처\] (월드 소스|견본 장면|구역 도시|GPU(SKIP|SET|PLAN|ASYNC|WARM|NOISE|BASE|PASS|SWITCH|COSTALL|SHOTALL)|타일|파일|프리셋 판|자리 캡처|수직 기준 비교|접지 확인|세밀도 비교|세밀도 주행|주행 캡처|주행 출발|주행 결과|주행 프레임 \||받지 못한 타일)|LogWorldDrive: Display: 주행면=" "$LOG" | grep -a -v "LogAutomationController" | sed 's/^\[[^]]*\]\[[^]]*\]//'
# 세밀도 비교는 자리 하나·주행 하나가 실패해도 나머지로 기준을 판정한다 — 시험이 실패한 실행에서도 판정 줄을 먼저 보인다 (실행은 그대로 실패로 끝난다).
case "$MODE" in cesium-detail|detail-rehearsal)
  if ! grep -a -q "TEST COMPLETE. EXIT CODE: 0" "$LOG"; then
    PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"; [ -x "$PYTHON" ] || PYTHON=python3
    "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --detail --set "$DETAIL_SET" --size "$SIZE" $LOST_ARG || true
  fi ;;
esac
[ "$ENGINE_EXIT" = "0" ] || fail "엔진이 코드 $ENGINE_EXIT 로 끝났습니다."
grep -a -q "TEST COMPLETE. EXIT CODE: 0" "$LOG" || fail "캡처 테스트가 성공으로 끝나지 않았습니다."
grep -a -q "WD_MAP_SERVICE_ACCESS_VIOLATION" "$LOG" && fail "지도 서비스 접근 위반이 기록됐습니다."
# 머티리얼 컴파일 실패는 화면 없는 자동화(-nullrhi)에 잡히지 않고, 기본 머티리얼로 그린 PNG 도 파일로는 멀쩡하다 (WD-040).
if grep -a -q "Failed to compile Material" "$LOG"; then grep -a -A1 "Failed to compile Material" "$LOG" | cut -c1-300 | head -12; fail "머티리얼 컴파일 실패가 기록됐습니다 (기본 머티리얼로 그려졌습니다)."; fi
if [ "$MODE" = "offline" ] || [ "$MODE" = "street" ] || [ "$MODE" = "map" ] || [ "$MODE" = "city" ] || [ "$MODE" = "city-cost" ] || [ "$MODE" = "gpu-cost" ] || [ "$MODE" = "gpu-quality" ] || [ "$MODE" = "gpu-motion" ] || [ "$MODE" = "drive-rehearsal" ] || [ "$MODE" = "datum-rehearsal" ] || [ "$MODE" = "contact-rehearsal" ] || [ "$MODE" = "detail-rehearsal" ]; then
  grep -a -q "\[캡처\] 월드 소스 OfflineTestTrack" "$LOG" || fail "오프라인을 요청했는데 월드 소스가 다릅니다."
else
  grep -a -E "\[캡처\] 월드 소스 (CesiumIonGoogleTiles|GoogleTilesDirect)" "$LOG" > /dev/null || fail "실제 지도를 요청했는데 월드 소스가 다릅니다."
  grep -a -q "오프라인 테스트 트랙으로 다시 엽니다" "$LOG" && fail "실행 중 오프라인으로 다시 열렸습니다."
  # Google 타일 실행에는 미니맵·전체 지도가 없어야 한다 (WD-077, D-27). 자동화 시험은 판정만 바꿔 보므로 실제 실행은 여기서 확인된다.
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"; [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_no_map_on_google.py" "$LOG" || fail "Google 타일 실행에서 미니맵·전체 지도의 자료가 만들어졌습니다 (위의 FAILED 줄)."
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
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --min-spots 25 --lane-width-shots 18 $LOST_ARG || fail "자리 지정 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "자리 지정 캡처: $RUN"
  exit 0
fi
# 수직 기준 비교 (WD-066): 여섯 자리 × 네 판의 상태·파일, 타일셋 로드 시작 수를 로그와 대조한다.
if [ "$MODE" = "cesium-datum" ] || [ "$MODE" = "datum-rehearsal" ]; then
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --datum $LOST_ARG || fail "수직 기준 비교 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "수직 기준 비교: $RUN"
  exit 0
fi
# 접지 확인 (WD-066): 25곳 × 네 시점의 상태·카메라·파일, 차가 제대로 섰는지, 타일셋 로드 시작 수를 로그와 대조한다.
if [ "$MODE" = "cesium-contact" ] || [ "$MODE" = "contact-rehearsal" ]; then
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --contact $LOST_ARG || fail "접지 확인 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "접지 확인: $RUN"
  exit 0
fi
# 지도 세밀도 비교 (WD-069 · WD-071): 42장의 값·순서·카메라·크기, 짧은 주행 여섯, 타일셋 로드 시작 수를 로그와 대조하고 채택 기준을 적는다.
if [ "$MODE" = "cesium-detail" ] || [ "$MODE" = "detail-rehearsal" ]; then
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_spot_capture.py" "$RUN" --detail --set "$DETAIL_SET" --size "$SIZE" $LOST_ARG || fail "세밀도 비교 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "지도 세밀도 비교: $RUN"
  exit 0
fi
# 주행 캡처 (WD-055): 장면·복귀 자리의 파일 이름, 프레임 통계 줄, 프레임 표, 타일셋 로드 시작 수를 로그와 대조한다.
if [ "$MODE" = "cesium-drive" ] || [ "$MODE" = "drive-rehearsal" ]; then
  PYTHON="$UE_ROOT/Engine/Binaries/ThirdParty/Python3/Mac/bin/python3"
  [ -x "$PYTHON" ] || PYTHON=python3
  "$PYTHON" -I "$ROOT/Scripts/Dev/check_drive_capture.py" "$RUN" --drill "${DRILL:-downtown.loop.a}" $LOST_ARG || fail "주행 캡처의 결과가 기대와 다릅니다 (위의 FAILED 줄)."
  echo "주행 캡처: $RUN"
  exit 0
fi
# 개수가 아니라 이름으로 확인한다 (다른 장면이 그 자리를 채우지 않게).
if [ "$MODE" = "offline" ]; then NAMES="01_chase 02_driver 03_route_checkpoint 04_route_arrived 05_pause 06_notice 07_vehicle_side 08_vehicle_front34 09_vehicle_rear34 10_steer_left 11_driving_chase 12_driving_driver 13_curve_chase 14_steer_front 15_steer_right 16_driving_side 17_braking_rear 18_coasting_rear 19_reverse 20_lap_arrived 21_stopline_result 22_stopline_overrun 23_stopline_approach 24_stopline_driver 25_attribution_layout 26_network_hud 27_network_end_warning 28_network_loop_arrived 30_network_lap_voided 31_network_left_turn 32_network_open_drill 33_network_open_arrived 34_network_stuck_notice 35_network_missed_checkpoint 36_network_missed_turn 37_map_loading 38_map_no_response 39_settings_default 40_settings_changed 41_settings_volume_zero 42_settings_start_view 43_settings_save_failed"; elif [ "$MODE" = "street" ]; then NAMES="street_01_chase street_02_driver street_03_road street_04_sidewalk street_05_facade street_06_back street_07_park street_08_wide street_09_ocean street_10_top street_11_minimap street_12_full_map street_13_far_ocean_wilshire street_14_far_wilshire_2nd street_15_on_sidewalk"; else NAMES="cesium_01_chase cesium_02_driver cesium_03_look_off cesium_04_look_v1 cesium_05_look_v2"; fi
# cesium_03~05 (WD-051): 같은 자리에서 실제 지도 화면 프리셋 off·v1·v2 를 차례로 찍은 것 (capture.log 의 "[캡처] 프리셋 판" 줄)
# 29_map_look_preset (WD-049): 실제 지도 화면 프리셋의 빛을 연습 코스에서 미리 본 것 (capture.log 의 "[캡처] 29_map_look_preset" 줄)
[ "$MODE" = "offline" ] && NAMES="$NAMES 29_map_look_preset 44_minimap 45_full_map 46_full_map_zoom 47_full_map_network 48_lincoln_minimap_wilshire 49_lincoln_minimap_santamonica 50_lincoln_full_map 51_lincoln_full_map_network"
[ "$MODE" = "map" ] && NAMES="44_minimap 45_full_map 46_full_map_zoom 47_full_map_network 48_lincoln_minimap_wilshire 49_lincoln_minimap_santamonica 50_lincoln_full_map 51_lincoln_full_map_network"
[ "$MODE" != "city" ] || NAMES="city_01_chase city_02_driver city_03_wilshire_2nd city_04_2nd_broadway city_05_broadway_ocean city_06_ocean_wilshire city_07_ocean_north city_08_pico city_09_top_downtown city_10_top_beach city_11_facade city_12_homes city_13_vicente_homes city_14_pch city_15_incline_top city_16_alley city_17_parking city_18_pier city_19_park_edge city_20_top_coast city_21_bridge_entry city_22_pier_entry city_30_wilshire_lincoln city_31_lincoln_santamonica city_32_top_wilshire_lincoln city_33_top_lincoln_santamonica city_34_santamonica_7th city_35_wilshire_lincoln_100m city_36_wilshire_lincoln_50m city_37_lincoln_santamonica_100m city_38_lincoln_santamonica_50m"
[ "$MODE" != "city-cost" ] || NAMES=""
if [ "$MODE" = "gpu-quality" ] || [ "$MODE" = "gpu-motion" ]; then
  for M in $(echo "${WD_GPU_MAPS:-all}" | sed "s/^all$/city street/" | tr "+" " "); do grep -a -q "GPUSHOTALL $M\|GPUCOSTALL $M: 고른 자리가 없어" "$LOG" || fail "GPUSHOTALL $M 줄이 없습니다."; done
  if [ "$MODE" = "gpu-motion" ]; then
    [ -s "$RUN/gpu-motion.csv" ] || fail "결과 파일이 없습니다: gpu-motion.csv"
    ls "$RUN"/*_move_*_64.png > /dev/null 2>&1 || fail "사진이 없습니다."
    "$ROOT/Scripts/Dev/motion_videos.sh" "$RUN" || fail "영상을 만들지 못했습니다."
  else
    ls "$RUN"/*_move_4.png > /dev/null 2>&1 || fail "사진이 없습니다."
  fi
  echo "화질 사진: $RUN"
  exit 0
fi
if [ "$MODE" = "gpu-cost" ]; then
  NAMES=""
  for F in gpu-cost.csv gpu-passes.csv; do [ -s "$RUN/$F" ] || fail "결과 파일이 없습니다: $F"; done
  for M in $(echo "${WD_GPU_MAPS:-all}" | sed "s/^all$/city street/" | tr "+" " "); do grep -a -q "GPUCOSTALL $M" "$LOG" || fail "GPUCOSTALL $M 줄이 없습니다."; done
fi
COUNT=0
for N in $NAMES; do
  [ -s "$RUN/$N.png" ] || fail "스크린샷이 없습니다: $N.png"
  COUNT=$((COUNT + 1))
done
echo "캡처 ${COUNT}개: $RUN"
ls "$RUN"
