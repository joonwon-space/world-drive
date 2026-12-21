# ROADMAP — WORLD DRIVE

2026-12-22 중간 결산([PROJECT_STATUS.md](PROJECT_STATUS.md))을 반영해 **앞부분(1~5장)을 새로 썼다.** 뒤쪽 "Phase 별 완료 조건" 은 기존 내용과 체크 이력을 그대로 둔다.

표기: ✅ 검증 완료(검증 방법 명시) · ⏳ 진행 중/미검증 · ⬜ 시작 전

**규칙**: 완료 조건의 모든 항목이 실제로 실행·확인되어야 Phase 를 완료로 표시한다.

## 1. 재수립 원칙

1. **현실 확인이 먼저.** 사람 주행과 Windows 첫 실행이 끝나기 전에는 새 기능을 넣지 않는다.
2. **MVP 를 좁게.** Windows + G29(또는 키보드) + 운전석 + 산타모니카 일대. 교통·날씨·미션·다른 도시는 MVP 밖.
3. **범위를 넓히기 전에 방식을 정한다.** 도로 파이프라인은 지금 방식으로 LA 까지 못 간다. 넓히는 시점에 새로 설계한다.
4. **측정 없이 최적화·튜닝하지 않는다.**

### Phase 번호
저장소 번호를 유지한다. 요청서 번호와의 대응은 PROJECT_STATUS.md 2장. 운전석은 **Phase 4.5** 로 추가했다.

| 저장소 Phase | 내용 | 진행 (2026-12-22) |
|---|---|---|
| 0 | 개발 환경·Windows 빌드 | 약 65% — Windows 쪽 0 |
| 1 | 테스트 트랙·키보드 주행 | 약 70% — 사람·Windows 확인 남음 |
| 2 | 산타모니카 실제 지도·도로 | Ocean Ave 범위 약 85% |
| 3 | G29 입력 | 약 35% — 공통 로직만 |
| 4 | 포스 피드백·물리 고도화 | 약 15% |
| 4.5 | 운전석·현실적 운전 환경 (신설) | 약 5% |
| 5 | LA 확장, 교통·날씨·내비 | 0% |
| 6 | 미션·콘텐츠 | 0% |
| 7 | 심레이싱 확장·세계 도시·VR·멀티 | 0% |

## 2. 일정 가정

- 작업량 단위 **세션** = Claude Code 반나절 집중 작업 1회. 하루 1~2 세션.
- **Windows PC(UE 5.8·Visual Studio 설치 가능)와 G29 를 사용자가 쓸 수 있다**고 가정한다. 없으면 S-02 이후 대부분이 멈춘다.
- Windows 첫 빌드, G29 백엔드, RX 590 성능은 해 본 적이 없어 **추정 오차가 가장 크다** (2배까지 밀릴 수 있음).
- 장기 계획(3~6개월)은 방향만 적는다. 날짜는 의미가 없다.

## 3. 단기 계획 (다음 세션 ~ 1주)

