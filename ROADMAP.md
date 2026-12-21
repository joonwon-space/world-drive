# ROADMAP — WORLD DRIVE

표기: ✅ 검증 완료(검증 방법 명시) · ⏳ 진행 중/미검증 · ⬜ 시작 전

**규칙**: 완료 조건의 모든 항목이 실제로 실행·확인되어야 Phase 를 완료로 표시한다.

---

## Phase 0 — 개발 환경 및 Windows 빌드 구축 (⏳ 진행 중)

**목표**: Mac 에서 개발하고 Windows 에서 빌드·실행할 수 있는 기반.

완료 조건
- [x] Mac 개발 환경 확인 (UE 5.8.4, Xcode 27.3) — `Build.sh` 실행으로 확인
- [x] UE 5.8 C++ 프로젝트가 macOS 에서 컴파일 — `./Scripts/mac-build.sh` 성공
- [x] 자동화 테스트 실행 체계 — `./Scripts/mac-test.sh` 5/5 통과
- [x] Git + LFS 규칙(.gitattributes, .gitignore)
- [x] 아키텍처·로드맵·개발 문서
- [ ] **Windows 11 PC 에서 clone → 에디터 컴파일 성공** (Windows 미검증)
- [ ] **Windows 에서 자동화 테스트 통과** (Windows 미검증)
- [ ] Windows 에서 에디터 실행 확인
- [x] GitHub 원격에 push — origin/main

테스트 항목
- macOS: `mac-build.sh` 성공, `mac-test.sh` 종료 코드 0
- Windows: `Scripts\win-build.bat` 성공, `Scripts\win-test.bat` 에서 5개 테스트 Success
- Windows: G29 미연결 상태에서 에디터 실행 시 로그에 휠 백엔드 `None` (Phase 1 맵이 생긴 뒤 PIE 로 확인)

## Phase 1 — 테스트 트랙 및 키보드 차량 주행 (⏳ macOS 자동 검증 완료, 수동·Windows 확인 남음)

완료 조건
- [x] 평지 + 곡선 + 경사로가 있는 테스트 트랙 맵 (API 키 불필요) — `TestTrackActor` + `/Game/Maps/TestTrack`, 스크린샷 확인
- [x] Chaos Vehicles 기반 4륜 차량 1대 — 엔진 템플릿 SportsCar (저장소 미포함, 스크립트로 복사)
- [x] 키보드 입력이 `IVehicleInputSource` → `IVehicleControllable` 경로로 차량을 움직임 — 주행 테스트(Enhanced Input 액션 주입)
- [x] 추적 / 운전석 카메라 전환 — 캡처 테스트 스크린샷 확인 (운전석: 실내 모델 없음, 아래 한계 참고)
- [x] 속도·기어·입력 HUD (UMG, C++ 위젯 트리) — 스크린샷 확인
- [ ] **사람이 실제 키보드로 트랙 한 바퀴 주행** (Mac) — 미확인
- [ ] **Windows 에서 빌드·테스트·패키지(`win-package.bat`)** — Windows 미검증

테스트 항목 (자동, `./Scripts/mac-test.sh`)
- `WorldDrive.Input.Keyboard.*`: 입력 없을 때 0, 램프/복귀, 양쪽 동시 0, 잘못된 dt
- `WorldDrive.Core.Input.SelectActiveSource`: 휠 우선, 키보드 폴백
- `WorldDrive.Functional.TestTrack.AccelerateAndBrake`: 실제 맵에서 액셀 4초 → 20 km/h 초과·130 km/h 미만·10 m 이상 이동·전복 없음, 브레이크 3초 → 정지
- `WorldDrive.Functional.TestTrack.SteerThroughCurve`: 키보드식 on/off 조향으로 반원 곡선을 돌아 반대편 직선 도달 (13.8초)
- `WorldDrive.Functional.TestTrack.DriveOverRamp`: 경사로 3 m 오르고 내려옴, 전복 없음
- `WorldDrive.Functional.TestTrack.ResetFlippedVehicle`: 뒤집힌 차량이 R 키로 바로 섬
- `WorldDrive.Functional.TestTrack.HandbrakeSlowsVehicle`: 50 km/h 에서 2초 — 핸드브레이크 50→0, 타력 50→17
- `WorldDrive.Capture.TestTrackCameras` (`./Scripts/mac-capture.sh`): 카메라별 스크린샷 — 사람이 눈으로 확인

측정값 (macOS, 2026-12-21): 액셀 2초 63 km/h, 4초 110 km/h, 브레이크 3초 후 0 km/h

