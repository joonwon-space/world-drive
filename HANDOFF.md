# HANDOFF — 함정 목록과 작업 방식 (2026-12-21 작성, 12-22 갱신)

> **2026-12-22**: 세션 인계는 [SESSION_HANDOFF.md](SESSION_HANDOFF.md) 로 옮겼다. 새 세션은 그 문서부터 읽는다.
> 이 문서는 오래 유지되는 내용(결정된 사항, 함정, 사용자 선호)을 위해 남긴다. 아래 1·5·8장의 상태·할 일·커밋 요약은 12-22 결산 이전 기준이므로 최신은 SESSION_HANDOFF.md 와 PROJECT_STATUS.md 를 따른다.

다음 Claude Code 세션은 `SESSION_HANDOFF.md` → `CLAUDE.md` → `TASKS.md` 순서로 읽고 시작한다.
세부 근거는 `ROADMAP.md`(단계별 체크와 검증 방법), `DEVELOPMENT.md`(환경·라이선스·알려진 문제), `ARCHITECTURE.md`(모듈 구조).

## 1. 한 줄 요약

UE 5.8 C++ 드라이빙 시뮬레이터. macOS 에서 **테스트 트랙 주행(Phase 1)**, **실제 산타모니카 Ocean Avenue 표시와 주행(Phase 2)**, **G29 입력의 플랫폼 공통 부분(Phase 3 일부)** 까지 완료. 자동화 테스트 36개 통과. Windows 는 아직 한 번도 빌드하지 않았다.

- 저장소: https://github.com/joonwon-space/world-drive (main, 2026-12-22 기준 마지막 push `ce88832`)
- 로컬 경로: `/Users/joonwonlee/Documents/sources-joonwon/world-drive`

## 2. 세션 시작 체크 (macOS)

```bash
cd /Users/joonwonlee/Documents/sources-joonwon/world-drive
git pull
./Scripts/mac-build.sh        # 기대: Result: Succeeded
./Scripts/mac-test.sh         # 기대: 전부 Success, EXIT CODE 0 (약 2~3분. 개수는 PROJECT_STATUS.md)
```

저장소에 없고 이 Mac 에만 있는 것 (새 PC 면 다시 준비):

| 항목 | 위치 | 준비 방법 |
|---|---|---|
| 차량 에셋 (Epic 템플릿) | `Content/Vehicles/` | `./Scripts/import-engine-vehicle.sh` |
| Cesium for Unreal v2.32.0 | `/Users/Shared/Epic Games/UE_5.8/Engine/Plugins/Marketplace/CesiumForUnreal` | `./Scripts/install-cesium.sh` (프로젝트 `Plugins/` 에 두면 Xcode 27 에서 컴파일 실패) |
| Cesium ion 토큰 | `Config/Secrets.ini` (권한 600, ignore) | ion.cesium.com → Access Tokens → `WorldDrive dev - Google 3D Tiles` 복사. 형식은 `Config/Secrets.ini.example` |
| Cesium 요청 캐시 | `cesium-request-cache.sqlite*` (ignore) | 자동 생성. 기본 캐시 허용으로 결정됨 |

## 3. 지금 동작하는 것

| 기능 | 확인 방법 |
|---|---|
| 테스트 트랙 + Chaos 차량 + 키보드 주행 + HUD + 카메라 2종 | `mac-test.sh` 주행 테스트, `mac-capture.sh` 스크린샷 |
| 월드 소스 자동 선택: 토큰 없음/잘못된 토큰 → 테스트 트랙, 정상 토큰 → 실제 지도 | `mac-world-source-check.sh`, `... invalid` |
| Ocean Ave Google 3D Tiles 표시 + Cesium/Google 출처(왼쪽 아래) | `mac-capture.sh cesium` (Google 루트 요청 1회 소모) |
| 보이지 않는 주행면 (OSM 도로 + USGS 3DEP 고도, Ocean Ave 35구간 3.4 km + 교차 도로 23조각, 교차점에서 150 m) + 데이터 출처(오른쪽 위) | `WorldDrive.Functional.Road.OceanAveSurfaceAndDrive` (300 m 주행), 캡처 |
| R 리셋·시작 배치: 가장 가까운 도로의 진행 방향 오른쪽 차로 (분기점에서 일방통행 역주행 회피) | `Functional.Road.OceanAveSurfaceAndDrive` 리셋 검사, 사람 확인 안 함 |
| 휠 보정·휠 입력 소스·연결 해제 시 키보드 폴백 | 가짜 휠 장치 테스트 (`WorldDrive.SteeringWheel.*`, `Functional.TestTrack.WheelDriveAndFallback`) |

## 4. 결정된 사항 (다시 묻지 말 것)