| ID | 작업 | 우선 | 목적 | 선행 | 구현 방법 | 작업량 | 완료 기준 (DoD) | 테스트 방법 | 리스크 |
|---|---|---|---|---|---|---|---|---|---|
| S-01 | **사용자 직접 주행 (Mac)** | P0 | 숫자로만 통과한 조작감·차로 배치·감속·타일 품질을 사람 기준으로 확인 | 없음 | 에디터 Play 로 테스트 트랙 10분, 토큰 켠 Ocean Ave 10분. 느낀 점을 항목별로 기록 | 사용자 30분 | 조작감·카메라·감속·차로 위치·타일 화면 각각 "괜찮음/고칠 것" 이 TASKS.md 에 적힘 | 사람 | 없음 |
| S-02 | **Windows 첫 빌드·테스트·패키지** | P0 | 목표 환경 첫 확인 | Windows PC, UE 5.8, VS | BUILD_WINDOWS.md 첫 실행 체크리스트. 컴파일 오류 수정 | 1~3 세션 | `win-build.bat` 성공, `win-test.bat` 36개 Success, `win-package.bat` 로 만든 실행 파일이 테스트 트랙에서 뜸. 툴체인 버전 기록 | 스크립트 종료 코드 + 사람이 실행 | MSVC 전용 컴파일 오류, 헤드리스 dt 차이, Cesium 설치 권한 |
| S-03 | `win-test.bat` 고정 시간 간격 + Windows 스크립트 정리 | P1 | Mac 과 같은 테스트 조건 | S-02 와 함께 | `-UseFixedTimeStep -FPS=60` 추가, 결과 요약 출력 | 0.2 세션 | Windows 테스트 결과가 Mac 과 같은 36개 | `win-test.bat` | 낮음 |
| S-04 | **RX 590 기준선 벤치마크** | P1 | 성능 목표 달성 가능 여부 판단 | S-02 | 패키지 빌드로 테스트 트랙·Ocean Ave 정지·Ocean Ave 주행 3장면, 기본값과 낮은 프리셋. `stat unit`, `stat gpu`, VRAM 기록 | 1 세션 | 1080p 에서 장면별 평균·최저 FPS, GPU·VRAM 수치가 PROJECT_STATUS.md 에 측정값으로 기록 | 측정 | 기본값에서 매우 낮게 나올 수 있음 → S-05 로 |
| S-05 | 그래픽 프리셋(낮음/중간) | P1 | RX 590 에서 60 FPS 근접 | S-04 | Lumen·가상 섀도 맵 끄기, 3D Tiles 화면 오차·캐시 크기, 해상도 스케일. `GameUserSettings` 저장 | 1 세션 | 낮은 프리셋 수치가 S-04 표에 추가, 목표 미달이면 원인 기록 | S-04 반복 | 타일 품질 저하 |
| S-06 | 오른쪽 차로 배치 화면 불일치 조사 | P1 | 차량이 자전거 칸에 놓여 보이는 원인 확인 | S-01 | OSM 태그(`lanes`, `cycleway`, `parking`)와 폭 추정 재검토. 사람 눈 확인 지점 3~5곳 | 1 세션 | 확인 지점에서 차량이 주행 차로 안에 놓임(스크린샷) | 스크린샷 + 기존 자동 테스트 | Google 화면을 보고 손으로 맞추면 안 됨 — OSM 태그 근거로만 보정 |
| S-07 | 고FPS(극소 dt) 보호 | P1 | 액셀 무반응 방지 | S-02(Windows 에서도 재현 확인) | 렌더링 실행에서 재현 → 프레임 상한 또는 물리 고정 스텝 | 0.5~1 세션 | 수백 FPS 조건에서 `PhysicsBaseline` 통과 | 자동 테스트 + 렌더링 실행 | `t.MaxFPS` 가 헤드리스에서 멈춤 |
| S-08 | HUD 안내에 F 키, 문서 수치 단일화 유지 | P3 | 사소한 불일치 제거 | 없음 | HUD 문자열 수정 | 0.1 세션 | 스크린샷 | 캡처 | 없음 |

**빠르게 체감되는 개선**: S-01 에서 나온 "고칠 것" 중 값 조정으로 끝나는 것(조향 속도, 카메라 거리, 감속)을 같은 세션에 바로 반영한다.

## 4. 중기 계획 (1개월 — MVP)

목표: **Windows 패키지에서 G29 로 산타모니카 일대를 운전석 시점으로 달린다.**

