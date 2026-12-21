# TASKS

표기: [x] 완료(검증 방법) · [ ] 미완료 · 🔒 사용자 결정/승인 필요

## Phase 0 — Mac 쪽 완료, Windows 확인 남음

- [x] Mac 환경·UE 5.8.4·Xcode 27.3 확인, 호환성 조사 — DEVELOPMENT.md
- [x] 최소 C++ 프로젝트, Git LFS, 문서 8종, GitHub push
- [ ] Windows PC: clone → `import-engine-vehicle.bat` → `win-build.bat` → `win-test.bat` (Windows 미검증)
- [ ] Windows PC: 툴체인 버전 기록 (VS, MSVC, Windows SDK)

## Phase 1 — 진행 중

- [x] `WorldDriveVehicle`: Chaos 차량 Pawn, `IVehicleControllable` 구현 — 주행 테스트 통과
- [x] `WorldDriveInput`: 키보드 소스(램프·복귀), Enhanced Input 액션 C++ 생성 — 단위 테스트 3개
- [x] 활성 입력 소스 선택(`SelectActiveSource`) — 단위 테스트
- [x] `ATestTrackActor` (평지·타원 코스·경사로) + `/Game/Maps/TestTrack` (Python 생성) — 스크린샷
- [x] 추적/운전석 카메라, C 키 전환 — 캡처 테스트 스크린샷
- [x] `WorldDriveUI`: UMG HUD (속도·기어·rpm·페달·조향·입력 장치) — 스크린샷
- [x] 실제 맵 주행 자동 테스트 (액셀·브레이크) — macOS 통과
- [ ] 🔒 사람이 키보드로 직접 주행해 조작감 확인 (Mac 에디터 Play)
- [ ] Windows 빌드·테스트·패키지 (Windows 미검증)
- [x] 곡선·경사로 자동 주행 테스트 (키보드식 on/off 조향) — macOS 통과
- [x] 차량 리셋(R), 핸드브레이크 자동 테스트 — macOS 통과

## Phase 2 — 준비 중

- [x] `WorldDriveWorld`: 자격 증명 로드·마스킹, 월드 소스 선택 — 테스트 2개
- [x] `Config/Secrets.ini.example`
- [x] Cesium for Unreal v2.32.0 설치 (승인 후) — SHA-256 확인, macOS 빌드·테스트 통과. `install-cesium.sh/.bat`
- [x] Cesium ion 무료 계정·전용 토큰 → `Config/Secrets.ini` (커밋 안 됨)
- [x] Cesium 제공자 `AWorldDriveCesiumWorld` (지오레퍼런스, Google 타일셋 생성, 실패 감지) — 테스트 3개
- [x] 잘못된 토큰 → 테스트 트랙 자동 대체 — 실제 게임 실행으로 확인 (`mac-world-source-check.sh invalid`)
- [x] 정상 토큰으로 Google 3D Tiles·출처 표시 화면 확인 — `mac-capture.sh cesium` 스크린샷
- [ ] 🔒 사람이 Cesium 모드에서 Ocean Ave 를 직접 주행해 보기 (주행면은 임시 평면)
- [x] 자동화 테스트는 토큰이 있어도 항상 오프라인 (`?WorldSource=Offline`) — 무료 한도 보호
- [x] Ocean Avenue 원점 좌표 (TIGER + USGS + NGS, DEVELOPMENT.md)
- [ ] Google 직접 키 경로 (현재 미구현 → 테스트 트랙으로 대체하고 로그에 명시)
- [x] Cesium 요청 캐시 정책: Cesium 기본 캐시(Cache-Control 헤더 범위) 허용 — 사용자 결정 2026-12-21
- [x] 도로 데이터 결정: OSM + USGS 3DEP (GPT Astra 6.3 논의, DEVELOPMENT.md)
- [x] `WorldDriveRoad`: 도로 데이터 로드·띠 메시 충돌·가장 가까운 도로 찾기, R 리셋 시 도로 위로 — 테스트 4개
- [x] `Scripts/Data/build_roads.py`: OSM 받기·USGS 고도 샘플링·가공, 데이터 ODbL 고지 (`Data/Roads/README.md`)
- [x] 차량을 오른쪽 차로에 배치 (시작·R 리셋) — `Road.RightLaneOffset` + Ocean Ave 기능 테스트(지리 방향·분기점). 사람 눈으로 화면 확인은 안 함
- [x] 오른쪽 차로가 우회전 전용이면 직진 가능한 차로로 — `build_roads.py` 가 방향별 차로 수·`turn:lanes` 를 JSON 에 포함, `Road.RightLaneOffset` + Ocean Ave 기능 테스트(실제 구간 4곳 숫자 고정)
- [x] 교차 도로 추가 (교차점에서 150 m) — `build_roads.py` 교차 도로 30개 받아 23조각 사용, Ocean Ave 주행면과 겹치는 부분 잘라 내고 가장자리 높이를 맞춘 뒤 20 m 완화. 기능 테스트: 이음매 22곳(중심·좌우 바퀴 선, 25 cm 간격 끊김, 1 m 간격 턱), Ocean Ave 오른쪽 차로 턱 3.8 cm 이하. 사람 주행 확인 안 함
- [ ] 교차 도로 보완: 남쪽 분기(Neilson Way 등 비스듬한 분기)·교차 도로끼리 만나는 곳·T자 바깥 모서리 (교차로 면 패치가 필요)
- [ ] 🔒 외부 플레이테스트·배포 전: Cesium/Google 에 비가시 OSM 충돌 병용 가능 여부 서면 확인

