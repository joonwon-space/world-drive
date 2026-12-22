# TASKS

표기: [x] 완료(검증 방법) · [ ] 미완료 · 🔒 사용자 결정/승인 필요

현재 수치·진행률은 [PROJECT_STATUS.md](PROJECT_STATUS.md), 작업 상세(목적·완료 기준·리스크)는 [ROADMAP.md](ROADMAP.md) 의 같은 ID.

## 지금 할 일 (2026-12-22 결산 뒤 재정렬)

신규 기능보다 **현실 확인**이 먼저다. 위에서부터 한다.

### CTO 지시서 (원본: docs/management/DEVELOPMENT_ORDERS.md — CTO 는 Fable 5.2, 2026-12-22 이관)
- [x] **WD-001** 기본 자동화에서 지도 요청·자격 접근 분리 — 승인·main 병합 (`b79c983`). GPT Astra 6.3 독립 리뷰 2회. 실제 네트워크 401·Windows 는 미검증
- [x] **WD-006** 스로틀 연동 변속 — 승인·main 병합 (`dd808c6`). 50 km/h 정속 3단 1515 rpm. 사람 주행 확인 안 함, 키보드 정속 시 2↔3단 왕복은 알려진 한계
- [x] **WD-007** 엔진·바람·스키드 소리 (절차 합성) — 승인·main 병합 (`32e9588`). 재생 경로는 음소거 실행으로 확인. **사람이 들어 본 적 없음** → 🔒 PO 청취
- [x] **WD-009** 도로 이탈 자동 복귀 — 승인·main 병합 (`2e89c8b`). 자동 테스트로 확인(강제 이탈·후진 이탈·일방통행 종점·먼 구간). **실제 지도·사람 주행 미확인** → 🔒 PO 주행 때 복귀 위치·방향 확인. 잔여: Pawn 소실 시 재스폰(WD-003)
- [x] **WD-008** 드라이브 루트 (체크포인트 6개, 남은 거리, 시간, 도착 화면, Backspace 다시 시작) — 승인·main 병합 (`f86e6a2`). 자동 테스트로 확인. **화면을 눈으로 본 적 없음, 실제 지도 미확인** → 🔒 PO 주행 때 HUD·표식·도착 패널 확인
- [x] **WD-010** 캡처에 드라이브 루트 화면(통과 알림·도착 패널) 추가 — 승인·main 병합 (`714039a`). 테스트 트랙·추적 카메라에서 두 화면을 CTO 가 PNG 로 확인. **사람 확인·실제 지도·운전석 카메라 미확인**
- [x] **WD-011** Esc/P 일시정지와 조작 안내 화면 — 승인·main 병합 (`29fccb9`). 키 주입 자동 테스트와 캡처 PNG 로 확인. **실제 키보드·멈춘 동안의 소리·사람 확인 없음** → 🔒 PO 주행
- [x] **WD-012** 일시정지 중 차량 소리가 멎는지 탐침으로 확인 (`cdb732b`, `./Scripts/mac-audio-probe.sh`) — 합성 프레임이 멈춘 동안 0. 귀로 들은 확인은 없음
- [x] **WD-013** Mac 패키징 점검 (`f188d8b`, `./Scripts/mac-package-check.sh`) — 실제 패키지에서 비밀 파일 없음·도로 데이터 있음 확인, **패키지된 게임으로 자동화 전체 통과(첫 패키지 실행)**. Windows 패키지는 미검증 → 🔒 S-02
- [x] **WD-014** F 키(휠 주행 방향)의 일시정지 풀림 시험 추가 (`9c5a871`) — 가짜 휠, 음성 확인 포함
- [x] **WD-005** 실제 지도 시작 감시 (`b3b19a4`) — 제한 시간 안에 루트 타일셋이 없으면 테스트 트랙으로 대체. 오프라인 시험 통과. **기본 꺼짐, 실제 네트워크로 미검증** → 🔒 PO 승인(실제 네트워크 시험) 뒤 켠다. CR-24 는 열림(루트 이후 실패는 미복구)
- [x] **WD-018** 첫 주행 준비: `mac-play.sh`(+`--tune`)와 `docs/FIRST_DRIVE.md` (`11c65f0`) — 자동 종료 실행으로 뜨는 것·값 적용 확인. **사람이 써 본 적 없음** → 🔒 PO 주행(S-01)은 이 스크립트로
- [x] **WD-017** 패키지된 Mac 게임에서 차량 설정 덮어쓰기 확인 (`c67def7`) — 실행 인자(자동)·저장 폴더 Game.ini(수동 1회). **Windows·Shipping 미검증** → 🔒 S-02
- [x] **WD-016** 대체 사유·차량 설정 거부를 화면에 안내 (`7ff49b0`) — 기능 시험·실제 시작 경로 로그·캡처 PNG 로 확인. **실제 지도 화면·다른 해상도·사람 확인 없음** → 🔒 PO 주행
- [x] **WD-015** 차량 물리·변속 값을 설정으로 (TD-09, `0428e74`) — 변경 전후 주행 CSV 동일, 설정 파일 양성·음성 대조. 값은 바꾸지 않았다. **패키지·Saved/Config·Windows 에서의 덮어쓰기 미검증**
- [x] **WD-002** 캡처·맵 생성 도구가 기존 결과를 지우지 않게 (CR-01) — 승인·main 병합 (`f57a64d`). 격리 사본에서 정상·재실행·실패·중단 시험. 오프라인 캡처로 WD-008 대기 화면을 처음 확인. **실제 지도 캡처·Windows bat 미검증**
- [ ] **WD-003** 시작 차로·도로 이탈 복구 — 조사 완료(원인: 자전거 차로 미반영). 차로 보정은 PO 주행 뒤 확정, 이탈 자동 복귀는 진행 가능
- [x] **WD-004** Windows 첫 실행 준비 — Mac 에서 가능한 부분 승인·main 병합 (`9f9e49e`). 공통 테스트 판정, 배치 파일 실패 판정, `win-first-run.bat`, 비밀 파일 패키지 차단. **배치 파일은 실행된 적 없음, 비밀 파일 차단은 실제 패키지로 미확인** → 🔒 S-02 (Windows PC)
- 우선순위 결정과 근거: `docs/management/DECISION_LOG.md` D-12. 첫 기술 협의: `docs/management/TECHNICAL_CONSULTATIONS.md` CONSULT-001