| ID | 작업 | 우선 | 목적 | 선행 | 구현 방법 | 작업량 | 완료 기준 (DoD) | 테스트 방법 | 리스크 |
|---|---|---|---|---|---|---|---|---|---|
| M-01 | 휠 장치 인터페이스 확장 | P1 | 백엔드 전에 출력·버튼 자리 마련 | 없음 (Mac 에서 가능) | `ISteeringWheelDevice` 에 힘 출력·기능 조회, 입력 소스에 버튼 에지 검출, D/R·카메라·리셋 버튼 연결 | 1 세션 | 가짜 장치로 버튼 → D/R 전환, 힘 출력 호출 기록 테스트 통과. macOS 빌드 영향 없음 | 단위 + 트랙 주행 테스트 | 실기기 API 와 안 맞아 다시 고칠 수 있음 |
| M-02 | G29 Windows 백엔드 | P1 | 실제 휠 입력 | S-02, M-01, G29 | Logitech SDK 와 GameInput 을 각각 붙여 축·버튼·핫플러그 비교, 하나 선택 | 2~3 세션 | G29 로 조향·3페달·버튼이 들어오고 HUD 에 표시. 뽑으면 키보드, 꽂으면 휠. 선택 근거 기록 | 실기기 수동 체크리스트 | SDK 재배포 조건 미확인, G HUB 의존 |
| M-03 | G29 실측 보정 | P1 | 추정값(`LogitechG29Default`) 교체 | M-02 | 축 끝값·반전·회전각 900° 기록, 기본값 수정 | 0.5 세션 | 휠 끝·페달 끝에서 정확히 ±1 / 0~1 | 실기기 | 낮음 |
| M-04 | 기본 포스 피드백 | P1 | 휠이 살아 있는 느낌 | M-02 | 속도 의존 센터링 + 정지 시 무게. 계산은 순수 함수, 장치 없으면 비활성 | 2 세션 | FFB 계산 단위 테스트, G29 에서 저속·고속 차이 체감, 강도 설정 값 | 단위 + 실기기 | 진동·발진, 안전(과한 힘) |
| M-05 | 변속 제어 + 물리 데이터 에셋 | P2 | 정속 고회전 해소, 값 조정 편의 | S-01 | 스로틀 연동 변속을 게임 스레드에서 제어, 차량 값을 데이터 에셋으로 | 2 세션 | 50 km/h 정속 1500~2300 rpm, 0→100 8.5~10.5 s 유지 (`PhysicsBaseline` 에 고정) | 자동 테스트 | Chaos 내부 자동변속과 충돌 |
| M-06 | 운전석 차량 에셋 | P1 | 운전석 몰입 | 🔒 예산·라이선스 결정 | 실내 있는 차량 모델 도입, 운전석 카메라·스티어링 휠 회전·계기판 | 에셋 확보 + 2 세션 | 운전석 시점에서 대시보드·휠·계기판이 보이고 휠이 입력대로 돈다 | 스크린샷 + 사람 | 에셋 품질·라이선스·성능 |
| M-07 | 산타모니카 도로 범위 결정과 확장 | P1 | 달릴 곳 확보 | S-01, S-06, 🔒 타일 품질 수용 여부 | 다운타운 격자(약 1~2 km²)를 새 파이프라인으로: 모든 도로 동등 처리, 교차로 면, 타일 분할 | 5~8 세션 | 선택 구역의 모든 차도 위에서 떨어지지 않고 주행, 교차로 통과 시 턱 기준 이내 | 자동 테스트(구역 전수) + 사람 주행 | 가장 큰 작업. 눈 검수량, 약관 해석 |
| M-08 | 최소 사운드 | P2 | 주행감 | 없음 | 엔진음(rpm 연동), 타이어·바람 | 1~2 세션 | rpm 에 따라 음높이 변화 | 사람 | 사운드 에셋 라이선스 |
| M-09 | 설정·일시정지 메뉴, 토큰 입력 경로 | P2 | 패키지에서 쓸 수 있게 | S-02 | 그래픽 프리셋·FFB 강도·토큰 입력(사용자 설정 파일) | 1~2 세션 | 패키지에서 토큰을 넣고 실제 지도로 진입 | 패키지 실행 | 토큰 저장 위치 보안 |
| M-10 | MVP 패키지와 플레이테스트 | P1 | 중간 목표 달성 확인 | 위 전부 | 패키지 → 사용자 30분 플레이 | 1 세션 | 사용자가 G29 로 Windows 에서 30분 주행하고 문제 목록 작성 | 사람 | — |
| M-11 | 라이선스 서면 확인 | P2 | 공개 가능 여부 | 🔒 공개 의사 | Cesium(필요 시 Google)에 "보이지 않는 OSM 충돌 병용" 문의 | 사용자 | 답변 기록 | — | 부정적 답변 시 설계 변경 |