## Phase 3 — 플랫폼 공통 부분 진행

- [x] 휠 보정(`FSteeringWheelCalibration`) — 단위 테스트 3개
- [x] 휠 입력 소스·키보드 폴백·재연결 — 단위 테스트 + 트랙 주행 테스트 (가짜 휠)
- [ ] 🔒 Windows + G29 실기기: 원시 값 범위 확인, 백엔드 구현·비교 (Windows 미검증)
- [ ] 보정 UI

## 확인하지 못한 것 / 알려진 한계
- 가속이 일반 승용차보다 빠름 (0→100 약 3.5초). 원인 미확인 → Phase 4
- 타력 주행 감속이 과함 (50→17 km/h / 2초) → Phase 4
- 차량 실내 모델 없음 → 운전석 시점 제한. 라이선스 명확한 차량 에셋 필요
- 엔진 템플릿 차량 에셋의 공개 재배포 가능 여부 미확인 → 저장소 미포함, 스크립트 복사
- `t.MaxFPS` + `-nullrhi` 멈춤 원인 미확인
- Logitech SDK 재배포 라이선스, Google §3.2.3(e) 해석 — Phase 2~3 전 확인
- 주행 테스트 `AccelerateAndBrake` 간헐 실패(차량이 액셀에 반응 안 함) 2회 관측, 원인 미확인 — DEVELOPMENT.md 알려진 문제
- Ocean Ave 주행 테스트가 한 번 56.7초(평소 11초, 제한 60초) 걸림 — 같은 계열 의심, DEVELOPMENT.md
- 교차 도로 한계: 45° 미만으로 비스듬히 갈라지는 길(Neilson Way·East Ocean Ave·Ocean Way·North Ocean Ave 등 남쪽 분기) 제외, 경사 15% 초과(DEM, Seaside Terrace) 제외, Colorado Ave(부두 쪽 11 m) 제외. 교차 도로끼리 만나는 곳의 겹침은 처리하지 않음. 주 도로가 교차점에서 끝나는 T자에서는 바깥 모서리에 작은 틈이 남을 수 있음(1 m 덜 자르기로 줄임, 테스트는 중심·±80 cm 선만 확인)
- Cesium 모드: Ocean Ave·교차 도로 밖은 주행면이 없음 → 원점 60 m 아래 안전 바닥에 떨어지면 R 로 가장 가까운 도로 위 복귀
- Cesium 자체 로그에 잘못된 토큰 원문이 남음 (플러그인 동작, `Saved/Logs` 공유 주의)