- 플러그인 설치 위치: 엔진 Marketplace 폴더. `.uproject` 에 Optional 등록, 없으면 `WITH_CESIUM=0` 으로 빌드되고 테스트 트랙으로 실행.
- Cesium ion: 계정 `joonwon-space` (Community 무료, 개인·비상업). 앱 토큰은 `assets:read` + 자산 2275207 만.
- Cesium 기본 캐시(Cache-Control 헤더 범위) 허용. 별도 타일 저장·사전 다운로드는 금지.
- 자동화 테스트는 항상 `?WorldSource=Offline` (무료 한도 보호).
- 원점: 1550 Ocean Ave (34.012024, -118.495715), 타원체고 -16.4 m. 출처 TIGER + USGS + NGS GEOID18.
- 도로 데이터: **OSM(ODbL) + USGS 3DEP**. GPT Astra 6.3 과 논의해 결정. 도로는 화면에 그리지 않는다. Google 타일에서 아무것도 추출하지 않는다. OSM 데이터는 ODbL 고지 유지 (`Data/Roads/README.md`).

## 5. 다음 할 일 (우선순위 순)

Mac 에서 바로 할 수 있는 것
1. ~~차량을 오른쪽 차로에 배치~~ — 완료 (`ARoadSurfaceActor::FindRightLaneResetPoint`, 우회전 전용 차로 건너뜀). 화면 확인은 안 함 (`mac-capture.sh cesium` 은 Google 요청을 쓰므로 필요할 때).
2. ~~교차 도로 추가~~ — 완료 (23조각). 남은 것: 남쪽 분기(Neilson Way 등 45° 미만 분기, Ocean Ave 남쪽 연장), 교차 도로끼리 겹침, T자 바깥 모서리 틈. 근본 해결은 교차로 면(폴리곤) 패치.
3. **Phase 4 차량 물리** — 기준선 측정 완료: "가속 과다·타력 과다" 는 실제 시간으로 잰 측정 오류였음(월드 시간 0→100 9.1 s). 중립 타력도 측정: Chaos 엔진 브레이크는 기어와 무관한 바퀴 제동 토크(RPM × EngineBrakeEffect)라 0.2 → 0.03 으로 낮춤(페달 뗌 0.25 g → 0.06 g, 사람 주행 확인 안 함). 남은 것은 TASKS.md "Phase 4 — 차량 물리 기준선": 고FPS(극소 dt) 보호, 변속 RPM, 데이터 에셋화·FFB. 휠은 브레이크로 후진하지 않고 D/R 선택(키보드 F, `Direction`)으로 후진 — G29 버튼 매핑은 Windows 에서.
4. ~~`AccelerateAndBrake` 간헐 실패~~ — 헤드리스 극소 dt(0.0005 s) 수치 문제로 확인, 테스트는 고정 1/60 s 로 해결.
5. 휠 보정 UI (중앙 잡기, 페달 끝값 측정) — 실기기 확인과 함께 하면 좋음.

사용자 또는 Windows 가 필요한 것
- 🔒 사람이 키보드로 직접 주행 (Mac 에디터 Play, 테스트 트랙과 Ocean Ave 모두)
- 🔒 Windows PC: clone → `import-engine-vehicle.bat` → `install-cesium.bat`(관리자 권한 또는 Fab) → `win-build.bat` → `win-test.bat` → `win-package.bat`. 모두 Windows 미검증
- 🔒 G29 실기기: 원시 값 범위 확인(`LogitechG29Default` 는 추정값), 백엔드 구현·비교 (Logitech SDK / GameInputWindows / RawInput)
- 🔒 외부 플레이테스트·배포 전: Cesium(필요 시 Google)에 "보이지 않는 OSM 충돌 병용" 서면 확인, 상업화 전 법률 검토

## 6. 함정 (이미 겪은 것)