### 사용자가 직접 해야 하는 것 🔒
- [ ] **S-01** Mac 에디터에서 직접 주행: 테스트 트랙 10분 + Ocean Ave(토큰 켠 상태) 10분. 조작감·카메라·감속·차로 위치·타일 화면을 각각 "괜찮음/고칠 것" 으로 기록
- [ ] **결정**: 도로 높이에서 본 Google 사진측량 타일 화면을 받아들일 수 있는가 (PROJECT_STATUS.md 9장 5번) — M-07 착수 조건
- [ ] **준비**: Windows PC (UE 5.8.4 + Visual Studio), 실제 그래픽카드 모델·VRAM 확인, G29 + G HUB
- [ ] **확인**: 승인된 작업을 CTO 재량으로 커밋·병합·푸시해도 되는지 (지금은 요청하실 때만 함, D-13)
- [ ] **결정**: 운전석 실내가 있는 차량 에셋을 구매할지·예산 (M-06)
- [ ] **결정**: 외부 공개·배포 의사 (있으면 M-11 라이선스 서면 문의)

### 다음 세션 (Mac 만으로 가능)
- [ ] **S-06** 오른쪽 차로 배치가 화면에서 자전거 칸으로 보이는 원인 조사 (OSM `cycleway`·`parking` 태그, 폭 추정) — S-01 뒤
- [ ] **M-01** 휠 장치 인터페이스 확장 (힘 출력, 기능 조회, 버튼 에지 → D/R·카메라·리셋)
- [ ] **S-08** HUD 조작 안내에 F 키 추가
- [ ] **M-05** 스로틀 연동 변속 + 차량 물리 값 데이터 에셋화 — S-01 결과를 본 뒤

