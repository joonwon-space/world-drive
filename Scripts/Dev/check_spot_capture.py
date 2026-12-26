#!/usr/bin/env python3
"""실제 지도 자리 지정 캡처(WD-053, WorldDrive.Capture.MapSpots)의 결과 폴더를 판정한다. 표준 라이브러리만.

    python3 -I Scripts/Dev/check_spot_capture.py <결과 폴더> [--log <로그 파일>] [--min-spots 20] [--lane-width-shots 18] [--require <파일> …]

결과 폴더 = PNG 가 있는 곳 (-WDCaptureDir). 로그는 기본으로 그 폴더의 capture.log (Windows 는 --log 로 -abslog 의 파일).
보는 것 (Mac·Windows 공통):
  - 로그의 "[캡처] 자리 NN <이름> | … | 파일 <추적>.png, <위>.png" 줄마다 두 PNG 가 있고 비어 있지 않다. 번호가 1 부터 빠짐없이 이어진다.
  - 자리 수가 --min-spots 이상이다. --require 로 준 파일(자리 사진 말고 덧붙인 장면)이 있고 비어 있지 않다.
  - 차로 폭 비교 장면 (WD-054): "[캡처] 차로 폭 NN <이름> <폭> m | … | 파일 cesium_lanew_NN_<폭>_top.png" 줄마다 그 PNG 가 있고 비어 있지 않다.
    그 수가 --lane-width-shots 이상이다 (기본 0 — 보지 않는다).
  - "자리 캡처 파일 N개 저장 확인" 줄이 있고, "자리 캡처를 멈춥니다" 줄이 없다.
  - "자리 캡처 끝: 타일셋 로드 시작 A회 (시작 때 B회)" 에서 A = B 다 (차를 옮기는 것만으로 타일셋을 다시 만들지 않았다).
첫 줄이 판정(OK: … / FAILED: …), 종료 코드 0 / 1. 그 아래에 자리마다 한 줄 요약(가장자리 거리 · 타일 대기 · 붙들어 둔 자리)을 적는다.
받지 못한 타일 (WD-074, 모든 캡처와 check_drive_capture.py 공통): 플러그인의 오류 줄을 HTTP 상태별로 세어 "lost tiles" 줄에 적는다. 요약 줄의 상한을 넘거나,
    인증·한도 오류(400·401·403·429)나 루트 요청의 실패가 하나라도 있거나, 요약 줄·lost-tiles.csv 와 맞지 않으면 FAILED 다.
    한 건이라도 있으면 어느 진행 줄 사이였는지와 .json(묶음 정보) 내용의 수를 적고, 맨 끝 줄에 "*** 받지 못한 타일 N건 — …" 을 한 번 더 적는다 (OK 여도). 주소는 적지 않는다.
    요약 줄이 없고 오류 줄도 없는 옛 로그는 NOTE 만 적는다. 새 실행을 판정하는 래퍼는 --require-lost-summary 를 줘서 실패로 만든다. 주소 줄을 뺀 사본은 수가 맞지 않아 FAILED 다 — 원본에서 판정한다.
수직 기준 비교 캡처 (WD-066, WorldDrive.Capture.MapDatum) 는 --datum 으로 본다 (다른 줄·다른 파일이다. --min-spots 등은 쓰지 않는다):
    python3 -I Scripts/Dev/check_spot_capture.py <결과 폴더> --datum [--log <로그 파일>]
  - "[캡처] 기준 판 NN <이름> <판> | 보정 … | 데칼 … | 타일 대기 … | 카메라 … | 파일 …" 줄이 여섯 자리(01·13·15·18·20·24) × 네 판(a·b·c·d, 시점 셋) + a2(a 를 d 뒤에
    한 번 더, 추적만) 모두 있고, 찍는 순간에 읽은 보정·데칼 값이 그 판의 것이며, 78장이 모두 있고 비어 있지 않다.
  - 같은 자리·같은 시점의 판들은 카메라가 같다 (방향 0.1°, 자리 2 cm). 추적 카메라는 정착한 뒤다 (남은 각 0.1° 이내). 저장·끝·멈춤 줄은 위와 같다 (타일셋 로드 시작 수가 늘면 실패).
접지 확인 캡처 (WD-066, WorldDrive.Capture.MapContact) 는 --contact 로 본다:
    python3 -I Scripts/Dev/check_spot_capture.py <결과 폴더> --contact [--log <로그 파일>]
  - "[캡처] 접지 NN <이름> <chase|left|right|rhigh> | 보정 … | 데칼 … | 타일 대기 … | 카메라 … | 차 … | 파일 …" 줄이 25곳 × 네 시점 모두 있고, 찍는 순간의 상태가 게임의 기본 설정
    (보정 0.68 m, 데칼 끔)이며, 100장이 모두 있고 비어 있지 않다. 추적 카메라는 정착한 뒤이고, 두 옆 카메라는 차를 사이에 두고 대칭이며, rhigh 는 오른쪽 앞 위에 있다.
  - "[캡처] 접지 자리 NN …" 줄에서 차가 제대로 섰는지 본다: 물리 안정 · 닿은 바퀴 4개 · 원점이 노면 위 12 ~ 20 cm. 24번만 붙들어 둔 자리(주행면의 끝)를 받아 준다.
  - 도중에 멈춘 실행은 실패지만, 그때까지 찍힌 자리는 아래에 그대로 적는다.
지도 세밀도 비교 캡처 (WD-069 · WD-071, WorldDrive.Capture.MapDetail) 는 --detail 로 본다:
    python3 -I Scripts/Dev/check_spot_capture.py <결과 폴더> --detail [--set fine|coarse] [--log <로그 파일>] [--size 2560x1440] [--no-drive]
  - 값 묶음: fine = 16,8,11 (WD-069), coarse = 16,24,32 (WD-071). 묶음은 로그에서 읽는다 (이름이 없는 예전 로그는 fine). --set 을 주면 로그와 같아야 한다. 아래의 기준 설명은 fine 이고, coarse 는 맨 끝에 적었다.
  - 온전한가 (첫 줄의 OK / FAILED): "[캡처] 세밀도 NN <이름> <판> <시점> | …" 줄이 여섯 자리 × (a·b·c × 추적·운전자 + a·b 가운데 먼저 찍은 판을 한 번 더) = 42줄이고, 찍는 순간에 읽은 화면 오차가
    그 판의 것이며, 순서와 카메라(판끼리 같음, 추적은 정착한 뒤)가 맞고, 42장이 모두 있고 크기가 같다(--size 를 주면 그 크기). 주행 b(준비) · a · b2 · c · b_new · a_new 와 그 재주행(_r)의 줄과 표가 있고 완주했다.
    타일셋 로드 시작 수가 늘지 않았다. FAILED 여도 자리 하나·주행 하나의 문제면 남은 것으로 아래의 기준을 판정한다.
  - 채택 기준 (Saved/Evidence/WD-069/criteria.md 3판) 2 ~ 6 을 후보 b · c 마다 통과 / 실패 / 보류로 적는다. 기준 1(눈가림)은 "사람 판정 필요" 이고, 쓸 수 있는 자리가 5곳보다 적으면 보류다. 보류 = 판정할 자료가 없거나 버려졌다.
    1초 넘는 프레임으로 폐기한 주행의 수치는 쓰지 않는다. 재주행(_r)은 다시 지나는 주행(기준 2 · 3)에는 쓰고, 첫 통과(기준 4, b_new · a_new)에는 쓰지 않는다. 준비 주행 b 는 판정에 쓰지 않는다.
    화면 오차를 잴 수 없는 프레임이 하나라도 있으면 기준 3 · 4 는 보류, 처음 타일이나 a 의 판이 덜 들어왔으면 망 의심이라 기준 5 는 보류다. 실패가 있으면 "stay at 16", 보류뿐이면 "undecided" 로 적는다.
    기준 값은 읽은 그대로 견준다: 상한과 같으면 통과다. 전체가 멈췄거나 크기·값·캐시가 다르면 모두 보류, 연습 실행이면 "연습" 으로 적는다 (지도의 판정이 아니다).
  - 상한까지 다 들어오지 않은 사진은 "TILES INCOMPLETE", 지도 안내(WD-070)가 떠 있을 때 찍은 사진은 "MAP NOTICE" 로 표시한다 — 뒤의 것은 눈가림 사본에서 빠진다 (blind_datum_capture.py --detail).
  - coarse 의 기준 (Saved/Evidence/WD-071/criteria.md 5판) 2 ~ 5. 준비 주행은 a, 재주행의 a 는 a2 다. **결정은 b(24) 만으로 한다.** c(32) 는 사진과 주행만 찍는 참고라 "[reference only]" 로 적는다.
    기준 2: 사진 자리보다 먼저 도는 도착만 재는 자리 (버리는 첫 자리 + 서로 먼 차가운 도착 12곳, a b b a 세 번). 문턱 24 까지 채워진 시간 — "채워짐" 은 문턱을 넘는 타일도 빈 자리(내용이 아직 안 온 타일)도 없는 것이다. 상한까지 안 채워진 판은 상한 시간.
    (가) b 의 중앙값이 a 의 0.6배 이하이고 3초 이상 짧다. 아니면 실패 (a 의 중앙값이 5초 이하면 "이득 없음" 으로 실패). (나) a 와 b 의 모든 짝에서 b 가 빠른 짝이 36 중 29 · 30 중 25 · 25 중 21 이상 (같으면 반 짝). (가) 만 되면 보류. 어느 값이든 5곳보다 적으면 보류.
    도착 둘이 잇따라 막혀 세션이 스스로 끝났으면("[캡처] 세밀도 막힘") "BLOCKED (막힘)" 이고 결정이 없다.
    기준 3: 빈 자리가 있는 프레임과, 후보 목표의 1.5배(b 는 36, c 는 48)를 넘는 타일이 있는 프레임. c 의 첫 통과는 재지 않고 b 의 첫 통과 결과(통과·실패·보류)를 그대로 따른다. 첫 통과가 없거나 폐기됐으면 재주행의 결과와 관계없이 보류다.
    끝내 실패한 타일은 빈 자리로 세지 않고 수를 따로 적는다 — 어느 판·주행이든 그릴 목록의 1% 를 넘으면 그것을 쓰는 기준은 보류다. 문턱의 칸이 없는 로그는 판정하지 않는다.
그림의 내용(차가 차도 위인가 보도·건물 위인가)은 판정하지 않는다 — 사람이나 다른 눈이 본다 (docs/management/SCREEN_REVIEW.md).
"""
import argparse
import math
import os
import re
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import check_no_map_on_google  # noqa: E402

SPOT_RE = re.compile(r"\[캡처\] 자리 (\d+) (\S+) \| (.*?) \| 파일 (\S+\.png), (\S+\.png)")
LANEW_RE = re.compile(r"\[캡처\] 차로 폭 (\d+) (\S+) (\d\.\d) m \| (.*?) \| 파일 (\S+\.png)")
DATUM_RE = re.compile(r"\[캡처\] 기준 판 (\d+) (\S+) (\S+) \| (보정 [^|]*? \| 데칼 [^|]*?) \| 타일 대기 (.*?) \| 카메라 (.*?) \| 파일 (\S+\.png(?:, \S+\.png)*)")
_N = r"(-?\d+(?:\.\d+)?)"
CAMERA_RE = re.compile(r"(chase|top|side) \(%s, %s, %s / %s, %s, %s\)(?: 남은 각 %s°)?" % ((_N,) * 7))   # 자리 cm / 피치·요·롤 도
CONTACT_RE = re.compile(r"\[캡처\] 접지 (\d+) (\S+) (chase|left|right|rhigh) \| (보정 [^|]*? \| 데칼 [^|]*?) \| 타일 대기 (.*?) \| 카메라 (chase|left|right|rhigh) \(%s, %s, %s / %s, %s, %s\)(?: 남은 각 %s°)? \| 차 \(%s, %s, %s\) \| 파일 (\S+\.png)" % ((_N,) * 10))
CONTACT_SPOT_RE = re.compile(r"\[캡처\] 접지 자리 (\d+) (\S+) \| .*\| 놓기 (\S.*?) \(닿은 바퀴 (\d+), 원점은 노면 위 %s cm\)" % _N)
CHASE_LEFT_RE = re.compile(r"추적 카메라 남은 각 %s°" % _N)
DETAIL_RE = re.compile(r"\[캡처\] 세밀도 (\d+) (\S+) (a|b|c|a2|b2) (chase|driver) \| 화면 오차 %s · 캐시 %s MB \| 로드\((자리|값|시점)\) %s초 \((\d+)%%( — 상한까지 다 들어오지 않음)?\), 가장 긴 프레임 %s ms"
                       r" \| 프레임 표본 (\d+) · 중앙값 %s ms · 95%% %s ms · 최대 %s ms \| 타일 그림 (\d+) · 올라옴 (\d+) · 거침 (\d+|잴 수 없음) · 끝 (\d+) · 안 펼침 (\d+) · 대기 (\d+) · 깊이 (\d+) · 자료 %s MB(?: \| 채워짐 [^|]*)? \| 프로세스 %s MB · VRAM (?:미확인|%s/%s MB)"
                       r" \| 카메라 (?:chase|driver) \(%s, %s, %s / %s, %s, %s\)(?: 남은 각 %s°)? \| 파일 (\S+\.png)" % ((_N,) * 18))