알려진 한계
- ~~가속 과다·타력 과다~~ → 실제 시간으로 잰 측정 오류 (2026-12-22, `PhysicsBaseline`). 월드 시간 0→100 9.1 s, 기어 연결 타력 0.22 g
- 차량 실내 모델이 없어 운전석 시점은 지붕선 아래에서 보닛을 보는 수준
- 키보드 → 키 매핑 단계 자체는 자동 테스트하지 않음 (액션 주입으로 그 이후 경로만 검증)

## Phase 2 — LA 산타모니카 실제 지도 연동 (⏳ 토큰 없이 가능한 부분 완료, 실제 타일 표시는 토큰 필요)

준비 완료 (macOS 테스트 통과)
- [x] `WorldDriveWorld` 모듈: 자격 증명 로드(환경변수 → `Config/Secrets.ini`), 마스킹, 월드 소스 선택 — `WorldDrive.World.*`
- [x] 키·플러그인이 없으면 오프라인 테스트 트랙으로 실행하고 이유를 로그로 남김 — 실행 로그 확인

착수 순서 (각 단계 사용자 승인 필요한 항목 🔒)
1. [x] Cesium for Unreal v2.32.0 설치 (사용자 승인 2026-12-21) — SHA-256 확인, macOS arm64 로드·빌드·전체 테스트 통과. 엔진 Marketplace 폴더에 설치 (DEVELOPMENT.md)
2. [x] Cesium ion 무료 계정(`joonwon-space`, Community)·전용 토큰 발급 (2026-12-21, 사용자 요청으로 Claude 가 진행, Google 로그인·이메일 인증은 사용자) → `Config/Secrets.ini`. 토큰 범위: `assets:read`, 자산 2275207 만
3. [~] Cesium 제공자 `AWorldDriveCesiumWorld`: 지오레퍼런스, Google 3D Tiles(ion 자산 2275207, 물리 메시 끔), 로드 실패 감지·오프라인 대체
   - [x] 지오레퍼런스 원점·축 방향·축척 — `WorldDrive.World.Cesium.GeoreferenceOrigin`
   - [x] 잘못된 토큰 → 401 감지 → 테스트 트랙으로 다시 열기 — `WorldDrive.World.Cesium.InvalidTokenReportsFailure` + `mac-world-source-check.sh invalid`
   - [x] 오류 메시지의 토큰 가림 — `WorldDrive.World.RedactSecrets`
   - [x] 정상 토큰으로 타일 표시·출처 표시 — `./Scripts/mac-capture.sh cesium` 스크린샷 (macOS, 2026-12-21). Ocean Ave 위 차량, 하단에 Cesium ion·Google Maps·Data attribution 표시 확인
4. [x] Ocean Avenue 원점 좌표 — 1550 Ocean Ave, TIGER + USGS 3DEP + NGS GEOID18 (DEVELOPMENT.md "원점 좌표"). 스크린샷에서 차량이 타일 도로면에 눈에 띄는 단차 없이 놓이고 진행 방향이 도로와 일치(눈으로 확인, 수치 측정은 안 함)
5. [x] 도로 데이터 결정 (2026-12-21, 사용자 위임 → Claude 와 GPT Astra 6.3 논의): **OSM 도로 중심선(ODbL) + USGS 3DEP 고도(퍼블릭 도메인)**. 근거·리스크는 DEVELOPMENT.md "도로 데이터 결정"
6. [x] 주행용 도로·충돌 생성 — `WorldDriveRoad` 모듈, Ocean Ave 35개 구간 약 3.4 km, 화면에 그리지 않는 충돌 전용
   - [x] 충돌 표면: 중심점 442/442 적중, 높이 오차 ≤ 2.2 cm — `WorldDrive.Functional.Road.OceanAveSurfaceAndDrive`
   - [x] 실제 주행: 생성된 노면 위 약 300 m 키보드식 주행, 중심선 최대 이탈 0.5 m, 전복 없음 — 같은 테스트
   - [x] 실제 지도 모드에서 차량이 도로 위에 놓이고, 출처 표시(OSM·USGS 오른쪽 위 / Google·Cesium 왼쪽 아래) 화면 확인 — `mac-capture.sh cesium`
   - [ ] 타일 노면과의 높이 차이 수치 측정 — Google 타일에서 값을 뽑을 수 없으므로 눈으로만 확인 (허용 오차 정의 미정)
   - [x] 차량을 오른쪽 차로에 놓기 — 자동 테스트(지리 방향·분기점). 우회전 전용 차로는 건너뜀(turn:lanes). 화면 확인 안 함
   - [x] 교차 도로(교차점에서 150 m) — 자동 테스트(이음매 턱·끊김). 비스듬한 분기·교차 도로끼리 겹침은 미처리