### Windows PC 가 생기면
- [ ] **S-02** 첫 빌드·테스트·패키지 — `Scripts\win-first-run.bat` 하나를 실행하고 `Saved\Logs\win-first-run-<시각>.txt` 를 돌려준다 ([BUILD_WINDOWS.md](BUILD_WINDOWS.md)). 첫 패키지는 남에게 주기 전에 `Secrets` 가 없는지 직접 확인
- [ ] **S-03** `win-test.bat` 고정 시간 간격·공통 판정 — 스크립트는 WD-004 로 준비됨. Windows 에서 `RESULT: PASS` 와 Mac 과 같은 테스트 이름이 나오는지 확인하면 닫는다
- [ ] **S-04** RX 590 기준선 벤치마크 (기본값, 3장면)
- [ ] **S-05** 낮음/중간 그래픽 프리셋
- [ ] **S-07** 고FPS(극소 dt) 보호
- [ ] **M-02 ~ M-04** G29 백엔드 → 실측 보정 → 기본 포스 피드백

### 그 뒤 (MVP 까지)
- [ ] **M-06** 운전석 차량 에셋 · **M-07** 산타모니카 도로 확장(새 파이프라인) · **M-08** 최소 사운드 · **M-09** 설정·토큰 입력 · **M-10** MVP 패키지 플레이테스트

---

# 이력 (Phase 별 완료·미완료 — 기존 내용 보존)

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

## Phase 2 — Ocean Ave 범위 구현 완료, 사람 확인 남음

- [x] `WorldDriveWorld`: 자격 증명 로드·마스킹, 월드 소스 선택 — 테스트 2개
- [x] `Config/Secrets.ini.example`
- [x] Cesium for Unreal v2.32.0 설치 (승인 후) — SHA-256 확인, macOS 빌드·테스트 통과. `install-cesium.sh/.bat`
- [x] Cesium ion 무료 계정·전용 토큰 → `Config/Secrets.ini` (커밋 안 됨)
- [x] Cesium 제공자 `AWorldDriveCesiumWorld` (지오레퍼런스, Google 타일셋 생성, 실패 감지) — 테스트 3개
- [x] 잘못된 토큰 → 테스트 트랙 자동 대체 — 실제 게임 실행으로 확인 (`mac-world-source-check.sh invalid`)
- [x] 정상 토큰으로 Google 3D Tiles·출처 표시 화면 확인 — `mac-capture.sh cesium` 스크린샷
- [ ] 🔒 사람이 Cesium 모드에서 Ocean Ave 를 직접 주행해 보기 (주행면은 OSM+USGS 도로면) → S-01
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

## Phase 4 — 차량 물리 기준선 (GPT Astra 6.3 과 논의해 "측정부터" 진행)

- [x] 물리 기준선 측정 테스트 `Functional.TestTrack.PhysicsBaseline` — 0→50/100, 기어 연결 타력, 매 프레임 텔레메트리 CSV(`Saved/Telemetry/`). 고정 30/60/120 fps·기본·렌더링(82 fps) 비교 1~3% 이내, 반복 동일
- [x] 테스트 시간축 교정: 월드 시간 대기(`FWaitWorldSeconds`, 실제 시간 제한 시 실패), `mac-test.sh` 고정 1/60 s — 전체 33개 2회 통과
- [x] 중립 타력 측정 — `PhysicsBaseline` C. 안 먹던 원인은 스로틀이 남은 프레임에 중립을 넣은 것. 엔진 브레이크 0/0.03/0.04/0.2 대조 측정으로 감속 원인 분리(엔진 브레이크 토크가 전부, 나머지 0.02 g)
- [x] `EngineBrakeEffect` 0.2 → 0.03 (페달 뗌 0.25 g → 0.06 g, 목표 0.03~0.06 g). 테스트로 0.02~0.08 g 고정, 전체 36개 통과. 사람 주행 확인 안 함
- [ ] 변속 RPM 튜닝: Chaos 자동변속은 업시프트 RPM 이 하나뿐(스로틀 무관)이라 50 km/h 정속에서도 1단 3800 rpm. 후보 3500/1500 비교 또는 스로틀 연동 변속 직접 구현 (목표: 50 km/h 정속 1500~2300 rpm, 0→100 8.5~10.5 s 유지)
- [x] 휠(G29) 은 브레이크로 후진하지 않음, 주행 방향 D/R 선택(키보드 F) — 사용자 위임으로 결정. `Functional.TestTrack.WheelDirectionSelect`(가짜 휠) 등 3개, 전체 36개 통과. 실기기·Windows 미검증
- [ ] G29 버튼(패들 등)으로 D/R 전환 매핑 — 🔒 Windows·실기기에서 버튼 번호 확인 필요. 지금은 키보드 F 로만 전환
- [ ] 실제 게임의 아주 높은 FPS(극소 dt) 보호 — 프레임 상한 또는 물리 고정 스텝 검토
- [ ] 물리 파라미터 데이터 에셋화, FFB 계산 함수 + 단위 테스트

