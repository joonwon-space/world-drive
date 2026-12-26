# SESSION_HANDOFF — 다음 개발 세션 인수인계

> **2026-12-27 오전 2시 반 (가장 최신)**: 링컨 한 바퀴(WD-080) 병합. **CEO 지시로 멈춘 상태** — 다시 시작하라는 말이 있으면 `docs/management/CTO_HANDOFF.md` 의 "오전 2시 반 갱신" 차례대로.
>
> **2026-12-27 0시**: 나머지 길·부두(WD-081) 병합. 화면 설정의 결함(먼 횡단보도)은 되돌려 병합(1시). `docs/management/CTO_HANDOFF.md` 의 "12월 27일 0시 갱신" 을 먼저 본다.
>
> **2026-12-26 오후 11시 반**: 화면 설정(WD-079) 병합. 진행 중: WD-080 재심·Windows 재시험, WD-081 마무리. `docs/management/CTO_HANDOFF.md` 의 "오후 11시 반 갱신" 을 먼저 본다.
>
> **2026-12-26 오후 9시**: 거리 견본(WD-076), 전체 건물(WD-078 2단계), 실제 높이의 땅(WD-078 1b·1c) 병합. 진행 중: WD-079·080·081. 최신 상태는 `docs/management/CTO_HANDOFF.md` 의 "12월 26일 오후 9시 갱신" 을 먼저 본다.

