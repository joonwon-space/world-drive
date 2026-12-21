# CLAUDE.md — WORLD DRIVE 작업 규칙

Claude Code 가 이 저장소에서 작업할 때 따르는 규칙입니다. 모든 문서와 설명은 **한국어**로 씁니다.

새 세션은 먼저 `SESSION_HANDOFF.md` 를 읽는다 (마지막 상태·다음 시작 지점·결정할 것). 이어서 `PROJECT_STATUS.md`(현황·수치), `TASKS.md`(할 일). 이미 겪은 함정은 `HANDOFF.md` 와 `KNOWN_ISSUES.md`.

## 협업 체계 (PO 결정 2026-12-22 — 매 세션 유지)

- **역할**: 사용자 = PO(제품 방향·비용·외부 사용·최종 승인). **Codex GPT = 개발 총괄(CTO)** — 지시서, 독립 코드 리뷰, 판정. **Claude Code = Senior Game Developer** — 합의된 범위의 구현, 테스트, 빌드·실행, 증거 제출, 리뷰 수정. 구현자는 자기 작업을 승인하지 않는다.
- **세션 시작 시 읽는 순서**: `SESSION_HANDOFF.md` → 이 파일 → `PROJECT_STATUS.md` → `TASKS.md` → `AGENTS.md` → `docs/management/` 의 `DEVELOPMENT_ORDERS.md`, `CODE_REVIEW.md`, `QUALITY_GATE.md`, `DECISION_LOG.md` (필요하면 `DEVELOPMENT_RESULTS.md`, `RISK_REGISTER.md`, `CTO_REPORT.md`).
- **무엇을 할지**: `DEVELOPMENT_ORDERS.md` 의 지시서(작업 ID)와 `CODE_REVIEW.md` 의 지적(CR-번호)이 기준이다. 지시서의 수정 대상·변경 금지 범위·완료 기준·필수 테스트를 그대로 따른다. 지시서에 없는 작업을 끼워 넣지 않는다. PO 가 직접 지시한 것은 지시서보다 우선한다.
- **상태 흐름**: READY → IN_PROGRESS → REVIEW_REQUIRED → (Codex) APPROVED/CHANGES_REQUESTED → DONE. 구현자가 바꿀 수 있는 것은 `DEVELOPMENT_ORDERS.md` 의 **작업 상태 칸**(IN_PROGRESS, REVIEW_REQUIRED, BLOCKED)뿐이다.
- **작업을 마치면** `docs/management/DEVELOPMENT_RESULTS.md` 에 추가한다(기존 기록은 지우지 않는다): 작업 ID, 구현 내용, 변경 파일, 빌드 결과, 테스트 결과(명령·필터·환경·증거 경로), 미검증 항목, 잔여 문제, 리뷰 요청 사항. 그리고 상태를 REVIEW_REQUIRED 로 바꾼다.
- **건드리지 않는 것**: `AGENTS.md`, `CODE_REVIEW.md`, `QUALITY_GATE.md`, `DECISION_LOG.md`, `CTO_REPORT.md`, `CTO_HANDOFF.md`, `RISK_REGISTER.md` 와 그 안의 판정·승인 기록. 고칠 점이 보이면 `DEVELOPMENT_RESULTS.md` 에 제안으로 적는다.
- **충돌 처리**: 기존 방식·이 파일의 규칙과 CTO 지시가 충돌하거나 지시가 기술적으로 맞지 않다고 판단하면, 조용히 한쪽을 고르지 않는다. `DEVELOPMENT_RESULTS.md` 의 해당 작업 아래에 충돌 내용·기술적 근거·이번에 어떻게 처리했는지를 표로 남기고 PO 에게 보고한다. 안전·데이터 손실·비용·비밀 값에 관한 것은 더 엄격한 쪽을 따른다.
- **커밋·푸시** (CTO 절차 결정 2026-12-22): 지시서별 `review/<작업 ID>` 로컬 브랜치에 구현과 문서를 분리 커밋하고 증거는 `Saved/Evidence` 에 보존하며, 독립 리뷰와 PO 승인 전 main 병합·원격 푸시를 금지한다. 브랜치를 만들기 전에 같은 체크아웃을 쓰는 다른 세션의 작업이 멈췄는지 확인한다. 결과 문서에 기준·구현 커밋 해시를 적는다. 이전 세션의 "묻지 않고 커밋·푸시" 허가는 이 체계에서 적용하지 않는다 (`AGENTS.md`).
- **리뷰 호출**: 구현자가 승인을 받으려고 Codex 를 직접 호출하지 않는다. 리뷰는 PO 가 CTO 세션에서 시작한다. 구현 중 사실 확인용 질문은 PO 가 허용할 때만.
- **검증 환경**: 공유 체크아웃의 로그·캡처·맵을 덮어쓰지 않는다. `mac-test.sh` 는 `Saved/Logs/automation.log` 를 덮어쓰므로 지시서 검증은 **격리 사본**(작업 트리 복사, 실제 `Secrets.ini` 제외)에서 실행하고 증거는 `Saved/Evidence/<작업 ID>/` 에 새로 둔다. CR-01 이 해결될 때까지 `mac-capture.sh`, `mac-create-map.sh`, `win-create-map.bat` 는 공유 체크아웃에서 실행하지 않는다 — 아래 "빌드와 테스트" 의 캡처 규칙보다 이 보류가 우선한다.