## 확인하지 못한 것 / 알려진 한계
- ~~가속 과다(0→100 3.5초)~~ → **측정 오류**: 실제 시간으로 기다려서 생긴 값. 월드 시간 0→100 9.1~9.2 s(134 m), 렌더링(82 fps) 9.14 s 로 일치 — `PhysicsBaseline`
- 타력 감속: 엔진 브레이크 값 조정 후 50→46.9 km/h/2 s(0.06 g). 사람이 운전해 체감을 확인하지 않음. 정속 주행 뒤 타력(풀 액셀 직후가 아닌 경우)은 따로 재지 않음
- 키보드는 S 를 계속 누르면 멈춘 뒤 후진(아케이드, 의도된 동작). 휠은 D/R 선택으로만 후진하며 전환 키가 키보드 F 뿐임(휠 버튼 매핑 없음)
- 차량 실내 모델 없음 → 운전석 시점 제한. 라이선스 명확한 차량 에셋 필요
- 엔진 템플릿 차량 에셋의 공개 재배포 가능 여부 미확인 → 저장소 미포함, 스크립트 복사
- `t.MaxFPS` + `-nullrhi` 멈춤 원인 미확인
- Logitech SDK 재배포 라이선스, Google §3.2.3(e) 해석 — Phase 2~3 전 확인
- ~~`AccelerateAndBrake` 간헐 실패~~ → 헤드리스 극소 dt(0.0005 s) 수치 문제로 확인, 테스트는 고정 1/60 s 로 해결 (DEVELOPMENT.md). 극소 dt 에서 Chaos 가 멈추는 내부 원인은 미확인
- 교차 도로 한계: 45° 미만으로 비스듬히 갈라지는 길(Neilson Way·East Ocean Ave·Ocean Way·North Ocean Ave 등 남쪽 분기) 제외, 경사 15% 초과(DEM, Seaside Terrace) 제외, Colorado Ave(부두 쪽 11 m) 제외. 교차 도로끼리 만나는 곳의 겹침은 처리하지 않음. 주 도로가 교차점에서 끝나는 T자에서는 바깥 모서리에 작은 틈이 남을 수 있음(1 m 덜 자르기로 줄임, 테스트는 중심·±80 cm 선만 확인)
- Cesium 모드: Ocean Ave·교차 도로 밖은 주행면이 없음 → 원점 60 m 아래 안전 바닥에 떨어지면 R 로 가장 가까운 도로 위 복귀
- Cesium 자체 로그에 잘못된 토큰 원문이 남음 (플러그인 동작, `Saved/Logs` 공유 주의)
- (2026-12-22 결산 스크린샷) 실제 지도에서 차량이 주행 차로가 아닌 길가 자전거 표시 칸에 놓인 것으로 보임 — 원인 미확인 (S-06)
- (2026-12-22 결산 스크린샷) 도로 높이에서 Google 사진측량 타일의 건물·나무가 뭉개져 보임 — 수용 여부는 사용자 결정