## 5. 장기 계획 (3~6개월 — 방향만)

| ID | 작업 | 선행 | 핵심 | 작업량 |
|---|---|---|---|---|
| L-01 | LA 서부 도로 스트리밍 | M-07 의 새 파이프라인 | 타일 단위 로드·언로드, 공간 인덱스, 자동 검수 | 설계 뒤 산정 |
| L-02 | 차로 수준 도로 그래프 | L-01 | 교통·내비의 공통 기반 | 설계 뒤 산정 |
| L-03 | 기본 교통 (AI 차량) | L-02 | 차로 추종, 신호 | 설계 뒤 산정 |
| L-04 | 내비게이션 | L-02 | 경로 탐색, 안내 UI | 설계 뒤 산정 |
| L-05 | 시간대·날씨 | — | 사진측량 타일과 조명 궁합 조사부터 | 조사 뒤 |
| L-06 | 심레이싱 고도화 | M-02~M-05 | 수동변속·클러치·H 시프터, FFB 노면·충돌, 텔레메트리 그래프 | 5~10 세션 |
| L-07 | 미션·저장·콘텐츠 | L-01 | 드라이브 루트, 체크포인트, 저장 | 설계 뒤 |
| L-08 | 다른 도시 | L-01 이 지역 설정만 바꿔 동작 | 원점·bbox 만 바꿔 새 도시 | 파이프라인 품질에 달림 |
| L-09 | VR·멀티플레이 | — | 각각 타당성 검토부터. 지금 구조는 멀티플레이를 고려하지 않았다 | 미정 |

## 6. 의존성과 순서

```mermaid
gantt
    title WORLD DRIVE 재수립 로드맵 (가정: 하루 1~2 세션, Windows PC·G29 사용 가능)
    dateFormat YYYY-MM-DD
    axisFormat %m-%d
    section 현실 확인
    S-01 사용자 주행 (Mac)            :crit, s01, 2026-12-23, 1d
    S-02 Windows 첫 빌드·패키지       :crit, s02, 2026-12-23, 3d
    S-03 Windows 스크립트 정리        :s03, after s02, 1d
    S-04 RX 590 벤치마크              :crit, s04, after s02, 1d
    S-05 그래픽 프리셋                :s05, after s04, 1d
    section 주행 품질
    S-06 차로 배치 조사               :s06, after s01, 1d
    S-07 고FPS 보호                   :s07, after s02, 1d
    M-05 변속·물리 데이터 에셋        :m05, after s06, 2d
    M-08 최소 사운드                  :m08, after m05, 2d
    section G29
    M-01 휠 인터페이스 확장           :m01, after s01, 1d
    M-02 G29 Windows 백엔드           :crit, m02, after s03, 3d
    M-03 G29 실측 보정                :m03, after m02, 1d
    M-04 기본 포스 피드백             :m04, after m03, 2d
    section 월드
    M-07 산타모니카 도로 확장         :crit, m07, after s06, 8d
    M-06 운전석 차량 에셋             :m06, after s05, 3d
    section MVP
    M-09 설정·토큰 입력               :m09, after s05, 2d
    M-10 MVP 패키지·플레이테스트      :milestone, m10, after m07 m04 m06 m08 m09, 1d
    section 장기 (방향만)
    L-01 도로 스트리밍                :l01, after m10, 30d
    L-06 심레이싱 고도화              :l06, after m10, 20d
    L-02~L-04 교통·내비               :l02, after l01, 40d
```