이 문서 하나로 이어서 작업할 수 있게 썼다. 읽는 순서: **이 문서 → [CLAUDE.md](CLAUDE.md)(규칙) → [PROJECT_STATUS.md](PROJECT_STATUS.md)(현황) → [TASKS.md](TASKS.md)(할 일)**.
오래 유지되는 함정 목록과 사용자 선호는 [HANDOFF.md](HANDOFF.md), 증상별 대응은 [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## 0. 지금 상태 (2026-12-23 저녁 갱신 — 아래 1~12장보다 우선)

- **2026-12-26 새벽 6시 (최신)**: CEO 가 오늘 오후 Windows 에서 달린다 — 그때까지 Windows PC 에서 빌드·동기화·캡처를 하지 않는다. WD-072(설정 화면)·073(저장 위치)·074(시험 도구)는 독립 검토까지 승인, `review/WD-074` 하나에 쌓여 있고 Windows 확인과 병합이 남았다. 다음은 `CTO_HANDOFF.md` 의 "12월 26일 새벽 3시 갱신" 줄 아래.
- **2026-12-25 오후 1시**: WD-071 병합(더 거친 타일 비교 → 16 유지, D-25). 진행 중인 작업 없음. CEO 의 주행을 기다린다. 자세한 것은 `CTO_HANDOFF.md` 의 "오후 1시 갱신" 줄.
- **2026-12-25 새벽 5시**: WD-069 병합(지도 세밀도 비교 → 16 유지, D-24). 네 곳 224개 통과. 달릴 패키지는 `Win64-20261225-052027-20444`. WD-071(더 거친 값으로 더 빨리) 진행 중. 다음은 `CTO_HANDOFF.md` 5시 줄.
- **2026-12-25 새벽 3시**: WD-070 병합(매끄러운 시작). 네 곳 219개 통과. 달릴 패키지는 `Win64-20261225-021446-16826`, 켜는 법은 `Scripts\PLAY_REAL_MAP.bat`. WD-069 진행 중. 다음은 `CTO_HANDOFF.md` 3시 줄.
- **2026-12-25 새벽**: WD-068 병합(안내 문구). 네 곳 216개 통과. 달릴 패키지는 `Win64-20261225-005112-31728`. 다음은 `CTO_HANDOFF.md` 맨 위 줄.
- **2026-12-24 자정**: WD-067 병합(놓침 안내, 길 끝 경고, 주행 기록). 네 곳 215개 통과. 달릴 패키지는 `Win64-20261224-233438-18219`. 다음은 `CTO_HANDOFF.md` 24시 줄.
- **2026-12-24 밤**: WD-060~066 병합(첫 주행 요약, 열린 과제 Ocean Ave, 연습 코스 바닥 충돌 수정, 막힘 안내, 높이 기준 보정 0.68 m). 네 곳 212개 통과, 실제 지도 25곳에서 묻힌 바퀴 0. 차는 아직 떠 보인다(KI-50). 다음은 남은 틈의 원인 조사. 상세는 CTO_HANDOFF 0절.

- **2026-12-24 낮**: WD-055~059 병합(실제 지도 자동 주행 측정, 놓는 차로 수정, HUD 어긋남, 복귀 뒤 안내, 과제 B). Mac·Windows 187개 통과. 모델은 Opus 5.6(CEO 지시). 상세는 CTO_HANDOFF 0절.

- **2026-12-24 아침**: WD-053(실제 지도 자리 캡처)·WD-054(차를 놓는 차로 모델 분리, D-20) 병합. Mac·Windows 172개 통과. 실제 지도에서 바깥 차로의 차가 차도 밖으로 보이던 곳은 대부분 고쳐졌으나 일부 길에서는 중앙선 쪽으로 붙는다(KI-51 열린 채). 상세는 CTO_HANDOFF 0절.

- **2026-12-24 새벽**: 도로망 2단계 완료(WD-044~047), 도로망 위 안내와 한 바퀴 과제(WD-048), 실제 지도 조명·실행 스크립트(WD-049·051), 차로 이음(WD-050), 그리고 **실제 지도의 기본 주행면을 다운타운 블록 도로망으로 전환(WD-052, D-19)**. Mac·Windows 165개 통과. 실제 지도는 새벽에 4세션 열었다(정지 장면 확인뿐 — 사람 주행 없음). CEO 지시로 GPT(Codex)는 부르지 않고 독립 검토는 Fable 5.2 서브에이전트. 진행 중인 구현 없음 — 다음은 `docs/management/CTO_HANDOFF.md` 0절 맨 위 문단.

- **2026-12-23**: CEO 가 직접 달린 피드백(바퀴·한 길·조향 좋음·그래픽)을 받아 기획·디자인을 다시 잡고 열네 건을 병합했다(WD-028~041: 바퀴, 캡처 24장·화면 검수, 계기판 HUD, 도로망 데이터, 그래픽 1~4차(4차는 CEO 가 승인한 CC0 에셋), 패키지 지도 수정, 운전 과제, 일시정지 메뉴, 지도 요청 차단기, 정지선 표식). Mac·Windows 119개 통과, RX 590 기본 품질 18.3 ms. 진행 중인 구현 없음. 실제 지도 요청은 중단(HTTP 429). 다음 후보와 답을 기다리는 것은 `docs/management/CTO_HANDOFF.md` 0절.

- **역할**: 이 Claude Code 세션(Fable 5.2)이 **CTO** 다. Codex(GPT Astra 6.3)는 독립 기술 자문(읽기 전용). 규칙은 `CLAUDE.md` "역할과 운영 체계", Codex 쪽 규칙은 `AGENTS.md`. (같은 날 오전에는 Codex 가 CTO 였다 — 그 기록은 `docs/management/` 에 보존.)
- **자율 개발 중.** 최신 상태·다음 실행은 [docs/management/CTO_HANDOFF.md](docs/management/CTO_HANDOFF.md) 맨 위 "지금 상태" 가 원본이다 (여기에 중복해 적지 않는다).
- 끝난 것: WD-001(지도 접근 격리), WD-006(스로틀 연동 변속), WD-007(차량 소리), WD-009(도로 이탈 자동 복귀), WD-008(드라이브 루트), WD-002(캡처·맵 도구), WD-010(루트 화면 캡처), WD-011(Esc/P 일시정지·조작 안내), WD-004(Windows 첫 실행 준비 — Mac 에서 가능한 부분), WD-015(차량 값을 설정으로, TD-09), WD-016(대체 사유 화면 안내), WD-017(패키지 게임의 차량 설정 확인), WD-018(첫 주행 준비: `mac-play.sh`·`docs/FIRST_DRIVE.md`), WD-019(주행 기록기·표시 키 M), WD-012(일시정지 중 소리 정지 탐침) — main 병합·푸시. WD-013(Mac 패키징 점검 — 비밀 파일 차단 실증, 패키지 게임 테스트 통과)도 병합·푸시. 진행 중인 작업 없음. **2026-12-22 PO 지시로 WD-008 뒤 멈춤**(진행 중인 작업 없음). WD-014(F 키 일시정지 시험)도 병합. WD-005(실제 지도 시작 감시 — 기본 꺼짐, 실제 네트워크 검증은 PO 승인 대기)도 병합·푸시. 진행 중인 작업 없음. 다음 후보: TD-09 차량 값 데이터화 / 대체 안내 HUD 표시 / 주행 카메라 최소 개선(PO 주행 뒤 권장). PO 가 Windows PC 에서 할 일은 `Scripts\win-first-run.bat` 하나. PO 가 직접 볼 것: 드라이브 루트 화면(HUD 줄·기둥·도착 패널 — 아직 아무도 눈으로 보지 않음), 자동 복귀 위치·방향, 소리. Codex 가 한도 초과면 Fable 5.2 서브에이전트로 대체 검토(CLAUDE.md).
- **CTO 인계 상세**: [docs/management/CTO_HANDOFF.md](docs/management/CTO_HANDOFF.md) — 미해결 기술 결정, 다음 세션 실행 계획, Codex 호출 방법.
- 캡처·맵 생성 스크립트는 WD-002 로 기존 결과를 지우지 않게 됐다(CR-01 해결). 실제 지도 캡처는 `WD_ALLOW_MAP_CAPTURE=1` 과 PO 승인이 필요하다. 지시서 검증은 격리 사본에서. 외부 통신 차단 확인에 외부 도메인을 쓰지 않는다.

### 다음 세션에 바로 쓸 프롬프트 (12장의 프롬프트보다 이것을 쓴다)

```text
docs/management/CTO_HANDOFF.md 맨 위 "지금 상태" 와 CLAUDE.md 를 읽고 CTO 로서 자율 개발을 이어가줘.
(직접 주행 결과가 있으면) 내가 운전해 본 결과: <테스트 트랙 / Ocean Ave 에서 느낀 점>
```

## 1. 마지막 작업

| 항목 | 값 |
|---|---|
| 일시 | 2026-12-22 |
| 한 일 | **중간 결산** — 신규 개발 없이 저장소 전체를 조사하고 문서를 정리 |
| 브랜치 | `main` (= `origin/main`) |
| 마지막 커밋 | `ce88832` Phase 4: 중립 타력 측정, 엔진 브레이크 0.2 → 0.03 |
| 저장소 | https://github.com/joonwon-space/world-drive |
| 로컬 경로 | `/Users/joonwonlee/Documents/sources-joonwon/world-drive` |

결산 문서는 사용자 확인 뒤 커밋·푸시했다 (소스코드·스크립트·설정·에셋 변경 없음).

## 2. 최근 완료한 작업 (커밋 순)

| 커밋 | 내용 |
|---|---|
| `ce88832` | 중립 타력 측정(`PhysicsBaseline` C), 엔진 브레이크 0.2 → 0.03 — 페달 뗌 감속 0.25 g → 0.06 g |
| `6b37f48` | 휠은 브레이크로 후진하지 않고 주행 방향 D/R 선택 (키보드 F). `FVehicleControlInput::Direction` |
| `8dcf141` | 물리 기준선 측정, 테스트를 월드 시간 기준으로 교정, `mac-test.sh` 고정 1/60 s |
| `f1b5a6e` | 교차 도로 23조각 추가 (교차점에서 150 m), 이음매 테스트 |
| `7fa71ba` / `33b6034` | 시작·리셋 시 오른쪽 차로 배치, 우회전 전용 차로 건너뜀 |
| 그 이전 (12-21) | 프로젝트 골격, 테스트 트랙·차량·키보드·HUD, Cesium 실제 지도, 휠 보정·폴백, Ocean Ave 도로면 |

## 3. 현재 작업 중인 내용
**진행 중인 코드 작업은 없다.** WD-023(Windows 첫 빌드·테스트·패키지, Cesium 포함 재확인, 창 없는 GPU 렌더링 캡처, 패키지에서 Cesium 이 꺼지던 결함 수정)과 WD-024(PO 첫 주행의 표시 구간 — 방호벽 마찰), WD-025(읽히는 화면 + 빌드 표시), WD-026(드라이브 루트 최고 기록), WD-027(패키지용 안내와 피드백 수집)까지 main 에 병합·푸시했다. 조직: CEO 아래 CTO·CPO(`CLAUDE.md` "조직"). Windows PC 접속 방법과 다음에 할 것은 `docs/management/CTO_HANDOFF.md` 2절 "WD-020".

## 4. 마지막으로 정상 동작을 확인한 상태 (2026-12-22, macOS, `ce88832`)

| 확인 | 결과 |
|---|---|
| `./Scripts/mac-build.sh` | 성공 |
| `./Scripts/mac-test.sh` | 전부 Success (개수는 PROJECT_STATUS.md 0장) |
| `./Scripts/mac-world-source-check.sh invalid` | 401 → 테스트 트랙 대체 동작 |
| `./Scripts/mac-capture.sh` / `... cesium` | 테스트 트랙·실제 지도 스크린샷 각 2장 (`Saved/Screenshots/WorldDrive/`) |

기준 수치(`PhysicsBaseline`, 고정 1/60 s): 0→50 km/h 4.28 s, 0→100 km/h 9.15 s(135 m), 50 km/h 에서 페달 뗌 0.06 g, 중립 0.05 g.

**한 번도 확인하지 않은 것**: Windows 전부, 패키징, 사람의 직접 주행, G29 실기기, 성능.

## 5. 미해결 문제 (우선순위 순)

1. Windows 에서 빌드·실행한 적 없음 — TD-01
2. 사람이 운전해 본 적 없음 — TD-02
3. 실제 지도에서 차량이 주행 차로가 아닌 자전거 표시 칸에 놓여 보임 (결산일 스크린샷, 원인 미확인) — S-06
4. 도로 높이에서 Google 사진측량 타일이 뭉개져 보임 — 사용자 수용 여부 결정 필요
5. G29 백엔드 없음, 휠 인터페이스가 입력 전용 — TD-05
6. RX 590 성능 측정 0, 그래픽 설정 없음 — TD-06
7. `win-test.bat` 에 고정 시간 간격 인자 없음 — TD-03
8. 아주 높은 FPS 에서 액셀 무반응 가능 — TD-04
9. 50 km/h 정속에서도 1단 3800 rpm — TD-10
10. 주행 가능 범위가 Ocean Ave + 150 m, 교차로 면 없음 — TD-11~13

전체 목록: [TECH_DEBT.md](TECH_DEBT.md) 25개, [KNOWN_ISSUES.md](KNOWN_ISSUES.md).

## 6. 시도했지만 실패한 접근 (다시 하지 말 것)

| 시도 | 결과 |
|---|---|
| `p.Vehicle.DisableVehicleSleep=1` 로 액셀 무반응 해결 | 오래 쉰 차량이 항상 멈추게 됨 → 되돌림 |
| `p.Vehicle.DisableConstraintSuspension=1` | 효과 없음 |
| 순간이동 뒤 `ResetVehicle()` 호출로 무반응 해결 | 효과 없음 |
| 테스트에서 `FEngineWaitLatentCommand`(실제 시간) 로 기다리기 | 헤드리스에서 월드 시간이 2.7배 → 측정값이 전부 틀림 |
| 헤드리스 실행에 `t.MaxFPS` | 프레임 0 에서 멈춤 |
| 교차 도로를 주 도로 안쪽으로 더 깎아 넣기 | Ocean Ave 차로 쪽 턱이 오히려 커짐 |
| 교차 도로 모서리를 제한 없이 줄이기 | 다른 조각과 겹침 |
| 달리는 중 중립 넣기 (`SetTargetGear(0)`) 를 키를 뗀 직후 호출 | 스로틀이 남은 프레임이라 Chaos 가 1단으로 되돌림 → 스로틀 0 뒤에 호출 |
| D/R 전환 조건에 "스로틀 해제" 포함 | 키보드로 후진한 뒤 휠을 연결해 액셀을 밟으면 영영 전환 안 됨 → 제거 |
| Cesium 을 프로젝트 `Plugins/` 에 설치 | Xcode 27.3 에서 컴파일 실패 → 엔진 폴더에 설치 |
| Chaos 차량을 `ETeleportType::ResetPhysics` 로 옮기기 | 물리 바디가 안 따라와 영구 불일치 |
| "1단에 머물러서 감속이 크다" 가설 | 틀림. 엔진 브레이크는 기어와 무관한 바퀴 제동 토크 |

## 7. 중요한 기술적 결정과 이유

| 결정 | 이유 |
|---|---|
| 엔진: Unreal 5.8 C++ (최초 기획은 Unity 6) | **이유가 저장소에 기록돼 있지 않다.** 첫 커밋부터 UE. 유지 여부는 PROJECT_STATUS.md 9장 4번 |
| 표시용 지도와 주행용 도로를 분리 | Google 약관: 3D Tiles 에서 추출·충돌 생성 금지 |
| 주행용 도로 = OSM(ODbL) + USGS 3DEP(퍼블릭 도메인), 화면에 그리지 않음 | 라이선스 확인 가능한 조합. Google §3.2.3(e) 리스크를 줄이려 비가시 |
| Google 타일은 Cesium ion(Community 무료) 경유, 직접 키 미구현 | 결제 계정 불필요. 개인·비상업 한정 |
| Cesium 기본 캐시 허용, 별도 저장·사전 다운로드 금지 | 사용자 결정 2026-12-21 |
| `mac-test.sh` 는 항상 `?WorldSource=Offline` (실제 지도 접속은 `mac-capture.sh cesium` 등 명시할 때만) | Google 무료 한도(월 1,000 루트 요청) 보호 |
| 테스트는 고정 1/60 s + 월드 시간 대기 | 헤드리스 기본 dt 0.0005 s 가 차량을 멈추게 하고 측정을 틀리게 함 |
| 휠은 브레이크로 후진하지 않음 (D/R 선택), 키보드는 S 유지 후진 | 사용자 위임 → 실제 차 조작에 맞춤. 키보드는 키가 적어 아케이드식 유지 |
| 엔진 브레이크 0.03 | 0.2 는 페달만 떼도 0.25 g. 목표 0.03~0.06 g 는 설계 목표(실측 아님). **사람 확인 전** |
| 차량 에셋·Cesium·Logitech SDK 는 저장소에 넣지 않음 | 재배포 조건 미확인 / 용량 |
| 장치·토큰·플러그인이 없으면 "없음" 을 보고하고 테스트 트랙으로 | 가짜 동작 금지 (CLAUDE.md 정직성 규칙) |

## 8. 다음 작업 시작 지점

**순서**: 사용자 주행(S-01) → 그 결과로 S-06(차로 배치)·값 조정 → Windows PC 가 있으면 S-02.

Mac 만 있을 때 다음 세션에서 바로 할 수 있는 것:
1. S-01 결과가 있으면 그 "고칠 것" 부터.
2. **S-06** 차로 배치 조사 — 시작 파일 `Scripts/Data/build_roads.py`(폭·차로 추정, `LANE_WIDTH_M`, `DEFAULT_LANES`), `Source/WorldDriveRoad/Private/RoadSurfaceActor.cpp` `FindRightLaneResetPoint`, `RoadNetwork.cpp` `ResetLaneOffsetCm`. OSM 태그 근거로만 보정한다(Google 화면을 보고 손으로 맞추지 않는다).
3. **M-01** 휠 인터페이스 확장 — `Source/WorldDriveSteeringWheel/Public/SteeringWheelDevice.h`, `FakeSteeringWheelDevice.h`, `SteeringWheelCalibration.h/.cpp`, `Source/WorldDrive/Private/WorldDrivePlayerController.cpp`.

Windows PC 가 있을 때: [BUILD_WINDOWS.md](BUILD_WINDOWS.md) "Windows 첫 실행 체크리스트" 1번부터.

## 9. 다음에 읽어야 할 핵심 파일

| 목적 | 파일 |
|---|---|
| 규칙 | `CLAUDE.md` |
| 현황·수치 | `PROJECT_STATUS.md` |
| 구조 | `ARCHITECTURE.md` ("한눈에 보기") |
| 입력 → 차량 | `Source/WorldDriveCore/Public/VehicleControlInput.h`, `VehicleInputSource.h`, `Source/WorldDrive/Private/WorldDrivePlayerController.cpp`, `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp` |
| 월드 구성 | `Source/WorldDrive/Private/WorldDriveGameMode.cpp`, `Source/WorldDriveWorld/Private/WorldDriveCesiumWorld.cpp` |
| 도로 | `Scripts/Data/build_roads.py`, `Source/WorldDriveRoad/Private/RoadNetwork.cpp`, `RoadSurfaceActor.cpp` |
| 테스트 도우미 | `Source/WorldDrive/Private/Tests/DriveTestUtils.h` (월드 시간 대기, 가상 키보드, 차량 배치) |
| 물리 측정 | `Source/WorldDrive/Private/Tests/PhysicsBaselineTests.cpp` |

## 10. 실행·테스트 명령

```bash
cd /Users/joonwonlee/Documents/sources-joonwon/world-drive
./Scripts/mac-build.sh                 # 기대: Result: Succeeded
./Scripts/mac-test.sh                  # 기대: 전부 Success, 종료 코드 0 (2~3분. 개수는 PROJECT_STATUS.md). 공유 Saved/Logs/automation.log 를 덮어쓴다
./Scripts/mac-test.sh WorldDrive.Functional.TestTrack.PhysicsBaseline   # 테스트 하나만
./Scripts/mac-capture.sh               # 테스트 트랙 스크린샷 (실행마다 Saved/Screenshots/WorldDrive/ 아래 새 폴더)
WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium   # 실제 지도 스크린샷 — Google 루트 요청 1회 사용, 필요할 때만
./Scripts/mac-world-source-check.sh invalid   # 잘못된 토큰 → 테스트 트랙 대체 확인 (Google 요청 없음)
python3 Scripts/Data/build_roads.py    # 도로 데이터 다시 만들기 (Overpass·USGS 호출)
```

새 PC: `./Scripts/import-engine-vehicle.sh`(차량 에셋), `./Scripts/install-cesium.sh`(선택), `Config/Secrets.ini`(형식은 `Secrets.ini.example`).

직접 주행: 에디터에서 `WorldDrive.uproject` 열고 Play. W/S 액셀·브레이크(정지 뒤 S 유지 = 후진), A/D 조향, Space 핸드브레이크, C 카메라, R 리셋, F 휠 주행 방향.

리뷰: `codex exec -m gpt-6.3-astra -s read-only "<요청>" < /dev/null`

## 11. 사용자가 결정해야 하는 사항

| # | 결정 | 왜 필요한가 |
|---|---|---|
| 2 | 직접 주행 후 조작감·감속·카메라 평가 (S-01) | 이후 튜닝의 유일한 사람 기준 |
| 3 | 도로 높이에서 본 Google 타일 화면을 받아들일지 | 받아들이지 않으면 표시 방식부터 재검토, M-07 보류 |
| 4 | Windows PC·G29 를 언제 쓸 수 있는지, 그래픽카드 정확한 모델 | S-02 이후 일정 전체 |
| 5 | 운전석 실내가 있는 차량 에셋 구매·예산 | M-06 |
| 6 | MVP 범위 확정 (제안: PROJECT_STATUS.md 2장) | 무엇을 미룰지 |
| 7 | 외부 공개·배포 의사 | 있으면 Cesium/Google 서면 문의, Cesium 유료 플랜 |
| 8 | 엔진 브레이크 0.03 유지 여부 | 사람 확인 없이 넣은 값 |
| 9 | "커밋·푸시는 묻지 않고 진행" 을 계속 적용할지 | 결산 세션은 예외적으로 금지였다 |

## 12. 다음 세션에 바로 쓸 프롬프트

Mac 에서 이어서 (사용자 주행 결과가 있을 때):

```text
SESSION_HANDOFF.md, CLAUDE.md, PROJECT_STATUS.md, TASKS.md 를 읽고 이어서 진행해줘.
내가 직접 주행해 본 결과는 다음과 같아: <테스트 트랙 / Ocean Ave 에서 느낀 점을 항목별로>
이 결과에서 "고칠 것" 을 먼저 반영하고, 이어서 ROADMAP 의 S-06(차로 배치 조사)과 M-01(휠 인터페이스 확장)을 진행해줘.
작업 단위마다 GPT Astra 6.3 리뷰를 받고, 빌드와 전체 테스트가 통과하면 커밋·푸시는 묻지 않고 진행해도 돼.
```

Windows PC 에서 처음 시작할 때:

```text
SESSION_HANDOFF.md, CLAUDE.md, BUILD_WINDOWS.md 를 읽어줘. 여기는 Windows PC 이고 이 프로젝트를 Windows 에서 처음 빌드하는 거야.
BUILD_WINDOWS.md 의 "Windows 첫 실행 체크리스트" 를 1번부터 순서대로 진행하고, 단계마다 결과와 오류를 문서에 기록해줘.
컴파일 오류가 나면 macOS 빌드를 깨지 않는 방식으로 고쳐줘. 그래픽카드 모델과 툴체인 버전도 기록해줘.
```

주행 결과 없이 Mac 에서 이어서:

```text
SESSION_HANDOFF.md, CLAUDE.md, PROJECT_STATUS.md, TASKS.md 를 읽고, Mac 만으로 가능한 작업인 ROADMAP M-01(휠 장치 인터페이스 확장)을 진행해줘.
새 물리 튜닝이나 도로 범위 확장은 내가 직접 주행해 보기 전까지 하지 마.
```