## 프로젝트 한 줄 요약
UE 5.8 C++ 기반 실제 도시(LA 산타모니카부터) 오픈월드 드라이빙 시뮬레이터. 키보드와 Logitech G29 를 같은 차량 제어 인터페이스로 지원.

## 필수 컨텍스트 (2026-12-22 결산)
- 개발은 macOS, 목표 실행 환경은 Windows + RX 590 추정 + G29. **Windows 에서는 아직 한 번도 빌드·실행하지 않았다.** UE 는 Mac 에서 Win64 를 만들 수 없다.
- **사람이 직접 운전해 본 적이 없다.** 모든 확인은 자동화 테스트와 정지 스크린샷이다. 사람 확인 없이 조작감·물리 값을 더 조정하지 않는다.
- 화면(Google 3D Tiles)과 주행면(OSM + USGS 로 만든 보이지 않는 충돌)은 별개 데이터다. 주행면은 Ocean Ave 3.4 km + 교차 도로 23조각뿐이고 밖은 충돌이 없다.
- G29 는 공통 로직(보정·폴백·주행 방향)만 있고 실제 장치 백엔드가 없다. 포스 피드백·사운드·설정 화면·운전석 실내도 없다.
- 우선순위: 현실 확인(사람 주행, Windows 첫 실행, 성능 측정)이 새 기능보다 먼저다. 순서는 `ROADMAP.md` 3장.

## 정직성 규칙 (가장 중요)
- 실행하거나 테스트하지 않은 기능을 완료 처리하지 않는다. TASKS.md / ROADMAP.md 의 체크는 **검증 방법과 함께** 표시한다.
- 미완성 기능을 가짜로 구현하거나, 하드코딩 값으로 정상 동작하는 것처럼 보이게 하지 않는다.
  장치가 없으면 "없음"을 반환하고 로그로 알린다(예: FNullSteeringWheelDevice).
- Windows 에서 확인하지 않은 것은 "Windows 미검증"이라고 적는다.
- 공식 문서로 확인하지 못한 버전·라이선스 정보는 "미확인"으로 적는다.

## 빌드와 테스트 (macOS)
```bash
./Scripts/mac-build.sh   # WorldDriveEditor Mac Development
./Scripts/mac-test.sh    # TestTrack 맵 -game -nullrhi 로 WorldDrive.* 실행 (실제 주행 테스트 포함)
./Scripts/mac-capture.sh # 렌더링 스크린샷 → Saved/Screenshots/WorldDrive (화면 변경 시 눈으로 확인)
./Scripts/mac-capture.sh cesium # 실제 지도(Google 3D Tiles) 스크린샷. Google 루트 요청 1회 소모 — 필요할 때만
```
- 코드를 바꾸면 두 스크립트를 모두 실행하고 결과를 확인한 뒤 커밋한다.
- 새 기능에는 가능한 한 `WorldDrive.*` 이름의 자동화 테스트를 추가한다.
- 엔진 경로는 `UE_ROOT` 환경변수로 바꿀 수 있다(기본 `/Users/Shared/Epic Games/UE_5.8`).
- 새 PC 에서는 먼저 `./Scripts/import-engine-vehicle.sh` (차량 에셋은 저장소에 없음), Cesium 이 필요하면 `./Scripts/install-cesium.sh` (엔진 폴더에 설치. 프로젝트 `Plugins/` 에 두지 않는다 — Xcode 27 에서 컴파일 실패).
- 월드 소스 흐름을 바꾸면 `./Scripts/mac-world-source-check.sh` 와 `... invalid` 로 실제 실행을 확인한다.
- 맵은 `Scripts/Editor/create_test_track_map.py` 가 원본. 맵을 바꾸려면 스크립트를 고치고 `./Scripts/mac-create-map.sh`.
- 테스트 실행에 `t.MaxFPS` 를 넣지 않는다 (-nullrhi 에서 멈춤, KNOWN_ISSUES.md).
- 주행 테스트의 대기는 월드 시간(`FWaitWorldSeconds`, `FDeadline`)으로 한다. 실제 시간 대기(`FEngineWaitLatentCommand`)는 쓰지 않는다 — 헤드리스에서 월드 시간이 다르게 흘러 측정이 틀린다.
- `mac-capture.sh` 는 `Saved/Screenshots/WorldDrive` 를 비우고 다시 만든다. 남길 스크린샷은 먼저 옮긴다.
- 자동화 테스트는 `?WorldSource=Offline` 으로 실행한다 (토큰이 있어도 무료 한도를 쓰지 않게). 맵 옵션만으로는 부족하다 — **테스트 본문이 직접 요청을 만들 수 있으므로 테스트 내부까지 확인한다.** 네트워크를 쓰는 시험은 이름에 `WorldDrive` 를 넣지 않는다(UE 필터는 부분 문자열 일치, 예: `WDIntegration.*`) — 기본 실행에 섞이지 않게. 실행은 PO 승인 뒤 `./Scripts/mac-test.sh WDIntegration`.