DETAIL_VALUES_RE = re.compile(r"\[캡처\] 세밀도 비교: (?:묶음 (\S+) · )?값 a=%s b=%s c=%s \| 화면 (\d+)x(\d+) (.*)" % (_N, _N, _N))
# 문턱의 칸 (WD-071): 멈춘 화면은 24 · 32, 달리기는 36 · 48 도. 예전 로그에는 없다
DETAIL_FILL_RE = re.compile(r" \| 채워짐 24 까지 %s초(\(남음\))? · 32 까지 %s초(\(남음\))? · 빈 자리 (\d+) \(로드 동안 최대 (\d+), 평균 %s\) · 실패 (\d+) \(로드 동안 최대 (\d+)\) · 일시 실패 (\d+) \(로드 동안 최대 (\d+)\) · 그림 없음 (\d+) \| " % (_N, _N, _N))
# 도착만 재는 자리 (coarse): 번호, 차례(0 = 버리는 자리), 판, 값, 상한, 로드, 타일
DETAIL_ARRIVAL_RE = re.compile(r"\[캡처\] 세밀도 도착 (\d+) (\S+) \| 차례 (\d+) 판 (a|b) \| 화면 오차 %s · 캐시 %s MB \| 상한 %s초 \| 로드 %s초 \((\d+)%%( — 상한까지 다 들어오지 않음)?\), 가장 긴 프레임 %s ms \| 타일 그림 (\d+) · 올라옴 (\d+) · " % ((_N,) * 5))
DETAIL_LAP_PAIR_RE = re.compile(r" \| 문턱 24 로 덜 채워진 프레임 %s%% \(넘는 타일의 평균 %s%%\) \| 문턱 32 로 덜 채워진 프레임 %s%% \(넘는 타일의 평균 %s%%\)"
                                r" \| 문턱 36 를 넘는 타일이 있는 프레임 %s%% \(평균 %s%%\) \| 문턱 48 를 넘는 타일이 있는 프레임 %s%% \(평균 %s%%\)"
                                r" \| 빈 자리 있는 프레임 %s%% \(최대 (\d+) · 평균 %s\) · 실패 최대 (\d+) \(%s%%\) · 그림 없음 최대 (\d+) \| " % ((_N,) * 11))
DETAIL_LAP_RE = re.compile(r"\[캡처\] 세밀도 주행 (\S+) \| 구간 (\d) · 첫 통과 (\d) · 재주행 (\d) · 폐기 (\d) \| 화면 오차 %s · 캐시 %s MB \| 완주 (\d) · %s m · %s초 \| 프레임 표본 (\d+) · 중앙값 %s ms · 95%% %s ms · 최대 %s ms \| 타일 100%% 미만인 프레임 %s%%"
                           r" \| 덜 들어온 타일을 그린 프레임 %s%% \(그린 타일의 평균 %s%%\) \| 화면 오차 %s 를 넘는 타일을 그린 프레임 %s%% \(평균 %s%%\)(?: \| (?:문턱|빈 자리) [^|]*)* \| 화면 오차를 잴 수 없는 프레임 (\d+) \| 타일 그림 최대 (\d+) · 끝 최대 (\d+) · 안 펼침 최대 (\d+) · 올라옴 최대 (\d+) · 자료 최대 %s MB"
                           r" \| 프로세스 %s MB · VRAM (?:미확인|최대 %s MB) \| 표 (\S+\.csv)" % ((_N,) * 16))
DETAIL_BLOCKED_RE = re.compile(r"\[캡처\] 세밀도 막힘: (.*)")   # 도착 자리가 잇따라 막혀 세션을 끝냈다 (criteria.md 5판)
DETAIL_ARRIVAL_ORDER = "a" + "abba" * 3   # 버리는 자리 + 12곳 (MapDetailCapture.h 의 ArrivalSeeds)
DETAIL_SPOT_FAILED_RE = re.compile(r"\[캡처\] 세밀도 (?:도착 )?자리 (\d+) 실패: (.*)")
DETAIL_LAP_FAILED_RE = re.compile(r"\[캡처\] 세밀도 주행 (\S+) 실패: (.*)")
DETAIL_SPOTS = (20, 22, 19, 13, 26, 2)   # 찍는 순서 (MapDetailCapture.h 의 DetailSpotNumbers)
DETAIL_ORDERS = ("abc", "bca", "cab", "cba", "acb", "bac")   # 자리마다의 순서 (MapSpotCapture.h 의 DetailSteps)
DETAIL_VIEWS = ("chase", "driver")
DETAIL_LAPS = {"b": (1, False), "a": (1, False), "b2": (1, False), "c": (1, False), "b_new": (2, True), "a_new": (3, True)}   # 차례대로: 구간, 첫 통과 (MapDetailCapture.h 의 DetailLapPlans)
# coarse 는 준비 주행을 a 로 한다: 후보만 a 의 뒤에 달려 유리해지지 않게 (WD-071 criteria.md 5판)
DETAIL_COARSE_LAPS = {"a": (1, False), "b": (1, False), "a2": (1, False), "c": (1, False), "b_new": (2, True), "a_new": (3, True)}
DETAIL_SEGMENT_M = {1: 800.0, 2: 400.0, 3: 400.0}
DETAIL_VALUES = {"a": 16.0, "b": 8.0, "c": 11.0}   # 기준이 정해진 조건
DETAIL_COARSE_VALUES = {"a": 16.0, "b": 24.0, "c": 32.0}
# 값 묶음 (이름은 MapDetailCapture.h 의 DetailSets · win-capture-detail.bat · mac-capture.sh 와 같다): 값, 주행의 차례, 준비 주행
DETAIL_SETS = {"fine": (DETAIL_VALUES, DETAIL_LAPS, "b"), "coarse": (DETAIL_COARSE_VALUES, DETAIL_COARSE_LAPS, "a")}
DETAIL_SIZE = (2560, 1440)
DISCARD_FRAME_MS = 1000.0   # 이보다 긴 프레임이 있는 주행의 수치는 버린다
# 채택 기준 2 ~ 6 (criteria.md 3판. 사진을 보기 전에 정했다 — 결과를 보고 고치지 않는다)
REPEAT_MEDIAN_MS, REPEAT_P95_MS, REPEAT_WORSE_MS, REPEAT_OVER_WORSE = 18.0, 22.0, 3.0, 5.0
FIRST_OVER, FIRST_OVER_WORSE, FIRST_P95_MS = 50.0, 10.0, 25.0
STILL_LOAD_S, TILE_DATA_MB = 20.0, 1536.0   # 1.5 GB
BLIND_SPOTS = 5   # 눈가림에 쓸 수 있어야 하는 자리 수
# 받지 못한 타일 (WD-074): 플러그인의 오류 줄(MapCaptureTestBase.h 의 ParseLostTile 과 같은 꼴), 게임의 요약 줄, 표, 하나라도 있으면 실패인 상태
LOST_TILE_RE = re.compile(r"LogCesium: Error: \[[^\]]*\] \[error\] \[\w+\.cpp:\d+\] Received status code ([1-5]\d\d) for tile content (\S+)\s*$")
LOST_SUMMARY_RE = re.compile(r"LogWorldDrive: Display: \[캡처\] 받지 못한 타일 (\d+)건(?: \([^)]*\))? · 상한 (\d+)건 · 판정 (통과|실패)")
LOST_CSV = "lost-tiles.csv"
PROGRESS_RE = re.compile(r"\[캡처\] (.+)$")
PROGRESS_SKIP = ("월드 소스", "출력 폴더", "받지 못한 타일", "주행 프레임", "주행 계획", "자리 목록 메모", "차량 ")   # 어느 장면인지 말해 주지 않는 줄
LAP_START_RE = re.compile(r"\[캡처\] 세밀도 주행 (\S+) 시작: (?:.*화면 오차 (\d+(?:\.\d+)?))?")
LAP_OVER_RE = re.compile(r"\[캡처\] 세밀도 주행 (?:끝: |\S+ 실패: )")
ARRIVAL_LABEL_RE = re.compile(r"(세밀도 도착 \d+ \S+) \| (차례 \d+ 판 \S+) \|")
LOST_REFUSED = (400, 401, 403, 429)
PASS, FAIL, HOLD, HUMAN = "PASS(통과)", "FAIL(실패)", "HOLD(보류)", "HUMAN(사람 판정 필요)"
SKIP = "NOT MEASURED(재지 않음)"   # coarse 의 참고 값 c 의 기준 2
CONTACT_SPOTS = 25
CONTACT_VIEWS = ("chase", "left", "right", "rhigh")
CONTACT_PINNED = (24,)   # 주행면의 끝에 걸쳐 붙들어 둔 자리 (runoff1_p43). 묻힘 판정에서도 뺀다 (D-22 보충)
CONTACT_HEIGHT_CM = (12.0, 20.0)   # 제대로 선 차의 원점 높이
RIGHT_HIGH_CM = (180.0, 275.0, 95.0)   # rhigh 의 자리: 차 원점에서 앞 · 오른쪽, right 카메라보다 위 (MapSpotCapture.h 의 RightHigh*)
CONTACT_STATE = "보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 끔"   # MapSpotCapture.h 의 ContactState 와 같은 글자
DATUM_CAMERA_DEG, DATUM_CAMERA_CM = 0.1, 2.0   # MapSpotCapture.h 의 SameCameraDeg · SameCameraCm 와 같은 값
DATUM_SPOTS = (1, 13, 15, 18, 20, 24)
# 판마다 찍는 순간에 읽혀야 하는 상태 (게임의 DescribeDatumState 와 같은 글자). 보정값은 0.68 m 로 고정이다 (D-22)
DATUM_STATES = {
    "a": "보정 0.00 m (Cesium 원점 높이 -16.40 m) | 데칼 세기 0.90 · 깊이 120 cm",
    "b": "보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 끔",
    "c": "보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 세기 0.90 · 깊이 120 cm",
    "d": "보정 0.68 m (Cesium 원점 높이 -17.08 m) | 데칼 세기 0.50 · 깊이 120 cm",
}
DATUM_STATES["a2"] = DATUM_STATES["a"]   # a 를 d 뒤에 한 번 더 (추적만)
DATUM_VIEWS = ("chase", "top", "side")


def datum_views(key):
    return ("chase",) if key == "a2" else DATUM_VIEWS


def datum_files(number, key):
    return tuple("cesium_datum_%02d_%s_%s.png" % (number, key, view) for view in datum_views(key))


def detail_steps(index):
    """자리 하나의 (판, 시점) 순서 (MapSpotCapture.h 의 DetailSteps 와 같다)."""
    order = DETAIL_ORDERS[index % len(DETAIL_ORDERS)]
    again = next(key for key in order if key != "c") + "2"
    return [(key, view) for key in order for view in DETAIL_VIEWS] + [(again, "chase")]


def detail_file(number, key, view):
    return "cesium_detail_%02d_%s_%s.png" % (number, key, view)