완료 조건
- Cesium for Unreal (5.8 지원 버전) 설치, 지오레퍼런스를 Ocean Avenue 부근에 설정
- Google Photorealistic 3D Tiles 표시(ion 또는 직접 키, 비용 승인 후), 출처 표시 화면 노출
- 키가 없으면 테스트 트랙으로 자동 대체되고 오류 없이 실행
- Ocean Avenue 구간 주행용 도로·충돌을 라이선스 확인된 데이터로 생성 (Google 데이터 미사용)
- 도로가 3D 타일 표면과 시각적으로 크게 어긋나지 않음(허용 오차는 Phase 2 시작 시 정의)

테스트 항목
- 키 없음/잘못된 키/정상 키 세 경우 실행 — 모두 ✅ (macOS). 정상 키는 정지 상태 스크린샷까지만, 주행은 미검증
- 출처 표시가 항상 보이는지 스크린샷 확인
- 도로 이탈 없이 Ocean Avenue 지정 구간 주행 — 자동화 테스트 ✅ (300 m), 사람이 직접 주행 ⏳

## Phase 3 — Logitech G29 입력 지원 (⏳ 플랫폼 공통 부분 완료, Windows 실기기 필요)

진행 (macOS 자동화 테스트로 확인, 가짜 휠 장치 사용 — 실기기 아님)
- [x] `FSteeringWheelCalibration`: 원시 값 → 휠 각도 → 조향 락 기준 -1~1, 페달 뗌/밟음 값으로 0~1, 데드존, 핸드브레이크 버튼 — `WorldDrive.SteeringWheel.Calibration.*`
- [x] 보정 값 저장/불러오기 (`GameUserSettings.ini` [WorldDrive.SteeringWheel]), 잘못된 값 거부 — `Calibration.ConfigRoundTrip`
- [x] `FSteeringWheelInputSource` + PlayerController 우선순위(휠 → 키보드), 해제 시 키보드 폴백·재연결 시 복귀 — `SteeringWheel.InputSourceFallback`, `Functional.TestTrack.WheelDriveAndFallback`
- [ ] G29 원시 값 범위(`LogitechG29Default`)는 **추정값** — Windows 실기기로 확인 필요
- [ ] Windows 백엔드 (Logitech SDK / GameInputWindows / RawInput 비교) — Windows 필요
- [ ] 보정 UI (중앙 잡기, 페달 끝값 측정) — 실기기와 함께

완료 조건
- Windows 에서 G29 조향·3페달·버튼 입력이 `IVehicleInputSource` 로 들어옴
- 백엔드 선택: Logitech SDK vs GameInputWindows vs RawInput(Deprecated) 실측 비교 후 결정, 근거 기록
- 캘리브레이션(중앙, 회전각 900°, 페달 범위) 저장
- 실행 중 연결/해제 시 키보드로 자동 폴백, 재연결 시 복귀
- macOS 빌드 영향 없음

테스트 항목
- 자동화: 원시값 → 정규화 매핑(기존 테스트 확장), 연결 해제 폴백
- 수동(G29 실기기): 각 축 끝값, 페달 반전 여부, 핫플러그

## Phase 4 — 포스 피드백 및 차량 물리 고도화 (⬜)

완료 조건
- 속도 의존 센터링, 노면 진동, 충돌 충격 FFB
- FFB 강도 설정, 장치 없을 때 FFB 비활성
- 차량 물리 파라미터(타이어, 서스펜션, 기어비) 데이터 에셋화
- Telemetry: 속도/조향/페달/FFB 출력 기록·그래프

진행
- [x] 물리 기준선 측정·테스트 시간축 교정 — `Functional.TestTrack.PhysicsBaseline`, 고정 스텝·렌더링 교차 확인 (TASKS.md)

테스트 항목
- 자동화: FFB 계산 함수(차량 상태 → 힘) 단위 테스트
- 수동: G29 로 저속/고속 조향감 비교

## Phase 5 — LA 오픈월드 확장 (⬜)
산타모니카 → 인접 지역 도로망 확장, 내비게이션, 기본 교통, 날씨·시간대, 오디오.
완료 조건·테스트는 Phase 4 종료 시 구체화.

## Phase 6 — 미션 및 게임 콘텐츠 (⬜)
드라이브 루트, 체크포인트, 저장/불러오기, 설정 UI.

## Phase 7 — 세계 도시, VR, 멀티플레이 확장 (⬜)
도시 추가 파이프라인, VR(OpenXR), 멀티플레이. 각 항목은 별도 타당성 검토 후 착수.