| 증상 | 원인/대응 |
|---|---|
| 헤드리스 테스트가 프레임 0 에서 멈춤 | `t.MaxFPS` 를 ExecCmds 에 넣지 말 것 |
| 헤드리스에서 차가 액셀에 반응 안 함 / 측정값이 이상함 | 기본 월드 dt 0.0005 s(월드 시간 2.7배). `mac-test.sh` 는 `-UseFixedTimeStep -FPS=60`, 테스트 대기는 `FWaitWorldSeconds`(월드 시간). `FEngineWaitLatentCommand`(실제 시간) 쓰지 말 것 |
| `p.Vehicle.DisableVehicleSleep=1` | 오래 쉰 차가 결정적으로 멈춤. 쓰지 말 것 |
| 테스트 순간이동 뒤 차가 영구히 어긋남 | Chaos 차량엔 `ETeleportType::TeleportPhysics` 만. `ResetPhysics` 금지 |
| `IsMovingOnGround()` 항상 false | 휠 접촉 `GetWheelState().bInContact` 사용 |
| 주석 안 `/*` 로 빌드 실패 | clang `-Werror,-Wcomment`. 주석에 `*.json` 같은 글로브를 쓰지 말 것 |
| 시작 로그의 `Condition failed`, `FCesiumMetadataPropertyStatisticValue ... not initialized` 오류 | 엔진·Cesium 자체 로그. 테스트 결과와 무관 |
| 잘못된 토큰 테스트가 Cesium 오류 로그 때문에 실패 | `AddExpectedMessage` 로 예상된 오류 등록 |
| Cesium 오류 메시지에 토큰 원문 | 우리 로그는 `RedactSecrets` 로 가림. `LogCesium` 은 원문이 남음 → 로그 공유 주의 |
| 캡처가 타일 로드 전에 찍힘 | 진행률이 처음부터 100% 로 보임 → 최소 10초 + 100% 3초 유지 후 캡처(구현됨) |
| 셸 `grep` 이 UE 로그를 바이너리로 보고 결과 없음 | `/usr/bin/grep -a` 사용 |
| Overpass 502/504 | `build_roads.py` 가 미러 3곳을 순서대로 시도. 실패하면 잠시 뒤 재시도 (2026-12-22 세 곳 모두 "at capacity" → 1분 뒤 성공) |
| 교차 도로가 Ocean Ave 위로 겹쳐 턱 | 띠 메시는 횡단 경사 0 → 경사가 다른 두 면이 겹치면 높은 쪽이 턱. 교차 도로를 주 도로 가장자리에서 자르고 높이를 맞춤 (`build_roads.py`) |
| 경사 측정 테스트의 가짜 턱 | 샘플 간격을 꼭짓점마다 0 부터 세면 간격이 불규칙 → 경로 전체에서 일정 간격 유지 |
| Codex CLI(`codex exec`)가 멈춤 | 표준입력 대기. `< /dev/null` 을 붙일 것 |
| 공중에 뜬 녹색 조각 (실제 지도 화면) | Google 사진측량 데이터의 야자수로 추정. 로드 완료 뒤에도 같음 |

## 7. 작업 방식 (사용자 선호)

- 설명·문서는 한국어. 실행·테스트하지 않은 것은 완료로 표시하지 않고 "미검증"이라 적는다.
- 코드를 바꾸면 `mac-build.sh` + `mac-test.sh`, 화면이 바뀌면 `mac-capture.sh`(필요 시 `cesium`) 후 커밋.
- ~~커밋·push 는 묻지 않고 바로 한다 (사용자 결정 2026-12-22)~~ → **2026-12-22 CTO 체계 도입으로 대체**: 커밋·푸시는 PO 가 요청할 때만 (`CLAUDE.md` "역할과 운영 체계" → Git).
- 리뷰·협의 (2026-12-22 저녁 CTO 이관 뒤): CTO 는 Fable 5.2, Codex(GPT Astra 6.3)는 독립 자문. 구현을 마치면 `docs/management/DEVELOPMENT_RESULTS.md` 에 결과를 적고 REVIEW_REQUIRED → CTO 리뷰, 중요한 변경과 CTO 가 직접 구현한 변경은 GPT Astra 6.3 독립 리뷰. 호출법과 협의 조건은 `CLAUDE.md` "GPT Astra 6.3 협의".
- 유료·비용 발생 작업, 계정 생성, 다운로드는 먼저 설명하고 승인받는다. 비밀번호·인증 코드는 사용자가 직접 입력한다.
- 커밋 메시지 끝의 `Co-Authored-By` 줄은 그 세션의 Claude Code 가 안내하는 모델 이름을 따른다 (이력에는 Opus 5.5 와 Fable 5.2 가 섞여 있다).

## 8. 커밋 이력 요약

```
958c445 Phase 2: Ocean Ave 주행용 도로 (OSM + USGS 3DEP, 보이지 않는 충돌)
9f04e6f Phase 3: 휠 보정·입력 소스·키보드 폴백 (플랫폼 공통)
a593ec2 문서: Cesium 기본 캐시 허용 결정
dccde87 Phase 2: 정상 토큰으로 Google 3D Tiles·출처 표시 확인
5915017 문서: AccelerateAndBrake 간헐 실패 기록
92b367e Phase 2: Cesium 월드 소스 (GeoOrigin, Google 3D 타일, 실패 시 테스트 트랙 복귀)
8972505 Phase 2 준비: WorldDriveWorld 모듈
599e29e / ae41f43 Phase 1: 테스트 트랙, Chaos 차량, 키보드 주행, HUD, 주행 테스트
2934cea Phase 0: 프로젝트 골격, 입력 규약, 문서 8종
```