def png_size(path):
    """(가로, 세로). PNG 머리가 아니면 None."""
    with open(path, "rb") as f:
        head = f.read(24)
    return struct.unpack(">II", head[16:24]) if len(head) == 24 and head[:8] == b"\x89PNG\r\n\x1a\n" and head[12:16] == b"IHDR" else None


def camera_axes(pitch, yaw, roll):
    """언리얼 회전(도)의 앞·위 방향. 각도끼리 빼지 않는다 — 수직으로 내려다보는 시점은 요와 롤이 섞인다."""
    p, y, r = (math.radians(v) for v in (pitch, yaw, roll))
    cp, sp, cy, sy, cr, sr = math.cos(p), math.sin(p), math.cos(y), math.sin(y), math.cos(r), math.sin(r)
    return (cp * cy, cp * sy, sp), (-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp)


def camera_difference(a, b):
    """(방향 차 도, 자리 차 cm). a, b = (x, y, z, 피치, 요, 롤)."""
    angle = max(2.0 * math.asin(min(1.0, math.dist(u, v) / 2.0)) for u, v in zip(camera_axes(*a[3:]), camera_axes(*b[3:])))
    return math.degrees(angle), math.dist(a[:3], b[:3])


END_RE = re.compile(r"\[캡처\] 자리 캡처 끝: 타일셋 로드 시작 (\d+)회 \(시작 때 (\d+)회\)")


