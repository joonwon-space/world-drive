# TECH_DEBT — 기술 부채와 개선 사항

작성: 2026-12-22 (커밋 `ce88832` 기준 코드 리뷰). 분석만 했고 코드는 고치지 않았다.
해결하면 이 문서에서 지우지 말고 **해결 커밋과 함께 "해결됨"으로 표시**한다. 실행 중 겪는 증상·우회는 [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

우선순위
- **P0** 개발 또는 실행을 막는 문제
- **P1** 다음 기능 개발 전에 해결할 문제
- **P2** 중장기 개선
- **P3** 선택 사항

작업량 단위: **세션** = Claude Code 로 반나절 정도 집중 작업 1회(빌드·테스트·리뷰 포함). 추정이며 Windows·실기기 작업은 처음이라 오차가 크다.

## 요약

| ID | 우선 | 문제 | 작업량 |
|---|---|---|---|
| TD-01 | P0 | Windows 에서 한 번도 빌드·실행하지 않음 | 1~3 세션 + Windows PC |
| TD-02 | P0 | 사람이 한 번도 운전해 보지 않음 (자동 테스트만) | 사용자 30분 |
| TD-03 | P1 | `win-test.bat` 에 고정 시간 간격 인자가 없음 | 0.1 세션 |
| TD-04 | P1 | 아주 높은 FPS(극소 dt)에서 차가 액셀에 반응하지 않을 수 있음 | 0.5~1 세션 |
| TD-05 | P1 | 휠 장치 인터페이스에 출력(FFB)·버튼 이벤트·회전각 설정이 없음 | 1 세션 |
| TD-06 | P1 | 그래픽 설정이 전혀 없음 (엔진 기본값 = Lumen·가상 섀도 맵) | 1 세션 + 측정 |
| TD-07 | P1 | 문서 수치가 서로 어긋남 (README·BUILD_WINDOWS 가 옛 상태) | 이번 세션에 정리 |
| TD-08 | P1 | 패키지 빌드에서 토큰을 넣는 정해진 방법이 없음, 패키징 자체 미검증 | 0.5 세션 |
| TD-09 | — | ~~차량 물리 값이 생성자에 하드코딩~~ **해결 (WD-015)**. 잔여: Windows·Shipping 덮어쓰기 미검증, 서스펜션 미노출 | — |
| TD-10 | P2 | Chaos 자동변속의 한계 (업시프트 RPM 하나) | 1~2 세션 |
| TD-11 | P2 | 도로 파이프라인이 "Ocean Avenue" 한 길 전용 | 2~3 세션 |
| TD-12 | P2 | 도로 주행면이 띠 메시뿐 — 교차로 면 없음, 횡단 경사 0 | 3~5 세션 |
| TD-13 | P2 | 도로 데이터 전체를 한 번에 로드, 최근접 탐색이 선형 | 2~3 세션 |
| TD-14 | P2 | `AWorldDriveGameMode` 가 월드 구성을 직접 함 (제공자 인터페이스 없음) | 1 세션 |
| TD-15 | P2 | 자동화 테스트가 한 월드·한 차량을 공유 | 1 세션 |
| TD-16 | P2 | 실제 지도 모드 주행은 자동 테스트가 없음 | 1 세션 |
| TD-17 | P2 | Google §3.2.3(e) 해석 미해결, Cesium ion Community 는 비상업 전용 | 사용자 + 서면 문의 |
| TD-18 | P2 | 차량 에셋: 실내 없음, 재배포 가능 여부 미확인 | 에셋 확보 |
| TD-19 | P2 | Cesium 요청 캐시 파일이 만료 뒤에도 디스크에 남음 | 0.2 세션 |
| TD-20 | P2 | `ARoadSurfaceActor` 가 같은 정보를 배열 여러 개로 중복 보관 | 0.3 세션 |
| TD-21 | P2 | 설정·종료 메뉴 없음 (소리는 WD-007, 일시정지·조작 안내는 WD-011 로 생김) | 1~2 세션 |
| TD-22 | P3 | HUD 문자열 한국어 하드코딩 | 0.5 세션 |
| TD-23 | P3 | `DefaultEngine.ini` 의 쓰지 않는 Android 설정 블록 | 0.1 세션 |
| TD-24 | P3 | 텔레메트리 CSV·스크린샷이 `Saved/` 에 계속 쌓임 | 0.1 세션 |
| TD-25 | P3 | CI 없음 (push 마다 사람이 스크립트 실행) | 1 세션 + Windows 러너 |

## P0

### TD-01 Windows 에서 한 번도 빌드·실행하지 않음
- **원인**: 개발 Mac 만 사용. UE 는 Mac 에서 Win64 를 교차 컴파일할 수 없다 (Unity 와 다른 점).
- **영향**: 목표 실행 환경(Windows + RX 590 + G29) 전체가 미검증. `Scripts/win-*.bat`, `install-cesium.bat`, `import-engine-vehicle.bat` 는 실행된 적이 없다. MSVC 는 clang 과 경고·오류 기준이 달라 첫 빌드에서 컴파일 오류가 나올 수 있다.
- **해결**: Windows PC 에서 [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 첫 실행 체크리스트를 따라가고, 나온 오류를 고쳐 커밋.
- **근거**: 저장소에 `Build/`, Win64 바이너리, Windows 로그 없음. 모든 문서에 "Windows 미검증".

### TD-02 사람이 한 번도 운전해 보지 않음
- **원인**: 모든 확인이 자동화 테스트(액션 주입)와 정지 스크린샷.
- **영향**: 조작감·카메라·엔진 브레이크 0.03·D/R 전환·오른쪽 차로 배치·교차 도로 이음매가 모두 숫자로만 통과. 사람 기준으로 어색한지 모른다. 이 상태에서 물리 값을 더 조정하면 근거 없는 튜닝이 된다.
- **해결**: 사용자가 Mac 에디터에서 테스트 트랙과 Ocean Ave 를 각각 10분 주행하고 느낀 점을 적는다.

## P1

### TD-03 `win-test.bat` 에 고정 시간 간격 인자가 없음
- **원인**: `mac-test.sh` 만 `-UseFixedTimeStep -FPS=60` 을 넣도록 고쳤다 (`8dcf141`).
- **영향**: Windows 헤더리스 실행에서 월드 dt 가 0.0005 s 가 되면 주행 테스트가 Mac 에서 겪은 것과 같이 실패할 수 있다(추정 — Windows 에서 dt 가 같은지 미확인).
- **해결**: `win-test.bat` 에 같은 인자 추가. Windows 첫 실행 때 함께.

### TD-04 극소 dt 보호 없음
- **원인**: Chaos 차량이 dt 0.0005 s 에서 오래 쉰 뒤 액셀에 반응하지 않는다(재현됨, 내부 원인 미확인).
- **영향**: 실제 게임이 수백~수천 FPS 로 돌면(가벼운 장면 + 수직 동기 꺼짐) 같은 증상이 날 수 있다. 실제 렌더링 실행(약 82 fps)에서는 정상.
- **해결 후보**: (a) 프레임 상한(`t.MaxFPS` — 단, `-nullrhi` 와 같이 쓰면 멈추는 문제 있음), (b) 물리 고정 스텝(Async Physics Tick), (c) 최소 dt 클램프. 렌더링 실행에서 먼저 재현해 본 뒤 선택.

### TD-05 휠 장치 인터페이스가 입력 전용
- **원인**: `ISteeringWheelDevice` 는 `Poll(FSteeringWheelRawState&)` 뿐이다. 출력(포스 피드백), 회전각 설정, 버튼 눌림/뗌 이벤트가 없다.
- **영향**: G29 백엔드를 붙인 뒤에 인터페이스를 바꾸면 백엔드·가짜 장치·테스트를 다시 고쳐야 한다. 지금 D/R 전환은 키보드 F 뿐이고 패들·버튼에 연결할 자리가 없다(`ButtonMask` 는 있지만 "방금 눌림" 판정이 없음).
- **해결**: 백엔드 구현 **전에** 인터페이스 확장 — `SetForce(...)`/`StopForce()`, `GetCapabilities()`(FFB 지원·회전각), 버튼 에지 검출은 `FSteeringWheelInputSource` 에서. 가짜 장치로 단위 테스트.
- **위치**: `Source/WorldDriveSteeringWheel/Public/SteeringWheelDevice.h`, `SteeringWheelCalibration.h`

### TD-06 그래픽 설정 없음
- **원인**: `Config/DefaultEngine.ini` 에 렌더링 설정이 하나도 없다 → UE 5.8 기본값(Lumen, 가상 섀도 맵, DX12).
- **영향**: RX 590 은 하드웨어 레이 트레이싱이 없고 2018년 중급 GPU 다. 기본값으로 1080p 60 FPS 가 나올지 **측정한 적이 없다.** 품질 프리셋·해상도·수직 동기 UI 도 없다.
- **해결**: Windows 에서 기본값 벤치마크 → 낮은 프리셋(Lumen 끔, 그림자 단순화, 3D Tiles 최대 화면 오차 조정) 정의 → `GameUserSettings` 로 저장.

### TD-07 문서 수치 어긋남
- **원인**: 작업마다 TASKS·CHANGELOG·HANDOFF 만 갱신하고 README·BUILD_WINDOWS 는 놓침.
- **영향**: README 가 "Phase 1 진행 중, 테스트 31개", BUILD_WINDOWS 가 "31개 Success, 4초 후 110 km/h" 라고 적혀 있었다(실제 36개, 측정 오류로 판명된 수치).
- **해결**: 2026-12-22 결산 때 정리. 앞으로 숫자는 PROJECT_STATUS.md 한 곳에만 쓰고 다른 문서는 링크한다.

### TD-08 패키지 빌드의 토큰 전달·패키징 미검증
- **원인**: `FMapServiceCredentials::Load` 는 환경변수 → `Config/Secrets.ini` 순서. `Secrets.ini` 는 패키지에 들어가지 않는다(들어가면 안 된다).
- **영향**: 패키지 실행 파일은 환경변수를 주거나 사용자가 패키지 `Config` 폴더에 `Secrets.ini` 를 직접 넣지 않으면 테스트 트랙으로 뜬다(코드상 추정, 패키지로 확인한 적 없음). 일반 사용자에게 안내할 방법이 없다. 도로 JSON 의 패키지 포함(`DirectoriesToAlwaysStageAsNonUFS`)도 실행으로 확인한 적 없다. 게임(비-에디터) 타깃은 어느 플랫폼에서도 빌드한 적이 없다.
- **해결**: 패키지 옆 사용자 설정 파일(예: `Saved/Config` 아래)에서 토큰 읽기 추가, `win-package.bat` 실행 확인.

## P2

### TD-09 차량 물리 값 하드코딩 — 해결 (WD-015, 2026-12-22)
- 값은 `UWorldDriveVehicleTuning`(코드 기본값 + `Config/DefaultGame.ini` 덮어쓰기, 검증 뒤 적용)에서 온다. 데이터 에셋이 아니라 설정 파일을 골랐다(CONSULT-018: 차량 1대, 헤드리스에서 고칠 수 있고 diff 가 보인다).
- **잔여**: Windows 와 Shipping 빌드에서의 덮어쓰기 미검증(Shipping 은 `-ini:` 인자 불가). Mac Development 패키지는 WD-017 로 확인(실행 인자·저장 폴더 Game.ini). 서스펜션은 여전히 엔진 기본값이고 조정·측정한 적 없다. `FrictionForceMultiplier = 2.0` 은 템플릿 값으로 근거 없음. 차량 2대 이상이 되면 값 묶음을 차량별로 나눠야 한다. `DownshiftHeadroom` 이 아주 작을 때 한 단씩 내려 변속이 막히는 조합은 검증이 못 거른다.

### TD-10 Chaos 자동변속 한계
- **원인**: `FSimpleTransmissionSim` 은 업시프트 RPM 이 하나(스로틀 무관). 엔진 브레이크는 기어와 무관한 "RPM × 계수" 바퀴 제동 토크(중립에서도 걸림).
- **영향**: 50 km/h 정속에서도 1단 3800 rpm. 풀 액셀 성능과 정속 RPM 을 동시에 맞출 수 없다. 수동변속·클러치도 이 구조로는 제대로 안 된다.
- **해결 후보**: 게임 스레드에서 스로틀 연동 변속을 직접 제어(`SetTargetGear`), 장기적으로 Chaos Modular Vehicles 검토(미조사).

### TD-11 도로 파이프라인이 한 길 전용
- **위치**: `Scripts/Data/build_roads.py` — `MAIN_NAME = "Ocean Avenue"`, `BBOX`, 지오이드고 한 점 값(-35.756 m)을 전 구역에 적용, 출력 파일명 고정. `FRoadNetwork::DefaultDataPath()` 도 `ocean_ave_roads.json` 고정. `WorldDriveGeo::OceanAvenueOrigin()` 하나.
- **영향**: 지역을 넓히려면 스크립트·코드 모두 수정. "주 도로 1개 + 교차 도로를 가장자리에서 자름" 구조라 격자 도로망에는 맞지 않는다.
- **해결**: 지역 설정 파일(bbox·원점) 입력, 모든 도로를 동등하게 처리, 지오이드 격자 보간.

### TD-12 띠 메시 한계
- **원인**: `RoadMesh::BuildRibbon` 은 중심선 양쪽으로 수평 띠를 만든다. 횡단 경사 0, 교차로 면 없음.
- **영향**: 교차로에서 두 띠가 겹치면 높은 쪽이 턱이 된다 → 지금은 교차 도로를 주 도로 가장자리에서 잘라 해결했지만 교차 도로끼리 만나는 곳, 45° 미만 분기, T자 모서리는 미처리(8개 도로 제외). 보도·연석·중앙분리대 없음.
- **해결**: 교차로 노드마다 면(폴리곤) 패치 생성. 표준 도로망 메시 생성 방식으로 교체.

### TD-13 스트리밍 없음
- **원인**: 도로 58개(점 1,114개)를 시작 때 한 `UProceduralMeshComponent` 에 전부 만든다(`bUseComplexAsSimpleCollision`). `FindNearestRoadPoint`/`FindRightLaneResetPoint` 는 모든 선분을 순회.
- **영향**: 지금 규모에서는 문제 없다. LA 서부만 해도 도로가 수만 개 → 로딩 시간·메모리·충돌 쿠킹·탐색 모두 다시 설계해야 한다.
- **해결**: 타일 단위 분할(예: 500 m 격자), 차량 주변만 로드, 공간 인덱스.

### TD-14 GameMode 가 월드 구성을 직접 수행
- **위치**: `AWorldDriveGameMode::StartCesiumWorld` — 테스트 트랙 숨기기, Cesium 스폰, 도로 로드, 차량 재배치가 한 함수.
- **영향**: ARCHITECTURE 에 적힌 `IWorldStreamingProvider`/`IRoadNetworkSource` 는 존재하지 않는다. 실제 지도 모드도 `TestTrack` 맵 위에 띄우고 테스트 트랙을 60 m 아래 안전 바닥으로 재사용한다(임시 구현).
- **해결**: 월드 소스별 제공자 클래스로 분리, 실제 지도 전용 빈 맵.

### TD-15 테스트가 월드를 공유
- **원인**: `mac-test.sh` 가 한 게임 프로세스에서 36개를 차례로 실행. 차량·기어·입력 장치 상태가 다음 테스트로 넘어간다.
- **영향**: 2026-12-22 에 실제로 겪음 — 앞 테스트가 후진 기어로 끝나 다음 테스트가 실패. 각 테스트가 직접 `PlaceVehicle` 로 정리하지만 기어·방향 선택 같은 상태는 빠질 수 있다.
- **해결**: 공용 "차량 초기화" 도우미(기어·입력·장치·방향 포함), 또는 주행 테스트 그룹별로 프로세스 분리.

### TD-16 실제 지도 모드의 자동 주행 테스트 없음
- **현재 있는 것**: `Functional.Road.OceanAveSurfaceAndDrive` 는 타일셋 없이 Cesium 지오레퍼런스를 띄워 도로면을 배치하고 달린다(네트워크 없음). *(2026-12-22 정정: 이전 판은 "평면 좌표 변환으로 달린다" 고 잘못 적었다 — Codex 감사 지적.)*
- **없는 것**: 실제 게임 시작 경로(GameMode 가 고른 시작 위치·차로), 도로 이탈·복귀, 타일이 스트리밍되는 중의 주행. 실제 지도에 접속하는 자동 실행은 `mac-capture.sh cesium`(정지 스크린샷)과 `mac-world-source-check.sh` 뿐이다.
- **영향**: "화면의 타일과 도로면이 맞는지", "시작 차로가 맞는지" 는 자동으로 확인되지 않는다.
- **해결**: 타일 없이 GameMode 시작 경로를 그대로 타는 테스트(시작·양방향 R·이탈 복구) — CR-03·CR-06 과 함께.

### TD-17 라이선스 미해결
- Google Maps Platform 약관 §3.2.3(e): 화면에 그리지 않는 OSM 충돌 데이터가 "non-Google Map" 병용인지 공식 해석 없음.
- Cesium ion Community 는 개인·비상업 전용. 공개 배포·수익화 시 플랜 변경 필요.
- 엔진 템플릿 차량의 공개 저장소 재배포 가능 여부, Logitech SDK 재배포 조건, GitHub LFS 무료 한도 — 모두 미확인.
- **해결**: 외부 공개 전 Cesium(필요 시 Google)에 서면 문의. 개인 사용 단계에서는 진행 가능.

### TD-18 차량 에셋
- 실내 모델이 없어 운전석 시점이 "지붕선 아래에서 보닛을 보는" 수준. 스켈레탈 메시는 물리 골격이라 보이는 차체를 C++ 에서 본에 붙인다.
- **해결**: 실내·계기판·스티어링 휠이 있는, 라이선스가 명확한 차량 모델 확보(구매 또는 자체 제작).

### TD-19 Cesium 요청 캐시가 디스크에 남음
- **관찰**: 프로젝트 루트 `cesium-request-cache.sqlite` 54.8 MB (2026-12-21 23:41 기록). 응답 헤더 만료(약 3시간)가 지나도 파일에서 지워지지는 않는다(만료 항목이 재사용되지 않을 뿐인지는 미확인).
- **영향**: "헤더 범위 안에서만 캐시" 라는 결정과 실제 디스크 상태가 다를 수 있다. 커밋되지는 않는다(`.gitignore`).
- **해결**: 만료 항목 처리 방식을 Cesium 소스로 확인, 필요하면 실행 전 정리 스크립트.

### TD-20 `ARoadSurfaceActor` 중복 보관
- `Centerlines`, `WidthsCm`, `OsmIds`, `LaneCounts`, `Oneways` 와 `RoadData`(같은 값을 가진 `FRoadPolyline`)를 함께 보관. 한쪽만 고치면 어긋난다.
- **해결**: `RoadData` + 월드 좌표 중심선만 남긴다.

### TD-21 사운드·설정·메뉴 없음
- (당시 기록) 엔진음·타이어음 코드 없음, 일시정지 없음 → WD-007(절차 합성 소리), WD-011(Esc/P 일시정지와 조작 안내)로 생겼다. 남은 것: 설정 화면, 키 재지정, 그래픽 옵션. 종료는 창 닫기.

## P3

- **TD-22** HUD 문자열이 한국어 하드코딩(`WorldDriveHUDWidget.cpp`). `LOCTEXT` 와 `TEXT` 가 섞여 있다.
- **TD-23** `DefaultEngine.ini` 의 `AndroidFileServerRuntimeSettings` 블록(템플릿이 만든 `SecurityToken` 포함)은 쓰지 않는다. 실제 비밀 값은 아니지만 지워도 된다.
- **TD-24** `Saved/Telemetry/physics_baseline_*.csv` 가 실행마다 하나씩 쌓인다(현재 20여 개). 최신 N개만 남기는 정리 필요.
- **TD-25** CI 없음. GitHub 호스티드 러너에는 UE 가 없어 Windows PC 에 self-hosted 러너를 두는 방법뿐.
- **TD-26** `win-first-run.bat` 의 보고서 완전성 검사는 헤더와 단계 시작 표식의 존재만 본다(단계 출력 일부 유실·다른 실행의 보고서로 교체·검사 직후 이동은 못 잡는다). 최종 성공 문구 기록 실패 때 메시지의 누락 항목이 빈다. 진단 도구라 그대로 둠 (CONSULT-023 P2-06·P3-04). Windows 체크아웃 갱신이 git 번들 수작업이다(그 PC 에 GitHub 접근 없음).
- **TD-27** Cesium 필수화(WD-023) 뒤에 남은 죽은 경로: `WITH_CESIUM=0` 분기(`WorldDriveCesiumWorld.cpp` 등)와 `IsCompiledWithCesium()`, "Cesium 없이 빌드되어 건너뜀" 시험 경로, `check_automation_log.py --allow-skips`·`CESIUM_SKIPPED`, `win-test.bat`·`win-package-test.bat`·`mac-test.sh` 의 `WD_ALLOW_SKIPS`. 리뷰가 남긴 개선(CONSULT-024): `win-first-run.bat` 의 설치 검사가 `.uplugin` 존재만 본다(중단 표식·DLL·버전 미확인), 등록 시험이 콘텐츠 경로 등록만 보고 Cesium 기본 머티리얼 로드는 안 본다, 가용성 식이 게임 모드와 시험에 따로 적혀 있다(공통 함수로), 자격 없음 사유를 부정형 문자열로 검사한다.
- **TD-28** `BarrierScrape` 시험의 한계(CONSULT-025): 벽 접촉이 이어졌는지를 직접 재지 않는다(끝 위치만), 약 50 km/h 로 벽에 진입한 뒤의 감속과 바깥 벽을 보지 않는다, 두 번째 주행이 첫 주행의 기어·변속 상태를 이어받을 수 있다(`PlaceVehicle` 은 위치·속도만 초기화), 잠재 명령이 차량·트랙 객체 유효성을 매 단계 확인하지 않는다. 방호벽 약 490개의 충돌 몸체를 시작 때 한 번 더 만든다(문제가 측정되면 `PreRegisterAllComponents` 검토). 방호벽은 3 m 블록에 1 m 틈이 있다.
- **TD-29** WD-025 에서 남긴 것(CONSULT-027): `build_label.py make` 가 배타 생성 뒤 쓰기·다시 읽기에서 실패하면 원본 체크아웃에 파일이 남는다(다음 패키징이 안전하게 실패하고 손으로 지워야 한다), 파일 상태 조회 오류를 "없음" 으로 읽는 곳이 있다, BuildInfo 폴더는 폴더째 스테이징된다(허용 파일 검사 없음). HUD: 왼쪽 위 안내 상자와 오른쪽 위 출처 표시가 서로의 폭을 모른다(실제 출처 문구·긴 휠 이름·좁은 화면에서의 겹침 시험 없음), 실제 C 입력으로 뜨는 카메라 알림과 2초 만료 시험 없음. 안내의 우선순위를 한국어 머리말 문자열로 가른다(안내 종류로 바꿀 것). 종료 메뉴가 없어 운영체제 단축키를 안내한다.
- **TD-30** 최고 기록(WD-026)에서 남긴 것(CONSULT-028): 루트를 이름과 10 m 단위 길이로 가른다(같은 이름·비슷한 길이의 다른 루트를 못 가르고, 이름을 고치면 기록이 갈린다 — 랩 루트를 넣을 때 고정 RouteId 로), 차량 식별자가 로그용 `ToString()` 의 CRC 다(출력 형식을 바꾸면 기록이 갈리고, 설정 밖의 물리 코드 변경은 감지하지 못한다 — 그럴 때는 `RulesVersion` 을 올린다), 시험이 기록 경로를 되돌릴 때 이전 메모리 기록·미저장 상태까지 복원하지는 않는다, 저장은 밀리초·비교는 double, 실제 지도 루트의 출발 투영값 시험 없음, 기록 초기화 화면 없음(파일 두 개를 손으로 지운다).

## 점검했지만 문제를 찾지 못한 것

| 항목 | 확인 방법 | 결과 |
|---|---|---|
| API 키·토큰 커밋 | 추적 파일과 전체 이력에서 JWT·Google 키 모양 문자열 검색 | 0건. `Config/Secrets.ini` 는 ignore, 권한 600 |
| 우리 로그의 토큰 노출 | `RedactSecrets`, `Mask` + 테스트 `WorldDrive.World.RedactSecrets` | 가려짐. 단 Cesium 자체 로그(`LogCesium`)는 원문이 남음 (KNOWN_ISSUES) |
| Google 타일 충돌 생성 | `SetCreatePhysicsMeshes(false)` (`WorldDriveCesiumWorld.cpp`) | 꺼져 있음 |
| 메모리 누수 | UObject 는 `UPROPERTY`/`TObjectPtr`, 휠 장치는 `TUniquePtr`, 델리게이트는 `EndPlay` 에서 해제 | 눈에 띄는 누수 경로 없음. **프로파일러로 측정한 것은 아님** |
| ODbL 고지 | `Data/Roads/README.md`, JSON `attribution`, 로드 시 OSM 문구 없으면 거부 | 유지됨 |
| 플랫폼 격리 | Logitech 헤더 include 0건, `PLATFORM_WINDOWS` 블록은 `WorldDriveSteeringWheel.cpp` 한 곳 | 규칙 지켜짐 (Windows 코드가 아직 없어서이기도 함) |
- **TD-31** 실제 지도 요청 폭주 방지 장치 없음(WD-034 사고): 지도 연결 감시(`MapConnectTimeoutSeconds`)가 기본 꺼짐이고, 타일셋 로드 반복 횟수를 세어 끊는 장치가 없다. 실제 네트워크로 감시를 검증해 기본으로 켜고, 반복 감지(예: N초 안에 로드 시작 로그 M회)를 넣는다. 패키지 실제 지도 확인을 `win-package-test` 계열의 선택 단계로 만든다(요청 1회).
- **TD-32** HUD(WD-030)에서 남긴 것(CONSULT-030 P2): 휠이 연결됐지만 읽기에 실패해 키보드로 운전 중일 때 "휠: 연결됨" 과 키보드 조향이 함께 보일 수 있다(입력 장치 이름이 일시정지 화면으로 옮겨 가 구분이 안 된다), 긴 기어 문구 "선택 R (멈추면 전환)" 이 폭 72 의 기어 칸에 들어가는지 미확인 — G29 실기기가 생기면 화면으로 확인하고 고친다. 4:3 화면에서 루트 줄이 단어 중간에서 끊긴다.
- **TD-33** 그래픽 1차(WD-032)에서 남긴 것(CONSULT-031 P2): 품질 단계가 모듈 시작에서 콘솔 변수를 거는 방식이라 사용자 설정(GameUserSettings·Scalability)과의 소유권이 불명확, 적용 성공 로그는 "변수를 넣었다" 는 뜻일 뿐 렌더링이 그렇게 됐다는 증거가 아님, 스카이라이트 아래 반구 색 미적용, 맵 프로퍼티를 시험이 확인하지 않음, High 의 Lumen 은 SM6 쿠킹·측정 뒤로 보류, 구름 그림자를 싸게 켜는 방법(해상도·샘플 축소) 미조사, 실제 지도에서의 노출 범위·낮은 태양의 이중 그림자 미확인.
- **TD-34** 그래픽 2차(WD-033)에서 남긴 것(CONSULT-033 P2): 실제 지도에서 BeginPlay 순서에 따라 장식이 잠깐 만들어졌다 없어질 수 있음, 체크포인트 기둥의 발광 머티리얼이 실제 지도에도 적용됨, 셰이더 컴파일 실패는 폴백이 잡지 못함, 에셋 재생성 절차(`chmod u+w` 가 LFS 잠금 보호를 무력화, 중간 실패 시 일부만 갱신, 픽셀 해시 자동 대조 없음), 노면 셰이더가 액터의 Scale·Pitch·Roll 을 반영하지 않고 치수 상수가 여러 곳에 중복, 차체 크기 Sweep 으로 보이는 벽과 충돌을 견주는 시험 없음, 여러 시험이 루트 시계를 공유해 "도착" 로그가 엉뚱한 시험에서 찍힘.
- **TD-35** 운전 과제(WD-035)에서 남긴 것(CONSULT-032 P2): Mac 에서 시험이 GUID 기록 경로마다 `~/Library/Application Support/Epic/WorldDriveRecords-*` 빈 잠금 파일을 남긴다(지금 38개 — 시험이 쓴 경로의 잠금 파일만 정확히 지우는 공통 도우미가 필요. 전체 일괄 삭제·제품에서 매번 삭제는 하지 않는다), 알려진 과제 ID 의 단위 검증, 이전 실패 시 화면 안내 없음, 고속·횡거리·30 m 경계 시험, Enter·Backspace·페달 유지 전환 시험, 주행 기록이 결과를 폴링으로 감지, 차 앞끝 오프셋의 독립 측정 없음, `VehicleDriveFunctionalTests.cpp` 가 `FindGameWorld` 를 따로 정의해 유니티 빌드 묶음이 바뀌면 모호한 호출 오류가 날 수 있음. TD-30(기록 키)은 이 지시서로 해소.