- 날짜는 **가정 위의 계산**이다. S-02(Windows)와 M-02(G29)가 밀리면 뒤가 그대로 밀린다.
- M-07 은 "지금 방식의 타일 화면을 받아들인다" 는 사용자 결정이 있어야 시작한다. 받아들이지 않으면 표시 방식부터 다시 정한다(PROJECT_STATUS.md 9장 5번).
- M-01·M-05·M-08·S-06 은 Mac 만으로 진행할 수 있다. Windows PC 가 늦어지면 이쪽을 먼저 한다.

---

# Phase 별 완료 조건 (기존 내용 — 체크 이력 보존)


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

~~측정값 (macOS, 2026-12-21): 액셀 2초 63 km/h, 4초 110 km/h~~ → 실제 시간으로 잰 **측정 오류**. 현재 값은 PROJECT_STATUS.md (0→100 km/h 9.15 s)

알려진 한계
- ~~가속 과다·타력 과다~~ → 실제 시간으로 잰 측정 오류 (2026-12-22, `PhysicsBaseline`). 월드 시간 0→100 9.1 s, 기어 연결 타력 0.22 g
- 차량 실내 모델이 없어 운전석 시점은 지붕선 아래에서 보닛을 보는 수준
- 키보드 → 키 매핑 단계 자체는 자동 테스트하지 않음 (액션 주입으로 그 이후 경로만 검증)

## Phase 2 — LA 산타모니카 실제 지도 연동 (⏳ Ocean Ave 범위 자동 검증·스크린샷 완료, 사람 주행 확인 남음)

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

## Phase 4 — 포스 피드백 및 차량 물리 고도화 (⏳ 측정·기초 조정만)

완료 조건
- 속도 의존 센터링, 노면 진동, 충돌 충격 FFB
- FFB 강도 설정, 장치 없을 때 FFB 비활성
- 차량 물리 파라미터(타이어, 서스펜션, 기어비) 데이터 에셋화
- Telemetry: 속도/조향/페달/FFB 출력 기록·그래프

진행
- [x] 물리 기준선 측정·테스트 시간축 교정 — `Functional.TestTrack.PhysicsBaseline`, 고정 스텝·렌더링 교차 확인 (TASKS.md)
- [x] 중립 타력 측정, 엔진 브레이크 0.2 → 0.03 (페달 뗌 0.25 g → 0.06 g) — 같은 테스트로 고정. 사람 주행 확인 안 함
- [x] 휠은 브레이크로 후진하지 않고 D/R 선택 — `Functional.TestTrack.WheelDirectionSelect` (가짜 휠)

테스트 항목
- 자동화: FFB 계산 함수(차량 상태 → 힘) 단위 테스트
- 수동: G29 로 저속/고속 조향감 비교

## Phase 4.5 — 운전석·현실적 운전 환경 (⬜, 2026-12-22 신설)

완료 조건
- 실내(대시보드·스티어링 휠·계기판)가 있는, 라이선스가 명확한 차량 모델
- 운전석 시점에서 스티어링 휠이 입력대로 회전, 속도·rpm 계기 동작
- 시점 높이·거리 조절, 좌우 둘러보기
- 엔진·타이어 기본 사운드

현재: 운전석 위치 카메라만 있음 (`DriverCamera`). 실내 모델 없음.

## Phase 5 — LA 오픈월드 확장 (⬜)
산타모니카 → 인접 지역 도로망 확장, 내비게이션, 기본 교통, 날씨·시간대, 오디오.
완료 조건·테스트는 Phase 4 종료 시 구체화.

## Phase 6 — 미션 및 게임 콘텐츠 (⬜)
드라이브 루트, 체크포인트, 저장/불러오기, 설정 UI.

## Phase 7 — 세계 도시, VR, 멀티플레이 확장 (⬜)
도시 추가 파이프라인, VR(OpenXR), 멀티플레이. 각 항목은 별도 타당성 검토 후 착수.