## 코드 구조 규칙
- 시스템별 모듈 분리: 상세는 ARCHITECTURE.md.
- `WorldDriveCore` 는 플랫폼 전용 코드·외부 SDK 를 포함하지 않는다.
- Windows 전용 코드와 Logitech SDK 는 `WorldDriveSteeringWheel` 모듈 안,
  `#if PLATFORM_WINDOWS && WITH_LOGITECH_WHEEL_SDK` 블록과 `Private/Windows/` 하위에만 둔다.
  macOS 빌드가 깨지면 안 된다.
- 입력 규약: Steering -1~1, Throttle/Brake/Clutch 0~1. 장치 구현은 `FVehicleControlInput::Normalized()` 를 거친 값만 내보낸다.
- 필요해진 시스템만 모듈로 만든다. 미리 빈 모듈을 만들지 않는다.
- 클래스 접두사: UE 규칙(U/A/F/I/E) + 기능명. 로그 카테고리는 `LogWorldDrive`.

## 저장소 규칙
- `.uasset`, `.umap` 은 Git LFS (잠금 가능). 바이너리 에셋 수정 전 `git lfs lock` 권장.
- `Binaries/ Intermediate/ Saved/ DerivedDataCache/ Build/` 는 커밋하지 않는다.
- API 키 등 비밀 값은 `Config/Secrets*.ini` 또는 환경변수에만 두고 커밋하지 않는다.
- Logitech SDK 는 커밋하지 않는다(`Source/ThirdParty/LogitechSteeringWheelSDK/` 는 ignore).
- 커밋은 작은 단위로, 커밋 메시지는 한국어 요약 + 필요 시 본문.

## 데이터·라이선스 규칙
- Google 3D Tiles 는 화면 표시용으로만 쓴다. 추출·도로 트레이싱·충돌 메시 생성 금지.
- 캐시는 Cesium 기본 동작(응답 `Cache-Control` 헤더 범위, 현재 `private` 약 3시간)만 허용한다 (사용자 결정 2026-12-21). 별도로 타일을 저장·사전 다운로드·오프라인용으로 보관하지 않는다.
- 출처 표시(Google, Cesium, OSM 등)를 가리지 않는다. 우리 데이터 출처(OSM·USGS)는 HUD 오른쪽 위, Google·Cesium 크레딧은 왼쪽 아래 — 겹치지 않게.
- 주행용 도로는 OSM(ODbL) + USGS 3DEP 로만 만든다 (`Scripts/Data/build_roads.py`). 도로 데이터를 화면에 지도로 그리지 않는다(디버그 표시는 Google 타일을 끈 상태에서만).
- `Data/Roads/`, `Content/WorldData/Roads/` 의 OSM 파생 데이터는 ODbL 이다. 고지(`Data/Roads/README.md`)를 유지한다.
- Cesium 타일셋은 `SetCreatePhysicsMeshes(false)` 를 유지한다 (Google 타일로 충돌을 만들지 않는다).
- 토큰·키가 섞일 수 있는 메시지는 `AWorldDriveCesiumWorld::RedactSecrets` 를 거쳐 기록한다.
- 유료 API 활성화나 비용이 드는 작업은 사용자에게 비용 구조를 먼저 설명하고 승인받는다.

## 문서 유지
- 작업할 때마다 TASKS.md, CHANGELOG.md 를 갱신하고, 세션을 마칠 때 SESSION_HANDOFF.md 를 갱신한다.
- 테스트 개수·측정값·진행률 같은 **숫자는 PROJECT_STATUS.md 한 곳에만** 쓰고 다른 문서는 링크한다 (README·BUILD_WINDOWS 가 낡은 숫자를 갖고 있던 적이 있다).
- 구조가 바뀌면 ARCHITECTURE.md, 버전이 바뀌면 DEVELOPMENT.md, 문제를 찾거나 해결하면 KNOWN_ISSUES.md / TECH_DEBT.md.
- 존재하지 않는 코드(예정 인터페이스·모듈)를 있는 것처럼 문서에 적지 않는다. 계획은 "미착수" 로 구분한다.