def read_log(path):
    """엔진 로그는 UTF-8(BOM 있을 수 있음) 또는 UTF-16 이다."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] in (b"\xff\xfe", b"\xfe\xff") or b"\x00" in data[:200]:
        return data.decode("utf-16", errors="replace")
    return data.decode("utf-8-sig", errors="replace")


def progress_label(line):
    """"[캡처] …" 진행 줄의 짧은 이름 (예: "자리 05 fork2_p28", "주행 장면 03 turn1_after", "세밀도 도착 3 … 차례 1 판 a"). 어느 장면인지 말해 주지 않는 줄은 None."""
    m = PROGRESS_RE.search(line)
    if not m or m.group(1).startswith(PROGRESS_SKIP) or "://" in m.group(1):
        return None
    m2 = ARRIVAL_LABEL_RE.match(m.group(1))
    return " ".join(m2.groups()) if m2 else re.split(r" \| | — | \(", m.group(1))[0].strip()[:60]


def drive_map_on_google(log_path):
    """Google 타일 실행인데 미니맵·전체 지도의 자료가 만들어졌으면 문제 한 줄 (WD-077, D-27). 연습(오프라인)의 로그에는 있어도 된다."""
    return check_no_map_on_google.problems(read_log(log_path)) if os.path.isfile(log_path) else []


def lost_tiles(run_dir, log_path, need_summary=False):
    """받지 못한 타일 (WD-074, KI-56): (문제 목록, 적을 줄들, 맨 끝에 적을 줄들). 게임의 요약 줄을 믿지 않고 플러그인의 오류 줄을 로그 전체에서 따로 센다 — 시험이 시작되기 전의 것도 들어간다.
    상한은 요약 줄에서 읽는다 (MapCaptureTestBase.h 의 MaxLostTiles 한 곳에만 있다). 주소에는 키가 있을 수 있어 옮겨 적지 않는다.
    자리는 오류 줄의 바로 앞과 바로 뒤의 진행 줄로 적는다: 진행 줄은 대개 그 장면을 찍은 **뒤**에 남으므로 앞의 것만으로는 한 장면 이르게 읽힌다.
    세밀도의 주행은 여럿이고 그 안의 진행 줄이 서로 같으므로, "세밀도 주행 <키> 시작" 부터 "세밀도 주행 끝" 까지는 키와 화면 오차를 앞에 붙인다 (합치는 단위에도 들어간다).
    need_summary: 요약 줄이 없으면 실패 (새 실행을 판정하는 래퍼가 쓴다)."""
    problems, report = [], []
    if not os.path.isfile(log_path):
        return problems, report, []   # 로그가 없다는 것은 다른 판정이 적는다
    root_failures, summaries, on_map = 0, [], False
    lost, before, lap = [], None, ""   # lost: [상태, .json 인가, 앞의 진행 줄, 뒤의 진행 줄, 세밀도의 주행]
    for line in read_log(log_path).splitlines():
        if "LogAutomationController" in line:
            continue
        on_map |= "[캡처] 월드 소스 " in line and "OfflineTestTrack" not in line
        root_failures += "LogCesium: Error: " in line and "Errors when loading tileset" in line
        label = progress_label(line)
        if label:
            for item in lost:
                item[3] = item[3] or label
            before = label
        m = LAP_START_RE.search(line)
        if m:
            lap = "세밀도 주행 %s%s · " % (m.group(1), " (화면 오차 %s)" % m.group(2) if m.group(2) else "")
        elif LAP_OVER_RE.search(line):
            lap = ""
        m = LOST_TILE_RE.search(line)
        if m and "/root.json" in m.group(2):
            root_failures += 1
        elif m:
            lost.append([int(m.group(1)), re.split(r"[?#]", m.group(2))[0].lower().endswith(".json"), before, None, lap])
        m = LOST_SUMMARY_RE.search(line)
        if m:
            summaries.append((int(m.group(1)), int(m.group(2)), m.group(3)))
    total = len(lost)
    counts, places, texts = {}, {}, {}
    for status, is_json, prev, after, drive in lost:
        counts[status] = counts.get(status, 0) + 1
        place = "%s%s ~ %s" % (drive, prev or "알 수 없음", after or "알 수 없음")
        places[place] = places.get(place, 0) + 1
        key = (place, status, is_json)
        texts[key] = texts.get(key, 0) + 1
    by_status = " (%s)" % ", ".join("HTTP %d x%d" % (s, counts[s]) for s in sorted(counts)) if counts else ""
    jsons = sum(1 for item in lost if item[1])
    where = ["  lost between (사이) %s: HTTP %d%s x%d" % (place, status, " .json" if is_json else "", n) for (place, status, is_json), n in texts.items()]
    last = []
    if lost:
        last.append("*** 받지 못한 타일 %d건%s — 이 사진·주행은 구멍이 있을 수 있음 (앞 진행 줄 ~ 뒤 진행 줄): %s. 진행 줄은 찍은 뒤에 남으므로 사진은 뒤 진행 줄의 장면부터 본다. 다시 받지 않을 수 있으므로 뒤의 자리에도 남을 수 있음 ***"
                    % (total, " (그중 .json %d건: 묶음이 통째로 빠졌을 수 있음)" % jsons if jsons else "", "; ".join("%s%s" % (p, " x%d" % n if n > 1 else "") for p, n in places.items())))
    if root_failures:
        problems.append("the root request of the map failed (%d log lines)" % root_failures)
    refused = [s for s in sorted(counts) if s in LOST_REFUSED]
    if refused:
        problems.append("the map service refused tiles (key or quota): %s" % ", ".join("HTTP %d x%d" % (s, counts[s]) for s in refused))
    if not summaries:
        report += ["lost tiles (받지 못한 타일): %d%s, .json %d" % (total, by_status, jsons)] + where if lost else []
        if total:
            problems.append("%d tiles were not received%s, but the log has no '받지 못한 타일' summary line (an older build, or the run did not reach the end)" % (total, by_status))
        elif need_summary:
            problems.append("no '받지 못한 타일' summary line (--require-lost-summary): the capture did not count its lost tiles, or did not reach the end")
        elif on_map:
            report.append("NOTE: no '받지 못한 타일' summary line in this map log (an older build, or the run did not reach the end)")
        return problems, report, last
    if len(summaries) > 1:
        problems.append("%d '받지 못한 타일' summary lines (one capture per log)" % len(summaries))
    in_test, limit, verdict = summaries[-1]
    report.append("lost tiles (받지 못한 타일): %d%s, .json %d, limit %d" % (total, by_status, jsons, limit))
    report += where
    if total > limit:
        problems.append("%d tiles were not received%s, more than the limit of %d" % (total, by_status, limit))
    elif verdict != "통과" and not refused:
        problems.append("the capture judged its lost tiles as failed (%d)" % in_test)
    if total < in_test:
        problems.append("the summary line says %d lost tiles, but the log has only %d such error lines (주소 줄을 뺀 사본이면 원본 로그에서 판정하라)" % (in_test, total))
        last.append("*** 요약 줄은 받지 못한 타일 %d건이라는데 이 로그에는 %d줄뿐 — 나머지의 자리는 알 수 없음 ***" % (in_test, total))
    elif total > in_test:
        report.append("NOTE: %d of the lost tiles came before or after the counting of the test" % (total - in_test))
    try:
        with open(os.path.join(run_dir, LOST_CSV), encoding="utf-8-sig") as f:
            rows = f.read().split()
    except OSError:
        problems.append("missing: %s" % LOST_CSV)
    else:
        if not rows or rows[0] != "http_status,tiles" or rows[-1] != "total,%d" % in_test:
            problems.append("%s does not match the summary line (%d lost tiles)" % (LOST_CSV, in_test))
    return problems, report, last


def check(run_dir, log_path, min_spots=20, required=(), lane_width_shots=0, lane_out=None):
    """(문제 목록, 자리 목록). 자리 = dict(number, name, detail, chase, top). required = 더 있어야 하는 파일 이름들.
    lane_width_shots = 차로 폭 비교 장면의 최소 수. lane_out(목록)을 주면 차로 폭 장면 dict(number, name, width, detail, top) 을 채운다."""
    problems, spots = [], []
    if not os.path.isdir(run_dir):
        return ["result folder not found: %s" % run_dir], spots
    if not os.path.isfile(log_path):
        return ["log not found: %s" % log_path], spots
    text = read_log(log_path)
    seen = set()
    lanes, lane_seen = [], set()
    saved = stopped = False
    ends = []
    for line in text.splitlines():
        if "자리 캡처를 멈춥니다" in line:
            stopped = True   # 시험의 오류 줄 — 자동화 제어기(LogAutomationController)가 적는다
        if "LogAutomationController" in line:
            continue   # 그 밖의 줄은 제어기가 한 번 더 적은 것이라 세지 않는다
        if "[캡처] 자리 캡처 파일" in line and "저장 확인" in line:
            saved = True
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = LANEW_RE.search(line)
        if m and (int(m.group(1)), m.group(3)) not in lane_seen:
            lane_seen.add((int(m.group(1)), m.group(3)))
            lanes.append({"number": int(m.group(1)), "name": m.group(2), "width": m.group(3), "detail": m.group(4), "top": m.group(5)})
        m = SPOT_RE.search(line)
        if m and int(m.group(1)) not in seen:
            seen.add(int(m.group(1)))
            spots.append({"number": int(m.group(1)), "name": m.group(2), "detail": m.group(3), "chase": m.group(4), "top": m.group(5)})
    spots.sort(key=lambda s: s["number"])
    if stopped:
        problems.append("the capture stopped early (log has '자리 캡처를 멈춥니다' — tileset reload, request-storm breaker, or the map went away)")
    if not spots:
        problems.append("no spot lines in the log ('[캡처] 자리 NN …'). Was -WDCaptureSpots given, on the real map with the network surface?")
    elif len(spots) < min_spots:
        problems.append("only %d spots (need at least %d)" % (len(spots), min_spots))
    numbers = [s["number"] for s in spots]
    if numbers and numbers != list(range(1, len(numbers) + 1)):
        problems.append("spot numbers are not 1..%d without gaps: %s" % (len(numbers), numbers))
    wanted = [(s["number"], f) for s in spots for f in (s["chase"], s["top"])]
    wanted += [(0, f) for f in required]
    wanted += [(s["number"], s["top"]) for s in lanes]
    if len(lanes) < lane_width_shots:
        problems.append("only %d lane-width shots ('[캡처] 차로 폭 NN …' lines; need at least %d)" % (len(lanes), lane_width_shots))
    for s in lanes:
        if s["top"] != "cesium_lanew_%02d_%s_top.png" % (s["number"], s["width"]):
            problems.append("lane-width shot file name does not match its line: %s" % s["top"])
    if lane_out is not None:
        lane_out.extend(lanes)
    for s in spots:
        left = CHASE_LEFT_RE.search(s["detail"])   # WD-066 전의 로그에는 없다
        if left and not float(left.group(1)) <= DATUM_CAMERA_DEG:
            problems.append("spot %02d: the chase camera had not settled (%s deg left)" % (s["number"], left.group(1)))
    names = [f for _, f in wanted]
    if len(set(names)) != len(names):
        problems.append("file names repeat")
    for number, name in wanted:
        path = os.path.join(run_dir, name)
        if os.path.basename(name) != name or not os.path.isfile(path) or os.path.getsize(path) <= 0:
            problems.append("missing or empty: %s%s" % (name, " (spot %02d)" % number if number else ""))
    if spots and not saved and not stopped:
        problems.append("no '자리 캡처 파일 … 저장 확인' line (the run did not reach the end)")
    if not ends:
        if spots and not stopped:
            problems.append("no '자리 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        problems.append("tileset load starts changed during the capture: %d -> %d (moving the car must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, spots


def check_datum(run_dir, log_path):
    """수직 기준 비교 캡처 (WD-066). (문제 목록, 판 목록). 판 = dict(number, name, key, state, waits, files)."""
    problems, shots = [], []
    if not os.path.isdir(run_dir):
        return ["result folder not found: %s" % run_dir], shots
    if not os.path.isfile(log_path):
        return ["log not found: %s" % log_path], shots
    saved = stopped = False
    ends, found = [], {}
    for line in read_log(log_path).splitlines():
        if "자리 캡처를 멈춥니다" in line:
            stopped = True
        if "LogAutomationController" in line:
            continue
        if "[캡처] 자리 캡처 파일" in line and "저장 확인" in line:
            saved = True
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = DATUM_RE.search(line)
        if m:
            shot = {"number": int(m.group(1)), "name": m.group(2), "key": m.group(3), "state": m.group(4), "waits": m.group(5), "files": tuple(m.group(7).split(", ")),
                    "cameras": {c[0]: tuple(float(v) for v in c[1:7]) for c in CAMERA_RE.findall(m.group(6))},
                    "left": {c[0]: float(c[7]) for c in CAMERA_RE.findall(m.group(6)) if c[7]}}
            if (shot["number"], shot["key"]) in found:
                problems.append("spot %02d case %s is logged twice" % (shot["number"], shot["key"]))
            found[(shot["number"], shot["key"])] = shot
            shots.append(shot)
    if stopped:
        problems.append("the capture stopped early (log has '자리 캡처를 멈춥니다' — tileset reload, request-storm breaker, or the map went away)")
    if not shots:
        problems.append("no case lines in the log ('[캡처] 기준 판 NN …'). Was -WDCaptureDatum given, on the real map with the network surface?")
        return problems, shots
    for number in DATUM_SPOTS:
        first = {}   # 시점 → (판, 카메라)
        for key in sorted(DATUM_STATES):
            shot = found.pop((number, key), None)
            if shot is None:
                problems.append("missing case: spot %02d %s" % (number, key))
                continue
            if shot["state"] != DATUM_STATES[key]:
                problems.append("spot %02d case %s has the wrong state: %s" % (number, key, shot["state"]))
            wanted = datum_files(number, key)
            for view in datum_views(key):
                camera = shot["cameras"].get(view)
                if camera is None or not any(camera[:3]):
                    problems.append("spot %02d case %s: no %s camera in the log" % (number, key, view))
                    continue
                if view == "chase" and not shot["left"].get(view, 360.0) <= DATUM_CAMERA_DEG:
                    problems.append("spot %02d case %s: the chase camera had not settled (%s deg left)" % (number, key, shot["left"].get(view, "?")))
                other, reference = first.setdefault(view, (key, camera))
                degrees, cm = camera_difference(reference, camera)
                if degrees > DATUM_CAMERA_DEG or cm > DATUM_CAMERA_CM:
                    problems.append("spot %02d %s: the camera differs between cases %s and %s (%.2f deg, %.1f cm)" % (number, view, other, key, degrees, cm))
            if shot["files"] != wanted:
                problems.append("spot %02d case %s: file names do not match: %s" % (number, key, ", ".join(shot["files"])))
            for name in wanted:
                path = os.path.join(run_dir, name)
                if not os.path.isfile(path) or os.path.getsize(path) <= 0:
                    problems.append("missing or empty: %s" % name)
    for number, key in sorted(found):
        problems.append("unexpected case: spot %02d %s" % (number, key))
    if not saved and not stopped:
        problems.append("no '자리 캡처 파일 … 저장 확인' line (the run did not reach the end)")
    if not ends:
        if not stopped:
            problems.append("no '자리 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        problems.append("tileset load starts changed during the capture: %d -> %d (switching the vertical datum must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, shots


def check_stand(number, stands):
    """"접지 자리" 줄 하나: 차가 제대로 선 자리에서 찍었는가. stands = [(이름, 놓기, 닿은 바퀴, 원점 높이 cm)]."""
    if len(stands) != 1:
        return ["spot %02d: %s" % (number, "no '접지 자리' line that says how the car stands" if not stands else "the '접지 자리' line is logged %d times" % len(stands))]
    name, how, wheels, height = stands[0]
    if how.startswith("붙들어 둠"):
        return [] if number in CONTACT_PINNED else ["spot %02d %s: the car was pinned, only spot %s may be" % (number, name, ", ".join("%02d" % n for n in CONTACT_PINNED))]
    wrong = []
    if how != "물리 안정":
        wrong.append("not settled (%s)" % how)
    if wheels != 4:
        wrong.append("%d wheels in contact" % wheels)
    if not CONTACT_HEIGHT_CM[0] <= height <= CONTACT_HEIGHT_CM[1]:
        wrong.append("origin %.1f cm above the surface (expected %.0f to %.0f)" % ((height,) + CONTACT_HEIGHT_CM))
    return ["spot %02d %s: the car does not stand properly: %s" % (number, name, ", ".join(wrong))] if wrong else []


def check_contact(run_dir, log_path):
    """접지 확인 캡처 (WD-066). (문제 목록, 찍힌 장 목록). 장 = dict(number, name, view, state, waits, camera, left, car, file)."""
    problems, shots = [], []
    if not os.path.isdir(run_dir):
        return ["result folder not found: %s" % run_dir], shots
    if not os.path.isfile(log_path):
        return ["log not found: %s" % log_path], shots
    saved = stopped = False
    ends, found, stands = [], {}, {}
    for line in read_log(log_path).splitlines():
        if "자리 캡처를 멈춥니다" in line:
            stopped = True
        if "LogAutomationController" in line:
            continue
        if "[캡처] 자리 캡처 파일" in line and "저장 확인" in line:
            saved = True
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = CONTACT_SPOT_RE.search(line)
        if m:
            stands.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3), int(m.group(4)), float(m.group(5))))
        m = CONTACT_RE.search(line)
        if m:
            g = m.groups()
            shot = {"number": int(g[0]), "name": g[1], "view": g[2], "state": g[3], "waits": g[4], "camera": tuple(float(v) for v in g[6:12]) if g[5] == g[2] else None,
                    "left": float(g[12]) if g[12] else None, "car": tuple(float(v) for v in g[13:16]), "file": g[16]}
            if (shot["number"], shot["view"]) in found:
                problems.append("spot %02d %s is logged twice" % (shot["number"], shot["view"]))
            found[(shot["number"], shot["view"])] = shot
            shots.append(shot)
    if stopped:
        problems.append("the capture stopped early (log has '자리 캡처를 멈춥니다' — tileset reload, request-storm breaker, or the map went away)")
    if not shots:
        problems.append("no contact lines in the log ('[캡처] 접지 NN …'). Was -WDCaptureContact given, on the real map with the network surface?")
        return problems, shots
    for number in range(1, CONTACT_SPOTS + 1):
        problems += check_stand(number, stands.get(number, []))
        group = {}
        for view in CONTACT_VIEWS:
            shot = found.pop((number, view), None)
            if shot is None:
                problems.append("missing shot: spot %02d %s" % (number, view))
                continue
            wanted = "cesium_contact_%02d_%s.png" % (number, view)
            if shot["state"] != CONTACT_STATE:
                problems.append("spot %02d %s was not shot with the game's default settings: %s" % (number, view, shot["state"]))
            if shot["file"] != wanted:
                problems.append("spot %02d %s: file name does not match: %s" % (number, view, shot["file"]))
            path = os.path.join(run_dir, wanted)
            if not os.path.isfile(path) or os.path.getsize(path) <= 0:
                problems.append("missing or empty: %s" % wanted)
            if shot["camera"] is None or not any(shot["camera"][:3]):
                problems.append("spot %02d %s: no camera in the log" % (number, view))
            else:
                group[view] = shot
        if "chase" in group and not (group["chase"]["left"] is not None and group["chase"]["left"] <= DATUM_CAMERA_DEG):
            problems.append("spot %02d: the chase camera had not settled (%s deg left)" % (number, group["chase"]["left"]))
        if "left" in group and "right" in group:
            a, b = group["left"]["camera"], group["right"]["camera"]
            middle = math.dist([(u + v) / 2.0 for u, v in zip(a[:2], b[:2])], group["left"]["car"][:2])
            forward_a, forward_b = camera_axes(*a[3:])[0], camera_axes(*b[3:])[0]
            if middle > DATUM_CAMERA_CM or abs(math.dist(a[:3], b[:3]) - 800.0) > DATUM_CAMERA_CM or sum(u * v for u, v in zip(forward_a, forward_b)) > -0.9999:
                problems.append("spot %02d: the left and right cameras are not mirrored about the car (middle %.1f cm off, %.1f cm apart)" % (number, middle, math.dist(a[:3], b[:3])))
        if "right" in group and "rhigh" in group:
            b, c, car = group["right"]["camera"], group["rhigh"]["camera"], group["rhigh"]["car"]
            look = camera_axes(*b[3:])[0]   # 오른쪽 카메라는 차의 왼쪽을 본다: 차의 오른쪽 = -look, 앞 = 그 오른쪽을 왼쪽으로 90° 돌린 것
            ahead, right = (-look[1], look[0]), (-look[0], -look[1])
            away = (c[0] - car[0], c[1] - car[1])
            at = (away[0] * ahead[0] + away[1] * ahead[1], away[0] * right[0] + away[1] * right[1], c[2] - b[2])
            if any(abs(u - v) > 5.0 for u, v in zip(at, RIGHT_HIGH_CM)):
                problems.append("spot %02d: the high right camera is not ahead-right of the car (%.0f cm ahead, %.0f cm right, %.0f cm above the low one)" % ((number,) + at))
    for number, view in sorted(found):
        problems.append("unexpected shot: spot %02d %s" % (number, view))
    if not saved and not stopped:
        problems.append("no '자리 캡처 파일 … 저장 확인' line (the run did not reach the end)")
    if not ends:
        if not stopped:
            problems.append("no '자리 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        problems.append("tileset load starts changed during the capture: %d -> %d (moving the car must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, shots


def value_of(key):
    """판·주행의 열쇠 → 값 글자: a2 → a, b2_r → b, a_new → a."""
    return key[0]


def pair_views(shots, pair):
    """눈가림에 쓸 수 있는 것: {자리: [시점]}, 그리고 뺀 것 [(자리, 시점, 까닭)]. 두 판이 다 있고 어느 쪽에도 지도 안내가 없어야 한다."""
    by_key = {(s["number"], s["key"], s["view"]): s for s in shots}
    usable, left_out = {}, []
    for number in sorted(DETAIL_SPOTS):
        for view in DETAIL_VIEWS:
            rows = [by_key.get((number, case, view)) for case in pair]
            why = "not taken" if None in rows else "map notice on screen" if any(row["notice"] for row in rows) else ""
            if why:
                left_out.append((number, view, why))
            else:
                usable.setdefault(number, []).append(view)
    return usable, left_out


def fill_numbers(line):
    """채워짐의 칸 (사진 한 장과 도착 자리가 같은 꼴이다). 없으면 fill 이 None."""
    m = DETAIL_FILL_RE.search(line)
    # 문턱 → (그 문턱까지 채워진 시간, 끝까지 채워져 있었는가)
    return {"fill": {24: (float(m.group(1)), m.group(2) is None), 32: (float(m.group(3)), m.group(4) is None)}, "blank": int(m.group(5)), "blank_max": int(m.group(6)), "blank_mean": float(m.group(7)),
            "failed": int(m.group(8)), "failed_max": int(m.group(9)), "retry": int(m.group(10)), "retry_max": int(m.group(11)), "pictureless": int(m.group(12))} if m else {"fill": None}


def check_detail(run_dir, log_path, size=None, drive=True, expected_set=None):
    """세밀도 비교 캡처 (WD-069 · WD-071). expected_set 을 주면 로그의 묶음이 그것이어야 한다. (문제 목록, 장 목록, 주행 목록, 그 밖의 것).

    그 밖의 것: screen 화면 조건 줄, map 실제 지도인가, set 묶음의 이름, values 세 값, size 사진 크기, unusable 수치를 통째로 믿을 수 없는 까닭들, initial_incomplete, arrivals 도착만 재는 자리들 (coarse).
    """
    problems, shots, laps = [], [], []
    info = {"screen": "", "map": False, "set": "fine", "values": None, "size": None, "unusable": [], "initial_incomplete": False, "arrivals": [], "blocked": ""}

    def unusable(text):
        problems.append(text)
        info["unusable"].append(text)
    if not os.path.isdir(run_dir):
        unusable("result folder not found: %s" % run_dir)
        return problems, shots, laps, info
    if not os.path.isfile(log_path):
        unusable("log not found: %s" % log_path)
        return problems, shots, laps, info
    saved = stopped = notice = False
    ends = []
    for line in read_log(log_path).splitlines():
        stopped |= "자리 캡처를 멈춥니다" in line or ("[캡처] 세밀도 주행 끝" in line and "전체를 멈춤" in line)
        if "LogAutomationController" in line:
            continue
        saved |= "[캡처] 자리 캡처 파일" in line and "저장 확인" in line
        info["map"] |= "[캡처] 월드 소스 " in line and "OfflineTestTrack" not in line
        info["initial_incomplete"] |= "처음 타일 로드가 덜 들어옴" in line
        # 지도 안내 (WD-070): "시작" 부터 "들어옴"(또는 실패 확정)까지 화면에 떠 있다 (WorldDriveGameMode.cpp UpdateMapLoadNotice 의 로그 줄)
        if "지도 불러오기 안내: " in line:
            text = line.split("지도 불러오기 안내: ", 1)[1]
            notice = not text.startswith(("들어옴", "실패가 확정"))
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = DETAIL_VALUES_RE.search(line)
        if m:
            info["set"], info["values"], info["screen"] = m.group(1) or "fine", dict(zip("abc", (float(v) for v in m.group(2, 3, 4)))), "%sx%s %s" % m.group(5, 6, 7)
        m = DETAIL_SPOT_FAILED_RE.search(line)
        if m:
            problems.append("spot %s failed and was left: %s" % m.group(1, 2))
        m = DETAIL_LAP_FAILED_RE.search(line)
        if m:
            problems.append("drive %s could not start: %s" % m.group(1, 2))
        m = DETAIL_BLOCKED_RE.search(line)
        if m:
            info["blocked"] = m.group(1)
        m = DETAIL_ARRIVAL_RE.search(line)
        if m:
            g = m.groups()
            info["arrivals"].append(dict({"number": int(g[0]), "name": g[1], "order": int(g[2]), "key": g[3], "error": float(g[4]), "cache": float(g[5]), "cap": float(g[6]), "load": float(g[7]),
                                          "progress": int(g[8]), "complete": g[9] is None, "load_max": float(g[10]), "drawn": int(g[11]), "loaded": int(g[12])}, **fill_numbers(line)))
        m = DETAIL_RE.search(line)
        if m:
            g = m.groups()
            shots.append({"number": int(g[0]), "name": g[1], "key": g[2], "view": g[3], "error": float(g[4]), "cache": float(g[5]), "cause": g[6], "load": float(g[7]), "progress": int(g[8]), "complete": g[9] is None,
                          "load_max": float(g[10]), "samples": int(g[11]), "median": float(g[12]), "p95": float(g[13]), "max": float(g[14]), "drawn": int(g[15]), "loaded": int(g[16]), "coarse": int(g[17]) if g[17].isdigit() else None, "leaf": int(g[18]),
                          "unopened": int(g[19]), "queue": int(g[20]), "depth": int(g[21]), "data": float(g[22]), "process": float(g[23]), "vram": float(g[24]) if g[24] else None, "vram_budget": float(g[25]) if g[25] else None,
                          "camera": tuple(float(v) for v in g[26:32]), "left": float(g[32]) if g[32] else None, "file": g[33], "notice": notice})
            shots[-1].update(fill_numbers(line))
        m = DETAIL_LAP_RE.search(line)
        if m:
            g = m.groups()
            laps.append({"key": g[0], "segment": int(g[1]), "first": g[2] == "1", "retry": g[3] == "1", "discarded": g[4] == "1", "error": float(g[5]), "cache": float(g[6]), "done": g[7] == "1", "meters": float(g[8]),
                         "seconds": float(g[9]), "samples": int(g[10]), "median": float(g[11]), "p95": float(g[12]), "max": float(g[13]), "incomplete": float(g[14]), "coarse": float(g[15]), "coarse_share": float(g[16]),
                         "reference": float(g[17]), "over": float(g[18]), "over_share": float(g[19]), "unmeasured": int(g[20]), "drawn": int(g[21]), "leaf": int(g[22]), "unopened": int(g[23]), "loaded": int(g[24]),
                         "data": float(g[25]), "process": float(g[26]), "vram": float(g[27]) if g[27] else None, "csv": g[28]})
            m = DETAIL_LAP_PAIR_RE.search(line)
            # 문턱 → (덜 채워진 프레임 %, 그린 타일 가운데 넘는 타일의 평균 %)
            laps[-1]["pair"] = {24: (float(m.group(1)), float(m.group(2))), 32: (float(m.group(3)), float(m.group(4)))} if m else None
            # 달리기의 문턱 → (넘는 타일이 있는 프레임 %, 그런 타일의 평균 %). 빈 자리는 세지 않은 것
            laps[-1].update({"drive": {36: (float(m.group(5)), float(m.group(6))), 48: (float(m.group(7)), float(m.group(8)))}, "blank": float(m.group(9)), "blank_max": int(m.group(10)), "blank_mean": float(m.group(11)),
                             "failed": int(m.group(12)), "failed_pct": float(m.group(13)), "pictureless": int(m.group(14))} if m else {})
    values = info["values"]
    if info["blocked"]:
        unusable("BLOCKED (막힘), the session ended itself before the pictures: %s" % info["blocked"])
    if stopped:
        unusable("the capture stopped early (log has '자리 캡처를 멈춥니다' or '전체를 멈춤' — tileset reload, request-storm breaker, or the map went away)")
    if values is None:
        unusable("no '[캡처] 세밀도 비교: 값 a=… b=… c=…' line")
    if info["set"] not in DETAIL_SETS:
        unusable("unknown value set in the log: %s (known: %s)" % (info["set"], ", ".join(DETAIL_SETS)))
        info["set"] = "fine"
    if expected_set and values and info["set"] != expected_set:
        unusable("the log is of the value set %s, not %s" % (info["set"], expected_set))
    order = DETAIL_SETS[info["set"]][1]
    if info["set"] == "coarse" and any(s["fill"] is None for s in shots + info["arrivals"]) | any(lap["pair"] is None for lap in laps):
        unusable("a line has no numbers for the thresholds 24, 32, 36 and 48 (an executable older than the 5th edition of WD-071?)")
    if not shots:
        unusable("no detail lines in the log ('[캡처] 세밀도 NN …'). Was -WDCaptureDetail given, on the real map with the network surface?")
        return problems, shots, laps, info
    want = [(number, key, view) for i, number in enumerate(DETAIL_SPOTS) for key, view in detail_steps(i)]
    got = [(s["number"], s["key"], s["view"]) for s in shots]
    if got != want:
        missing = [w for w in want if w not in got]
        problems.append("the shots are not the expected %d in order (missing: %s)" % (len(want), ", ".join("%02d %s %s" % w for w in missing) or "none — order or repeats differ"))
    if info["set"] == "coarse":
        want = [(100 + i, i, key) for i, key in enumerate(DETAIL_ARRIVAL_ORDER)]
        got = [(r["number"], r["order"], r["key"]) for r in info["arrivals"]]
        if got != want:
            missing = [w for w in want if w not in got]
            (problems.append if got == [w for w in want if w in got] else unusable)("the arrivals are not the expected %d in order (missing: %s)" % (len(want), ", ".join("%d %s" % (w[0], w[2]) for w in missing) or "none — order or repeats differ"))
        for r in info["arrivals"]:
            if values and r["error"] != values[r["key"]]:
                unusable("arrival %d %s: the tileset had screen-space error %s, expected %s" % (r["number"], r["key"], r["error"], values[r["key"]]))
    first, sizes = {}, set()
    for s in shots:
        label = "spot %02d %s %s" % (s["number"], s["key"], s["view"])
        if values and s["error"] != values[value_of(s["key"])]:
            unusable("%s: the tileset had screen-space error %s, expected %s" % (label, s["error"], values[value_of(s["key"])]))
        if s["samples"] < 1:
            problems.append("%s: no frame samples" % label)
        if s["view"] == "chase" and not (s["left"] is not None and s["left"] <= DATUM_CAMERA_DEG):
            problems.append("%s: the chase camera had not settled (%s deg left)" % (label, s["left"]))
        if not any(s["camera"][:3]):
            problems.append("%s: no camera in the log" % label)
        other, reference = first.setdefault((s["number"], s["view"]), (s["key"], s["camera"]))
        degrees, cm = camera_difference(reference, s["camera"])
        if degrees > DATUM_CAMERA_DEG or cm > DATUM_CAMERA_CM:
            problems.append("%s: the camera differs from case %s (%.2f deg, %.1f cm)" % (label, other, degrees, cm))
        wanted = detail_file(s["number"], s["key"], s["view"])
        if s["file"] != wanted:
            problems.append("%s: file name does not match: %s" % (label, s["file"]))
        path = os.path.join(run_dir, wanted)
        if not os.path.isfile(path) or os.path.getsize(path) <= 0:
            problems.append("missing or empty: %s" % wanted)
        else:
            sizes.add(png_size(path))
    if None in sizes or len(sizes) > 1 or (size and sizes and sizes != {size}):
        unusable("PNG sizes are %s, expected %s" % (", ".join(sorted("%dx%d" % v if v else "not a PNG" for v in sizes)), "%dx%d" % size if size else "one size"))
    elif sizes:
        info["size"] = next(iter(sizes))
    if len({s["cache"] for s in shots + laps + info["arrivals"]}) > 1:
        unusable("the tile cache size changed during the capture")
    if drive:
        # 폐기한 주행 뒤에는 그 재주행이 바로 이어진다
        expected = []
        for key in order:
            expected.append(key)
            if any(lap["key"] == key and lap["discarded"] for lap in laps):
                expected.append(key + "_r")
        if [lap["key"] for lap in laps] != expected:
            problems.append("the short drives are not %s (found: %s)" % (", ".join(expected), ", ".join(lap["key"] for lap in laps) or "none"))
        for lap in laps:
            base = lap["key"][:-2] if lap["key"].endswith("_r") else lap["key"]
            segment, first_pass = order.get(base, (None, None))
            retry = base != lap["key"]
            if (lap["segment"], lap["first"], lap["retry"], lap["discarded"]) != (segment, first_pass and not retry, retry, lap["max"] > DISCARD_FRAME_MS):
                unusable("drive %s: its segment, first-pass, repeat or discard mark is wrong" % lap["key"])
            if not lap["done"] or lap["samples"] < 1:
                problems.append("drive %s was not completed" % lap["key"])
            elif abs(lap["meters"] - DETAIL_SEGMENT_M.get(segment, 0.0)) > 5.0:
                unusable("drive %s: %.0f m, expected %.0f" % (lap["key"], lap["meters"], DETAIL_SEGMENT_M.get(segment, 0.0)))
            if values and lap["error"] != values[value_of(lap["key"])]:
                unusable("drive %s: the tileset had screen-space error %s" % (lap["key"], lap["error"]))
            if lap["csv"] != "detail-drive-%s.csv" % lap["key"] or not os.path.isfile(os.path.join(run_dir, lap["csv"])):
                problems.append("missing: detail-drive-%s.csv" % lap["key"])
    if not saved and not stopped:
        problems.append("no '자리 캡처 파일 … 저장 확인' line (the still shots did not reach the end)")
    if not ends:
        if not stopped:
            unusable("no '자리 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        unusable("tileset load starts changed during the capture: %d -> %d (changing the screen-space error must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, shots, laps, info


def usable_lap(laps, key, first_pass=False):
    """그 열쇠의 쓸 수 있는 주행: 완주했고 폐기하지 않은 것. 첫 통과가 아니면 재주행도 된다. 없으면 (None, 까닭)."""
    tried = [lap for lap in laps if lap["key"] in ((key,) if first_pass else (key, key + "_r"))]
    good = [lap for lap in tried if lap["done"] and not lap["discarded"] and lap["samples"] > 0]
    if good:
        return good[-1], ""
    if not tried:
        return None, "drive %s is missing" % key
    if any(lap["discarded"] for lap in tried):
        return None, "drive %s was discarded (a frame over 1 s)%s" % (key, " and its repeat is no longer a first pass" if first_pass else ", also when repeated" if len(tried) > 1 else "")
    return None, "drive %s was not completed" % key


def vram_text(shots, rows):
    used = [r["vram"] for r in rows if r["vram"] is not None]
    budget = [s["vram_budget"] for s in shots if s["vram_budget"]]
    return "VRAM max %.0f MB%s" % (max(used), " of %.0f MB budget" % min(budget) if budget else "") if used else "VRAM not measured (VRAM 미확인)"


def fine_verdicts(shots, laps, info):
    """fine 묶음의 채택 기준 1 ~ 6 (WD-069 criteria.md 3판): {(기준, 후보): (판정, 까닭)}. 기준 4 는 b 에만 있다."""
    out = {}
    under = lambda value, limit: round(value, 2) <= limit   # noqa: E731   로그의 자릿수에서 견준다 (뺄셈의 끝자리 오차가 경계를 넘기지 않게)

    def judge(tests):
        """[(맞는가, 글)] → 판정."""
        return PASS if all(ok for ok, _ in tests) else FAIL, "; ".join("%s%s" % (text, "" if ok else " <-- over") for ok, text in tests)

    def shares(lap):
        """함께 보는 값 (판정에는 쓰지 않는다)."""
        return "%s: mean share of such tiles %.2f%%, of unrefined tiles %.2f%%, unopened max %d" % (lap["key"], lap["over_share"], lap["coarse_share"], lap["unopened"])
    unmeasured = ["%s %d" % (lap["key"], lap["unmeasured"]) for lap in laps if lap["unmeasured"]]
    unmeasured = "the screen-space error could not be measured in some frames (잴 수 없음): %s" % ", ".join(unmeasured) if unmeasured else ""
    a, why_a = usable_lap(laps, "a")
    if a and not any(lap["key"] in ("b", "b_r") and lap["done"] for lap in laps):
        a, why_a = None, "the preparation drive b did not complete segment 1, so a was not a repeat pass"
    # 망 의심: 후보의 탓으로 돌릴 수 없다
    slow_a = sum(not s["complete"] for s in shots if value_of(s["key"]) == "a")
    network = "the first tiles were not all loaded when the shots began" if info["initial_incomplete"] else "%d shots of a were incomplete too" % slow_a if slow_a else ""
    for key in ("b", "c"):
        usable = len(pair_views(shots, ("a", key))[0])
        out[1, key] = (HUMAN, "blinded pair a-%s (blind_datum_capture.py --detail), %d usable spots: better at %d or more, and no spot where a is clearly better" % (key, usable, BLIND_SPOTS)) if usable >= BLIND_SPOTS \
            else (HOLD, "only %d usable spots for the blinded pair a-%s (%d needed)" % (usable, key, BLIND_SPOTS))
        lap, why = usable_lap(laps, "b2" if key == "b" else "c")
        if lap and a:
            out[2, key] = judge([(under(lap["median"], REPEAT_MEDIAN_MS), "median %.2f ms (limit %.0f)" % (lap["median"], REPEAT_MEDIAN_MS)), (under(lap["p95"], REPEAT_P95_MS), "p95 %.2f ms (limit %.0f)" % (lap["p95"], REPEAT_P95_MS)),
                                 (under(lap["median"] - a["median"], REPEAT_WORSE_MS), "median %+.2f ms against a (limit +%.0f)" % (lap["median"] - a["median"], REPEAT_WORSE_MS)),
                                 (under(lap["p95"] - a["p95"], REPEAT_WORSE_MS), "p95 %+.2f ms against a (limit +%.0f)" % (lap["p95"] - a["p95"], REPEAT_WORSE_MS))])
            out[3, key] = (HOLD, unmeasured) if unmeasured else judge([(under(lap["over"] - a["over"], REPEAT_OVER_WORSE), "frames with tiles above SSE %.0f: %.2f%% against %.2f%%, %+.2f points (limit +%.0f)" % (
                lap["reference"], lap["over"], a["over"], lap["over"] - a["over"], REPEAT_OVER_WORSE))])
            out[3, key] = (out[3, key][0], "%s; %s; %s" % (out[3, key][1], shares(lap), shares(a)))
        else:
            out[2, key] = out[3, key] = (HOLD, why or why_a)
        rows = [s for s in shots if value_of(s["key"]) == key]
        arrived = [s for s in rows if s["cause"] == "자리"]
        want_rows = [(number, k) for i, number in enumerate(DETAIL_SPOTS) for k, _ in detail_steps(i) if value_of(k) == key]
        want_arrived = sum(order[0] == key for order in DETAIL_ORDERS)
        tests = [(under(max(s["load"] for s in arrived), STILL_LOAD_S), "first load on arrival %s s (limit %.0f)" % ("/".join("%.1f" % s["load"] for s in arrived), STILL_LOAD_S))] if arrived else []
        incomplete = sum(not s["complete"] for s in rows)
        verdict = judge(tests + [(incomplete == 0, "%d of %d shots incomplete" % (incomplete, len(rows)))]) if rows else (HOLD, "no shots")
        if network:
            verdict = (HOLD, "network suspected (망 의심): %s; %s" % (network, verdict[1]))
        elif verdict[0] == PASS and (len(arrived) != want_arrived or len(rows) != len(want_rows)):
            verdict = (HOLD, verdict[1] + "; shots are missing (%d of %d arrivals, %d of %d shots)" % (len(arrived), want_arrived, len(rows), len(want_rows)))
        out[5, key] = verdict
        own = rows + [lap for lap in laps if value_of(lap["key"]) == key]
        if own:
            most = max(r["data"] for r in own)
            verdict = judge([(under(most, TILE_DATA_MB), "tile data max %.0f MB (limit %.0f)" % (most, TILE_DATA_MB))])
            if verdict[0] == PASS and not any(lap["done"] for lap in laps if value_of(lap["key"]) == key):
                verdict = (HOLD, verdict[1] + "; no completed drive")
            out[6, key] = (verdict[0], verdict[1] + "; " + vram_text(shots, own))
        else:
            out[6, key] = (HOLD, "nothing measured; " + vram_text(shots, own))
    lap, why = usable_lap(laps, "b_new", first_pass=True)
    fresh, why_fresh = usable_lap(laps, "a_new", first_pass=True)
    if not lap or not fresh:
        out[4, "b"] = (HOLD, why or why_fresh)
    else:
        tests = [(under(lap["over"] - fresh["over"], FIRST_OVER_WORSE), "frames with tiles above SSE %.0f: %.2f%% against %.2f%% of a_new, %+.2f points (limit +%.0f)" % (lap["reference"], lap["over"], fresh["over"], lap["over"] - fresh["over"], FIRST_OVER_WORSE)),
                 (under(lap["p95"], FIRST_P95_MS), "p95 %.2f ms (limit %.0f)" % (lap["p95"], FIRST_P95_MS))]
        # 지금 값도 절대 상한을 넘는 길이면 견주는 것만 뜻이 있다
        absolute = under(fresh["over"], FIRST_OVER)
        if absolute:
            tests.append((under(lap["over"], FIRST_OVER), "absolute limit %.0f%%" % FIRST_OVER))
        verdict = (HOLD, unmeasured) if unmeasured else judge(tests)
        out[4, "b"] = (verdict[0], "%s%s; %s; %s" % (verdict[1], "" if absolute else "; absolute limit %.0f%% not applied (a_new is above it)" % FIRST_OVER, shares(lap), shares(fresh)))
    if info["unusable"]:
        out = {k: (HOLD, "the numbers of this run cannot be used (see FAILED above)") for k in out}
    return out


# 채택 기준 2 ~ 5 (WD-071 criteria.md 5판. 사진을 보기 전에 정했다 — 결과를 보고 고치지 않는다)
FILL_RATIO, FILL_SHORTER_S, FILL_FAST_S, FILL_ARRIVALS = 0.6, 3.0, 5.0, 5
FILL_PAIRS = {36: 29, 30: 25, 25: 21}   # 짝의 수 → b 가 빨라야 하는 짝 (순위합 검정 한쪽 5%)
DRIVE_WORSE, DRIVE_FIRST_WORSE = 5.0, 10.0   # %p: 재주행, 첫 통과
COARSE_MEDIAN_MS, COARSE_P95_MS = 0.5, 2.0
FAILED_TILES_PCT = 1.0   # 끝내 실패한 타일이 그릴 목록의 이 비율을 넘은 판·주행을 쓰는 기준은 보류
FILL_LEVEL = 24   # 도착 자리의 문턱 (a-b 의 짝)
DRIVE_LEVEL = {"b": 36, "c": 48}   # 후보 목표의 1.5배 (달리기)


def median(values):
    values = sorted(values)
    return (values[(len(values) - 1) // 2] + values[len(values) // 2]) / 2.0


def exact(value):
    """소수 계산의 끝자리 오차만 지운다 (로그 값의 중앙값·비율은 반올림하지 않는다)."""
    return round(value, 6)


def fill_times(arrivals, key):
    """그 판의 도착 자리마다 문턱 24 까지 채워진 시간 (차례대로, 버리는 자리는 뺀다). 채워지지 않은 판은 상한 시간이다."""
    return [seconds if ok else r["cap"] for r in arrivals if r["order"] > 0 and r["key"] == key for seconds, ok in [r["fill"][FILL_LEVEL]]]


def fill_verdict(arrivals):
    """기준 2: (가) 중앙값, (나) 모든 짝에서 b 가 빠른 수. (가) 가 아니면 실패, (가) 는 되는데 (나) 가 아니면 보류."""
    a, own = fill_times(arrivals, "a"), fill_times(arrivals, "b")
    text = "time on a cold arrival until filled to SSE %d (no tile above it, no blank tile): a %s; b %s" % (FILL_LEVEL, *("/".join("%.2f" % v for v in values) or "-" for values in (a, own)))
    needed = FILL_PAIRS.get(len(a) * len(own))
    if min(len(a), len(own)) < FILL_ARRIVALS or needed is None:
        return HOLD, "%s; only %d arrivals of a and %d of b (%d of each needed)" % (text, len(a), len(own), FILL_ARRIVALS)
    base, mean = median(a), median(own)
    tests = [(exact(base) > FILL_FAST_S, "median of a %.3f s%s" % (base, "" if exact(base) > FILL_FAST_S else ", %.0f s or less: nothing to gain (이득 없음)" % FILL_FAST_S)),
             (exact(mean - FILL_RATIO * base) <= 0, "median of b %.3f s = %.4f of a (limit %.1f)" % (mean, mean / base if base > 0 else math.inf, FILL_RATIO)),
             (exact(base - mean) >= FILL_SHORTER_S, "%.3f s shorter (%.0f s needed)" % (base - mean, FILL_SHORTER_S))]
    faster = sum(1.0 if y < x else 0.5 if y == x else 0.0 for x in a for y in own)
    text += "; " + "; ".join("%s%s" % (words, "" if ok else " <-- not met") for ok, words in tests)
    text += "; b faster in %.1f of %d pairs (%d needed)%s" % (faster, len(a) * len(own), needed, "" if faster >= needed else " <-- not met: could be chance")
    return FAIL if not all(ok for ok, _ in tests) else PASS if faster >= needed else HOLD, text


def coarse_verdicts(shots, laps, info):
    """coarse 묶음의 기준 1 ~ 5 (WD-071 criteria.md 5판): {(기준, 후보): (판정, 까닭)}. c 는 참고이고 결정에 쓰지 않는다."""
    out = {}

    def judge(tests):
        return PASS if all(ok for ok, _ in tests) else FAIL, "; ".join("%s%s" % (text, "" if ok else " <-- not met") for ok, text in tests)

    def worse(lap, against, level, room):
        """달리기에서 더 나빠지지 않았는가: (가) 빈 자리가 있는 프레임 (나) 문턱을 넘는 타일이 있는 프레임."""
        own, other = lap["drive"][level], against["drive"][level]
        verdict = judge([(exact(lap["blank"] - against["blank"]) <= room, "frames with a blank tile: %s %.2f%% against %s %.2f%%, %+.2f points (limit +%.0f; max blank %d against %d)" % (
                             lap["key"], lap["blank"], against["key"], against["blank"], lap["blank"] - against["blank"], room, lap["blank_max"], against["blank_max"])),
                         (exact(own[0] - other[0]) <= room, "frames with a tile above SSE %d: %.2f%% against %.2f%%, %+.2f points (limit +%.0f; mean share of such tiles %.2f%% against %.2f%%)" % (level, own[0], other[0], own[0] - other[0], room, own[1], other[1]))])
        return verdict[0], verdict[1] + "; for reference, not filled to %s" % ", ".join("SSE %d %.2f%% against %.2f%%" % (at, lap["pair"][at][0], against["pair"][at][0]) for at in sorted(lap["pair"]))
    if info["unusable"]:
        return {(n, k): (HOLD, "the numbers of this run cannot be used (see FAILED above)") for n in range(1, 6) for k in "bc"}

    def held(verdict, rows):
        """그 기준이 쓴 장·도착·주행 가운데 끝내 실패한 타일이 1% 를 넘은 것이 있으면 보류."""
        bad = ["%s %d" % ("%02d %s %s" % (r["number"], r["key"], r.get("view", "arrival")) if "number" in r else "drive " + r["key"], r["failed"]) for r in rows
               if r and (r["failed"] * 100.0 > FAILED_TILES_PCT * r["drawn"] if "number" in r else r["failed_pct"] > FAILED_TILES_PCT)]
        return (HOLD, "tiles that failed for good are more than %.0f%% of the drawn list (%s); %s" % (FAILED_TILES_PCT, ", ".join(bad), verdict[1])) if bad else verdict
    unmeasured = ["%s %d" % (lap["key"], lap["unmeasured"]) for lap in laps if lap["unmeasured"]]
    unmeasured = "the screen-space error could not be measured in some frames (잴 수 없음): %s" % ", ".join(unmeasured) if unmeasured else ""
    a, why_a = usable_lap(laps, "a2")
    if a and not any(lap["key"] in ("a", "a_r") and lap["done"] for lap in laps):
        a, why_a = None, "the preparation drive a did not complete segment 1, so the later drives were not repeat passes"
    ready = usable_lap(laps, "a")[0]
    noise = "the two drives of a differ by %+.2f ms (median) and %+.2f ms (p95), a2 against the preparation a (the scale of the noise; the preparation also loads the road for the first time)" % (a["median"] - ready["median"], a["p95"] - ready["p95"]) if a and ready \
        else "the two drives of a cannot be compared"
    slow_a = sum(not s["complete"] for s in shots if value_of(s["key"]) == "a")
    network = "the first tiles were not all loaded when the shots began" if info["initial_incomplete"] else "%d shots of a were incomplete" % slow_a if slow_a else ""
    lap, why = usable_lap(laps, "b_new", first_pass=True)
    fresh, why_fresh = usable_lap(laps, "a_new", first_pass=True)
    first_rows = (lap, fresh)
    first = worse(lap, fresh, DRIVE_LEVEL["b"], DRIVE_FIRST_WORSE) if lap and fresh else (HOLD, why or why_fresh)
    for key in "bc":
        usable = len(pair_views(shots, ("a", key))[0])
        out[1, key] = (HUMAN, "blinded pair a-%s (blind_datum_capture.py --detail), %d usable spots: a clearly better at none, slightly better at 1 or fewer" % (key, usable)) if usable >= BLIND_SPOTS \
            else (HOLD, "only %d usable spots for the blinded pair a-%s (%d needed)" % (usable, key, BLIND_SPOTS))
        out[1, key] = held(out[1, key], [s for s in shots if s["key"] in ("a", key)])
        # 2. 도착만 재는 자리가 문턱 24 까지 채워지는 시간 (c 는 도착을 재지 않는다)
        out[2, key] = held(fill_verdict(info["arrivals"]), [r for r in info["arrivals"] if r["order"] > 0]) if key == "b" else (SKIP, "arrivals are only measured for a and b")
        # 3 · 4. 재주행 (a2 와 견준다), 첫 통과 (b_new 와 a_new. c 는 b 의 결과를 따른다)
        lap, why = usable_lap(laps, key)
        again = worse(lap, a, DRIVE_LEVEL[key], DRIVE_WORSE) if lap and a else (HOLD, why or why_a)
        state = HOLD if unmeasured or first[0] == HOLD else FAIL if FAIL in (again[0], first[0]) else again[0]
        out[3, key] = (state, "%srepeat pass %s: %s; first pass%s %s: %s" % (unmeasured + "; " if unmeasured else "", again[0], again[1], " of b (c was not measured)" if key == "c" else "", first[0], first[1]))
        out[3, key] = held(out[3, key], (lap, a) + first_rows)
        out[4, key] = judge([(exact(lap[name] - a[name]) <= limit, "%s %.2f ms, %+.2f against a2 (limit +%.1f)" % (name, lap[name], lap[name] - a[name], limit)) for name, limit in (("median", COARSE_MEDIAN_MS), ("p95", COARSE_P95_MS))]) if lap and a else (HOLD, why or why_a)
        out[4, key] = held((out[4, key][0], out[4, key][1] + "; " + noise), (lap, a))
        # 5. 덜 들어온 사진
        rows = [s for s in shots if value_of(s["key"]) == key]
        want_rows = sum(value_of(k) == key for i in range(len(DETAIL_SPOTS)) for k, _ in detail_steps(i))
        incomplete = sum(not s["complete"] for s in rows)
        verdict = judge([(incomplete == 0, "%d of %d shots incomplete" % (incomplete, len(rows)))])
        if network:
            verdict = (HOLD, "network suspected (망 의심): %s; %s" % (network, verdict[1]))
        elif verdict[0] == PASS and len(rows) != want_rows:
            verdict = (HOLD, "%s; shots are missing (%d of %d)" % (verdict[1], len(rows), want_rows))
        out[5, key] = held(verdict, rows)
    return out


def detail_verdicts(shots, laps, info):
    return (coarse_verdicts if info["set"] == "coarse" else fine_verdicts)(shots, laps, info)


def coarse_decision(verdicts, shots, laps):
    """coarse 묶음의 결정 줄과 함께 적을 한계. 결정은 b 만으로 한다 (c 는 참고)."""
    found = [verdicts[n, "b"][0] for n in range(1, 6)]
    state = FAIL if FAIL in found else HOLD if HOLD in found else PASS
    text = {PASS: "Criterion 1 (사람 판정 필요) decides: adopt 24 if b meets it, stay at 16 if b fails it, undecided (모름, stays 16) if the reviewers could not judge.",
            FAIL: "A criterion failed: stay at 16 (16 유지).", HOLD: "Nothing failed, but the run cannot tell: undecided (모름, stays 16)."}[state]
    return ["DECISION: b (24) %s before the reviewers. %s" % (state, text),
            "  c (32) was measured for reference only and cannot be adopted from this run.",
            "  Write with the result: %s; every arrival has one value only, so the difference between places is mixed in; one drive per value; the first pass of c was not measured." % vram_text(shots, shots + laps),
            "  Still pictures cannot show tiles changing (popping) while driving: if a value is adopted, a person must still check that in a real drive. This PC, this network, this hour. A failed or undecided run is not repeated automatically."]


def detail_decision(shots, laps, info):
    """기준마다 한 줄, 그리고 결정에 무엇이 남았는가."""
    verdicts = detail_verdicts(shots, laps, info)
    coarse = info["set"] == "coarse"
    judged = info["map"] and info["values"] == DETAIL_SETS[info["set"]][0] and (info["size"] == DETAIL_SIZE or not shots)
    out = ["CRITERIA %s%s" % ("2-5 (WD-071 criteria.md, 5th edition)" if coarse else "2-6 (WD-069 criteria.md, 3rd edition)", "" if judged else " -- NOT A VERDICT ON THE MAP: %s. The lines below only show that the tool works." % (
        "this was a rehearsal without the map (연습)" if not info["map"] else "values or size are not %s at 2560x1440" % "/".join("%.0f" % v for v in DETAIL_SETS[info["set"]][0].values())))]
    for (number, key), (verdict, why) in sorted(verdicts.items()):
        out.append("  criterion %d, %s (SSE %s)%s: %-22s %s" % (number, key, "%.0f" % info["values"][key] if info["values"] else "?", " [reference only]" if coarse and key == "c" else "", verdict, why))
    if info["blocked"]:
        return out + ["DECISION: none (결정 없음) -- BLOCKED (막힘): two arrivals in a row hit the limit while more tiles failed. This says nothing about the values; the setting stays 16. The run is not repeated automatically."]
    if coarse and info["map"] and info["arrivals"] and not any(r.get("blank_max") for r in info["arrivals"] + laps):
        out.append("  NOTE: no arrival and no drive ever had a blank tile. Criterion 3 (blank tiles) carries no information (빈 자리 항목은 정보 없음): either this map never leaves blanks or they were not counted.")
    if not judged:
        return out + ["DECISION: none (결정 없음)"]
    if coarse:
        return out + coarse_decision(verdicts, shots, laps)

    def state(keys):
        found = [verdicts[k][0] for k in keys]
        return FAIL if FAIL in found else HOLD if HOLD in found else PASS
    b, c = state([(n, "b") for n in range(1, 7)]), state([(n, "c") for n in (1, 2, 3, 5, 6)])
    first = verdicts[4, "b"][0]
    c = c if first == PASS or c == FAIL else first   # 11 의 첫 통과는 재지 않는다: 더 무거운 b 가 기준 4 를 통과할 때만 채택할 수 있다
    lost = "stay at 16" if FAIL in (b, c) else "stay at 16 if the reviewers did not prefer it, undecided if they could not tell"
    if (b, c) == (PASS, PASS):
        text = "Criterion 1 (사람 판정 필요) decides: 8 if a-b is won, otherwise 11 if a-c is won, otherwise %s." % lost
    elif PASS in (b, c):
        text = "Criterion 1 (사람 판정 필요) decides: %s if its pair is won, otherwise %s." % ("8 (b)" if b == PASS else "11 (c)", lost)
    elif FAIL in (b, c):
        text = "Neither candidate can be adopted and a criterion failed: stay at 16."
    else:
        text = "Nothing failed, but the run cannot tell: undecided (default stays 16)."
    out.append("DECISION: b %s, c %s before the reviewers. %s" % (b, c, text))
    return out + ["  Write with the result: %s; one drive per value, first-load times from two spots per candidate, this PC, this network, this hour; the first pass of c was not measured and c drove right after b2." % vram_text(shots, shots + laps),
                  "  Do not write 'loads as fast as a'. A failed or undecided run is not repeated automatically."]


def detail_report(shots, laps, info):
    """장마다 한 줄, 세 값을 견준 표, 주행 한 줄씩."""
    vram = lambda row: "VRAM %.0f MB" % row["vram"] if row["vram"] is not None else "VRAM ?"   # noqa: E731
    fill = lambda s: "" if not s["fill"] else " | filled to " + " · ".join("%d: %.2f s%s" % (level, seconds, "" if ok else " <-- NOT FILLED") for level, (seconds, ok) in s["fill"].items()) + (   # noqa: E731
        " · blank %d (while loading max %d, mean %.3f) · failed %d (while loading max %d) · failed for now %d (while loading max %d) · without a picture %d" % (s["blank"], s["blank_max"], s["blank_mean"], s["failed"], s["failed_max"], s["retry"], s["retry_max"], s["pictureless"]))
    pair = lambda lap: "" if not lap["pair"] else "".join(" | not filled to SSE %d %.2f%% (share above it %.2f%%)" % ((level,) + v) for level, v in lap["pair"].items()) + "".join(   # noqa: E731
        " | tiles above SSE %d in %.2f%% (share %.2f%%)" % ((level,) + v) for level, v in lap["drive"].items()) + (
        " | blank in %.2f%% (max %d, mean %.3f) · failed max %d (%.4f%%) · without a picture max %d" % (lap["blank"], lap["blank_max"], lap["blank_mean"], lap["failed"], lap["failed_pct"], lap["pictureless"]))
    out = ["  screen: %s | value set: %s" % (info["screen"], info["set"])]
    if info["initial_incomplete"]:
        out.append("  <-- the first tiles were NOT all loaded when the shots began (처음 타일이 덜 들어옴)")
    for r in info["arrivals"]:
        out.append("  arrival %d %-14s %s %s SSE %4.1f | load %5.1f s%s%s | tiles drawn %d · loaded %d" % (r["number"], r["name"], "cold %2d" % r["order"] if r["order"] else "THROWN AWAY", r["key"], r["error"], r["load"],
                                                                                              "" if r["complete"] else " <-- TILES INCOMPLETE (%d%%, limit %.0f s)" % (r["progress"], r["cap"]), fill(r), r["drawn"], r["loaded"]))
    for s in shots:
        out.append("  %02d %-18s %-2s %-6s SSE %4.1f | load after %s %5.1f s%s%s | frame median %6.2f · p95 %6.2f · max %6.2f ms (while loading max %.1f) | tiles drawn %d (leaf %d, unopened %d, coarse %s) · loaded %d · %.0f MB%s | process %.0f MB · %s" % (
            s["number"], s["name"], s["key"], s["view"], s["error"], {"자리": "move ", "값": "value", "시점": "view "}[s["cause"]], s["load"], "" if s["complete"] else " <-- TILES INCOMPLETE (%d%%)" % s["progress"],
            " <-- MAP NOTICE on screen" if s["notice"] else "", s["median"], s["p95"], s["max"], s["load_max"], s["drawn"], s["leaf"], s["unopened"], "?" if s["coarse"] is None else s["coarse"], s["loaded"], s["data"], fill(s), s["process"], vram(s)))
    middle = lambda rows, key: sorted(r[key] for r in rows)[(len(rows) - 1) // 2] if rows else float("nan")   # noqa: E731
    for key in ("a", "b", "c"):
        rows = [s for s in shots if s["key"] == key]
        arrived = [s for s in rows if s["cause"] == "자리"]   # 그 값으로 처음 온 자리 (앞 판이 받아 둔 타일이 없다)
        again = [s for s in shots if s["key"] == key + "2"]
        out.append("  still %s: frame median %.2f ms, p95 %.2f ms, drawn %d, tile data %.0f MB (medians over %d shots) | first load on arrival %s s%s | again %s s | incomplete %d%s" % (
            key, middle(rows, "median"), middle(rows, "p95"), middle(rows, "drawn") if rows else 0, middle(rows, "data"), len(rows), "/".join("%.1f" % s["load"] for s in arrived) or "-",
            "".join(" (to SSE %d: %s s)" % (level, "/".join("%.2f%s" % (s["fill"][level][0], "" if s["fill"][level][1] else "+") for s in arrived)) for level in (24, 32)) if arrived and all(s["fill"] for s in arrived) else "",
            "/".join("%.1f" % s["load"] for s in again) or "-", sum(not s["complete"] for s in rows + again),
            " | blank while loading max %d, mean %.3f | failed max %d" % (max(s["blank_max"] for s in rows + again), sum(s["blank_mean"] for s in rows + again) / len(rows + again), max(s["failed_max"] for s in rows + again)) if rows and all(s["fill"] for s in rows + again) else ""))
    for lap in laps:
        marks = ["segment %d" % lap["segment"]] + ["first pass"] * lap["first"] + ["preparation, not judged"] * (lap["key"].replace("_r", "") == DETAIL_SETS[info["set"]][2]) + ["%d FRAMES NOT MEASURED" % lap["unmeasured"]] * bool(lap["unmeasured"]) + ["repeat of a discarded drive"] * lap["retry"] + ["DISCARDED: a frame over 1 s"] * lap["discarded"] + ["NOT COMPLETED"] * (not lap["done"])
        out.append("  drive %-5s SSE %4.1f | %.0f m in %.1f s | frame median %.2f · p95 %.2f · max %.2f ms | frames with loading %.1f%% | with unrefined tiles %.1f%% (share %.2f%%) | above SSE %.0f %.1f%% (share %.2f%%)%s | drawn max %d (leaf %d, unopened %d) · %.0f MB | process %.0f MB · %s | %s" % (
            lap["key"], lap["error"], lap["meters"], lap["seconds"], lap["median"], lap["p95"], lap["max"], lap["incomplete"], lap["coarse"], lap["coarse_share"], lap["reference"], lap["over"], lap["over_share"], pair(lap), lap["drawn"],
            lap["leaf"], lap["unopened"], lap["data"], lap["process"], vram(lap), ", ".join(marks)))
    return out


def parse_size(text):
    m = re.fullmatch(r"(\d+)x(\d+)", text)
    if not m:
        raise argparse.ArgumentTypeError("expected WIDTHxHEIGHT, e.g. 2560x1440")
    return int(m.group(1)), int(m.group(2))


def summarize(spot):
    """자리 한 줄: 가장자리 거리 · 바깥 바퀴 밖 · 놓기 · 타일 대기."""
    keep = [part.strip() for part in spot["detail"].split("|")]
    picked = [p for p in keep if p.startswith(("가장자리까지", "바깥 바퀴 밖", "놓기", "타일 대기", "노드"))]
    flags = []
    if "다 들어오지 않음" in spot["detail"]:
        flags.append("TILES INCOMPLETE")
    if "붙들어 둠" in spot["detail"]:
        flags.append("PINNED (wheel off the surface on purpose)")
    if "물리 미안정" in spot["detail"]:
        flags.append("NOT SETTLED")
    return "  %02d %-22s %s%s" % (spot["number"], spot["name"], " | ".join(picked), "  <-- " + ", ".join(flags) if flags else "")


def main(argv=None):
    ap = argparse.ArgumentParser(description="Judge a map-spot capture folder (WD-053).")
    ap.add_argument("run_dir")
    ap.add_argument("--log", default=None, help="engine log (default: <run_dir>/capture.log)")
    ap.add_argument("--min-spots", type=int, default=20)
    ap.add_argument("--lane-width-shots", type=int, default=0, help="minimum number of lane-width comparison shots (WD-054)")
    ap.add_argument("--require", nargs="*", default=[], metavar="FILE", help="extra files that must exist in the folder (scenes shot besides the spots)")
    ap.add_argument("--datum", action="store_true", help="judge the vertical datum comparison capture instead (WD-066)")
    ap.add_argument("--contact", action="store_true", help="judge the wheel-contact capture instead: 25 spots, chase + left + right + high right (WD-066)")
    ap.add_argument("--detail", action="store_true", help="judge the map detail (screen-space error) comparison capture instead (WD-069, WD-071)")
    ap.add_argument("--set", choices=sorted(DETAIL_SETS), default=None, help="with --detail: the value set the log must have (fine = 16/8/11, coarse = 16/24/32)")
    ap.add_argument("--size", type=parse_size, default=None, metavar="WxH", help="with --detail: the PNG size the capture must have")
    ap.add_argument("--require-lost-summary", action="store_true", help="fail when the log has no '받지 못한 타일' summary line (for new runs on the real map, WD-074)")
    ap.add_argument("--no-drive", action="store_true", help="with --detail: the run had -WDCaptureDetailNoDrive")
    args = ap.parse_args(argv)
    if args.datum + args.contact + args.detail > 1:
        ap.error("--datum, --contact and --detail are different captures")
    if (args.size or args.no_drive or args.set) and not args.detail:
        ap.error("--size, --set and --no-drive go with --detail")
    log_path = args.log or os.path.join(args.run_dir, "capture.log")
    lanes, spots, shots, contacts, detail = [], [], [], [], []
    if args.datum:
        problems, shots = check_datum(args.run_dir, log_path)
    elif args.contact:
        problems, contacts = check_contact(args.run_dir, log_path)
    elif args.detail:
        problems, details, laps, info = check_detail(args.run_dir, log_path, args.size, not args.no_drive, args.set)
        detail = detail_report(details, laps, info) + detail_decision(details, laps, info) if details or info["map"] else []
    else:
        problems, spots = check(args.run_dir, log_path, args.min_spots, tuple(args.require), args.lane_width_shots, lanes)
    lost_problems, lost_report, lost_last = lost_tiles(args.run_dir, log_path, args.require_lost_summary)
    problems += lost_problems + drive_map_on_google(log_path)
    out = sys.stdout
    try:
        out.reconfigure(encoding="utf-8", errors="replace")   # Windows 콘솔 코드 페이지에서도 한글 줄이 죽지 않게
    except (AttributeError, ValueError):
        pass
    if problems:
        out.write("FAILED: %s\n" % "; ".join(problems))
    elif args.datum:
        out.write("OK: %d spots x (%d cases x %d views + a2 chase), %d PNG files, same camera across cases, tileset load starts unchanged\n" % (
            len(DATUM_SPOTS), len(DATUM_STATES) - 1, len(DATUM_VIEWS), sum(len(shot["files"]) for shot in shots)))
    elif args.contact:
        out.write("OK: %d spots x %d views (chase, left, right, rhigh), %d PNG files, default settings, car standing on 4 wheels (spot 24 pinned), mirrored side cameras, tileset load starts unchanged\n" % (CONTACT_SPOTS, len(CONTACT_VIEWS), len(contacts)))
    elif args.detail:
        out.write("OK: %d spots, %d PNG files, %s%d short drives, same camera across cases, tileset load starts unchanged (= no extra root request)\n" % (len(DETAIL_SPOTS), len(details), "%d arrivals without a picture, " % len(info["arrivals"]) if info["arrivals"] else "", len(laps)))
    else:
        out.write("OK: %d spots, %d PNG files%s%s, tileset load starts unchanged\n" % (len(spots), len(spots) * 2, " + %d lane-width shots" % len(lanes) if lanes else "",
                                                                                     " + %d extra" % len(args.require) if args.require else ""))
    for line in lost_report + detail:
        out.write(line + "\n")
    for spot in spots:
        out.write(summarize(spot) + "\n")
    for shot in shots:
        out.write("  %02d %-18s %s | %s | %s%s\n" % (shot["number"], shot["name"], shot["key"], shot["state"], shot["waits"], "  <-- TILES INCOMPLETE" if "다 들어오지 않음" in shot["waits"] else ""))
    for shot in contacts:
        out.write("  %02d %-22s %-5s %s | %s%s\n" % (shot["number"], shot["name"], shot["view"], shot["state"], shot["waits"], "  <-- TILES INCOMPLETE" if "다 들어오지 않음" in shot["waits"] else ""))
    for lane in lanes:
        picked = [p.strip() for p in lane["detail"].split("|") if p.strip().startswith(("차로 ", "가장자리까지", "바깥 바퀴 밖"))]
        out.write("  %02d %-22s lane width %s m | %s\n" % (lane["number"], lane["name"], lane["width"], " | ".join(picked)))
    for line in lost_last:   # 래퍼의 결과 줄 바로 앞에 오게 맨 끝에
        out.write(line + "\n")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
