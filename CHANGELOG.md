# CHANGELOG

형식: [Keep a Changelog](https://keepachangelog.com/ko/1.1.0/) 을 따릅니다.

## [Unreleased]

> 2026-12-23 저녁 복구: `96f51e3`(WD-030 문서 커밋)의 스크립트 오류로 이 파일이 비워진 채 하루가 지났다. `7c7577a` 판에서 되살리고, 그 사이 병합된 WD-029~044 를 아래에 한꺼번에 적었다(상세는 `docs/management/DEVELOPMENT_RESULTS.md`).

### 추가 — WD-071 더 거친 세밀도 24 · 32 의 비교 준비 (2026-12-25)
- 세밀도 비교 캡처의 값을 묶음 이름으로 고른다: `fine`(16 · 8 · 11, 기본, WD-069 그대로)과 `coarse`(16 · 24 · 32). `win-capture-detail.bat [rehearsal|map] [fine|coarse]`, Mac 은 `WD_CAPTURE_DETAIL_SET=coarse`, 게임 인자는 `-WDCaptureDetailSet=`. 숫자를 직접 주던 `-WDCaptureDetailValues` 는 거부한다. 판정과 눈가림 사본의 `--set` 도 같은 이름이고 로그의 묶음과 다르면 실패한다.
- 값과 무관한 두 문턱 24 · 32 를 늘 함께 잰다: 정지 장면은 그 문턱을 넘는 타일이 없어질 때까지의 시간("채워짐"), 주행은 넘는 타일을 그린 프레임 비율과 평균 비율. 값마다 자기 목표로 재면 거친 값이 저절로 이기기 때문이다. 프레임 시간을 재는 2초 동안에는 타일을 세지 않는다.
- `coarse` 의 구간 1 은 16(준비) → 24 → 16 → 32 로 달린다. `fine` 의 순서와 판정은 그대로다.
- `check_spot_capture.py --detail` 이 `coarse` 의 채택 기준 2 ~ 5 를 통과 / 실패 / 보류로 적는다(기준 1 은 사람 판정). 32 의 첫 통과는 재지 않고 24 의 결과를 따른다.
- **실제 지도의 비교는 아직 돌리지 않았다.** 게임의 기본값은 16 그대로다. `coarse` 는 Windows 미검증이다.

### 추가 — WD-070 실제 지도를 매끄럽게 켜기 (2026-12-25)
- **더블클릭으로 실제 지도**: `Scripts\PLAY_REAL_MAP.bat`(`win-play-map.bat map` 을 부르기만 한다). 끝난 뒤 창이 닫히지 않는다. 명령 프롬프트(cmd)·SSH·다른 배치에서 `win-play-map.bat` 을 부르면 기다리지 않고, PowerShell 에서 치면 기다린다(`--pause` / `--no-pause`, `WD_PLAY_MAP_PAUSE=1|0` 으로 직접 정한다). 확인 질문과 종료 코드는 그대로다.
- 어떻게 끝나든 마지막에 `==> 무슨 일. NEXT: 다음에 할 일.` 이 남는다(정상으로 달린 뒤에는 보낼 `share` 폴더의 경로). 사람이 보는 콘솔이면 바로 아래에 같은 뜻의 한국어 한 줄이 더 나오고, 파이프·파일로 받으면 영어(ASCII)만 나온다.
- 지도 서버가 오류로 **답한** 때(429·404·5xx)에는 다시 켜라고 하지 않는다. 429 는 요청 한도라고 말한다. 인터넷을 확인하라는 말은 답이 없을 때만 한다. 모르는 옵션은 종료 코드 1 이다(2 는 "토큰 없음").
- 실제 지도로 시작했지만 지도가 다 들어왔다는 기록이 없는 실행은 "달렸다" 대신 "지도가 다 들어오기 전에 끝났다" 고 말하고 `summary.txt` 에 `map tiles: not reported as arrived` 를 남긴다(종료 코드는 그대로. 이 로그가 없는 예전 패키지는 예전 문구).
- **지도가 들어오는 동안의 안내**: 실제 지도에서 "지도를 불러오는 중입니다 · 잠시 기다려 주세요" 가 루트 줄 아래의 주황 안내 줄에 뜨고, 차 주변의 타일이 보이거나 지금 시점의 타일을 거의 다(로드율 99%) 받으면 사라진다. 그 뒤로는 다시 뜨지 않는다. 진행률은 보이지 않는다. 20초(`[WorldDrive.World] MapLoadNoResponseSeconds`) 동안 아무것도 오지 않으면 "지도 서버의 응답이 없습니다 · 인터넷 연결을 확인하고 게임을 다시 켜세요" 로 바뀐다. 길 끝 경고만 이보다 먼저고, 회전·막힘 안내는 지도가 보인 뒤에 나온다. 떠 있는 동안에는 대기 줄의 "출발하면 시간이 시작됩니다" 를 뺀다(그때 출발하면 시계는 평소처럼 간다). 차를 묶거나 연습 코스로 바꾸지 않는다. 연습 코스에서는 뜨지 않는다.
- 안내서(`docs/FIRST_DRIVE.md` 첫 쪽, `README_PLAY.txt`)를 더블클릭 기준으로 고치고, 뭉개진 건물·나무를 "지도 데이터의 한계" 라고 단정하던 것을 "얼마나 세밀하게 받을지 비교하는 중" 으로 고쳤다.
- 오프라인 캡처에 장면 37·38 을 더했다(타일 상태는 시험이 만들어 넣은 것이다). 배치 파일은 Mac 에서 글자만 검사했다 — **더블클릭과 창이 남는 것은 Windows 미검증, 두 안내는 실제 지도 미검증이다.**

### 추가 — WD-069 지도 세밀도 설정과 비교 캡처 (2026-12-25)
- 실제 지도의 세밀도(타일의 화면 오차)와 타일 캐시 크기를 설정으로 뺐다: `Config/DefaultGame.ini` `[WorldDrive.World] TileScreenSpaceError=16`, `TileCacheMB=256`. 둘 다 플러그인의 기본값이라 **화면은 지금까지와 같다**. 범위 밖(화면 오차 2 ~ 64, 캐시 64 ~ 4096 MB)이면 기본값으로 돌아가고 경고를 남긴다. 실제로 걸린 값은 시작 로그의 "지도 세밀도:" 줄. 한 번만 바꾸기: 실행 인자 `-WDTileScreenSpaceError=8 -WDTileCacheMB=512`.
- 비교 캡처 `win-capture-detail.bat map`(Windows) · `mac-capture.sh cesium-detail`: 화면 오차 16 · 8 · 11(`-WDCaptureDetailValues=16,8,11`)을 한 세션에서 견준다. 여섯 자리 × 추적·운전자 시점 + 16·8 가운데 먼저 찍은 값을 한 번 더 = 42장. 이어서 구간 1 을 8(준비) → 16 → 8 → 11 로 800 m 씩, 이 세션에서 안 간 길을 8(첫 통과) → 16(첫 통과)으로 400 m 씩 달린다. 장·주행마다 로드 시간, 프레임 시간, 타일 수(트리의 끝 · 아직 안 펼친 것 따로), 메모리(GPU 메모리는 엔진이 내주면. 아니면 "VRAM 미확인")가 로그에 남는다. 값을 바꿔도 타일셋을 다시 만들지 않아 Google 루트 요청은 1회다(플러그인 소스와 네트워크 없는 타원체 타일셋 시험으로 확인. 실제 지도로는 미검증).
- 지도 요청을 헛되이 쓰지 않게: 크기 · 값 · 출력 폴더 인자가 틀리면 맵을 열기 전에 끝낸다. 자리 하나·주행 하나의 실패로는 멈추지 않고, 1초 넘는 프레임이 있는 주행은 폐기로 적고 한 번만 다시 달린다. 처음 타일이 300초 안에 다 들어오지 않아도 적고 계속하고, 화면에 나온 타일이 하나도 없으면(망 장애) 전체를 멈춘다. `win-capture-detail.bat` 은 인자 없이 돌리면 네트워크 없는 연습이다.
- 판정 `check_spot_capture.py --detail` 이 채택 기준 2 ~ 6 을 값마다 통과 / 실패 / 보류로 적는다(기준 1 은 사람 판정). 실패는 "16 유지", 보류뿐이면 "모름" 으로 나눠 적고, 망이 의심되거나 화면 오차를 잴 수 없던 프레임이 있으면 그 기준을 보류한다. 이름을 가린 사본 `blind_datum_capture.py --detail` 은 16-8, 16-11 두 묶음으로 만들고 한 사람에게 한 묶음만 준다. 쓸 수 있는 자리가 5곳보다 적은 묶음은 알린다.
- 받는 타일의 세밀도는 출력 해상도에 달렸다(1280x720 의 16 은 2560x1440 의 32 와 같은 기준). 비교는 2560x1440 으로 찍는다.
- 화면 없는 패키지 게임은 타일의 그림을 만들 수 없어(엔진의 제한) 시험 둘이 그 부분을 건너뛰고 이름과 까닭을 적는다. 같은 내용은 에디터 실행이 끝까지 확인한다. 판정 `check_automation_log.py` 는 패키지 스크립트가 주는 `--packaged-headless` 에서만 이 둘을 받아들인다.
- **결과: 기본값 16 유지 (D-24)**. 실제 지도 1세션(Windows RX 590, 2560x1440)에서 8 과 11 은 로드 시간·타일 자료 크기 기준에서, 8 은 프레임 95%·첫 통과에서도 떨어졌다. 이름을 가린 두 검수자는 여섯 자리 모두에서 차이를 못 찾았고, 픽셀 차이도 같은 값을 두 번 찍은 것과 같은 수준이었다.
- 패키지 게임의 화면 없는 시험에서 타원체 타일을 만들다 죽던 것을 고쳤다(시험 코드). 그 두 시험의 타일 본문은 패키지에서만 건너뛰고 판정이 이름을 따로 찍는다.

### 수정 — WD-068 안내 문구가 할 일을 말하게 (2026-12-24)
- 문구는 모두 제안값이고, 통과·도착·기록·무효 판정과 끝 경고가 켜지는 조건은 그대로다.
- 놓친 체크포인트까지 되돌아갈 거리를 말한다: "체크포인트 3으로 돌아가세요 · 뒤로 120 m". 경로를 따라 잰 거리다. "뒤로" 는 차가 체크포인트를 등지고 있을 때만 붙고(되돌아가는 중에는 "… · 80 m"), 경로 밖이면 거리를 말하지 않는다. "처음부터: Backspace" 는 윗줄 끝으로 옮겼다.
- 체크포인트의 선을 되넘은 뒤 아직 거꾸로 보고 있으면 "돌아서 체크포인트 3을 지나세요" 라고 한다. 정방향으로 돌아서면 보통의 안내로 돌아간다.
- 길 끝 경고가 할 일부터 말한다: "이 길은 여기까지입니다 (지도 범위 끝) · 60 m" → "돌아가세요 · 60 m 앞에서 길이 끝납니다 (지도 범위 끝)". 합법적으로 들어설 수 있는 모든 갈래가 그 안에 끝날 때만 켜지는 경고라, 앞에 교차로가 있어도 맞는 말이다.
- 교차로 안에서 끝 경고를 이어 가는 범위를 경고 거리(100 m)에서 떼어 120 m 로 두고, 데이터의 가장 넓은 교차로(92.4 m)보다 큰지 시험이 본다. 체크포인트를 놓친 채 결승선을 지났을 때의 로그에서 "을(를)" 을 숫자에 맞는 조사로 고쳤다.
- 오프라인 캡처에 장면 36(되돌아온 뒤의 안내)을 더했다. 실제 지도·Windows·사람 주행은 미검증이다.

### 수정 — WD-067 첫 주행의 안내·기록 어긋남 (2026-12-24)
- 한 바퀴에서 체크포인트를 놓치면 윗줄이 "체크포인트 3 놓침 (통과 2/8) · 01:23", 안내 줄이 "체크포인트 3으로 돌아가세요 (처음부터: Backspace)" 가 된다(제안 문구, 조사는 숫자에 맞춘다). 전에는 회전과 결승을 정상 주행처럼 안내했고, 결승 자리에서는 "남은 거리 0 m" 와 "다음: 결승선 · 10 m" 가 함께 뜰 수 있었다(이 조합은 코드로 추론한 것이고, 시험으로는 결승 5 m 앞까지 놓침 안내가 없는 것을 확인했다). 블록을 가로질러 경로의 다른 길에 올라섰을 때도 옛 자리의 안내가 남지 않는다. 통과·완주·기록의 규칙은 그대로다(되돌아가 지나면 이어진다). 주행면 끝 경고는 이 안내보다 먼저다.
- 놓침 안내는 체크포인트의 5 m 앞까지 되돌아오거나 지났을 때 꺼지고, 그 뒤 체크포인트 앞 30 m 안에서 돌아서는 동안에는 "경로의 반대 방향입니다" 라고 하지 않는다(독립 검토 지적: 처음에는 체크포인트 너머 10 m 에서 꺼져, 안내대로 되돌아가는 차에 반대 방향이라고 했다). 놓친 채 결승선을 지나면 "체크포인트 4를 지나지 않아 완주가 아닙니다" 를 한 번 알린다(제안 문구).
- 막다른 길에서 `Backspace` 를 누르면 앞 자리의 끝 경고와 길 이름이 한 틱 남던 것을 고쳤다. 끝 경고는 교차로 안에서 들어간 만큼 줄고, 온 길로 되돌아가는 동안(135° 이상 돌아섬)에만 꺼진다. 큰 각도의 회전에서는 켜져 있고, 후진했다가 다시 나아가거나 길 밖에서 교차로로 돌아오면 되살아난다. 길 이름은 교차로 안에서는 그대로 두고, 길 밖에 1초 넘게 있으면 끝 경고와 함께 사라진다.
- 주행 기록(`drive.csv`): 연습 코스에서 한 바퀴 도중에 `R` 을 누르면 `LAP_VOID` 가 남는다(전에는 `RESET` 뿐). 출발 구역에 놓여 무효가 될 때의 `to_start_m` 은 한 바퀴 길이가 아니라 출발선까지의 실제 앞 거리다. 예전 기록도 요약 도구가 그대로 읽는다(없던 무효를 짐작해 세지는 않는다).
- 오프라인 캡처에 장면 35(놓침 안내)를 더했다. 실제 지도·Windows·사람 주행은 미검증이다.

### 수정 — WD-066 수직 기준 보정: 화면의 지도를 0.68 m 올림 (2026-12-24)
- 우리 높이(NAVD88 + GEOID18)는 NAD83 타원체고인데 WGS84 값으로 Cesium 에 넘기고 있었다. 이 자리에서 NAD83 이 0.68 m 커서 차가 화면의 노면보다 그만큼 높게 섰다. 이제 Cesium 에 넘기는 원점 높이에서만 0.68 m 를 뺀다(출처: EPSG:8970·7807 의 공개 계수. 타일이나 사진에서 잰 값이 아니다). 주행면·예전 한 길(v1)·물리·시작·복귀 자리는 그대로다. 남는 높이 차는 원인 미확인이라 **차가 떠 보이는 것이 다 풀리지는 않는다**.
- 끄기: `Config/DefaultGame.ini` `[WorldDrive.World] VerticalDatumCorrection=False`. 시작 로그에 "수직 기준 보정:" 줄이 나온다.
- 비교 캡처 `mac-capture.sh cesium-datum` (`-WDCaptureDatum`): 여섯 자리 × 추적·위·바퀴 높이의 옆 × 네 판(지금 / 보정만 / 보정 + 지금 데칼 / 보정 + 약한 데칼) + "지금" 을 자리마다 한 번 더(추적만, 순서의 영향), 78장. 추적 카메라가 정착한 뒤에만 찍고 판끼리 카메라가 다르면 실패한다. 판정은 `check_spot_capture.py --datum`, 판 이름을 가린 사본은 `Scripts/Dev/blind_datum_capture.py`, 지도 없는 화면 연습은 `mac-capture.sh datum-rehearsal`. 보정을 켜고 꺼도 타일셋이 다시 만들어지지 않는 것을 네트워크 없는 타일셋으로 확인하는 시험을 더했다.
- **실제 지도에서 차 밑 접지 그림자 데칼을 기본으로 끈다**(연습 코스는 그대로 보인다). 실제 지도 비교 캡처 78장을 판 이름을 가리고 검수했더니 여섯 자리 모두 보정을 끈 판이 가장 떠 보였고, 보정으로 노면이 가까워지자 데칼(세기 0.9 · 깊이 120 cm)이 20 · 24 자리에서 검은 얼룩으로 보였다. 세기 0.5 는 끈 것과 거의 구별되지 않았다(검수자 1명). 반례: 18번 자리는 0.9 · 120 이 근소하게 나았다. 다시 켜기: `Config/DefaultGame.ini` `[WorldDrive.MapLook] ContactShadowEnabled=True` (예전 값 0.9 · 120 으로 보인다).
- 접지 확인 캡처 `mac-capture.sh cesium-contact` (`-WDCaptureContact`): 게임의 기본 설정 그대로 자리 캡처의 25곳을 추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위에서 100장. 바퀴가 화면의 노면에 묻히는 자리를 눈으로 찾으려는 것이다. 한 장마다 로그 줄이 바로 남아 도중에 멈춰도 앞의 기록이 있다. 판정 `check_spot_capture.py --contact`(차가 제대로 서지 않은 자리도 실패로 끝낸다. 붙들어 둔 24번은 뺀다), 지도 없는 연습 `mac-capture.sh contact-rehearsal`.
- 자리 캡처(`cesium-spots`)와 주행 캡처의 복귀 자리 장면도 추적 카메라가 정착한 뒤에 찍는다. 전에는 카메라가 덜 돌아온 채 찍힐 수 있었다.
- 25곳의 묻힘 여부, 데칼을 끈 기본 설정의 실제 지도 화면, 사람 주행은 미검증이다.

### 추가 — WD-065 차가 막혔을 때의 안내와 기록 (2026-12-24)
- 액셀을 밟는데 4초 동안 차가 거의 움직이지 않으면 루트 줄 아래에 "차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다" 가 뜬다. 되돌려진 뒤 같은 자리에서 또 막히거나 `R` 이 놓을 자리를 찾지 못했으면 `Backspace`(출발선으로)를 말한다. 연습 코스에서는 `R` 이 제자리에서 세우기만 하므로 `Backspace`(출발선으로)를 말한다. 휠로 운전 중이면 "키보드 R" 이라고 한다. 페달을 톡톡 밟거나 `W`·`S` 를 번갈아 밟아도(틈 1.5초 안) 이어 센다. 움직이거나 `R` 을 누르면 바로 사라진다. **게임이 스스로 차를 되돌리지는 않는다.** 문구와 문턱(`Config/DefaultGame.ini` `[WorldDrive.StuckNotice]`)은 모두 사람 주행 전의 제안값이다.
- 주행 기록(`drive.csv`)에 `STUCK` 사건(접지 바퀴 수, 기어, 높이, 기울기, 차에 닿아 있던 것의 이름)과 `START` 의 `surface=network|v1|none` 을 더했다. 요약 도구가 막힌 자리를 길 이름과 함께 한 줄로 말하고, `surface=` 가 있으면 그것으로 도로망 주행을 가른다. 예전 기록도 그대로 읽는다.
- 오프라인 캡처에 장면 34(막힘 안내)를 더했다. 실제 지도·Windows·사람 주행은 미검증이다.

### 추가 — WD-064 실제 지도의 시작을 실제 높이에서 보는 오프라인 시험 (2026-12-24)
- 실제 지도에서 차가 보이지 않는 판에 끼던 결함(WD-063)과 같은 종류를 지도·토큰 없이 잡는 시험 넷을 더했다: 길 위에 막는 것이 없는지 주행면 전체를 훑고(`WorldDrive.World.RealMapClearance`), 연습 코스가 충돌도 화면도 남지 않는지 보고(`…RealMapTrackGone`), 게임의 시작 순서 그대로 시작해 실제 높이에서 달리고(`WorldDrive.Functional.RealMap.StartAndDrive`), 노면 0 ~ 3 m 인 자리에서 길을 벗어나 복귀한다(`…OffRoadRecovery`). WD-063 앞의 코드에서는 넷 다 실패한다. 시험마다 끝에서 맵을 다시 열어 되돌린다.
- 이를 위해 게임 모드의 실제 지도 시작에서 지도 요청 앞의 준비와 차 놓기를 함수로 떼어 냈다(`PrepareRealMapGround` · `PlaceVehiclesOnRealMapStart`, 순서와 동작은 그대로).
- 열린 과제에서 결승 앞의 마지막 체크포인트를 도로 복귀로 조금(30 m 안) 넘겨 놓인 주행이 최고 기록에서 빠지던 것을 고쳤다. 결승을 그렇게 넘은 주행만 뺀다.
- 주행 캡처의 멈춤 진단: 달리는 동안에는 값만 모으고 멈췄을 때 글자로 만든다. 차 위로도 한 번 쏘고, 다시 달리면 기록을 지운다.

### 수정 — WD-063 실제 지도에서 차가 보이지 않는 판에 끼던 것 (2026-12-24)
- 숨긴 연습 코스 바닥의 충돌이 제자리에 남아, Ocean Ave 남쪽 등 낮은 길에서 차가 그 밑에 끼어 멈췄다. 이제 실제로 60 m 아래로 내려간다. 같은 판 때문에 길을 벗어나도 복귀하지 않던 구간도 정상으로 복귀한다(한 바퀴 과제는 규칙대로 무효).

### 추가 — WD-062 열린 과제 "Ocean Ave 끝까지" (2026-12-24)
- 다운타운 블록에 출발선으로 돌아오지 않는 첫 과제를 더했다: Pico Blvd 앞에서 Ocean Ave 를 따라 북쪽 끝까지 약 2.7 km, 회전 없음. 나무 덩어리에 덮인 2nd St·4th St 를 지나지 않는다. 한 바퀴 A·B 의 정의·체크포인트·기록 키는 그대로다. 기본 과제도 A 그대로다.
- `Enter`(와 메뉴의 "다음 과제")가 A → B → Ocean Ave 끝까지 → 자유 주행 → A 로 돈다. 자유 주행의 `Backspace` 는 마지막으로 골랐던 과제의 출발선으로 간다.
- 이 과제에서는 도로로 복귀해도 무효가 아니라 이어서 달리고 횟수가 도착 화면에 나온다. 옆길로 돌아 체크포인트를 건너뛰었거나 차가 30 m 넘게 앞쪽으로 옮겨진 주행은 도착은 하되 최고 기록에 넣지 않고, 그때와 도착 화면에서 까닭을 말한다(제안 문구).
- 마지막 안내는 "다음: 도착 지점 · N m" 다(제안 문구). 도착 지점이 주행면의 끝보다 앞에 있는 동안은 도착 안내가 끝 경고보다 먼저이고, 지나면 끝 경고가 다시 가장 먼저다.
- 도착한 뒤 계속 달리면 "멈추세요 · 길 끝까지 N m" 를 도착 직후부터 보인다(제안 문구). 옆길을 세지 않은 곧은 거리다.
- 자유 주행의 `Backspace` 알림이 `"다운타운 한 바퀴 B" 출발선으로 돌아왔습니다 (자유 주행)` 처럼 과제 이름을 따옴표로 감싼다. 과제 바꿈의 자유 주행 설명도 같다.
- 과제 정의 형식에 `kind: point_to_point` 와 `end_station_m` 을 더했다. 주행 기록(`drive.csv`)에 `RUN_START`·`CHECKPOINT_MISSED` 사건과, 기록에 넣지 않는 도착의 까닭(`ARRIVED … excluded=missed|moved|rolling|start`)을 더했고 요약 도구가 읽는다.
- 주행 캡처가 회전이 없는 과제를 고르게 나눈 12곳에서 찍는다(`-WDCaptureDriveDrill=ocean.northbound`). 오프라인 캡처에 장면 32·33 을 더했다.
- 실제 지도 화면·Windows·사람 주행은 미검증이다.

### 추가 — WD-060 첫 실제 지도 주행의 자료 (2026-12-24)
- 주행 요약(`Scripts/Dev/summarize_drive_log.py`)이 다운타운 블록 도로망의 기록에서 길 이름으로 말한다: 길마다의 시간·거리·속도와 지나간 순서, 길을 벗어난 시간·멈춘 시간, 차가 되돌려진 자리(저절로 / `R`, 가까운 교차로, 직전 속도, 놓인 길), 과제마다의 시도(도착·무효·연습 바퀴), `M` 표시의 자리. 길 이름은 기록된 위치를 도로망에 맞춰 낸다. 연습 코스·예전 한 길(v1)의 기록에는 내지 않고, 어느 지도인지 표시가 없는 기록은 까닭을 적는다.
- `win-play-map.bat` 의 `share` 폴더에 한국어 요약 `drive-summary.txt` 가 더해진다. `share` 안의 `drive*.csv` 만 읽어 만들고 게임 로그는 옮기지 않는다. 만들지 못해도 실행 결과는 그대로다. Windows 미검증.
- `docs/FIRST_DRIVE.md` 맨 위에 "10분 한 쪽"(순서, 키, 물어볼 것 다섯 가지, 미리 알릴 것)을 두었다.
- 확인은 합성 기록과 예전 연습 코스 기록으로 했다. 도로망을 실제로 달린 `drive.csv` 는 아직 없다.

### 추가 — WD-059 두 번째 고리 과제 B (2026-12-24)
- 다운타운 블록에 과제 "다운타운 한 바퀴 B" 를 더했다: Ocean Ave → Broadway → 4th St → Wilshire Blvd, 좌회전 네 번, 약 2 km. 기록은 A 와 따로 남고, A 의 경로·체크포인트·기록 키는 그대로다. 기본 과제도 A 그대로다.
- `Enter`(와 일시정지 메뉴의 "다음 과제")가 A → B → 자유 주행 → A 로 돈다. 한 바퀴로 바꾸면 차가 그 과제의 출발선에 선다. 자유 주행의 `Backspace` 는 마지막으로 골랐던 한 바퀴의 출발선으로 간다.
- 달리며 시작한 연습 바퀴 동안 윗줄이 "연습 바퀴 · 남은 거리 …" 로 시작한다. 시작 알림의 끝은 "(기록하려면 Backspace)" 로 바꿨다(제안 문구). 연습 코스의 한 바퀴도 같다.
- 주행 캡처가 과제를 고를 수 있다(`-WDCaptureDriveDrill=`, `mac-capture.sh drive-rehearsal downtown.loop.b`). 오프라인 캡처에 장면 31(좌회전 안내)을 더했다.
- 실제 지도에서 시험 운전자가 B 를 완주했다(체크포인트 11/11, 복귀 0회). 4th St 구간(한 바퀴의 약 30%)은 나무 덩어리가 길 위까지 덮어 차선이 잘 보이지 않는다 — A 의 2nd St 보다 낫지 않다. 나머지 길은 앞이 트여 있다. 사람이 달린 적은 없다.

### 수정 — WD-058 무효가 된 바퀴의 안내 (2026-12-24)
- 한 바퀴 과제를 달리다가 도로로 복귀하면(자동·R) 안내가 출발 직후의 값("1.3 km — 출발하면 시간이 시작됩니다")으로 돌아가던 것: 바퀴는 지금처럼 무효이지만, 남은 거리·회전 안내·경로 이탈·반대 방향 안내가 지금 자리에서 이어진다.
- 무효인 동안 윗줄이 시계 대신 "이번 바퀴 무효 · 출발선까지 330 m · 지나면 연습 바퀴 시작" 을 보인다(제안 문구). 다음 체크포인트 기둥은 출발선에 선다.
- 출발선을 정방향으로 지나면 Backspace 없이 새 바퀴가 시작되고 시계가 돈다. 달리면서 시작한 바퀴라 **시간은 재지만 최고 기록에는 넣지 않는다**(정지 출발 기록과 섞이지 않게) — 시작할 때와 도착 화면에서 그렇게 말한다. 기록하려면 Backspace 로 출발한다.
- 주행 기록(`drive.csv`)에 `LAP_VOID`·`LAP_START` 사건을 더했다. 한 바퀴 과제에서 도로로 복귀하면 `RECOVERY` 가 남지 않던 것도 고쳤다(이제 과제·상태와 무관하게 복귀마다 남고, `count` 는 그 기록 안의 누적이다).
- 연습 코스의 한 바퀴도 같은 규칙이다. 정지 출발의 완주·기록 판정, 체크포인트, 기록 키는 그대로다.

### 수정 — WD-057 계기판·안내 줄의 작은 어긋남 (2026-12-24)
- 달리는 중 변속 순간에 기어 칸이 "N" 으로 깜박이던 것: 변속 중에는 넣고 있는 단을 보인다. 실제 중립·후진 표시와 변속 자체, 주행 기록의 기어 값은 그대로다.
- 한 바퀴 과제의 회전 안내가 교차로 안에서 비거나 다음 회전을 앞질러 말하던 것: 교차로 안에서는 하고 있는 회전("Wilshire Blvd 로 우회전" — 제안 문구)을 보이고, 새 길에 올라서 길 이름이 바뀔 때 다음 안내로 넘어간다.
- 결승 직전 "남은 거리 0 m" 와 "결승선 · 10 m" 가 함께 뜨던 것: 달리는 중의 남은 거리도 가장 작은 값을 10 m 로 맞췄다(연습 코스·v1 의 루트 줄도 같다).
- `Scripts\win-play-map.bat` 머리말의 검증 상태를 사실대로 고쳤다(오프라인 경로만 SSH 로 확인, 창과 실제 지도 모드는 미검증).

### 수정 — WD-056 차를 반대 차로에 놓던 길 (2026-12-24)
- WD-054 가 Wilshire Blvd 등 "한 방향 1차로, 반대 방향 2차로 이상" 인 길에서 차를 중앙선 왼쪽(반대 차로)에 놓았다. 반대 차로가 될 수 있는 자리는 쓰지 않도록 규칙을 고쳤다(20개 방향). 실제 지도에서 Wilshire 의 복귀 자리 두 곳을 다시 확인했다.

### 변경 — WD-054 차를 놓는 차로 (2026-12-24)
- 도로망에서 차를 놓는 자리(시작·복귀)를 방향별 차로 수와 회전 전용 차로로 계산한다. 보이지 않는 충돌면은 그대로다. 실제 지도에서 바깥 차로의 차가 차도 밖으로 보이던 곳 대부분이 차로 안으로 들어왔다. 일부 길(Pico Blvd 등)에서는 차가 중앙선 쪽으로 붙는다(KI-51, 미해결). 설정 `[WorldDrive.Guidance] LaneWidthM`(기본 3.5).
- 한 바퀴 A 의 시작 자리가 한 차로 안쪽으로 옮겨졌다. 루트·체크포인트·기록은 그대로.

### 변경 — WD-052 실제 지도의 기본 주행면 (2026-12-24)
- **실제 지도로 시작하면 이제 다운타운 블록 도로망(9.46 km)에서 시작한다.** 예전 Ocean Ave 한 길은 `?RoadSurface=v1`(실행 스크립트는 `v1` 인자). 기본값은 `Config/DefaultGame.ini [WorldDrive.World] RoadSurface=`. 도로망 데이터 준비에 실패하면 한 길로 떨어지지 않고 연습 코스로 대체하며 사유를 표시한다.
- `Scripts\win-play-map.bat`: 인자 없음 = 새 도로망, `v1` = 한 길, `offline` = 연습 코스. 이 변경 이전에 만든 패키지는 실제 지도 실행이 거부된다(다시 패키징).

### 수정 — WD-050 차로가 줄어드는 곳의 주행면 (2026-12-24)
- 도로망 주행면에서 차로 수가 줄어드는 이음과 갈림에, 넓은 쪽 가장자리를 30 m 유지한 뒤 좁히는 "차로 이음" 을 넣었다. 바깥 차로를 지키며 달려도 보이지 않는 면 밖으로 떨어지지 않는다.

### 변경 — WD-051 실제 지도 화면 2차 (2026-12-24)
- 오른쪽 위 출처 표시(OSM·USGS)에 어두운 바탕 판을 깔아 어떤 배경에서도 읽히게 했다. 실제 지도 조명 프리셋 v2: 타일이 드리우는 그림자를 끄고, 그늘을 채우는 빛과 색 보정을 중성으로(건물의 푸른 기 해소). 콘솔 `WorldDrive.MapLook off|on|v1|v2`. 값은 제안값.

### 추가 — WD-048 도로망 위 안내와 한 바퀴 과제 (2026-12-24)
- 새 주행면(`?RoadSurface=santa_monica_surface`)으로 시작하면: 왼쪽 위에 "맵: 실제 지도 · 산타모니카 다운타운 블록" 과 지금 달리는 길 이름·방위, 주행면 끝 100 m 앞 경고, 복귀 안내, 그리고 "다운타운 한 바퀴 A"(Ocean Ave → Wilshire Blvd → 2nd St → Broadway, 약 1.5 km — 회전 안내 한 줄과 최고 기록). Enter 로 자유 주행과 오간다. 안내 거리·문구는 제안값.

### 추가 — WD-047 새 주행면 통합 검증 (2026-12-24)
- 시험 전용 자동 운전자로 다운타운 블록의 고리 8개와 교차로를 실제 차량으로 달리는 통합 시험. 새 주행면에서 차가 가장자리에 걸쳐 멈추면 3초 뒤 복귀한다(이전에는 복귀가 일어나지 않았다 — 수치는 초기값).

### 추가 — WD-049 실제 지도 화면 프리셋과 실행 스크립트 (2026-12-23)
- 실제 지도로 시작했을 때만 해를 높이고 그림자·대비를 낮추는 조명 프리셋(`[WorldDrive.MapLook]`, 제안값). 연습 코스 화면은 그대로.
- `Scripts\win-play-map.bat [map|network|offline]`: 저장소의 토큰을 그 실행에만 넘겨 패키지를 띄운다. 요청 폭주 차단기 이전의 옛 패키지는 토큰을 읽기 전에 거부한다(패키지 안전 표식 `worlddrive-map-safe.txt`).

### 추가 — WD-046 새 주행면 런타임 (2026-12-23)
- 게임이 도로망 주행면 파일을 읽어 충돌면으로 올린다: `?RoadSurface=santa_monica_surface` 또는 `[WorldDrive.World] RoadSurface=`(기본은 꺼짐 — 지금의 Ocean Ave 한 길 방식 그대로). 새 면에서는 자유 주행만(루트·과제·기록 없음), 도로 이탈 복귀가 새 면을 본다. 읽기에 실패하면 연습 코스로 대체하고 사유를 표시한다.

### 추가 — WD-045 도로망 전체 주행면 (2026-12-23)
- `Content/WorldData/Roads/santa_monica_surface.json`: 다운타운 블록 9.46 km 를 겹침 없는 한 장의 삼각망으로(정점 6,212·삼각형 7,228, ODbL). 교차로는 통과 도로의 종단 형상을 따른다(D-17, 횡단 기울기 상한 1% — D-18). 게임은 아직 읽지 않는다(WD-046).

### 수정 — WD-043 출처 표시를 가리지 않는 HUD 배치 (2026-12-23)
- 실제 지도에서 위 가운데 안내 판이 오른쪽 위 OSM·USGS 출처 표시에 닿던 것을 고쳤다(처음 뜨는 프레임·창 크기 변경 직후 포함). 실제 지도에서는 키캡·계기를 크레딧 줄 위로 올린다. 정지선 흰 선을 90 cm 로 굵게(판정선 불변).

### 추가 — WD-044 도로망 주행면 형식과 난제 교차로 (2026-12-23)
- 주행면 데이터 형식 `worlddrive-road-surface-v1` 과 생성 도구 첫 판(`Scripts/Data/road_surface.py` 등), 난제 교차로 여섯 형태의 고정 표본(`Data/Roads/SurfaceCases/`)과 기하 시험. 게임은 아직 읽지 않는다. 설계 결정 D-16·D-17.

### 추가 — WD-042 다운타운 블록 도로 데이터 (2026-12-23)
- 도로망 그래프 v2(`Content/WorldData/Roads/santa_monica_network.json`: 노드 124·엣지 132·9.46 km·고리 9), 요청 수 상한이 있는 받기 도구. 게임은 아직 읽지 않는다.

### 추가 — WD-041 정지선 표식 · WD-037 일시정지 메뉴 · WD-035 운전 과제 (2026-12-23)
- 과제 세 가지(직선·한 바퀴·정지선 정지)와 최고 기록(`drill-best-v2.tsv`), 정지선·문·접근 표지와 결과 문구, 일시정지 메뉴(계속·다시 시작·다음 과제·조작 방법·끝내기).

### 추가 — WD-038 실제 지도 요청 폭주 차단기 · 수정 — WD-034 패키지에 Cesium 콘텐츠 쿡 (2026-12-23)
- 패키지에서 지도 플러그인 콘텐츠가 빠져 타일셋 로드가 되풀이되던 결함 수정. 사전 점검 + 60초 5회/합계 20회 차단. `Scripts/win-map-check.bat`.

### 변경 — WD-032·033·036·040 그래픽 개편 1~4차 (2026-12-23)
- 빛·하늘·구름·안개·후처리와 품질 3단계(`-WDGraphics=`), 노면·차선·연석·방호벽·주변 지형·나무·피트 건물, 차량 도장·유리·후미등, CC0 에셋 9종(`Art/ThirdParty/MANIFEST.md`). 충돌 모양·마찰·차량 물리는 바꾸지 않았다.

### 추가 — WD-031 도로망 1단계 데이터 · WD-030 계기판 HUD · WD-029·039 캡처 장면과 화면 검수 (2026-12-23)
- 도로망 그래프 도구와 계획(`docs/ROAD_NETWORK_PLAN.md`), 계기판·도착 화면·맵 표시와 대체 사유, 캡처 24장과 검수 절차(`docs/management/SCREEN_REVIEW.md`).

### 수정 — WD-028 바퀴 방향 (2026-12-23, `2c36a85`)
- 차량의 보이는 바퀴 넷이 원반처럼 누워 있던 것을 세우고 림이 바깥을 보게 했다(CEO 직접 주행에서 발견). 방향을 잡는 자동 시험과 옆모습 캡처 추가.

### 추가 — WD-027 패키지용 안내 (2026-12-23, `2895ea9`)
- Windows 패키지에 `README_PLAY.txt`(실행·조작·끝내기·피드백 방법)와 `collect-feedback.bat`(주행 기록·로그·빌드 표시를 zip 으로) 포함

### 추가 — WD-026 최고 기록 (2026-12-23, `41ee49c`)
- 드라이브 루트에 도착하면 지난 최고 기록과의 차이를 보여 준다 ("첫 기록 13.6초", "최고 기록 13.6초 대비 -0.3초 · 새 기록"). 같은 루트·같은 차량 설정끼리, 출발 지점에서 시작한 주행만
- 사람이 띄운 실행은 `Saved/Records/route-best.tsv` 에 저장 (지우려면 `.bak` 과 함께)
### 변경 — WD-026
- 도착 패널을 어두운 상자 안으로, 걸린 시간을 소수 한 자리까지

### 변경 — WD-025 읽히는 화면 (2026-12-23, `decc4d6`)
- HUD 조작 안내를 더 큰 글자와 어두운 상자로, 키보드일 때 휠 상태를 적지 않음, 페달 막대 라벨이 막대와 겹치지 않게
- 일시정지 상자 맨 위에 계속하기·다시 시작·게임 끝내기(Windows Alt+F4, Mac Cmd+Q), 맨 아래에 빌드 표시
- 카메라를 바꾸면 화면에 2초 알림
### 추가 — WD-025 빌드 표시
- 패키지된 게임이 어느 빌드인지 시작 로그·주행 기록·일시정지 화면에 표시 (`Scripts/Dev/build_label.py`). 에디터 실행은 "개발 실행"

### 수정 — WD-024 방호벽 (2026-12-23, `c57352c`)
- 테스트 트랙 방호벽에 비스듬히 붙으면 풀 액셀에서도 속도를 잃던 것 (PO 첫 주행에서 표시한 구간). 방호벽을 미끄럽게 했다 — 차량 값은 그대로
- 새 시험 `WorldDrive.Functional.TestTrack.BarrierScrape`

### 수정 — WD-023 패키지된 게임의 Cesium (2026-12-23, `a87b1fc`)
- 패키지된 Development 게임에서 Cesium 플러그인이 꺼져 실제 지도가 시작될 수 없던 것. Cesium for Unreal 은 이제 **필수 플러그인**이다(없으면 빌드 실패)
- 새 시험 `WorldDrive.World.Cesium.PluginRegistration`: 실행 중인 게임에서 플러그인이 실제로 켜졌는지 확인 (패키지 테스트에 포함)

### 추가 — WD-022 Windows 화면 캡처 (2026-12-22)
- `Scripts\win-capture.bat`: 창 없이 GPU 로 그려 테스트 트랙 스크린샷 6장을 남긴다 (SSH 세션에서도 동작). RX 590 에서 첫 렌더링 확인

### 확인 — WD-021 Windows + Cesium (2026-12-22)
- Windows PC 에 Cesium for Unreal v2.32.0 을 설치하고(`install-cesium.bat` 첫 실행) 건너뜀 허용 없이 에디터·패키지 게임 테스트가 통과했다. 코드 변경 없음

### 추가 — WD-020 Windows 첫 빌드·테스트·패키지 (2026-12-22, `dcf7ef7`)
- 실제 Windows PC(Windows 10, VS 2022 17.14, UE 5.8.4, RX 590)에서 처음으로 빌드·자동화 테스트·패키징·패키지 게임 테스트를 돌렸다 (원격 SSH, Cesium 없음, 화면 없음)
- `win-package-test.bat`: `WD_ALLOW_SKIPS=1` (Cesium 없이 만든 패키지)
### 수정 — WD-020
- MSVC 에서만 나는 컴파일 오류 2건 (상수 넘침 C4056, 멤버 이름 가림 C4458)
- `win-first-run.bat`: `Program Files (x86)` 경로에서의 구문 오류, 보고서 파일 잠금으로 뒤 단계가 기록되지 않던 것. 단계가 실제로 실행됐고 출력이 보고서에 들어갔는지를 판정에 포함
- `win-test.bat`: 낡은 로그를 이번 실행 결과로 읽을 수 있던 것

### 추가 — WD-019 주행 기록기와 표시 키 (2026-12-22, `216eb82`)
- 사람이 띄운 실행은 매 프레임의 속도·기어·rpm·입력과 사건을 `drive.csv` 에 남긴다 (자동화·캡처는 남기지 않는다. 끄기: `-WDNoDriveLog`)
- `M` 키: "여기 이상함" 표시 — 기록에 MARK 가 남고 화면에 잠깐 알린다
- `Scripts/Dev/summarize_drive_log.py`: 표시 앞뒤 구간, 변속·왕복 변속, 프레임 시간 요약. `mac-play.sh` 가 끝날 때 보여 준다
### 수정 — WD-019
- 바퀴 접지 판정이 바퀴 상태 배열이 만들어지기 전에 범위를 벗어날 수 있던 것 (`AreAllWheelsInContact`, `IsAnyWheelInContact`)
### 추가 — WD-018 첫 주행 준비 (2026-12-22, `11c65f0`)
- `./Scripts/mac-play.sh`: 에디터를 열지 않고 바로 운전(창 모드). `--tune 이름=값` 으로 차량 값을 이번 실행에만 바꾼다
- `docs/FIRST_DRIVE.md`: 첫 주행에서 볼 것, 느낀 점 양식, 느낌 → 설정 값 대응표
### 추가 — WD-017 패키지 게임의 차량 설정 확인 (2026-12-22, `c67def7`)
- `mac-package-check.sh` 5단계: 패키지된 게임이 차량 설정을 읽는지(실행 인자 양성 대조)
- 패키지된 Mac 게임에서 저장 폴더 `Saved/Config/Mac/Game.ini` 로 차량 값을 바꿀 수 있음을 확인(수동). 그 파일에서는 배열에 `+` 를 쓰지 않고 키를 반복한다 — 틀리면 알려 주는 오류 문구 추가
### 추가 — WD-016 화면 안내 (2026-12-22, `7ff49b0`)
- 실제 지도 대신 테스트 트랙으로 다시 열린 이유와, 차량 설정 파일이 틀려 기본값으로 달리는 것을 화면 위 가운데 상자에 15초 보여 준다 (지금까지 로그뿐)
- 대체 사유 문구는 URL 옵션의 글자를 그대로 옮기지 않는다(세 자리 HTTP 상태 코드만). 서버 응답이 없는 실패는 원인을 단정하지 않는 문구
- 캡처에 `06_notice.png` 추가
### 변경 — WD-015 차량 물리·변속 값을 설정으로 (2026-12-22, `0428e74`) — 동작은 그대로
- 질량·엔진·토크 커브·기어비·바퀴·변속 임계값을 `Config/DefaultGame.ini [/Script/WorldDriveVehicle.WorldDriveVehicleTuning]` 로 재컴파일 없이 바꿀 수 있다 (다시 실행하면 적용). 적지 않으면 코드 기본값 = 이전과 같은 값
- 값이 하나라도 틀리면(범위 밖, 글자, 오타 키, 토크가 0 인 커브, 올려 변속이 불가능한 조합) 전체를 코드 기본값으로 되돌리고 Error 로그. 쓴 값은 시작 로그 "차량 설정:" 줄
- 시험 5개 추가(`WorldDrive.Vehicle.Tuning.*`). 패키지·Windows 에서의 덮어쓰기는 미검증
### 추가 — WD-005 실제 지도 시작 감시 (2026-12-22, `b3b19a4`) — 기본 꺼짐
- 실제 지도를 시작하고 제한 시간 안에 루트 타일셋을 받지 못하면 오프라인 테스트 트랙으로 다시 연다 (네트워크가 끊긴 채 시작하면 타일 없는 화면에 머물던 문제, KI-15)
- 켜는 법: `Config/DefaultGame.ini [WorldDrive.World] MapConnectTimeoutSeconds=30` 또는 실행 인자 `-WDMapConnectTimeout=30`. **실제 네트워크로 검증하기 전이라 기본은 0(꺼짐)**
### 추가 — WD-014 시험 (2026-12-22, `9c5a871`)
- `WorldDrive.Functional.Pause.WheelDirectionKey`: 일시정지 중·풀릴 때 F 키가 잘못 실행되지 않는지 (가짜 휠)
### 추가 — WD-013 Mac 패키징 점검 (2026-12-22, `f188d8b`)
- `./Scripts/mac-package-check.sh`: 전용 사본에서 Mac 패키지를 만들어 비밀 파일이 없는지(가짜 값으로), 도로 데이터가 들어갔는지 확인하고 패키지된 게임으로 자동화 테스트를 돌린다. `WD_PKG_NO_DENY=1` 은 음성 대조
- `Scripts/win-package-test.bat`: 패키지된 Windows 게임으로 자동화 테스트 — **Windows 미검증**
### 추가 — WD-012 소리 탐침 (2026-12-22, `cdb732b`)
- `./Scripts/mac-audio-probe.sh`: 음소거 상태로 차량 소리 재생 경로를 확인. 일시정지 중에는 합성이 멎고 풀면 다시 시작하는 것을 프레임 수로 확인
### 보안 — 패키지에 비밀 파일이 들어가지 않게 (2026-12-22, WD-004)
- `Config/DefaultGame.ini` `[Staging] DisallowedConfigFiles` 에 `Config/Secrets.ini` 추가. 그 전에는 패키징하면 토큰 파일이 패키지에 들어가는 설정이었다 (패키지를 만든 적은 없음). `win-package.bat` 이 패키징 전후로 확인. **실제 패키지로는 미확인**

### 변경 — WD-004 Windows 첫 실행 준비 (2026-12-22, `9f9e49e`)
- 자동화 테스트의 성공·실패를 Mac·Windows 공통 도구가 정한다 (`Scripts/Dev/check_automation_log.py`, `expected-tests.txt`): 중단·빈 선택·이름 불일치·예상 밖 건너뜀은 실패. `mac-test.sh` 는 엔진 종료 코드도 본다
- Windows 배치 파일을 다시 씀(실패 판정, ASCII 메시지), `Scripts/win-first-run.bat` 추가 — **Windows 미검증**
- `import-engine-vehicle`: 복사 실패·누락을 실패로
- 유니티·PCH 없는 빌드에서 드러난 빠진 `#include` 보강
### 추가 — WD-011 일시정지와 조작 안내 화면 (2026-12-22, `29fccb9`)
- Esc 또는 P 로 일시정지. 가운데 상자에 모든 조작 키(Backspace·R·F 포함)를 보인다. 왼쪽 위 조작 줄에 `Esc/P 일시정지·조작법`
- 멈춘 동안 카메라·리셋·주행 방향·다시 시작 키는 듣지 않고, 누른 채 풀어도 실행되지 않는다 (이 다섯 명령은 "눌리는 순간" 에만 반응하도록 변경)
- 캡처에 `05_pause.png` 추가 (오프라인 5장)
### 추가 — WD-010 드라이브 루트 화면 캡처 (2026-12-22, `714039a`)
- `./Scripts/mac-capture.sh` 가 테스트 트랙에서 4장을 찍는다: 추적·운전석 카메라, 체크포인트 통과 직후, 도착 패널
- 캡처 시험이 시작·종료 때 루트·차량 위치·카메라를 처음 상태로 돌린다

### 변경 — WD-002 캡처·맵 생성 도구 (2026-12-22, `f57a64d`)
- `mac-capture.sh`: 기존 스크린샷을 지우지 않고 실행마다 `Saved/Screenshots/WorldDrive/<시각>-<PID>-<모드>/` 에 저장. 실패는 종료 코드로. 오프라인은 지도 서비스 접근 차단
- 실제 지도 캡처는 `WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium` (승인 표시 없으면 거부). 타일 로드 실패·시간 초과는 실패
- `mac-create-map.sh`·`win-create-map.bat`: 기존 맵을 먼저 지우지 않음. `Saved/Backup/Maps/` 에 사본, 실패·중단 시 복원. bat 은 Windows 미검증

### 추가 — 격리 검증 스크립트 (2026-12-22)
- `Scripts/mac-isolated-test.sh`: 작업 트리를 임시 사본에 복사해 외부 통신을 막고 빌드 + 자동화 테스트. `Scripts/Dev/nonet.sb` (sandbox-exec 프로파일)

### 운영 — CTO 업무 이관 (2026-12-22, 게임 코드 변경 없음)
- CTO 가 Codex GPT 에서 Fable 5.2 로 바뀜. Codex(GPT Astra 6.3)는 독립 기술 자문(읽기 전용). `AGENTS.md`, `CLAUDE.md` "역할과 운영 체계" 개편
- 직전 CTO 결정 D-01~D-08 과 리뷰 지적 CR-01~CR-24 재평가 (`DECISION_LOG.md` D-09~D-14, `CODE_REVIEW.md` 재평가 표)
- 첫 기술 협의 CONSULT-001 (`docs/management/TECHNICAL_CONSULTATIONS.md` 신설): WD-001 재제출을 접근 정책 방식(B+)으로, CR-01 을 P1 로, 우선순위를 제품 병목(사람 주행·시작 차로·Windows 준비)으로
- WD-001 은 반려 상태 유지 — 재제출 지시를 CTO 개정판으로 교체. WD-002 축소, WD-003·WD-004 추가

### 추가 — WD-008 드라이브 루트 (2026-12-22, `f86e6a2`)
- 시작 위치에서 Ocean Avenue 북쪽 끝까지(약 2.1 km) 체크포인트 6개. 화면 위 가운데에 목적지·남은 거리·체크포인트·시간, 다음 체크포인트에 기둥 한 쌍, 도착 화면(걸린 시간·평균 속도·도로 복귀 횟수).
- Backspace 로 다시 시작. 테스트 트랙에서는 아래쪽 직선이 루트.
- 미니맵·경로선은 없다. 화면은 아직 사람이 확인하지 않았다.

### 추가 — WD-009 도로 이탈 자동 복귀 (2026-12-22, `2e89c8b`)
- 실제 지도에서 도로 밖으로 떨어지면(노면보다 3 m 아래) 자동으로 도로의 차로에 정지 상태로 복귀. 마지막으로 도로 위에 있던 위치·방향 기준.
- 막다른 끝(잘린 교차 도로 끝 등 27곳)에서는 8 m 안쪽에, 끝을 등지게 놓는다. 일방통행은 방향을 뒤집지 않고 근처 양방향 도로로. 바퀴 지지를 충돌면으로 확인.
- R 키도 같은 경로(떨어진 상태에서 눌러도 올바른 도로). 테스트 트랙은 바닥 아래로 떨어지면 시작 지점.
- 사람 주행·실제 지도에서는 아직 확인하지 않았다.

### 추가 — WD-007 차량 소리 (2026-12-22, `32e9588`)
- 엔진(rpm → 음높이, 스로틀 → 음량·거칠기), 속도 비례 바람·노면, 구동 바퀴 슬립 시 스키드. 에셋 없이 코드로 합성 (`USynthComponent`)
- 첫 청취 전이라 전체 출력을 0.25배로 낮춰 둠. 사람이 들어 본 적 없음 — 음색·음량은 청취 뒤 조정

### 추가 — WD-006 스로틀 연동 변속 (2026-12-22, `dd808c6`)
- 전진 단수를 차속·스로틀로 정하는 `ShiftScheduler` (Chaos 는 수동 변속 모드). 50 km/h 정속이 1단 약 3800 rpm → 3단 1515 rpm
- 끝까지 밟으면 킥다운, 정지하면 1단, 공중·슬립·뒤로 밀림에서는 변속 보류
- 0→100 km/h 9.15 → 9.32 s. 키보드 정속 시 2↔3단 왕복이 남음 (알려진 한계)
- HUD 조작 안내를 입력 장치에 맞게 (휠이면 F 키 안내)
- 기획: Game Director 에이전트 1순위, 설계·리뷰: GPT Astra 6.3 (CONSULT-002, 005, 006)

### 변경 — WD-001 승인 (2026-12-22, `b79c983`)
- 지도 서비스 접근 정책 `MapServiceAccess`: 테스트 스크립트는 격리 자동화(`-WDIsolatedAutomation`)로 돌고 자격 읽기·타일 요청을 실제 I/O 전에 막는다. 위반은 `WD_MAP_SERVICE_ACCESS_VIOLATION` 표식으로 실행 실패
- 외부 서비스에 요청하는 시험은 `WD_ALLOW_MAP_SERVICE_TESTS=1 ./Scripts/mac-test.sh WDIntegration` 로만 (PO 승인 뒤). 일부러 실패하는 음성 대조는 `WDNegative.*`
- `win-test.bat`: 고정 시간 간격, 격리 인자, 위반 검사 추가 (Windows 미검증)
- GPT Astra 6.3 독립 리뷰 2회(수정 요청 → 승인)

### 변경 — WD-001 1차 제출 (2026-12-22, 반려됨 — 이력)
- 개발 체계 변경: Codex GPT 가 CTO(지시·독립 리뷰), Claude Code 가 구현 담당 (`AGENTS.md`, `docs/management/`)
- 강제 오프라인(`?WorldSource=Offline`)이면 자격을 읽기 전에 분기 (`WorldSourceSelection::DecideAtStartup`), 로그에 자격 조각 없음
- 로드 실패 처리 일원화 `AWorldDriveCesiumWorld::ReportLoadFailure` (첫 실패만 방송), 인증 거부·연결 실패·기타 구분
- 무효 자격 시험을 통합 시험 `WDIntegration.MapService.InvalidTokenIsRejected` 로 분리 (기본 필터에서 제외, 401 을 명시적으로 단정)
- 합성 테스트 3개 추가. 격리 사본 + 외부 통신 차단에서 기본 전체 38개 통과, 지도 요청·자격 읽기 0건
- 발견: 연결 실패 때 Cesium 이 로드 실패 이벤트를 주지 않아 대체 흐름이 시작되지 않음 (KI-15)

### 문서 — 중간 결산과 로드맵 재수립 (2026-12-22, 코드 변경 없음)
- 저장소 전체(소스·이력·설정·데이터·문서)를 조사하고 빌드·테스트 36개·토큰 대체 흐름·스크린샷을 다시 실행해 현황 정리
- 새 문서: `PROJECT_STATUS.md`(진행률·기능별 상태·성능·TOP 10 문제·방향 의견), `TECH_DEBT.md`(25개, P0~P3), `KNOWN_ISSUES.md`, `SESSION_HANDOFF.md`
- `ROADMAP.md` 앞부분 재작성: 현실 확인 우선(S-01 사용자 주행, S-02 Windows 첫 빌드), 작업 ID·완료 기준·Gantt. Phase 4.5(운전석) 신설. 기존 Phase 조건은 보존
- `ARCHITECTURE.md`: 실제 코드 기준 다이어그램(모듈 의존성, 입력→물리, 시작 흐름, 데이터 흐름), 확장성 평가. 존재하지 않는 예정 인터페이스를 "미착수" 로 표시
- `README.md`·`BUILD_WINDOWS.md` 의 낡은 수치(테스트 31개, 4초 110 km/h) 정정, Windows 첫 실행 체크리스트 추가
- `CLAUDE.md`: 필수 컨텍스트, 문서 수치 단일 원본 규칙, 시작 문서를 `SESSION_HANDOFF.md` 로
- 결산 스크린샷에서 발견: 실제 지도에서 차량이 길가 자전거 표시 칸에 놓여 보임(원인 미확인), 도로 높이에서 사진측량 타일이 뭉개져 보임

### 변경 — 중립 타력 측정과 엔진 브레이크 값 조정 (2026-12-22, GPT Astra 6.3 과 논의·리뷰)
- `PhysicsBaseline` 시나리오 C(중립 타력) 추가. 예전에 중립이 안 먹던 원인: 키보드 스로틀이 내려가는 몇 프레임 사이에 중립을 넣어 Chaos 가 1단으로 되돌림 → 스로틀 0 이 된 뒤 넣도록 수정. B·C 시작 조건 통일(스로틀 0 시점)
- 발견: 중립도 기어 연결과 같은 0.22 g. Chaos 엔진 브레이크는 기어와 무관하게 "엔진 RPM × EngineBrakeEffect" 를 구동 바퀴 제동 토크로 거는 구조 (UE 5.8 소스 + 대조 측정: 값 0 이면 기어 연결·중립 모두 0.02 g). "1단에 머물러서 감속이 크다" 는 이전 가설은 틀림
- `EngineBrakeEffect` 0.2 → **0.03**: 50 km/h 에서 페달을 뗐을 때 0.25 g → 0.06 g (2초 뒤 46.9, 5초 뒤 41.2 km/h), 중립 0.05 g. 목표 0.03~0.06 g 는 설계 목표(특정 차량 실측 아님). 0→100 은 9.15 s 로 변화 없음
- 테스트가 기어 연결 타력 0.02~0.08 g 를 벗어나면 실패하도록 고정. 전체 36개 통과
- 사람이 운전해 확인한 값은 아님. 변속 RPM(6000/2000)은 그대로

### 변경 — 휠은 브레이크로 후진하지 않고 주행 방향 D/R 선택 (2026-12-22, GPT Astra 6.3 과 논의·리뷰)
- 결정(사용자 위임): 휠(G29) 은 브레이크 페달을 계속 밟아도 후진하지 않는다. 후진은 D/R 선택으로만. 키보드 S 유지 후진(아케이드)은 그대로
- `FVehicleControlInput::Direction` (`EVehicleDriveDirection` Arcade/Forward/Reverse). 키보드 = Arcade, 휠 = 선택한 Forward/Reverse
- `FSteeringWheelInputSource` 가 선택 상태 소유 (`ToggleDirection`, 끊김·Poll 실패·장치 교체 시 D 로 초기화)
- 차량: Arcade 는 Chaos `bReverseAsBrake` 그대로, D/R 은 끄고 기어를 직접 지정. 1 km/h 이상으로 달리는 중이면 전환을 미루고 그동안 스로틀을 막음(`IsDirectionChangePending`)
- 전환 입력: 키보드 **F** (`IA_ToggleReverse`, 휠이 활성일 때만). G29 버튼 매핑은 없음 — Windows·실기기 미검증
- HUD: 휠 사용 시 "선택 D/R", 전환 대기 안내
- 테스트: `Functional.TestTrack.WheelDirectionSelect`(가짜 휠, 실제 트랙), `SteeringWheel.DirectionSelect`, `UI.HUD.FormatDirection`. 전체 36개 통과
- 테스트로 잡은 문제: 키보드로 후진한 뒤 휠을 연결해 액셀을 밟으면 전환이 안 되던 함정(스로틀 해제 조건 제거), 중립에서 R 선택이 무시되던 판정(리뷰 지적)

### 변경 — Phase 4 차량 물리 기준선·테스트 시간축 교정 (2026-12-22, GPT Astra 6.3 과 논의)
- `WorldDrive.Functional.TestTrack.PhysicsBaseline` 추가: 0→50/100 km/h, 기어 연결 타력, 매 프레임 텔레메트리 CSV (`Saved/Telemetry/`)
- 발견: 헤드리스 기본 월드 dt 0.0005 s 로 월드 시간이 실제의 2.7배 → 기존 "0→100 3.5초", "50→17 km/h/2초" 는 측정 오류. 월드 시간 0→100 9.1 s, 타력 0.22 g. 고정 30/60/120 fps·렌더링 82 fps 와 1~3% 이내 일치
- 발견: `AccelerateAndBrake` 간헐 실패(액셀 무반응)는 극소 dt 수치 문제 — 고정 1/60 s 에서 사라짐. `DisableVehicleSleep` 우회는 오래 쉰 차량에서 같은 정지를 만들어 채택 안 함
- `mac-test.sh`: 기본 `-UseFixedTimeStep -FPS=60` (`WD_PHYSICS_ARGS`, `WD_EXTRA_ARGS` 로 변경 가능)
- `DriveTestUtils.h`: `FWaitWorldSeconds`(월드 시간 대기, 실제 시간 제한 넘으면 실패), `FDeadline`, `WorldNow`. 기능 테스트 대기·시간 제한을 월드 시간으로. 시간 초과는 오류로 처리
- 브레이크 판정: 계속 밟으면 Chaos 자동 후진으로 뒤로 가는 것을 확인 → "3초 중 최저 |속도|" 로 정지 판정 (기존 판정은 후진도 통과시키던 허점). 핸드브레이크 비교는 두 번 모두 50 km/h 근처에서 시작했는지 확인
- 테스트 33개

### 추가 — 교차 도로 (2026-12-22)
- `build_roads.py`: Ocean Avenue 노드를 공유하는 교차 도로(primary~living_street)도 받아 교차점에서 150 m 까지 사용. 교량·터널 제외
- 교차 도로를 Ocean Ave 주행면 가장자리에서 잘라 냄 (겹치면 횡단 경사 0 인 두 면 중 높은 쪽이 턱이 됨). 잘린 끝 높이 = 주 도로 높이, 20 m smoothstep 으로 DEM 높이로 완화, 띠 모서리 틈을 줄이려 최대 1 m 덜 자름
- 제외 규칙(이유 출력): 45° 미만 비스듬한 분기, DEM 경사 15% 초과, 완화 후 경사 20% 초과, 5 m 미만 조각
- 도로 JSON: `role`(main/cross), `edge_start`/`edge_end`(이음매 끝). Ocean Ave 데이터는 그대로(좌표 동일 확인)
- 기능 테스트: 이음매 22곳 — 중심·좌우 바퀴(±80 cm) 선의 1 m 간격 경사 변화(턱)와 25 cm 간격 끊김, 표시 누락 독립 확인, Ocean Ave 오른쪽 차로 턱(교차점 앞뒤 20 m). 결과 Ocean Ave 3.8 cm, 교차 도로 3.7 cm, 끊김 0
- GPT Astra 6.3 리뷰 2회 반영 (완화 후 경사 검사, 이음매 표시·바퀴 선 검사, 하드코딩 제외 목록 대신 데이터 규칙, 구간 겹침 버그, 테스트 샘플 간격 버그)
- 한계: 남쪽 분기(Neilson Way 등)·교차 도로끼리 겹침·T자 바깥 모서리 틈 미처리, 사람 주행 확인 안 함

### 변경 — 리셋 시 오른쪽 차로 배치 (2026-12-22)
- `ARoadSurfaceActor::FindRightLaneResetPoint`: 가장 가까운 도로의 진행 방향 가장 오른쪽 차로 중심(오프셋 = 폭/2 − 차로 폭/2)에 놓는다. 양방향 도로는 차가 향한 방향에 가까운 쪽, 일방통행은 OSM 방향만
- 분기점에서 일방통행을 거꾸로 타게 되는 도로는 10 m 먼 것으로 쳐서 갈 수 있는 도로 우선 (GPT Astra 6.3 리뷰 지적 반영)
- `RoadLane::RightmostLaneOffsetCm`, `RoadLane::RightOf`. 게임 시작 배치·R 리셋 모두 적용
- 테스트 1개 추가 (총 32개): Road.RightLaneOffset. Functional.Road.OceanAveSurfaceAndDrive 에 지리 방향(북행=동쪽) 검사 61건, 일방통행 17건, 분기점 4건 추가
- 우회전 전용 차로는 건너뛰고 직진 가능한 가장 오른쪽 차로 (`RoadLane::ResetLaneOffsetCm`, `LaneAllowsThrough`). 방향별 차로 수가 어긋나면 회전 정보를 쓰지 않음
- `build_roads.py`: `lanes_forward/backward`, `turn_lanes_forward/backward` 출력, `oneway=-1` 처리 (점 순서 뒤집기). 도로 JSON 재생성(오프라인, 좌표 동일)
- 한계: 폭은 차로 수 × 3.5 m 추정, 주차 차로 미반영, 화면 확인 안 함

### 추가 — Phase 2 주행용 도로 (2026-12-21)
- 도로 데이터 결정: OSM(ODbL) 도로 중심선 + USGS 3DEP 고도. GPT Astra 6.3 과 논의, 라이선스 원문 확인
- `Scripts/Data/build_roads.py`, `Data/Roads/` (OSM 원본·고도 캐시, ODbL 고지), `Content/WorldData/Roads/ocean_ave_roads.json`
- `WorldDriveRoad` 모듈: `FRoadNetwork`(JSON 로드·검증), `RoadMesh::BuildRibbon`(끝 1 m 겹침), `ARoadSurfaceActor`(보이지 않는 충돌, 가장 가까운 도로 찾기)
- 실제 지도 모드: 주행면 생성, 차량을 가장 가까운 도로 위에 배치, R 리셋 시 도로 위로, 테스트 트랙은 60 m 아래 안전 바닥
- HUD 오른쪽 위 데이터 출처 표시 (OSM·USGS), `AWorldDriveVehiclePawn::ResetVehicleTo`
- 패키지에 도로 JSON 포함 (`DirectoriesToAlwaysStageAsNonUFS`, 패키징 미검증)
- 테스트 4개 추가 (총 31개): Road.LoadData/InvalidData/RibbonGeometry, Functional.Road.OceanAveSurfaceAndDrive

### 추가 — Phase 3 플랫폼 공통 (2026-12-21)
- `FSteeringWheelCalibration`: 휠 원시 값 정규화(조향 락, 페달 뗌/밟음, 데드존, 핸드브레이크 버튼), ini 저장/불러오기, 검증
- `FSteeringWheelInputSource`: 휠 장치를 `IVehicleInputSource` 로 감쌈. 끊기면 사용 불가 → 키보드 폴백
- PlayerController: 휠 → 키보드 우선순위, 입력 장치 전환 로그, `ReplaceWheelDevice`
- `FFakeSteeringWheelDevice` (테스트 전용)
- 테스트 5개 추가 (총 27개): Calibration.G29Mapping/Invalid/ConfigRoundTrip, InputSourceFallback, Functional.TestTrack.WheelDriveAndFallback

### 추가 — Phase 2 실제 지도 표시 확인 (2026-12-21)
- Cesium ion 계정·전용 토큰 발급, 정상 토큰으로 Ocean Ave 의 Google 3D Tiles 와 출처 표시 렌더링 확인
- `mac-capture.sh cesium` 모드, 캡처 테스트가 타일 로드 완료(100% 3초 유지, 최소 10초)를 기다림
- `AWorldDriveCesiumWorld::GetTilesetLoadProgress`
- 자동화 테스트(`mac-test.sh`, `win-test.bat`)는 `?WorldSource=Offline` 으로 고정
- 캐시 정책 결정: Cesium 기본 캐시(Cache-Control 헤더 범위) 허용, CLAUDE.md 데이터 규칙 갱신

### 추가 — Phase 2 Cesium 연동 (2026-12-21)
- Cesium for Unreal v2.32.0 설치 스크립트 `install-cesium.sh/.bat` (SHA-256 검증, 엔진 Marketplace 폴더에 설치)
- `.uproject` 에 CesiumForUnreal 을 Optional 플러그인으로 등록. `WorldDriveWorld` 는 플러그인이 있을 때만 `WITH_CESIUM=1`
- `AWorldDriveCesiumWorld`: 지오레퍼런스, Google Photorealistic 3D Tiles(ion 자산 2275207, 물리 메시 끔), 로드 실패 감지, 토큰 가림
- `FGeoOrigin` / `WorldDriveGeo::OceanAvenueOrigin()` — 1550 Ocean Ave (TIGER·USGS·NGS 출처)
- GameMode: InitGame 에서 월드 소스 결정, Cesium 모드 시작, 실패 시 `?WorldSource=Offline` 로 재시작하고 사유 기록
- `ATestTrackActor::UseAsInvisibleFlatGround` — Cesium 모드 임시 주행면
- `Scripts/mac-world-source-check.sh` — 실제 게임 실행으로 월드 소스·대체 흐름 확인
- 테스트 4개 추가 (총 22개): GeoOrigin, Cesium.GeoreferenceOrigin, Cesium.InvalidTokenReportsFailure, RedactSecrets

### 수정
- `mac-test.sh` 주석이 실제와 달리 `t.MaxFPS 60` 사용이라고 적혀 있던 것

### 추가 — Phase 1 (2026-12-21)
- `WorldDriveVehicle` 모듈: Chaos 기반 `AWorldDriveVehiclePawn` (SportsCar 메시, 자동변속, 추적/운전석 카메라, 리셋)
- `WorldDriveInput` 모듈: `FKeyboardVehicleInputSource` (조향 램프·복귀), Enhanced Input 액션/매핑 C++ 생성
- `WorldDriveUI` 모듈: UMG HUD (속도·기어·rpm·페달·조향·입력 장치·경고)
- `ATestTrackActor` 와 `/Game/Maps/TestTrack` (Python 스크립트로 재생성 가능)
- `VehicleInputRouting::SelectActiveSource` — 우선순위 기반 입력 장치 선택
- 자동화 테스트 7개 추가 (총 12개) — 실제 맵 주행 테스트, 캡처 테스트 포함
- 스크립트: `import-engine-vehicle.*`, `mac-create-map.sh`, `win-create-map.bat`, `mac-capture.sh`

### 추가 — Phase 2 준비 (API 키 불필요)
- `WorldDriveWorld` 모듈: `FMapServiceCredentials`(환경변수 → Secrets.ini, 마스킹), `WorldSourceSelection::Choose`
- 시작 시 월드 소스와 이유를 로그로 출력 (키 값은 마스킹)
- `Config/Secrets.ini.example`, 테스트 2개 (총 18개)

### 추가 — Phase 1 자동 검증 보강
- 주행 테스트 4개: 곡선 조향, 경사로, 뒤집힘 리셋, 핸드브레이크 (총 16개)
- 테스트 도우미 `DriveTestUtils.h`: 키를 누르고 떼는 방식(Enhanced Input 주입)으로만 차량 조작
- 입력 이벤트 Verbose 로그 (`LogWorldDrive`)

### 변경
- `IVehicleControllable` 을 UInterface 로 변경 (`Cast<>` 사용 가능)
- 테스트 실행을 TestTrack 맵 게임 모드(-game)로 변경
- 차량 튜닝: 템플릿 값(750 Nm, 0→86 km/h 1초)이 비현실적이라 250 Nm·질량 1500 kg·마찰 계수 2.0 으로 조정

### 수정
- 키보드 조향이 0에서 출발할 때 복귀 속도로 잘못 움직이던 문제
- 템플릿 스켈레탈 메시만 붙여 차량이 보이지 않던 문제 (차체 스태틱 메시 부착)

### 추가 — Phase 0 (2026-12-21)
- UE 5.8 C++ 프로젝트 `WorldDrive.uproject` (모듈: WorldDrive, WorldDriveCore, WorldDriveSteeringWheel)
- 차량 제어 입력 규약 `FVehicleControlInput` (Steering -1~1, 페달 0~1) 과 정규화 함수 `VehicleInputMath`
- 입력 장치 인터페이스 `IVehicleInputSource`, 차량 인터페이스 `IVehicleControllable`
- 스티어링 휠 장치 인터페이스 `ISteeringWheelDevice` 와 휠 미지원 빌드용 Null 백엔드
  - Logitech SDK 는 Win64 + SDK 파일 존재 시에만 `WITH_LOGITECH_WHEEL_SDK=1`
- 자동화 테스트 5개 (`WorldDrive.Core.Input.*`, `WorldDrive.SteeringWheel.NoDeviceFallback`) — macOS 통과
- 빌드·테스트 스크립트: `Scripts/mac-build.sh`, `mac-test.sh`, `win-build.bat`, `win-test.bat`, `win-package.bat` (Windows 스크립트는 미검증)
- Git LFS 규칙, 문서 8종 (README, CLAUDE, ROADMAP, ARCHITECTURE, DEVELOPMENT, BUILD_WINDOWS, CHANGELOG, TASKS)
