# 구현 결과와 검증 증거

Claude Code가 지시별로 아래 항목을 추가한다. 재제출 이력은 보존한다. [지시 상태](DEVELOPMENT_ORDERS.md)와 [독립 판정](CODE_REVIEW.md)을 분리한다.

- 작업 ID, 제출자·일시, 기준 및 결과 커밋 또는 미커밋 diff 범위
- 변경·신규 파일, 목적별 변경 요약, 지시와 달라진 점
- 실행자, 플랫폼·툴체인·구성, 명령·필터, 종료 상태, 증거 경로와 줄
- 실제 검사한 동작, 실패·건너뜀·경고와 재현 방법, 미검증과 이유
- 성능 영향, [수치 원본](../../PROJECT_STATUS.md), 잔여 위험·후속 작업, 검토 요청

## 인수 시점 증거 E-01 · 2026-12-22 KST

Codex가 전달된 실행 증거를 대조해 기록했다. **실행자: Claude Code 창구 세션, Codex 가 직접 실행한 것이 아님**. 기준은 `4cc6899ffa827ae274f2a5ae849a4774c5756f07`. 구현 변경이 없는 감사용 실행이며 이후 지시의 완료 보고에는 사용할 수 없다.

임시 경로는 `/private/tmp/claude-501/s/003548571280/scratchpad/`다. 파일은 다음 세션까지 보존된다는 보장이 없다.

| 근거 | 직접 확인한 범위 |
|---|---|
| `audit-run-summary.txt:1-4` | 전체 HEAD 일치, 빌드 및 테스트 성공 종료 |
| `audit-build.log:11,18`, `Scripts/mac-build.sh:4-6` | Mac Development 에디터 타깃 최신 상태로 성공. 클린 빌드·게임 타깃 미검증 |
| `audit-test.log:1-37`, `Scripts/mac-test.sh:12-18` | WorldDrive 등록 테스트명과 성공 목록을 일대일 대조. 고정 시간·헤드리스·트랙 월드. 실행기 내부에서 UE 종료값은 무시하므로 로그 완료 표식과 대조 |
| `Saved/Logs/automation.log:25,127-129,160,219,236-238,346-354,363` | 같은 시각의 로컬 보조 로그. Cesium 메타데이터 초기화 오류, 캡처 생략, 도로 주행, 무효 자격 시험의 타일 요청 시작, 월드 경계 경고, 성공 종료. 과금·외부 도달·정확한 응답 코드 미확인. 로그는 다음 실행 때 바뀐다 |

[이전 결산 실행](../../PROJECT_STATUS.md#L7-L25)은 `ce88832` 기준이다. 별도 과거 산출물인 `Saved/Screenshots/WorldDrive/{cesium,offline}_0{1_chase,2_driver}.png`의 당일 07시 14분대 파일을 직접 열었다. 트랙·실제 지도, HUD·양측 크레딧, 보닛 시점, 길가 쪽 배치와 바퀴가 옆으로 돌출돼 보이는 현상을 확인했다. 정지 화면에서 실제 노면 위치나 물리축을 확정할 수 없다.

Windows 빌드·실행·패키지, G29·FFB, 사람 주행, 성능·입력 지연·메모리 측정, 이번 감사의 렌더링과 정상 자격 스트리밍·실패 후 맵 재진입은 미검증이다. 신규 지시 결과는 아직 없다.

## WD-001 · 1차 제출 · 2026-12-22 KST

| 항목 | 내용 |
|---|---|
| 작업 ID | WD-001 기본 자동화에서 지도 서비스 요청 및 실제 자격 접근 분리 |
| 제출자 | Claude Code (Senior Game Developer). 자기 승인 아님 — Codex 리뷰 요청 |
| 기준 커밋 | 지시서 기준 `4cc6899`. 착수 시 HEAD 는 `7cce722` (차이는 `AGENTS.md` 와 `docs/management/` 문서 9개뿐, 게임 코드 동일) |
| 결과 | 로컬 브랜치 `review/WD-001`. **구현 커밋 `bf6676d33d3d33ec0b04ae4ae7ad2ebcf24a7c93`** (게임 코드 8개, 기준 `7cce722` 대비 `git diff 7cce722 bf6676d`), 그 다음 커밋이 문서. 원격 푸시·main 병합 없음 — CTO 절차 결정(아래 "제출 뒤 절차") |
| 지시 상태 | [DEVELOPMENT_ORDERS](DEVELOPMENT_ORDERS.md) 를 REVIEW_REQUIRED 로 변경 |

### 구현 내용

1. **강제 오프라인이면 자격을 읽기 전에 분기** — `WorldSourceSelection::DecideAtStartup(bForceOffline, bCesiumPluginAvailable, LoadCredentials)` 추가. 강제 오프라인이면 자격 로더를 부르지 않고 바로 테스트 트랙을 고른다. 그 외에는 로더를 한 번 부르고 기존 `Choose(Auto)` 규칙을 그대로 쓴다. `AWorldDriveGameMode::InitGame` 이 이 함수를 쓴다 (기존에는 옵션과 무관하게 `FMapServiceCredentials::Load()` 를 먼저 불렀다).
2. **강제 오프라인 로그에 자격 조각 없음** — `WorldSourceSelection::DescribeForLog`. 자격을 읽지 않은 실행은 `… / 자격 증명: 읽지 않음` 만 남긴다. 읽은 실행은 기존 형식(가린 값) 그대로.
3. **호출 감시** — `FMapServiceCredentials::GetLoadCallCount()` (프로세스 내 `Load()` 호출 횟수).
4. **로드 실패 처리 경로 일원화** — `AWorldDriveCesiumWorld::ReportLoadFailure(HttpStatus, RawMessage)`. 토큰 가림 → 상태 저장 → 방송. **첫 실패만** 저장·방송한다. 실제 Cesium 콜백과 테스트의 합성 실패가 같은 함수를 탄다.
5. **실패 종류 구분** — `EWorldDriveLoadFailureKind { AuthRejected(401·403), ConnectionFailed(0 이하), Other }`, `ClassifyLoadFailure`, `DescribeLoadFailure`(종류별 안내 문구). GameMode 의 대체 사유 문구가 이를 쓴다. 대체 옵션(`?WorldSource=Offline?WorldSourceFallbackHttp=코드`)은 그대로.
6. **무효 자격 시험을 통합 시험으로 분리** — `WorldDrive.World.Cesium.InvalidTokenReportsFailure` → `WDIntegration.MapService.InvalidTokenIsRejected`. UE 자동화 필터는 **부분 문자열 일치**(`AutomationCommandline.cpp`)라서 이름에 `WorldDrive` 가 들어가면 기본 필터에 걸린다. 그래서 이름에 넣지 않았다. HTTP 401 과 `AuthRejected` 를 명시적으로 단정하고, 응답이 없거나 연결 실패면 **실패**로 보고한다 (기존: 401 이 아니면 경고 후 통과). Cesium 없이 빌드된 경우도 실패(기존: 경고 후 통과).
7. **기본 검사에 합성 테스트 3개 추가**
   - `WorldDrive.World.StartupDecision` — 강제 오프라인(로더 0회·자격 조각 없음), 자동(로더 1회·ion 우선·Google 직접), 자격 부재, 플러그인 부재.
   - `WorldDrive.World.OfflineRunDoesNotLoadCredentials` — 실행 중인 게임 월드가 `WorldSource=Offline` 이고 `GetLoadCallCount() == 0` 인지. 오프라인 실행이 아니면 **실패**(조용히 통과하지 않음).
   - `WorldDrive.World.Cesium.LoadFailureHandling` — 401 뒤 후속 실패 2건: 방송 1회·첫 원인 유지·토큰 가림. 응답 없음(0): 다른 종류로 전달. 분류·안내 문구. 경고 로그는 각 1회로 고정.

### 변경 파일 (게임 코드 8개, +368 −33)

| 파일 | 변경 |
|---|---|
| `Source/WorldDriveWorld/Public/WorldSourceSelection.h`, `Private/WorldSourceSelection.cpp` | `FWorldSourceStartup`, `DecideAtStartup`, `DescribeForLog`, `GetLoadCallCount` |
| `Source/WorldDriveWorld/Public/WorldDriveCesiumWorld.h`, `Private/WorldDriveCesiumWorld.cpp` | 실패 종류·분류·안내, `ReportLoadFailure`, Cesium 콜백이 이를 호출 |
| `Source/WorldDrive/Private/WorldDriveGameMode.cpp`, `Public/WorldDriveGameMode.h` | `DecideAtStartup` 사용, 멤버 `Decision`+`Credentials` → `Startup`, 로그 한 줄, 실패 문구 |
| `Source/WorldDriveWorld/Private/Tests/WorldSourceSelectionTests.cpp` | 테스트 2개 추가 |
| `Source/WorldDriveWorld/Private/Tests/CesiumWorldTests.cpp` | 합성 실패 테스트 추가, 무효 자격 시험 이름 변경·판정 강화 |

문서: 이 파일, `DEVELOPMENT_ORDERS.md`(상태 칸만), `PROJECT_STATUS.md`, `TASKS.md`, `CHANGELOG.md`, `SESSION_HANDOFF.md`, `KNOWN_ISSUES.md`, `TECH_DEBT.md`, `HANDOFF.md`, `README.md`, `BUILD_WINDOWS.md`, `CLAUDE.md`. `AGENTS.md`, `CODE_REVIEW.md`, `QUALITY_GATE.md`, `DECISION_LOG.md`, `CTO_REPORT.md`, `CTO_HANDOFF.md`, `RISK_REGISTER.md` 는 건드리지 않았다.

**지시와 달라진 점**: 수정 대상 목록에 없는 `Source/WorldDrive/Public/WorldDriveGameMode.h` 를 고쳤다 (GameMode.cpp 의 멤버 타입을 바꾸려면 필요). 스크립트는 고치지 않았다 — 통합 시험은 기존 필터 인자로 고른다 (`./Scripts/mac-test.sh WDIntegration`).

### 빌드 결과

| 환경 | 명령 | 결과 |
|---|---|---|
| 공유 체크아웃 (macOS, UE 5.8.4, Xcode 27.3) | `./Scripts/mac-build.sh` | `Result: Succeeded` (증분) |
| **격리 사본 + 외부 통신 차단** | `sandbox-exec -f nonet.sb ./Scripts/mac-build.sh` | `Result: Succeeded`, 프로젝트 모듈 처음부터 컴파일 (컴파일 52단계, 링크 8개) — `wd001-build.log` |

게임(비-에디터) 타깃과 Windows 는 빌드하지 않았다.

### 테스트 결과

**검증 환경**: 작업 트리를 `rsync` 로 복사한 격리 사본(`.git`·`Saved`·`Intermediate`·`Binaries`·Cesium 캐시·`Config/Secrets.ini` 제외). 실제 자격 대신 **표식 값**을 넣었다 — 사본의 `Config/Secrets.ini` 와 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN`·`WORLDDRIVE_GOOGLE_MAPS_KEY` 에 `CANARY…` 문자열. 프로세스는 macOS `sandbox-exec` 프로파일(`nonet.sb`: 로컬호스트·유닉스 소켓 외 네트워크 거부)로 실행했다. 같은 프로파일에서 `curl https://example.com` 이 연결 실패(종료 코드 7)하는 것을 먼저 확인했다.

| 실행 | 명령 | 결과 |
|---|---|---|
| 테스트 목록 | `UnrealEditor … "/Game/Maps/TestTrack?WorldSource=Offline" -game -ExecCmds="Automation List; Quit" -nullrhi` | 이름에 `WorldDrive` 가 들어간 테스트 38개, `WDIntegration.*` 1개 — `wd001-list.log`, `list-default.txt`, `list-integration.txt` |
| **기본 전체** | `sandbox-exec -f nonet.sb ./Scripts/mac-test.sh` (필터 `WorldDrive`, 고정 1/60 s, 헤드리스) | **38개 Success, 실패 0**, 종료 코드 0 — `wd001-test.log` |
| 목록 대 실행 | `diff list-default.txt ran.txt` | 일치 (38 = 38). 실행 목록에 `WDIntegration` 0건 |
| 통합 시험 선택 (차단 상태) | `… -ExecCmds="Automation RunTests WDIntegration; Quit"` | `Found 1 automation tests`, 그 1개가 **Fail** — "30초 안에 서버의 거부 응답을 받지 못했습니다 … 인증 거부를 검증하지 못했습니다" (`wd001-integration-blocked.log`). 연결 실패가 통과로 처리되지 않음을 확인 |

**격리 실행 로그 검사** (`automation-isolated.log`, 스크립트 `wd001-check.sh`):

| 검사 | 결과 |
|---|---|
| `Google Photorealistic 3D Tiles 요청 시작` 줄 | 0 (이전 E-01 에서는 있었음) |
| `LogCesium`, `LogHttp`, `api.cesium.com` 줄 | 0 / 0 / 0 |
| 시작 로그 | `월드 소스=OfflineTestTrack (설정에서 오프라인 테스트 트랙을 지정했습니다.) / 자격 증명: 읽지 않음` |
| `ion 토큰` 표기 | 0 |
| 표식 값(`CANARY`, `do-not-read`, 앞뒤 4자) — 로그와 사본 `Saved/` 전체 | 0 |
| 실제 자격 읽기 호출 | 0 (`OfflineRunDoesNotLoadCredentials` Success) |

**회귀**: 도로(`Functional.Road.OceanAveSurfaceAndDrive`, `Road.*` 4개), 트랙 주행 7개, 가짜 휠 2개 포함 기존 35개 그대로 Success. `PhysicsBaseline` 수치 변화 없음 (0→100 km/h 9.15 s, 페달 뗌 0.06 g, 중립 0.05 g).

**건너뜀·경고**: `WorldDrive.Capture.TestTrackCameras` 는 헤드리스라 본문을 건너뛰고 경고 1건과 함께 Success (기존 동작, CR-05 범위). 그 외 경고 없음.

**증거 위치**: `Saved/Evidence/WD-001/` (Git 에 없는 로컬 폴더. 새 폴더라 기존 로그를 덮어쓰지 않았다). 격리 사본은 `/private/tmp/claude-501/s/268575876783/scratchpad/wd001-iso` (임시).

### 성능 영향
주행 Tick 에 추가한 분기·할당·폴링 없음. 바뀐 것은 `InitGame` 1회(강제 오프라인이면 파일·환경변수 읽기가 줄어듦)와 로드 실패 시점뿐이다. 오프라인 기동은 서비스 응답을 기다리지 않는다 (네트워크 차단 상태에서 전체 테스트 통과). 수치 원본은 [PROJECT_STATUS](../../PROJECT_STATUS.md).

### 미검증 항목
- **실제 네트워크에서의 통합 시험** (`WDIntegration.MapService.InvalidTokenIsRejected` 가 실제로 401 을 받아 통과하는지). 지시서가 네트워크 사용을 금지해 실행하지 않았다. 판정 로직은 이전 시험과 같은 경로(HTTP 상태)를 쓰지만 새 이름·새 단정으로는 한 번도 통과시켜 보지 않았다. 외부 사용 승인 뒤 `./Scripts/mac-test.sh WDIntegration`.
- **정상 토큰으로 실제 지도 진입** (자동 선택 경로의 실제 실행), 잘못된 토큰으로 게임을 열었을 때의 대체 흐름(`mac-world-source-check.sh invalid`). 둘 다 네트워크가 필요해 실행하지 않았다. 자동 선택 순서는 합성 테스트로만 확인했다.
- Windows 전체, 게임 타깃·패키지, 렌더링 실행, 사람 주행.
- Cesium 플러그인 없이 빌드한 구성(`WITH_CESIUM=0`)에서의 기본 실행. 새 합성 테스트는 플러그인 없이도 본문을 실행하도록 썼지만 그 구성으로 돌려 보지 않았다.
- Google 사용량이 과거에 실제로 차감됐는지.
- 새 테스트가 회귀를 잡는지에 대한 변이 검사(예: `InitGame` 을 옛 코드로 되돌렸을 때 `OfflineRunDoesNotLoadCredentials` 가 실패하는지)는 하지 않았다.

### 잔여 문제

1. **연결 실패는 대체 흐름을 일으키지 않는다 (새로 확인).** 네트워크를 막고 통합 시험을 돌리면 Cesium 은 `LogCesium: … An unexpected error occurred when loading tile: Request failed` 만 남기고 `OnCesium3DTilesetLoadFailure` 를 30초 안에 부르지 않았다. 즉 실제 게임에서 **네트워크가 끊긴 채 정상 토큰으로 시작하면 테스트 트랙으로 대체되지 않고 타일 없는 화면에 머문다**(코드상 추정, 게임 실행으로 확인하지 않음). `ConnectionFailed` 분류는 Cesium 이 상태 0 으로 실패를 알려 줄 때만 쓰인다. 해결은 이 지시 범위 밖(타임아웃·진행률 감시가 필요) → 후속 지시 제안. [KNOWN_ISSUES](../../KNOWN_ISSUES.md) KI-15 로 기록.
2. `OfflineRunDoesNotLoadCredentials` 는 오프라인 실행이 아니면 실패한다. 에디터에서 PIE 로 `WorldDrive` 전체를 돌리면 이 1개가 실패로 보인다. 조용한 통과보다 낫다고 판단했으나 운영상 불편할 수 있다.
3. `GetLoadCallCount()` 는 프로세스 전체 누적이다. 같은 프로세스에서 먼저 자동 선택으로 맵을 연 뒤 오프라인으로 다시 열면(실패 대체 흐름) 0 이 아니다 — 기본 자동화는 처음부터 오프라인이라 해당 없음.
4. `Scripts/mac-test.sh` 는 실행 때마다 공유 `Saved/Logs/automation.log` 를 덮어쓴다 (CR-01 과 같은 종류, 지시 범위 밖). 이번 검증은 격리 사본에서만 실행해 공유 로그를 건드리지 않았다.
5. `win-test.bat` 도 같은 오프라인 옵션을 쓰므로 같은 격리가 적용될 것으로 보이나 Windows 미검증.
6. Cesium 플러그인 자체 로그의 토큰 노출(KI-40)은 그대로다. 기본 실행에서는 요청 자체가 없어 해당 로그가 생기지 않는다.

### 지시·기존 개발 방식과의 충돌 (기록)

| # | 충돌 | 근거 | 이번 처리 | 요청 |
|---|---|---|---|---|
| 1 | 기존: "커밋·푸시는 묻지 않고 진행"(`HANDOFF.md` 7장, 사용자 2026-12-22). 새 체계: 구현자는 승인할 수 없고 이전 Git 허가는 현재 지시와 충돌하면 적용하지 않음(`AGENTS.md`) | 리뷰 전 변경이 `main` 에 올라가면 독립 승인의 의미가 없다 | 제출 시점에는 커밋하지 않고 작업 트리에 둠 → **해결**: PO 가 CTO 에게 묻도록 지시, CTO 결정에 따라 `review/WD-001` 로컬 브랜치에 커밋 | — |
| 2 | 기존: 작업 단위마다 Claude 가 `codex exec` 로 리뷰를 직접 호출. 새 체계: 다른 AI 의 자동 호출을 전제하지 않음, 리뷰는 CTO 의 독립 행위 | 구현자가 리뷰어를 직접 불러 프롬프트를 쓰면 독립성이 약해진다 | Codex 를 호출하지 않았다. 결과만 제출 | PO 가 CTO 세션에서 리뷰를 시작 |
| 3 | `CLAUDE.md`: "코드를 바꾸면 `mac-build.sh` 와 `mac-test.sh` 를 실행". `AGENTS.md`·QUALITY_GATE: 공유 로그를 덮어쓰지 않음, 격리 환경 | `mac-test.sh` 가 공유 `automation.log` 를 덮어쓴다 | 빌드는 공유 체크아웃, 테스트는 격리 사본에서만 | `CLAUDE.md` 에 반영함. 스크립트 수정은 별도 지시 필요 |
| 4 | `CLAUDE.md`: "화면이 바뀌면 `mac-capture.sh`". CR-01: 캡처·맵 도구 보류 | 도구가 기존 캡처를 지운다 | 화면 변경이 없어 실행하지 않음. CR-01 해결 전까지 보류를 따름 | — |
| 5 | 지시서의 검증 조건 "격리 사본 + 외부 통신 차단" 은 표준 스크립트로 재현할 수 없다 | 수동 절차(rsync, 표식 자격, `sandbox-exec`)에 의존. `sandbox-exec` 는 Apple 이 사용 중단 예고한 도구 | 수동으로 수행하고 프로파일·검사 스크립트를 증거에 넣음 | 이 검증을 반복하려면 스크립트화 지시 필요 |
| 6 | CR-01 의 P0 등급 | 캡처 손실은 재생성 가능한 산출물, 맵은 LFS 추적으로 복구 가능. QUALITY_GATE 의 P0 정의(실행 불가·데이터 손실·안전)에는 닿지만 복구 불가 손실은 아님 | 보류 지시는 따름 | 등급 재검토 의견만 남김 |

**구현 중 실수 (공개)**: 처음 만든 네트워크 차단 프로파일이 실제로는 막지 못했고, 그 확인용 `curl` 이 `https://api.cesium.com/` 루트에 요청 1건을 보냈다(토큰·자격 없음, 응답 405). 지시서의 "네트워크 사용 금지" 에 어긋난다. 이후 프로파일을 고쳐 `example.com` 으로 차단을 확인했고, 빌드·테스트는 모두 고친 프로파일에서 실행했다. 차단 확인용 `curl https://example.com` 도 차단 밖에서 1회 나갔다.

### 제출 뒤 절차 (2026-12-22, CTO 절차 결정 반영)

PO 지시("CTO 한테 물어보고 진행")로 창구 세션을 통해 Codex CTO 에게 보관 방식을 물었고, 아래 지시를 받아 그대로 실행했다. 이 결정은 코드 리뷰 판정이 아니다.

- 리뷰 전 변경은 로컬 브랜치 `review/WD-001` 에 커밋한다. 1차 커밋 = 게임 코드 8개(`bf6676d`), 2차 커밋 = 관련 문서 전체.
- 원격 푸시와 main 병합은 하지 않는다. 체크아웃은 `review/WD-001` 에 둔다. `main` 과 `origin/main` 은 `7cce722` 그대로다.
- `Saved/Evidence/WD-001/` 는 Git 에 넣거나 옮기지 않고 리뷰가 끝날 때까지 보존한다.
- 이후 지시서의 기본 규칙으로 `CLAUDE.md` "협업 체계" 에 반영했다.
- 구현 커밋 뒤에 게임 코드를 바꾸지 않았다. 검증 증거(격리 실행)는 이 커밋과 같은 소스로 얻은 것이다 (`diff -rq Source <격리 사본>/Source` 로 동일 확인 후 실행).

### 리뷰 요청 사항

1. 강제 오프라인 분기 위치(`DecideAtStartup`)와 "자격 조각 없음" 로그 형식이 CR-02 의 의도에 맞는지.
2. 첫 실패만 방송하도록 한 것(`ReportLoadFailure`)이 실제 Cesium 콜백 순서에서 문제 없는지 — 이전에는 GameMode 의 `bFallingBack` 만으로 중복을 막았다.
3. 실패 분류 기준(401·403 / 0 이하 / 그 외)과 안내 문구.
4. 통합 시험 이름·필터 분리 방식(`WDIntegration.*`), 그리고 연결 실패·플러그인 부재를 실패로 바꾼 판정.
5. `OfflineRunDoesNotLoadCredentials` 를 오프라인이 아닌 실행에서 실패시키는 선택(잔여 문제 2).
6. 잔여 문제 1(연결 실패 시 대체 없음)의 우선순위와 후속 지시 여부.
7. 충돌 표의 2·3·5 에 대한 CTO 의견 (1 은 절차 결정으로 해결).
8. 격리·차단 검증 방법이 완료 기준의 "호출 감시 또는 테스트 대역으로 입증" 을 충족하는지.

## E-02 · WD-001 독립 대조 · 2026-12-22 KST

**실행자: Claude Code 창구 세션, Codex 직접 실행 아님**. 구현 세션과 구별한다. Codex는 로컬 Git, 소스, 설치 엔진, 제출 자료와 창구 산출물을 읽어 대조했다. 수치는 [PROJECT_STATUS](../../PROJECT_STATUS.md#L7-L15), 판정은 [독립 리뷰](CODE_REVIEW.md#wd-001-1차-독립-리뷰)에서 관리한다.

### 구현자 자료 대조

기준 경로는 `Saved/Evidence/WD-001/`이다. Git 미추적 로컬 증거이며 원문은 공유하지 않는다.

| 근거 | 직접 확인한 사실과 한계 |
|---|---|
| `wd001-build.log:3,59-76,89`, `nonet.sb:1-7` | 격리 경로에서 변경 모듈을 컴파일·링크한 Mac Development 에디터 빌드 성공. 현재 남은 격리 사본의 Source와 검토 소스가 일치한다. 프로파일에는 외부 통신 거부와 로컬 예외가 있다. 빌드·기본 실행 각각에 실제 적용됐는지, 당시 환경변수·표식 설정과 사전 확인 순서는 제출자 진술에 의존한다 |
| `wd001-list.log:2932-2970`, `automation-isolated.log:19,154,171-213,224-354`, `wd001-test.log:1-39` | 등록 코드와 목록 원본에서 필터별 이름을 다시 추출했다. 기본 발견·시작·성공 목록은 중복까지 포함해 서로 일치하고 `list-default.txt`, `ran.txt`와 같다. 이전 무효 자격 시험은 별도 명칭으로 이동했다. 통합 이름은 기본 실행에 없었다 |
| `wd001-integration-blocked.log:177-198` | `list-integration.txt`와 같은 시험이 요청을 시작했다. HTTP 계층의 권한 거부와 Cesium 오류, 시간 내 실패 이벤트 미수신, 시험 실패와 비정상 완료 표식을 확인했다. HTTP 로그에 소스의 무효 시험값이 URL 형태로 남았다. 실서비스 인증 거부나 정상 자격 게임의 전환 결과는 입증하지 않는다 |
| `wd001-check.sh:4-14`, 제출 기록 위 ‘건너뜀·경고’ | 스크립트는 로그 검색과 기존 목록 대조용이다. 요청 감시나 실행 이력 보증이 없고 경고 검색이 제한적이다. 전체 Saved 검색도 표식 일부만 대상으로 한다. `automation-isolated.log:121-123,130-150,213,355`에 초기화 오류, UI 등록 경고, 캡처 생략과 종료 경고가 있다. ‘그 외 경고 없음’은 전체 로그 기준으로 틀리다 |
| 제출 기록 ‘구현 중 실수’ | 초기 차단 확인 중 Cesium API 루트와 example.com 외부 접속을 구현자가 신고했다. 지시 위반으로 기록한다. 해당 접속의 원본 추적 자료와 실자격 전송·과금 여부는 독립 확인하지 못했다. 이후 차단된 통합 실행과 구분한다 |

### 창구 실행 대조

임시 경로는 `/private/tmp/claude-501/s/003548571280/scratchpad/`다. 파일명 앞에 `wd001-indep-`가 붙는다. 외부 통신 차단을 적용하지 않은 일반 실행이라는 설명은 창구에서 받았다.

| 근거 | 직접 확인한 사실과 한계 |
|---|---|
| `summary.txt:1-4`, `build.log:3,22-23,30` | `review/WD-001`의 `9f0f11166b70a169f321a21cf05e2a45b871a04a` 일치. 빌드·시험 스크립트 성공 종료. 에디터 증분 링크이며 독립 재컴파일은 미검증 |
| `test.log:1-39`, `automation-full.log:25,160,179-221,232-362` | 고정 시간·헤드리스·강제 오프라인. 구현자와 필터 결과 파일이 바이트 단위로 같다. 전체 로그에서도 발견·시작·성공 이름이 일치한다. 도로·트랙·가짜 휠과 합성 회귀를 확인했다. 캡처는 생략 후 성공이다 |
| `automation-full.log:127-129,136-156,218,221,362-363` | Cesium 메타데이터 초기화 오류는 [기존 기록](../../DEVELOPMENT.md#L159)에도 있다. UI 등록 및 종료 경고도 반복됐다. 공유 프로젝트 경로에서 실행했고 전달본은 현재 공유 로그의 시작부터 종료 경고까지와 동일하다. 뒤에 추가된 보조 프로세스 출력도 확인했다. `Scripts/mac-test.sh:14-18`은 고정 로그를 덮어쓰고 엔진 반환값을 버린다. 이전 자료의 별도 보존과 엔진 자체 종료값은 미검증 |

두 기본 전체 로그에서 오프라인 선택과 ‘자격 증명 읽지 않음’을 확인했다. 요청 시작 문구, LogHttp·LogCesium, Cesium API·Google 타일 호스트, 토큰·키 표시와 쿼리, 자격 파일명·변수명, 표식과 통합 시험명을 검색해 일치 흔적을 찾지 못했다. 로그 검색으로 모든 통신 부재를 보증할 수 없다. 공유 실행은 보조 증거로만 사용한다.

## WD-001 · 2차·3차 제출 · 2026-12-22 (CTO 개정 지시, B+ 설계)

구현 Fable 5.2 (CTO 세션). 승인은 독립 리뷰 뒤 — [CODE_REVIEW](CODE_REVIEW.md#wd-001-최종-판정--2026-12-22). 수치 원본은 [PROJECT_STATUS](../../PROJECT_STATUS.md).

| 제출 | 커밋 | 내용 | 독립 리뷰 |
|---|---|---|---|
| 2차 | `02130e2` | 접근 정책 `MapServiceAccess`(정상/격리 자동화/승인된 통합), 게이트 2곳(`FMapServiceCredentials::Load`, `AWorldDriveCesiumWorld::SpawnGoogleTiles`), 통합 시험 옵트인·정확한 401 판정, 자격 접근자 제거, `mac-test.sh`/`win-test.bat` 인자와 위반 표식 검사 | CONSULT-003: CHANGES REQUESTED |
| 3차 | `77e6824`, `b79c983` | 테스트 대역은 조이기만, 정책 표 순수 함수, 인자 충돌 시 격리 우선, 음성 대조 시험 `WDNegative.*` 2개와 양성 대조, `win-test.bat` 위반 검사, 부분 생성 정리 | CONSULT-004: **APPROVE** |

**검증** (격리 사본 = `git archive b79c983` 의 Source·Scripts·Config, 실자격 대신 표식 값, `sandbox-exec` 로 외부 통신 차단, 증거 `Saved/Evidence/WD-001/r3b/`):
- 처음부터 빌드 성공. 기본 전체 Success·실패 0, 등록 목록 = 실행 목록. 변경 시험 단독 통과.
- 기본 실행 로그: 타일 요청 0, HTTP 0, 위반 표식 0, 표식 자격 값 0.
- 음성 대조(모두 스크립트 종료 1): 옵트인 없는 통합 선택(요청 0) / 격리 중 자격 접근(위반 표식) / 옵트인 + 차단(요청 시도, OS 거부, 판정 실패) / 합성 403(판정 실패) / 늦은 타일 요청(타일셋 0, 위반 표식) / 인자 충돌(요청 0). 음성 대조 뒤 재실행 통과.
- 로그 경고·오류: 엔진 에디터 UI 등록 경고, 종료 경고, Cesium 메타데이터 초기화 오류(KI-28), 캡처 생략 경고. 그 외 없음.

**미검증·부채**: 통합 시험이 실제 네트워크에서 401 로 통과하는지(외부 사용 승인 필요), 예상 로그 문구를 더 좁히는 것, 통합 시험의 부분 생성 실패·대기 중 파괴 주입, Windows 실행(`win-test.bat` 포함), `mac-test.sh` 의 엔진 종료값 처리(WD-004), 연결 실패 시 대체(CR-24). 외부 차단의 근거는 음성 대조의 "Operation not permitted" 로그다 — 로컬 LAN 주소 검사는 샌드박스 안에서도 연결돼 근거가 되지 못했다.

**1차 제출 기록 정정**(CR-23): 위 1차 제출의 "그 외 경고 없음" 은 틀렸다 — 엔진 UI 경고와 Cesium 초기화 오류가 있었다. 기본 테스트 개수는 PROJECT_STATUS 를 따른다.

## WD-006 · 스로틀 연동 변속 · 2026-12-22

구현 Fable 5.2 (CTO 세션). 커밋 `aee1079` → `9d4a201` → `dd808c6` (브랜치 `review/WD-006`). 기획 근거: Game Director 1순위. 설계 CONSULT-002, 독립 리뷰 CONSULT-005(CHANGES REQUESTED) → CONSULT-006(**APPROVE WITH CONDITIONS**, 조건 반영).

- **구현**: Chaos 는 수동 변속 모드로 고정. 전진 단수는 `ShiftScheduler`(순수 함수, `Source/WorldDriveVehicle/`)가 차속으로 계산한 각 단의 예상 rpm 과 스로틀로 정한다. `AWorldDriveVehiclePawn::UpdateAutoShift`: 변속 완료를 본 뒤에만 다음 판단, 구동 바퀴가 떠 있거나 미끄러지면 보류, 전진 단으로 뒤로 움직이면 보류, 정지가 0.15초 이어지면 1단, 리셋 시 초기화. 키보드 on/off 입력은 걸러 쓰고 킥다운은 끝까지 0.7초 유지 뒤. 후진·중립·방향 전환(Arcade, 휠 D/R)은 기존 로직 그대로. HUD 조작 안내를 입력 장치별로 표시(휠이면 F 키 — CR-16).
- **결과** (격리 사본, 외부 차단, macOS. 증거 `Saved/Evidence/WD-006/`): 60 fps 전체 통과, 30·120 fps 주행 테스트 통과.

| 측정 | 변경 전 | 변경 후 |
|---|---|---|
| 50 km/h 정속 (페달 입력) | 1단 약 3800 rpm | 3단 1515 rpm, 5초간 변속 0회 |
| 0→100 km/h | 9.15 s | 9.32 s (30/60/120 fps: 9.33/9.32/9.30) |
| 끝까지 밟기(3단 50 km/h) | — | 2초 안에 1단까지 내림 |
| 정지 직후 재출발 2초 | — | 21 km/h, 1단 |
| 페달 뗌 타력(기어 연결) | 0.06 g | 0.05 g (타력 중 올려 변속) |

- **알려진 한계**: 키보드(on/off)로 정속을 유지하면 2↔3단을 오간다 (5초에 2~3회). 0→100 이 0.17 s 느려짐 — 1→2 변속 시점이 차속 기준이라 엔진 rpm 기준보다 약 3.7 km/h 이름(자문 분석, CSV 로 확정하지 않음).
- **미검증·후속**: 사람 주행(체감), 경사·휠스핀 상황, 변속 도중 리셋 주입 시험, 30초 이상 키보드 반복 입력, Windows, 렌더링 실행.

## WD-007 · 엔진·바람·스키드 소리 · 2026-12-22

구현 서브에이전트(`01573f1`) + CTO 보완(`32e9588`), 브랜치 `review/WD-007`. 독립 리뷰 CONSULT-007: **APPROVE WITH CONDITIONS**(병합 전 필수 수정 없음, 출력 여유와 실제 재생 증거를 조건으로) → 조건 반영.

- **구현** (`Source/WorldDriveVehicle/`): `VehicleAudioModel`(순수 — rpm·스로틀·속도·슬립 → 엔진 주파수 rpm/30, 음량, 거칠기, 바람, 스키드), `FVehicleAudioSynth`(모노 합성: 반차수 + 배음 8 + 잡음, 저역·대역 통과, 약 40 ms 보간, 할당 없음), `UWorldDriveVehicleAudioComponent`(`USynthComponent` + `ISoundGenerator`. 게임 스레드가 원자 변수에 쓰고 오디오 스레드가 읽는다. UObject 를 오디오 스레드에서 만지지 않는다). 에셋·플러그인 추가 없음(`AudioMixer` 모듈 의존성만).
- **안전 조치**: 전체 출력 0.25배, 슬립 크기 데드존(정지·저속의 슬립 플래그 깜빡임으로 스키드가 새지 않게), 방향 전환 대기 중에는 가속음 없음.
- **검증** (격리 사본, 외부 차단, macOS, 증거 `Saved/Evidence/WD-007/`): 기본 전체 통과(개수는 PROJECT_STATUS). `-nosound` 대신 `-muteaudio` 로 실행한 `WDAudioProbe.VehicleSynthRenders`: **실제 2초 동안 합성 프레임 95,232개**(약 48 kHz) — 오디오 렌더 스레드에서 합성기가 실제로 돈다. 스피커로는 내보내지 않았다.
- **미검증**: **사람이 들어 본 적이 없다** — 음색·음량·믹스 균형은 전부 귀로 맞추지 않은 값이다. 클램프 전 피크 측정, Windows, 렌더링 실행, PIE 반복 종료 시 잔음.
- **PO 가 처음 들을 때 볼 것**: ① 낮은 음량에서 아이들 → 가속 → 변속 때 음높이·끊김·왜곡 ② 정지·서행·후진에서 스키드가 새는지, 바람이 엔진음을 덮는지 ③ 테스트 트랙으로 다시 열릴 때 소리가 겹치거나 남는지.

## WD-009 · 도로 이탈 자동 복귀 · 2026-12-22

CTO 세션 구현(`842a820`) + 리뷰 조건 반영(`2e89c8b`), 브랜치 `review/WD-009`. 설계 협의 CONSULT-008(GPT Astra 6.3), 독립 리뷰 CONSULT-009(**Codex 사용 한도 초과 → Fable 5.2 대체 검토**): APPROVE WITH CONDITIONS → 필수 수정 4건 반영.

- **구현**: `FOffRoadRecovery`(WorldDriveRoad, 순수) — 주행면 위쪽이 아니고 가장 가까운 노면 또는 기억한 노면 높이보다 3 m 넘게 아래면 발동(접지 여부 무관, 위쪽·점프는 발동 안 함), 네 바퀴 접지·똑바름·가장자리 1.5 m 안쪽·같은 도로 0.25초일 때만 자세 기억, 쿨다운 1초. `ARoadSurfaceActor` — 막다른 끝 판정(다른 도로 면 위가 아니고 끝 너머에 충돌면 없음), 리셋 위치를 막다른 끝에서 8 m 안쪽으로(후진 이탈은 20 m), 앞 20 m 안에 막다른 끝이면 양방향은 반대 방향 차로·일방통행은 방향을 유지한 채 상류 끝 근처 양방향 도로로, 발자국 네 귀퉁이를 충돌면에 쏴 지지 확인, 떨어진 위치에서는 수평 거리로 탐색. `AWorldDriveGameMode` — 물리 뒤 틱에서 판정, R 키와 같은 `RecoverVehicleToRoad`, 같은 자리 반복 복귀(15초·15 m) 시 양방향 도로로 대체, 차량 교체 시 기억 초기화, 테스트 트랙은 바닥 50 m 아래에서 시작 지점.
- **협의와 다르게 한 것**: 일방통행 역방향 복귀(CTO 초안)는 자문 반대로 버림. 자문 권고 중 "이전 후보 2개 보관·교차로 연속성" 은 넣지 않음(막다른 끝 앞 20 m 판정과 지지 확인으로 대신). **Pawn 소실 시 재스폰은 범위 밖 — CR-03 잔여.**
- **검증** (격리 사본, 외부 차단, macOS 헤드리스, 증거 `Saved/Evidence/WD-009/`): 기본 전체 통과(개수는 PROJECT_STATUS), 30·120 fps `WorldDrive.Functional` 12개 통과. 새 테스트 `WorldDrive.Road.OffRoadRecoveryLogic`(경계값 299/301 cm, 점프·면 위 무발동, 기억 조건, 쿨다운), `WorldDrive.Functional.Road.OffRoadRecovery` — 모든 도로 양 끝 464건(지지, 일방통행 방향 유지, 앞 20 m 안 막다른 끝 없음), 막다른 끝 27곳, 막다른 끝 이탈 0.88초에 복귀·끝을 등짐·3초 가속 재낙하 없음, 후진으로 끝을 넘으면 20 m 안쪽·후진 유지 2초 재낙하 없음, 일방통행 종점(way 13463299) 이탈 → 양방향 도로, 원점 2.2 km 구간 기억 없는 낙하 2초 안 정지·정렬, R 키, 테스트 트랙 낙하. 기존 Ocean Ave 300 m 주행에서 자동 복귀 0회.
- **개발 중 테스트가 잡은 결함**: 교차점에서 면 밖 옆 도로가 "가장 가까운 도로" 로 잡히던 것(30·120 fps 에서 드러남) → 면 안의 도로 우선으로 수정.
- **미검증**: 실제 지도(타일)·`StartCesiumWorld` 실경로, 사람 주행(복귀 위치·방향이 자연스러운지, 3 m·8 m·20 m 값), Windows, 실제 주행으로 끝을 넘는 고속 이탈(테스트는 강제 이동과 저속 후진), 10% 경사 교차 도로 장거리 주행에서의 오발동.
- **알려진 한계**: 후진 입력을 계속 유지하면 20 m 를 다시 후진해 떨어질 수 있다(약 5초 주기). 수동 R 은 도로 위에서는 방향·도로를 바꾸지 않는다(제자리 근처).

## WD-008 · 드라이브 루트 · 2026-12-22

구현 서브에이전트(`1b929a4`) + CTO 보완(`f86e6a2`), 브랜치 `review/WD-008`. 기획 Game Director(Fable 5.2). 독립 리뷰 CONSULT-010(**Codex 사용 한도 초과 → Fable 5.2 대체 검토**): APPROVE WITH CONDITIONS, P0·P1 없음 → 필수 수정 반영.

- **구현**: `FDriveRoute`·`DriveRoutePath::Chain`·`DriveRouteText`(WorldDriveRoad, 순수 — 루트 잇기, 체크포인트 6등분, 진행거리 투영(±100 m 창, 복귀·순간이동 뒤 전체 재투영), 상태·시계, 문구), `ADriveRouteMarkerActor`(다음 체크포인트 한 곳에 원기둥 한 쌍, 충돌 없음), GameMode(자동 복귀 다음에 루트 갱신, 실제 지도는 main 중심선을 북쪽으로, 테스트 트랙은 아래쪽 직선), HUD 위 가운데 한 줄 + 도착 패널, Backspace 다시 시작.
- **명세와 다르게 한 것**: 시계 시작은 차체 실제 속도 기준(순간이동 뒤 Chaos 속도 값이 늦음), 한 틱 30 m 초과 이동도 재투영, 건너뛴 체크포인트는 일괄 통과, 복귀 횟수는 주행 상태에서만, 테스트 트랙도 끝에서 60 m 안쪽이 결승.
- **리뷰 반영**: 목적지 반대쪽 일방통행 구간에서는 루트를 시작하지 않음, 되돌아가는 연결 금지, 실제 도로 루트가 북쪽으로 500 m 이상 이어지지 않으면 루트 없이 주행(경고), 표식 포인터 `IsValid`.
- **검증** (격리 사본, 외부 차단, macOS 헤드리스, 증거 `Saved/Evidence/WD-008/`): 기본 전체 통과(개수는 PROJECT_STATUS), 30·120 fps `WorldDrive.Functional` 15개 통과. 새 테스트 `WorldDrive.Route.*` 5개, `WorldDrive.Functional.Route.*` 3개(테스트 트랙 실제 주행으로 순서대로 통과·도착, 걸린 시간이 월드 시간과 0.04초 안 일치, 횡거리·복귀·다시 시작, 실제 도로 데이터 루트 약 2.18 km 가 모두 주행면 위). 리뷰어의 독립 계산과 루트 길이 일치.
- **미검증**: **화면을 눈으로 본 적이 없다**(HUD 배치·겹침, 표식 모양·색 — 캡처 스크립트 보류 중), 실제 지도 모드 실행(`StartCesiumWorld` 실경로, 표식과 Google 타일의 높이 차), 사람 주행, Windows. `mac-world-source-check.sh` 는 실행하지 않았다 — 실제 지도 서비스에 접속하는 검사라 PO 승인 대상(차단 항목)이고, 이번 변경은 월드 소스 선택 흐름 자체는 건드리지 않았다.
- **남긴 것** (PO 주행 뒤 판단): 도착 패널이 Backspace 전까지 화면 가운데에 남음(테스트 트랙은 첫 직선 180 m 만 지나면 도착), 제자리 R(도로 복귀가 아닌 세우기)은 복귀 횟수에 안 들어감, 경사에서 입력 없이 굴러도 시계 시작, 조작 안내에 Backspace 없음, 좁은 해상도에서 위 가운데 줄과 출처 표시의 간격, 반대 방향 안내의 주행 테스트.

## WD-002 · 캡처·맵 생성 도구의 기존 결과 보존과 실패 전파 · 2026-12-22

CTO 세션 직접 구현(`57a5cc5`), 브랜치 `review/WD-002`. 지시: [WD-002 CTO 개정](DEVELOPMENT_ORDERS.md#wd-002-cto-개정--2026-12-22). 순서를 WD-004 앞으로 당긴 이유: WD-008 의 화면을 한 번도 보지 못한 상태를 푸는 유일한 길이 캡처 도구다.

- **구현**
  - `mac-capture.sh`: 실행마다 `Saved/Screenshots/WorldDrive/<시각>-<모드>/` 에 PNG 와 `capture.log`. 삭제 없음. 오프라인은 `-WDIsolatedAutomation`(자격 읽기·타일 요청 차단). 엔진 종료 코드, 테스트 실패, 월드 소스 불일치, 접근 위반 표식, PNG 2개 미만이면 0 이 아닌 코드.
  - `VisualCaptureTests.cpp`: `-WDCaptureDir=`(없으면 `run-<시각>`), `-WDCaptureExpect=Offline|Map` 대조(다르면 찍기 전에 실패), 이미 있는 파일 덮어쓰기 거부, PNG 가 실제로 써졌는지 확인(20초). 기본 `-nullrhi` 실행에서는 전과 같이 건너뜀.
  - `create_test_track_map.py`: 이름 없는 새 맵을 메모리에 만들고 마지막 `save_map` 에서만 기존 파일을 바꾼다.
  - `mac-create-map.sh`·`win-create-map.bat`: 삭제 대신 `Saved/Backup/Maps/` 에 사본, 실패 시 복원(권한 포함), 실행별 로그, 엔진 종료 코드·표식·파일 확인.
- **지시와 다르게 한 것**: "임시 경로에 만든 뒤 교체" 대신 "메모리에서 만들고 마지막 저장에서만 교체 + 사본·복원". 다른 패키지 이름으로 저장한 `.umap` 을 파일 이름만 바꾸면 패키지 안의 월드 이름과 어긋날 수 있어서다.
- **구현 중 발견**: `.umap` 은 Git LFS 잠금 대상이라 잠그기 전에는 읽기 전용이고, 에디터는 그 위에 저장하지 못한다(이전 스크립트는 삭제로 우회하고 있었다). 사본을 만든 뒤에만 쓰기 권한을 연다.
- **검증** (격리 사본, 외부 차단, macOS, 증거 `Saved/Evidence/WD-002/`): 빌드 성공, 기본 전체 통과(개수는 PROJECT_STATUS).
  - 캡처: 정상 2회(각각 새 폴더, 기존 파일 해시 불변) · 엔진 없음 rc=1 · 잘못된 인자 rc=2 · 오프라인인데 Map 기대 → 테스트 Fail, 파일 없음 · 쓸 수 없는 폴더 → "저장되지 않았습니다" Fail.
  - 맵: 엔진 없음·Python 예외 주입 → rc=1, 원본 해시·권한 불변 · 정상 → 교체 + 사본 · **새로 만든 맵으로 기본 전체 통과** · 기존 맵 없음 → 생성.
  - **눈으로 확인(사람 아님, CTO 가 PNG 를 봄)**: 추적·운전석 2장. 위 가운데 루트 안내 줄이 읽히고 왼쪽 위 조작 줄·오른쪽 아래 속도계와 겹치지 않는다. 다음 체크포인트의 노란 기둥 한 쌍이 도로 양쪽에 보인다. WD-008 화면의 첫 확인이다(대기 상태만 — 주행 중 줄·통과 알림·도착 패널은 아직 못 봄).
- **미검증**: `win-create-map.bat` 은 Windows 에서 실행한 적 없음. `mac-capture.sh cesium` 은 실행하지 않음(실제 지도 접속). 공유 체크아웃에서의 실행(격리 사본에서만 실행). 저장소의 맵 파일은 다시 만들지 않았다(변경 없음).
- **독립 리뷰 CONSULT-011** (Codex 사용 한도 초과 → **Fable 5.2 대체 검토**): APPROVE WITH CONDITIONS, P1 1건·P2 5건·P3 5건 → `f57a64d` 에서 반영.
  - P1: 실제 지도 캡처가 타일 로드 실패·시간 초과를 경고만 남기고 성공으로 보고했다(실패 시 오프라인으로 다시 열린 화면이 `cesium_` 이름으로 저장될 수 있었다). 이제 오류로 끝내고 찍지 않으며, 각 촬영 직전과 확인 단계에서 월드 소스를 다시 대조한다.
  - 그 밖: 실제 지도 캡처에 승인 표시 `WD_ALLOW_MAP_CAPTURE=1`, 출력 폴더는 이미 있으면 실패(+PID), 맵 생성 중 신호로 끊기면 에디터가 끝난 뒤 복원, 복원은 임시 파일 뒤 `mv`, 맵 생성 에디터에 `-WDIsolatedAutomation`, bat 은 괄호 블록·한글 메시지 없이 재작성.
- **재검증** (같은 환경): 기본 전체 통과 · 승인 없는 `cesium` rc=2 · 동시 캡처 2개가 각자 폴더에 성공 · 맵 생성 중 SIGTERM → rc=1, 원본 해시·권한 불변, 에디터 잔존 0(1차 시험에서 에디터가 남는 것을 보고 종료 대기를 추가).
- **반영 뒤에도 미검증**: 실제 지도 캡처의 실패 경로(로드 실패·시간 초과·도중 월드 교체)는 **실행해 본 적 없다** — 네트워크가 있어야 한다. 공백·괄호가 든 경로. bat 전체(Windows). bat 은 복원 때 원래 읽기 전용이 아니었어도 읽기 전용으로 둔다.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-002-판정--2026-12-22)).

## WD-027 · 패키지용 안내 한 장 + 피드백 수집 · 2026-12-23

CTO 세션 직접 작성(`2895ea9`), 브랜치 `review/WD-027`. 계기: [PRODUCT-001](PRODUCT_REVIEWS.md) 운영 팀 — 패키지 폴더만 받은 사람에게는 실행·종료·피드백 방법을 알려 줄 것이 없었다. 게임 코드 변경 없음 — CTO 승인.

- **내용**: `Packaging/README_PLAY.txt`(실행, 조작, 끝내는 법, 해 볼 것, 느낀 점 세 줄 양식, 기록에 담기는 것과 담기지 않는 것, 빌드 표시 보는 곳), `Packaging/collect-feedback.bat`(최근 주행 기록 폴더 5개·게임 로그·최고 기록 파일·빌드 표시를 `feedback-<시각>.zip` 으로. 아무것도 전송하지 않는다). `win-package.bat` 이 둘을 패키지 루트에 복사하고, 복사에 실패하면 패키징을 실패로 끝낸다.
- **확인** (실제 Windows, 증거 `Saved/Evidence/WD-027/win-handout-check.txt`): 패키지 루트에 두 파일이 있음 → 한 번도 실행하지 않은 패키지에서 수집 스크립트는 안내와 함께 실패(종료 코드 1) → 게임을 20초 띄운 뒤 다시 실행하면 zip 생성(주행 기록 `drive.csv`, `WorldDrive.log`, `build.txt` 3개 항목).
- **미검증**: 개발자가 아닌 사람이 이 문서만으로 실행하고 zip 을 돌려주는 것, Windows 메모장에서의 표시(UTF-8 BOM·CRLF 로 저장함), Mac 패키지에는 넣지 않았다(Mac 은 `mac-play.sh` 와 `docs/FIRST_DRIVE.md`).
- **운영 메모**: 실제 지도는 남에게 건네지 않는다(토큰·약관 범위 미확인 — 운영 팀 권고). 게임 로그에는 그 PC 의 폴더 경로(Windows 사용자 이름)가 들어갈 수 있고, 안내문에 그렇게 적었다.
- **상태**: APPROVED (CTO, 도구·문서).

## WD-026 · 드라이브 루트 최고 기록 · 2026-12-23

CTO 세션 직접 구현(`556c316` → `d00967c` → `41ee49c`), 브랜치 `review/WD-026`. 계기: [PRODUCT-001](PRODUCT_REVIEWS.md) — CEO 가 루트를 11초에 완주한 뒤 1분 반을 목적 없이 돌았다. 리뷰 CONSULT-028. **조작감·물리 값은 그대로.**

- **기능**: 도착하면 같은 루트·같은 차량 설정의 지난 최고 기록과 비교한 한 줄이 도착 패널의 "걸린 시간" 아래에 뜬다 — "첫 기록 13.6초" / "최고 기록 13.6초 대비 -0.3초 · 새 기록" / "+0.8초" / "…와 거의 같음(· 근소한 새 기록)". 도착 패널은 어두운 상자 안으로(UX 팀 권고), 걸린 시간은 `00:13.6` 으로.
- **기록 규칙**: 키 = 루트 이름 | 결승까지 길이(10 m 단위) | 차량 설정 해시 | 규칙 판(`r1`). 차량 값을 바꾸면 다른 기록이다. **시계가 출발 지점 3 m 안에서 시작한 주행만** 기록한다(천천히 굴러가 거리를 벌어 둔 뒤 가속하면 뒷부분만 잰 시간이 되기 때문 — 리뷰 지적). 밖이면 "기록 제외 — 출발 지점에서 시작한 주행만 기록합니다". 실제 자동 주행에서 시계 시작 지점은 0.1 m 였다.
- **저장**: 사람이 띄운 실행만 `Saved/Records/route-best.tsv`(탭 구분 글자 파일. 패키지는 `<패키지>\WorldDrive\Saved\Records\`). 자동화·무인 실행은 메모리에만. 교체는 `.tmp` → 지금 파일을 `.bak` 으로 → `.tmp` 를 제자리로(어느 단계에서 끊겨도 직전 기록이 본 파일이나 `.bak` 에 남고, 본 파일이 없으면 `.bak` 을 읽는다). 우리가 아는 머리말이 아닌 파일은 읽지 않고 그 위에 쓰지도 않는다. 저장에 실패하면 줄 끝에 "(저장 안 됨)" 을 붙이고 다음 도착 때 다시 시도한다. **기록을 지우려면 `route-best.tsv` 와 `route-best.tsv.bak` 을 함께 지운다.**
- **검증** (증거 `Saved/Evidence/WD-026/`, 최종 `41ee49c`): Mac 격리·Mac 패키지 게임·Windows 에디터·Windows 패키지 게임 네 곳 전부 통과(개수는 PROJECT_STATUS). 새 시험 4개 — `Road.DriveRouteRecords`(순수 로직, 글자·파일 왕복, 교체 실패 주입 4가지), `Route.ClockStart`, `Functional.Route.RecordSaving`(저장 실패 → 알림 → 더 느린 도착에서 재시도 → 파일에는 실패 당시의 더 빠른 기록, 제외, 다시 열기, 다른 판의 파일 보존, 저장 정책 네 조합), 그리고 `Functional.Route.DriveToDestination` 이 임시 경로로 실제 도착 → 화면의 첫 기록 줄 → 파일의 값 = 걸린 시간 → 다시 시작하면 줄만 지워짐. 캡처(Mac·Windows `04_route_arrived.png`)에서 어두운 상자와 "첫 기록 13.6초" 를 CTO 가 봄. 패키지를 사람 실행 조건으로 띄우면 `최고 기록: ../../../WorldDrive/Saved/Records/route-best.tsv (0개)`.
- **중간 실패(기록)**: 도착 시간 표시를 바꾸며 단위 시험 기댓값을 "04:37.0" 으로 잘못 적음(실제 277.4초) → 수정.
- **미검증**: 사람이 실제로 도착해 파일이 쓰이고 다음 실행에서 읽히는 것(패키지에서), 실제 지도 루트에서 정상 출발이 3 m 안에 드는지, "기록 제외" 화면(순수 함수와 게임 모드 호출로만).
- **독립 리뷰 CONSULT-028** (GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1: 엔진의 `Move(Replace)` 는 먼저 지우므로 교체 실패 시 기존 기록 유실·수 초 멈춤 / 결승 직전부터 잰 시간이 전체 루트 기록이 됨) → 재심 CHANGES_REQUESTED(P1: 교체 실패 시험 없음 / 출발 구역 20 m 는 180 m 직선의 11%) → 2차 재심 **APPROVE**. 남은 것은 TD-30.
- **남긴 일 (PRODUCT-001)**: 테스트 트랙 한 바퀴 랩 루트, 패키지용 안내 한 장 + 기록 수집 스크립트.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-026-판정--2026-12-23)).

## WD-025 · 읽히는 화면 + 빌드 표시 · 2026-12-23

CTO 세션 직접 구현(`3ef0d09` → `de25211` → `aeafd1e` → `decc4d6`), 브랜치 `review/WD-025`. 계기: 첫 제품 검토 [PRODUCT-001](PRODUCT_REVIEWS.md)(UX·운영 팀, CPO). 리뷰 CONSULT-027. **표시만 바꿨다 — 조작감·물리·카메라 값은 그대로.**

- **화면**: 왼쪽 위 조작 안내를 14pt + 어두운 상자로, 키보드일 때 "휠: 연결 안 됨" 을 적지 않음, 오른쪽 아래 막대 라벨 칸을 넓혀 겹침 해소, 일시정지 상자 맨 위에 계속하기·"계속한 뒤 누르면 드라이브 루트 다시 시작"(Backspace 는 멈춘 동안 듣지 않는다)·게임 끝내기(Windows `Alt + F4`, Mac `Cmd + Q` — 종료 메뉴는 아직 없다), 카메라 전환 시 "카메라: 운전석 (C 로 전환)" 2초 알림(다른 안내를 덮지 않고, 표시(M) 안내에는 밀린다).
- **빌드 표시**: 패키징 스크립트가 `<커밋>[+local] <win64|mac> <시각>` 을 패키지의 `Content/WorldData/BuildInfo/build.txt` 에 넣고, 게임이 시작 로그(`빌드:`)·주행 기록 START 사건(`build=`)·일시정지 상자 맨 아래에 보여 준다. 에디터·개발 실행은 파일을 읽지 않고 "개발 실행". 형식에 맞지 않는 내용은 내보내지 않는다. 생성·확인·삭제는 공용 도구 `Scripts/Dev/build_label.py`(기존 파일을 덮어쓰지 않음, 링크·정션 거부, 파일 전체 대조, git 이 답하지 않으면 `unknown`). `+local` 은 Source·Config·`.uproject`·`Content/WorldData/Roads` 의 미커밋 변경만 뜻한다(맵은 보지 않는다).
- **하지 않은 것** (CPO·UX 권고 중): 안내 상자 문구 다듬기, 첫 화면의 "W 를 눌러 출발", 도착 패널의 어두운 배경(WD-026 에서), 운전석 시점.
- **검증** (증거 `Saved/Evidence/WD-025/`, 최종 `decc4d6`): Mac 격리·Mac 패키지 게임·Windows 에디터·Windows 패키지 게임 네 곳 전부 통과(개수는 PROJECT_STATUS). 패키지 게임 로그에 이번 실행의 빌드 표시가 그대로(`decc4d6 mac 20261223-014107`, `decc4d6 win64 20261223-014158`), 패키징 직후 에디터 실행은 "개발 실행", 원본 체크아웃에 표시 파일이 남지 않음. 음성 대조: Mac 사본의 표시 경로가 링크 → 실패·바깥 파일 불변 / Windows 기존 파일 있음 → 실패·내용 보존 / Windows 정션 → 실패·바깥 폴더 비어 있음. 도구 자체 시험 Mac·Windows PASS.
- **눈으로 확인**: CTO 가 Mac 캡처 2장(체크포인트 통과, 일시정지)을 봄. UX 팀 서브에이전트가 Windows 전후 4장씩을 비교해 다섯 항목 모두 "개선됨", 출처 표시 영역 침범 없음, 병합 전 필수 수정 없음(`3ef0d09` 화면 기준 — 그 뒤 일시정지 문구가 바뀌었고 최종 Windows 캡처는 `windows-wd025-final/`).
- **중간 실패(기록)**: 시험에 네 번째 표시를 넣고 뒤쪽 단언 개수를 고치지 않아 Mac·Windows 모두 `Functional.DriveLog` 1개 Fail → `aeafd1e` 에서 수정. Windows 패키징 스크립트를 편집하다 두 번 본문을 망가뜨려 깨끗한 원본에서 다시 조립(라벨·goto 대응을 기계로 검사).
- **미검증**: CEO 가 실제 모니터에서 읽히는지, 실제 지도 화면·다른 해상도에서의 겹침, 실제 C 입력으로 뜨는 카메라 알림과 2초 만료, UAT 가 실패한 실제 실행에서의 표시 파일 정리, 동시 패키징.
- **독립 리뷰 CONSULT-027** (GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1: 에디터에 옛 패키지의 빌드 번호가 뜬다 / Mac 사본의 새 쓰기 경로가 링크 검사에 없다) → 재심 CHANGES_REQUESTED(P1: Windows 에서 잘못된 표시로도 패키징 성공 가능 / 원본 파일 삭제·정션 보호 부족) → 2차 재심 **APPROVE**. 남은 P2·P3 는 TD-29.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-025-판정--2026-12-23)).

## WD-024 · 방호벽에 붙으면 속도를 잃던 것 · 2026-12-23

CTO 세션 직접 구현(`068f317` → `439ee04` → `c57352c`), 브랜치 `review/WD-024`. 리뷰 CONSULT-025. **사람이 운전하다 남긴 표시에서 나온 첫 수정이다.**

- **근거**: PO 첫 주행(Windows 패키지, `Saved/Evidence/S-01-windows/20261222-233841/drive.csv`)의 표시(M) 2개, 01:05 부근. 65.1~68.6초(표본 239개): 풀 액셀·1단·브레이크 0·네 바퀴 접지인데 **49.6 → 29.2 km/h** 로 한 번도 늘지 않고 감소(약 0.16 g), 차 중심이 안쪽 벽 면에서 정확히 112 cm(벽에 붙음). 그 앞의 72 → 약 50 km/h 구간은 급조향·차체 회전·일시적 접지 손실이 섞여 있어 벽 탓으로 단정하지 않는다(리뷰 정정).
- **재현 시험** `WorldDrive.Functional.TestTrack.BarrierScrape`: 같은 5초 풀 액셀을 트랙 가운데와 안쪽 벽 옆(벽 쪽으로 3도)에서 달려 비교. 수정 전 60.9 / **31.6** km/h (Fail — 이 실행의 원본 로그는 격리 사본이 덮어써 남지 않았다).
- **수정**: 방호벽(안·바깥)에 마찰 0.05·결합 Min 물리 재질. `BeginPlay` 에서 `SetPhysMaterialOverride` + `RecreatePhysicsState()`(충돌이 꺼진 벽은 건너뜀). **차량 물리 값은 바꾸지 않았다.** 0.05 는 효과가 확인된 설계값일 뿐 맞춘 값이 아니다.
  - 처음에는 생성자에서 적용했고 에디터 자동화는 통과했지만 **Windows 쿠킹이 `GEngine not initialized ... during native CDO construction` 오류 6건으로 실패**했다(`win-package-fail.log`) — 패키징까지 돌려서 잡혔다.
- **검증** (증거 `Saved/Evidence/WD-024/`, 최종 `c57352c`): 수정 후 60.9 / **53.6** km/h(기준의 88%)가 Mac 격리·Mac 패키지·Windows 에디터·Windows 패키지 네 곳에서 같다. 네 곳 모두 전체 통과(개수는 PROJECT_STATUS). 단독 실행 통과. 30 fps 60.5/56.9, 120 fps 61.1/58.8(120 fps 는 끝에서 벽 면과 140 cm — 접촉이 끝까지 이어졌는지는 불확실). 기준선 0→100 km/h 9.32 s 변함없음. Windows 화면 캡처 6장 통과(`439ee04` 이전 판).
- **미검증·한계**: PO 의 재주행 확인. 남은 차이(53.6 vs 60.9)의 원인은 규명하지 않았다(남은 벽 마찰·타이어 횡력·1 m 틈이 있는 분절 벽의 반복 접촉이 섞일 수 있다). 시험은 접촉 지속을 직접 재지 않고, 고속(50 km/h) 진입 뒤의 감속과 바깥 벽은 보지 않는다. 실제 지도에서 숨긴 벽의 충돌이 꺼진 채인지는 코드로만 확인.
- **독립 리뷰 CONSULT-025** (GPT Astra 6.3): **APPROVE**, P1 없음. P3 2건 반영(충돌 꺼진 벽 건너뜀, 결합 방식 주석). P2 3건(시험의 접촉·고속 판별력, 앞 주행의 차량 상태 의존 가능성, 잠재 명령의 객체 유효성 검사)은 TD-28.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-024-판정--2026-12-23)).

## WD-023 · 패키지된 게임에서 Cesium 플러그인이 꺼지던 것 · 2026-12-23

CTO 세션 직접 구현(`201b713` 시험 → `a87b1fc` 수정), 브랜치 `review/WD-023`. 협의·리뷰 CONSULT-024.

- **발견**: PO 가 Windows 패키지(Cesium 포함)를 처음 직접 실행한 로그(`Saved/Evidence/S-01-windows/20261222-233841/WorldDrive.log`)가 `월드 소스=OfflineTestTrack (Cesium for Unreal 플러그인이 없어 ...)`. 자동화는 항상 `?WorldSource=Offline` 을 강제하고 Cesium 클래스는 실행 파일에 링크돼 있어(지오레퍼런스 시험 통과) **72개가 통과하는 동안 제품의 실제 지도는 패키지에서 시작될 수 없는 상태였다.**
- **원인** (엔진 소스·로그로 확인): 런처로 설치한 엔진의 Development 게임은 선택적(`"Optional": true`) 플러그인 참조를 엔진에 미리 컴파일된 허용 목록으로 걸러 낸다(`PluginManager.cpp` 2543~2548행, `Ignored optional reference to 'CesiumForUnreal' plugin; plugin was not built by target`). 에디터 실행은 타깃 영수증을 읽어 정상이라 드러나지 않았다. Shipping 은 이 검사가 없다(실행 미검증).
- **수정**: `.uproject` 에서 `Optional` 제거(필수 플러그인), `WorldDriveWorld.Build.cs` 는 `CesiumRuntime` 무조건 의존·`WITH_CESIUM=1` 고정(자체 플러그인 탐색 제거), `win-first-run.bat` 은 Cesium 설치를 먼저 확인하고 건너뜀 허용을 켜지 않는다. **Cesium 없는 PC 에서는 이제 빌드되지 않는다**(WD-020 의 무설치 빌드는 당시 기록).
- **새 시험** `WorldDrive.World.Cesium.PluginRegistration`: 플러그인 발견·켜짐·마운트·`CesiumRuntime` 모듈 로드·콘텐츠 경로, 제품과 같은 가용성 판정, 합성 자격으로 실제 지도를 고르는지, 자격이 없을 때 사유가 "플러그인 없음" 이 아닌지. 건너뛰지 않고 모듈을 스스로 올리지 않는다. 네트워크·타일셋 없음.
- **검증** (증거 `Saved/Evidence/WD-023/`, PoC·진단 로그 `Saved/Evidence/CONSULT-024/`)
  - 수정 전(`201b713`) Windows 패키지: 새 시험 **Fail**(켜짐·마운트·모듈·제품 판정), 나머지 Success — 같은 시험으로 결함을 재현.
  - 수정 후(`a87b1fc`) Windows: 첫 실행 6단계 통과(에디터·게임 타깃은 "최신 상태" 판정 포함), 패키지 게임 전부 Success·허용 없이 PASS. 패키지를 **월드 소스 지정·플러그인 인자 없이** 띄우면(창 없는 렌더링·로그 인자는 줌) `Mounting Engine plugin CesiumForUnreal`, 사유는 "Cesium ion 토큰과 Google API 키가 모두 없어".
  - 수정 후 Mac: 격리 전체 통과, `mac-package-check.sh` 패키지 게임 전부 Success(새 시험 포함). 개수는 PROJECT_STATUS.
  - Windows 검증 체크아웃은 번들로 맞춘 것이라 문서 차이·맵 M 표시·미추적 `Content/CesiumSettings/` 가 있었다(깨끗한 클론 재현이 아니다).
- **미검증**: 실제 지도 접속·표시(패키지에서 토큰으로 — PO 승인 필요), Mac 패키지의 수정 전 실패 재현, Shipping, Cesium 없는 PC 에서의 실패 안내, 에디터 GUI 로 열기.
- **독립 리뷰** (GPT Astra 6.3): 협의에서 필수화(A) 권고 — CTO 판단과 같음, Target.cs 로 푸는 안(D)은 엔진 소스 근거로 기각. 코드 리뷰 **APPROVE**, P1 없음, P2 3건·P3 2건 → P3-02(콘솔 안내) 반영, 나머지는 TD-27.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-023-판정--2026-12-23)).

## WD-022 · Windows 에서 화면을 그려 캡처 · 2026-12-22

CTO 세션 직접 수행(원격 SSH), 브랜치 `review/WD-022`. PO 질문 "화면까지 띄워서 테스트할 수는 없어?". 게임 코드 변경 없음(새 스크립트 `Scripts/win-capture.bat` 와 문서) — CTO 승인.

- **방법**: SSH 세션에는 데스크톱이 없어 창을 띄우면 `DXGI_ERROR_NOT_CURRENTLY_AVAILABLE`(스왑체인 생성 실패)로 죽는다(실제로 확인). `-RenderOffscreen` 을 주면 창 없이 GPU(D3D12, RX 590)로 그리고 스크린샷도 찍힌다.
- **결과** (증거 `Saved/Screenshots/WorldDrive/windows-20261222-*`, `Saved/Evidence/WD-022/`)
  - `win-capture.bat` 첫 실행 `RESULT: PASS`: `WorldDrive.Capture.*` 2개 Success, 1280×720 PNG 6장(추적·운전석·체크포인트 통과·도착·일시정지·안내 상자). **Windows 에서 렌더링 시험이 처음 실제로 실행됐다.**
  - **눈으로 확인 (사람 아님, CTO 가 PNG 를 봄)**: 차·트랙·하늘·그림자, HUD 한글(조작 안내, 속도·기어·rpm, 목적지 줄), 도착 패널, 일시정지 상자의 10줄이 Mac 캡처와 같은 배치로 나온다. 글자 깨짐 없음. 주행 중 장면에서 바닥 무늬가 뭉개져 보인다(Mac 과 같은지는 비교하지 않았다).
  - 패키지 게임(Cesium 포함)을 창 없이 60초 띄움(정지 상태, 테스트 트랙): 프레임 시간 중앙값 8.6~8.7 ms(약 115 fps), 99% 9.4~9.9 ms, 시작 10초 뒤 최대 약 20 ms. `-ResX=1920 -ResY=1080` 과 `1280x720` 이 같은 값 → **프레임 상한에 걸렸거나 창 없는 모드에서 해상도 인자가 적용되지 않은 것으로 보인다(로그의 `r.setres:1280x720`). 1080p 성능 수치로 쓰지 않는다.**
- **미검증**: 실제 모니터에 뜬 화면(창·전체 화면·프레젠트), 사람 주행, 1080p 성능과 상한 없는 프레임(S-04), 실제 지도 화면, 주행 중 프레임, 소리.
- **상태**: APPROVED (CTO, 도구·문서).

## WD-021 · Windows 에 Cesium 을 넣고 건너뜀 없는 테스트·패키지 · 2026-12-22

CTO 세션 직접 수행(원격 SSH), 브랜치 `review/WD-021`. PO 가 설치를 지시했다. **게임 코드·스크립트 로직 변경 없음**(스크립트 머리말 한 줄과 문서뿐) — 독립 리뷰 없이 CTO 승인.

- **설치**: `Scripts\install-cesium.bat` 이 수정 없이 첫 실행에 통과 — Cesium for Unreal v2.32.0 을 공식 GitHub 릴리스에서 받아 SHA-256 대조 후 `Engine\Plugins\Marketplace\CesiumForUnreal` 에 설치(관리자 SSH 세션). `.uplugin` 의 버전 2.32.0, 미완료 표식 없음.
- **결과** (증거 `Saved/Evidence/WD-021/`, 소스 `dcf7ef7` = main 의 게임 코드와 같음)
  - 에디터 재빌드 성공(`WorldDriveCesiumWorld.cpp`, `CesiumWorldTests.cpp` 가 Windows 에서 처음 컴파일됨, 80초).
  - `win-test.bat` **`WD_ALLOW_SKIPS` 없이** `RESULT: PASS`: 전부 Success(개수는 PROJECT_STATUS), 본문 건너뜀은 캡처 2개뿐. WD-020 에서 건너뛴 `Road.OceanAveSurfaceAndDrive`, `Road.OffRoadRecovery`, `Route.RealRoadRoute`, `World.Cesium.GeoreferenceOrigin` 이 실제로 실행돼 Success.
  - `win-package.bat` 성공(약 6분, 패키지 약 1.15 GB, Secrets 없음 확인) → `win-package-test.bat` **허용 없이** `RESULT: PASS`: 패키지 게임으로 전부 Success, 건너뜀 2.
  - 모두 오프라인(`?WorldSource=Offline`, 격리 자동화). 지도 서비스 접근 위반 0. Google·ion 요청 없음.
- **미검증**: 실제 지도(토큰·네트워크)를 Windows 에서 띄우기, 화면 렌더링, 사람 주행, 성능, G29. 패키지 실행 파일을 창으로 띄워 본 적 없음.
- **상태**: APPROVED (CTO, 코드 변경 없음).

## WD-020 · Windows 첫 빌드·테스트·패키지 (S-02) · 2026-12-22

CTO 세션 직접 수행(마지막 `dcf7ef7`), 브랜치 `review/WD-020`. PO 가 같은 네트워크의 Windows PC 를 SSH 로 열어 줬고("여기서 테스트해", "알아서 테스트 진행해") Visual Studio 원격 설치를 승인했다. **이 프로젝트가 Windows 에서 빌드·실행된 첫 기록이다.**

- **환경** (실측): Windows 10 22H2 (10.0.19045), Ryzen 5 3600XT, RAM 16 GB, ASUS Radeon RX 590(그래픽 메모리 8 GB, 드라이버 31.0.21912.14). UE 5.8.4(런처 설치, `C:\Program Files\Epic Games\UE_5.8`), Visual Studio 2022 Community 17.14.38010(17.7 에서 원격 업데이트, C++ 게임·데스크톱 워크로드 추가), MSVC 도구 폴더 14.44.35207 = UBT 가 읽은 버전 14.44.35230, Windows SDK 10.0.22621(사용)·10.0.26100. 저장소는 그 PC 에 GitHub 접근이 없어 git 번들로 `C:\dev\world-drive` 에 보냈다(맵 파일은 따로 복사, SHA-256 대조).
- **드러난 문제와 수정**
  - MSVC 오류 2건(clang 은 통과): `VehicleAudioTests.cpp` 의 `Max() * 10.0f` 상수 넘침(C4056) → `std::numeric_limits<float>::infinity()`. `WorldDriveVehiclePawn.cpp` 람다 인자 `Mesh` 가 부모 멤버를 가림(C4458) → `VisualMesh`. 동작 변화 없음.
  - `win-first-run.bat`: `for /f` 가 `Program Files (x86)` 의 괄호로 구문 오류 → `vswhere -find ...\cl.exe`. 엔진이 띄운 보조 프로세스가 리디렉션 핸들을 잡아 다음 단계가 보고서에 못 씀 → 단계별 파일 + PowerShell 병합. Windows 에서 **리디렉션 실패는 명령을 건너뛰고도 종료 코드를 남기지 않는다**는 것을 실제로 확인 → 단계 실행을 `STEP_DONE` 변수로 증명, 판정 전 보고서 완전성 검사.
  - `win-test.bat`: 낡은 `automation.log` 를 지우고 시작(못 지우면 FAIL, 폴더면 지우지 않고 FAIL). `win-package-test.bat`: `WD_ALLOW_SKIPS=1` 지원. 배치 5개에 `set "ERRORLEVEL="`.
  - 오디오 시험 보강(리뷰 P2): 무한대가 실제 무한대인지, ±Inf 속도에서 바람 0, 무한대·NaN 샘플레이트 대체, 합성 샘플 수.
- **Windows 결과** (증거 `Saved/Evidence/WD-020/`, 최종 `win-first-run-final3.txt` = `dcf7ef7`)
  - `win-first-run.bat` 6단계 ALL STEPS PASSED: 차량 에셋, 에디터 빌드, 자동화 **전부 Success**(개수는 PROJECT_STATUS, 기대 목록 일치, 본문 건너뜀 6 = 캡처 2 + Cesium 미설치 4), 게임 타깃 빌드.
  - `win-package.bat` 성공(실행 파일·도로 데이터 있음, 매니페스트·pak 목록에 Secrets 없음). `win-package-test.bat`: 패키지 게임으로 전부 Success — 기본 판정은 Cesium 건너뜀 4개로 **FAIL**(의도된 엄격함), `WD_ALLOW_SKIPS=1` 로 PASS. (`5c2d1e5` 기준)
  - 물리 기준: 0→100 km/h 9.32 s(월드), 타력 0.05 g — **Mac 과 같다.** 고정 1/60 s.
  - 첫 전체 빌드 약 7분(UBT 가 여유 메모리를 보고 동시 작업을 4개로 줄임 — 따로 조정하지 않음), 게임 타깃 약 5분, 패키징 약 2분.
  - 실패 주입 12가지(대체 하위 배치, `failure-injection-3.txt`): 정상만 PASS, 나머지 11가지 FAIL. 낡은 로그 잠금·로그 이름의 폴더도 FAIL. 합성 로그 2종(허용 시험이 Fail, 목록 밖 건너뜀)도 FAIL.
- **Mac**: 격리 실행 전부 Success(`mac-isolated-final.txt`, `5c2d1e5`).
- **미검증**: Windows 에서 Cesium(실제 도로 시험 4개), 화면 렌더링(SSH 세션, `-nullrhi` 만 돌렸다), 사람 주행·소리, RX 590 프레임 측정, 에디터 열기·PIE, G29, Shipping, 패키지 실행 파일을 창으로 띄우기, `win-create-map.bat`·`install-cesium.bat`, 비밀 파일 차단의 양성 대조(Windows 패키지에 가짜 Secrets 를 넣어 보는 시험). 마지막 `dcf7ef7` 의 Windows 빌드는 "최신 상태" 확인이었다(컴파일은 `bcd0f82` 까지의 소스로 실제 수행).
- **독립 리뷰 CONSULT-023** (GPT Astra 6.3): 1차·재심·2차 재심 CHANGES_REQUESTED → 3차 재심 **APPROVE**. 상세는 [협의 기록](TECHNICAL_CONSULTATIONS.md).
- **남긴 것**: 보고서 완전성 검사는 헤더와 단계 표식의 존재만 본다(P2-06), 최종 문구 기록 실패 때 메시지의 누락 항목이 빔(P3-04). `RawInput` 플러그인이 5.8 에서 deprecated 라는 빌드 경고.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-020-판정--2026-12-22)).

## WD-019 · 주행 기록기와 표시 키 · 2026-12-22

CTO 세션 직접 구현(구현 → 리뷰 반영 두 번, 마지막 `216eb82`), 브랜치 `review/WD-019`. 코드 리뷰 CONSULT-022(GPT Astra 6.3, 1차·재심). Game Director 기획 2·3번.

- **구현**: `FDriveLogRecorder`(프레임 줄 S / 사건 줄 E 의 CSV). 사람이 띄운 실행에서 컨트롤러가 스스로 시작한다 — `-unattended`(자동화·캡처)·`-WDIsolatedAutomation`·`-WDNoDriveLog` 면 하지 않는다. 폴더는 `-WDDriveLogDir=`(mac-play.sh 가 실행 폴더로 준다) 또는 `Saved/DriveLogs/<시각>/`. 같은 폴더에서 다시 시작하면(월드가 다시 열린 경우) `drive-2.csv` … 로 이어 쓴다. 사건: START(맵·월드 소스), END, MARK, PAUSE, RESUME, RESET, CAMERA, ROUTE_RESTART, CHECKPOINT, ARRIVED, RECOVERY, INPUT.
- **표시 키 M**: MARK 사건 + 화면 안내 "표시 #n 기록함" 3초(더 중요한 안내가 떠 있으면 덮지 않는다). 일시정지 중에는 듣지 않는다. 일시정지 화면의 조작 안내에 추가.
- **요약 도구** `Scripts/Dev/summarize_drive_log.py`: 시간·거리·최고 속도, 프레임 시간(아주 짧은 프레임 수 포함 — KI-11 관찰용), 변속과 왕복 변속(KI-16 관찰용), 사건 순서, 표시마다 앞뒤 구간의 속도·기어·rpm·입력. `mac-play.sh` 가 끝날 때 보여 준다.
- **검증** (증거 `Saved/Evidence/WD-019/`): 격리 전체 통과·기대 목록 일치(개수는 PROJECT_STATUS), 30·120 fps 에서 `WorldDrive.Functional` 전부 통과. 새 시험 2개 — 줄 형식·파일 이름·쓰기 실패 뒤 안전 / 실제 주행 중 표시·일시정지·재시작·리셋과 파일 내용. 실제 창 실행(자동 종료)에서 `drive.csv` 와 요약 확인. 캡처 실행은 기록을 만들지 않음. 요약 도구 자체 시험 통과.
- **리뷰에서 고친 것**: P1 세 건 — END 를 쓰다 실패하면 종료 중 널 참조 / 실제 지도 실패로 맵이 다시 열리면 같은 파일 이름이라 뒤 기록이 시작되지 않음 / 바퀴 상태 배열을 설정 개수로 순회(기존 접지 판정 함수 두 개도 함께 고침). P2 — 같은 프레임의 M·일시정지 순서, 첫 체크포인트 전 재시작 누락, 매초 디스크 동기화.
- **미검증·잔여**: **사람이 운전한 기록이 아직 없다**(창 실행은 정지 상태였다). 기록 켬·끔의 프레임 시간 비교 미측정(매초 동기화는 없앴다). 실제 디스크 가득 참·실제 OpenLevel 재진입·바퀴 상태 배열이 빈 상태는 실행해 보지 않음. RECOVERY 는 드라이브 루트가 센 횟수(주행 중의 자동 복귀·R)라 대기·도착 상태의 복귀는 빠진다. 동시에 두 게임이 같은 폴더에 쓰면 파일 이름이 겹칠 수 있다. Windows 미검증.

## WD-018 · 첫 주행 준비: 실행 스크립트와 안내서 · 2026-12-22

CTO 세션 직접 작성(`11c65f0`), 브랜치 `review/WD-018`. PO 지시 "계속 진행" → 후보가 얇아 Game Director(Fable 5.2 서브에이전트) 기획 검토를 받음: ① 한 번에 실행 + 15분 안내서 ② 주행 기록기 + 표시 키 ③ 기록 요약 도구 ④ 피드백 → 설정 키 대응표. 이 작업은 ①·④, ②·③은 WD-019.

- **만든 것**: `Scripts/mac-play.sh`(빌드 확인 → 창 모드 실행, 기본 오프라인 테스트 트랙, `map` 은 실제 지도, `--tune 이름=값` 은 WD-015 의 `-ini:` 인자로 이번 실행에만 적용, 실행마다 `Saved/PlayLogs/<시각>-<PID>/`, 끝나면 차량 설정·화면 안내·오류 요약). `docs/FIRST_DRIVE.md`(볼 것 11가지, 피드백 양식, 느낌 → 설정 값 대응표). `Scripts/Dev/check_first_drive_doc.py`(대응표의 이름·기본값을 코드와 대조).
- **검증** (공유 체크아웃, 렌더링 창, 소리 끔, 자동 종료 — 증거 `Saved/Evidence/WD-018/`): 기본 실행이 뜨고 "차량 설정: 코드 기본값". `--tune MaxTorque=280 --tune EngineBrakeEffect=0.04` → 로그에 그 값. `--tune Mass=-5` → 전체 기본값 + 화면 안내 로그 + 요약에 오류 줄. 없는 이름·글자 값·배열 항목은 띄우기 전에 거부. 대응표 대조 통과, 기본값을 일부러 틀리게 하면 FAIL.
- **판정**: 게임 코드 변경 없음(도구·문서) — CTO 승인, 독립 리뷰 생략(WD-012·014 와 같은 기준).
- **미검증**: 사람이 이 스크립트로 실제 운전한 적 없음(자동 종료 실행뿐), `map` 모드와 `--fullscreen` 은 실행하지 않음(실제 지도는 PO 선택), 창을 닫아 끝냈을 때의 종료 코드, 안내서의 "볼 것" 이 실제로 15분 안에 되는지, 대응표의 "방향" 설명은 측정이 아니라 설정의 뜻에 따른 설명.

## WD-017 · 패키지 게임의 차량 설정 · 2026-12-22

CTO 세션 직접 수행(`7135afe`, 리뷰 반영 `9bcd202`·`c67def7`), 브랜치 `review/WD-017`. 코드 리뷰 CONSULT-021(GPT Astra 6.3, 1차·재심). PO 가 "패키지 확인 진행" 을 지시.

- **확인한 것** (패키지된 Mac Development 게임, 렌더링 없음, 증거 `Saved/Evidence/WD-017/`):
  - 기본 실행은 "차량 설정: 코드 기본값", 0→100 km/h 9.32 s — 에디터와 같다. 패키지 게임으로 자동화 전체 통과(WD-015·016 시험 포함. 개수는 PROJECT_STATUS).
  - 실행 인자 `-ini:Game:[/Script/WorldDriveVehicle.WorldDriveVehicleTuning]:MaxTorque=400` → 적용(6.25 s).
  - **저장 폴더의 `Saved/Config/Mac/Game.ini`** (Mac 패키지 앱은 `~/Library/Containers/<번들 ID>/Data/Library/Application Support/Epic/WorldDrive/Saved/`): 토크 400·뒷바퀴 반지름 36·기어비 6개(키를 기호 없이 반복) → 적용(6.05 s, 적용 확인 시험 통과). 잘못된 글자 → 전체 기본값 + 화면 안내. 파일을 지우면 코드 기본값으로 복귀.
  - **발견**: 그 파일에서 배열에 `+` 를 붙이면 UE 가 `+ForwardGearRatios` 를 키 이름으로 읽어 설정 전체가 거부된다. 오류 문구를 "기호 없이 키를 반복해 적어야 함" 으로 고쳤다(결과는 같다 — 전체 기본값).
- **도구**: `./Scripts/mac-package-check.sh` 에 5단계 추가 — 패키지 게임이 설정을 거부하지 않았는지, 실행 인자로 바꾼 토크가 적용되는지(공용 판정 도구 + 적용 확인 시험 성공 1건). 사용자 폴더의 Saved/Config 는 스크립트가 건드리지 않는다(위 확인은 수동 1회, 시험 뒤 파일 삭제).
- **미검증·잔여**: Windows 패키지, Shipping 빌드(엔진이 `-ini:` 를 막는다. Saved/Config 경로는 미확인), 저장 폴더 확인의 자동화 없음(수동 기록에 의존), 5단계 양성 대조의 실패 경로는 판정 도구 수준에서만 음성 대조(완료 줄을 지운 로그 → FAIL).

## WD-016 · 화면 안내 · 2026-12-22

CTO 세션 직접 구현(`533dcf5`, 리뷰 반영 `7ff49b0`), 브랜치 `review/WD-016`. 코드 리뷰 CONSULT-020(GPT Astra 6.3, 1차·재심). 설계 협의는 하지 않았다(HUD 한 줄 추가 — 협의 범주 밖).

- **구현**: 게임모드 `ShowScreenNotice`/`GetScreenNotice`/`ComposeStartupNotice`. 실제 지도 실패로 다시 열린 월드(`?WorldSourceFallbackHttp=`)와 차량 설정이 거부된 실행에서 시작할 때 띄운다. HUD 위 가운데 묶음의 맨 아래 어두운 상자, 15초(월드 시간 — 일시정지 중에는 흐르지 않는다). 로그에도 "화면 안내:" 한 줄.
- **문구**: 세 자리 HTTP 상태 코드(100~599)면 "(HTTP n) … 토큰과 네트워크를 확인", 시간 초과면 기존 문구, 그 밖(코드 0 — 연결 실패·도로 데이터 준비 실패 등, 또는 URL 에 임의 글자)은 원인을 단정하지 않는 일반 문구. URL 옵션의 글자는 화면·로그에 옮기지 않는다.
- **검증** (증거 `Saved/Evidence/WD-016/`): 격리 전체 통과·기대 목록 일치(개수는 PROJECT_STATUS). 새 시험 `WorldDrive.Functional.ScreenNotice`(표시·일시정지 중 유지·만료·표시 중 교체·지우기), 문구 시험 보강(가짜 비밀 문자열 등). 새 프로세스로 대체 URL 을 직접 연 실제 시작 경로 3건(401 / 시간 초과 + 차량 설정 거부 / 평범한 오프라인 시작에는 없음). 캡처 `06_notice.png`: 두 문장이 한 줄씩, 조작 안내·도착 패널과 겹치지 않음(1280x720 테스트 트랙). 첫 캡처에서 배경 없는 주황 글자가 하늘에 묻혀 상자를 넣었다.
- **미검증·잔여**: 실제 지도 화면(출처·Google 크레딧이 있는 상태)과 다른 해상도·좁은 화면(줄바꿈 폭 고정), 헤드리스 실행에서는 위젯 글자 검사를 건너뜀(게임모드 값까지만), 15초와 글자 크기는 사람이 본 값이 아님, 일시정지 화면과 함께 뜬 모습, 분할 화면·네트워크(범위 밖).

## WD-015 · 차량 값을 설정으로 (TD-09) · 2026-12-22

CTO 세션 직접 구현(`466c776`, 리뷰 반영 `6758d9b`·`39f9b64`·`0428e74`), 브랜치 `review/WD-015`. 설계 협의 CONSULT-018, 코드 리뷰 CONSULT-019(1차·재심·2차 재심), 모두 GPT Astra 6.3.

- **구현**: `FWorldDriveVehicleTuningValues`(값 한 벌, 코드 기본값 = 옮기기 전 하드코딩 값) + `UWorldDriveVehicleTuning`(Config=Game). Pawn·휠 클래스 생성자가 `UWorldDriveVehicleTuning::Get()` 으로 읽는다. `Config/DefaultGame.ini [/Script/WorldDriveVehicle.WorldDriveVehicleTuning]` 에 적은 항목만 덮는다(지금은 주석 안내뿐, 값 없음). 다시 실행해야 적용된다. 시작할 때 쓴 값을 로그 "차량 설정:" 한 줄로 남긴다.
- **범위**: 프로젝트가 직접 정하던 값만 — 질량·차체·엔진·토크 커브·변속기·조향 비·앞뒤 바퀴·스로틀 연동 변속 임계값·킥다운 시간. 서스펜션, 뒷바퀴 브레이크 토크 등 엔진 기본값 그대로인 것과 방향 전환·정지 판정 상수, 소리는 옮기지 않았다.
- **검증 규칙**: 하나라도 틀리면 **전체를** 코드 기본값으로 되돌리고 Error 로그. 항목별 허용 범위, Chaos 가 정수로 쓰는 항목(rpm, 조향각)은 정수만, 설정 파일 글자 검사(모르는 키·숫자 아님·커브 꼴), 토크 커브는 Chaos 표본 그래프(0~MaxRPM 20등분)로 공회전~업시프트 구간 > 0, 기어비 내림차순, 올려 변속이 가능한 조합.
- **변경 파일**: `WorldDriveVehicleTuning.h/.cpp`(신규), `Tests/VehicleTuningTests.cpp`(신규), `WorldDriveVehiclePawn.cpp/.h`, `WorldDriveWheels.cpp/.h`, `Config/DefaultGame.ini`, `Scripts/Dev/expected-tests.txt`.
- **검증** (격리 사본, 외부 차단, 증거 `Saved/Evidence/WD-015/`):
  - **동작 불변**: 변경 전후 `PhysicsBaseline` 텔레메트리 CSV(고정 60 fps, 데이터 1162행 — 속도·거리·기어·rpm·입력)가 실제 시간 열을 빼고 전 행 동일. 세 번 대조(1차 구현, 리뷰 반영 두 번). 0→100 km/h 9.32 s, 타력 0.05 g 그대로.
  - 기본 전체 통과·기대 목록 일치(개수는 PROJECT_STATUS), 30·120 fps 주행 시험 통과.
  - 새 시험 5개: 기본값 고정 / 적용 확인(Pawn·휠 CDO·변속 설정) / 검증 경계 / 임시 설정 파일 읽기 / 실제 Chaos 토크 그래프와 대조.
  - 양성·음성 대조(새 프로세스, 격리 사본의 실제 `DefaultGame.ini`): 토크 400·뒷바퀴 반지름 36·커브 3키 → 적용되고 0→100 이 6.17 s. `EngineBrakeEffect=abc`, 오타 키, 배열에 글자 → 전체 기본값 + Error. 실행 인자 `-ini:Game:[…]:MaxTorque=400` 도 적용.
- **리뷰에서 고친 것**: 1차 P1 3건(정수 변환 범위, 계산을 멈추게 하는 극단값, 잘못된 글자가 전체 복구를 우회) → 재심 P1(검증 표본이 Chaos 표본과 달라 토크 0 인 커브가 통과)·P2(가능한 변속 조합을 거부) → 2차 재심 APPROVE, P2 두 건 중 0 나눗셈은 반영.
- **미검증·잔여**: 패키지된 게임과 `Saved/Config/<플랫폼>/Game.ini` 로 덮어쓰기(그 파일은 배열에 `+` 를 쓰지 않고 키를 반복), Windows. Shipping 빌드는 `-ini:` 실행 인자가 막혀 있다(엔진 제한). `DownshiftHeadroom` 이 아주 작으면 한 단씩 내려 변속이 사실상 일어나지 않는 조합이 검증을 통과한다(정지 시 1단 복귀는 동작). 적용 확인 시험은 CDO 값까지만 본다. 사람이 운전해 값을 조정한 적은 없다 — 이 작업은 값을 바꾸지 않았다.

## WD-005 · 실제 지도 시작 감시 · 2026-12-22

CTO 세션 직접 구현(`6568adc`, 리뷰 반영 `3ad60aa`·`b3b19a4`), 브랜치 `review/WD-005`. 설계 협의 CONSULT-016, 코드 리뷰 CONSULT-017 (둘 다 GPT Astra 6.3).

- **문제** (CR-24, KI-15): 네트워크가 끊긴 채 정상 토큰으로 시작하면 Cesium 이 로드 실패 이벤트를 주지 않아 테스트 트랙 대체가 시작되지 않는다. 자문이 플러그인 소스로 짚은 유력한 원인: 연결 자체가 실패하면 요청이 예외로 끝나고, 그 경로는 오류를 기록만 하고 실패 콜백까지 가지 않는다(cesium-native 구현 소스가 없어 확정은 아님).
- **구현**
  - `FMapConnectWatchdog`(순수 판정): 제한 시간 안에 연결의 증거가 없으면 시간 초과. 증거와 만료가 겹치면 증거가 이김, 한 호출 최대 1초, 음수·NaN 무시.
  - `AWorldDriveCesiumWorld`: `SpawnGoogleTiles` 뒤 감시 시작. 증거 = 루트 타일셋 도착(`getRootTile() != nullptr`). 실제 시간으로 재고, 일시정지 중과 풀린 첫 틱은 세지 않는다. Cesium 이 그 프레임의 응답을 반영한 뒤(`TG_PostUpdateWork` + 타일셋을 틱 선행 조건)에 본다. 시간 초과는 기존 실패 경로(`ReportLoadFailure` → `OnLoadFailed` → `FallBackToOffline`)를 한 번 타고, 종류는 `StartupTimeout`(HTTP 0 의 연결 실패와 구분).
  - 설정: `Config/DefaultGame.ini [WorldDrive.World] MapConnectTimeoutSeconds`, 실행 인자 `-WDMapConnectTimeout=초`(먼저). **기본 0 = 꺼짐.**
  - 대체 안내 문구에서 시간 초과를 구분("제한 시간 안에 실제 지도를 불러오지 못해…").
- **기본값을 꺼 둔 이유 (CTO 결정)**: "정상 세션에서는 루트 타일셋이 반드시, 제한 시간 안에 도착한다" 를 오프라인으로 확인할 수 없다. 틀리면 지금 되는 실제 지도 모드가 제한 시간 뒤 테스트 트랙으로 바뀐다 — 지금의 문제(끊긴 채 시작하면 타일이 안 뜸)보다 나쁘다. 꺼져 있으면 기존 동작과 같다(비활성 틱 함수 하나와 설정 조회가 더해질 뿐).
- **자문과 달랐던 점**: 자문은 "첫 타일이 화면에 표시될 때까지" 감시하라고 권고(루트만 캐시되고 하위 타일이 전부 실패하는 경우). CTO 는 받지 않았다 — 그 신호도 오프라인으로 검증할 수 없고, 신호가 넓을수록 오대체 위험이 커진다. **이 경우는 여전히 복구하지 못한다 → CR-24 는 열어 둔다.**
- **검증** (격리 사본, 외부 차단, 증거 `Saved/Evidence/WD-005/`): 기본 전체 통과, 기대 목록과 일치(개수는 PROJECT_STATUS). 새 시험 3개 — 판정 단위 시험 / 타일셋 없이 시간을 직접 넣는 시험(시간 초과 1회, 제한 시간 전 도착, 401 선행, 꺼짐, 큰 프레임 지연, 감시 중 액터 정리, 설정 해석) / **실제 틱·실제 시간 시험**(틱만으로 만료, 3초 일시정지가 세어지지 않음). 음성 확인: 일시정지 처리를 뺀 빌드에서 틱 시험이 세 단언으로 실패.
- **독립 리뷰 CONSULT-017**: 1차 CHANGES_REQUESTED — P1 2건: ① 일시정지 시간이 풀린 첫 틱에 최대 1초씩 합산됨 ② 감시가 Cesium 보다 먼저 틱해, 같은 프레임에 도착한 루트를 못 보고 만료를 확정할 수 있음. 처음 시험은 시간을 직접 넣어서 둘 다 못 잡았다. → 반영, 틱 시험 추가. 재심 **APPROVE**(WD-005 한정).
- **미검증 (VALIDATION_REQUIRED — PO 승인이 필요한 실제 네트워크)**: 실제 타일셋으로는 한 번도 돌지 않았다. 켜기 전 최소 절차(자문 제안): ① 정상 토큰 + `-WDMapConnectTimeout=30`, 캐시 없는 시작·재시작에서 30초 뒤에도 정상 ② 로딩 중 일시정지·재개 ③ 가짜 토큰은 정확히 401(시간 초과로 대체되지 않음) ④ 캐시 없는 상태에서 연결 차단 → 약 30초 뒤 대체 1회 ⑤ 부분 캐시·루트 이후 차단(미복구 범위 확인) ⑥ 감시 중 종료, 대체 뒤 주행.
- **남긴 것**: 대체 안내가 로그에만 있고 화면(HUD)에는 없음(기존 401 대체도 같다), GameMode 의 대체 예약·오프라인 재진입 자동 시험 없음(레벨을 다시 열어 자동화가 끊긴다), 실제 타일셋과의 같은 프레임 경쟁 재현 없음.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-005-판정--2026-12-22)).
## WD-014 · F 키 일시정지 풀림 시험 · 2026-12-22

CTO 세션 직접 구현(`9c5a871`), 브랜치 `review/WD-014`. CONSULT-013 재심이 P3 로 남긴 것(F 키의 풀림 회귀시험)을 메운다. 시험 추가뿐이라 CTO 가 승인했다.

- **구현**: `WorldDrive.Functional.Pause.WheelDirectionKey` (가짜 휠 장치): 멈춘 동안 누른 F 는 듣지 않고 누른 채 풀어도 선택 D 유지 → 뗐다 누르면 한 번 바뀜(R) → 멈추기 전부터 누르던 F 는 풀릴 때 다시 실행되지 않음. `Scripts/Dev/expected-tests.txt` 에 이름 추가.
- **검증** (격리 사본, 증거 `Saved/Evidence/WD-014/`): 기본 전체 통과, 기대 목록과 일치(개수는 PROJECT_STATUS). **음성 확인**: F 의 Pressed 트리거를 뺀 빌드에서 이 시험이 실패(빌드는 성공, 테스트 실패 확인) → 복원 뒤 통과.
- **미검증**: 실제 휠·실제 키보드, Windows.
- **상태**: DONE.
## WD-013 · Mac 패키징 점검 · 2026-12-22

CTO 세션 직접 구현(`f1ba018`, 리뷰 반영 `9dbe190`·`f188d8b`), 브랜치 `review/WD-013`. WD-004 에서 "비밀 파일 차단은 실제 패키지로 확인되지 않았다" 로 남긴 것을 메운다. 게임 코드 변경 없음.

- **구현**: `Scripts/mac-package-check.sh` — 전용 사본(`$TMPDIR/worlddrive-package`, 표식 파일로 확인, 실행 잠금)에서 `BuildCookRun -platform=Mac` 으로 패키징하고 확인한다: ① 가짜 값이 든 `Config/Secrets.ini` 가 매니페스트·낱개 파일·pak 목록·pak 에서 꺼낸 설정 파일의 글자 어디에도 없음 ② 도로 JSON 이 낱개 파일로 있음 ③ 게임 실행 파일 ④ 패키지된 게임으로 기본 자동화 전체. `WD_PKG_NO_DENY=1` 은 음성 대조(금지 규칙을 지우면 세 검사가 모두 Secrets 를 찾아야 함). `Scripts/win-package-test.bat` — 패키지된 Windows 게임으로 같은 테스트(**Windows 미실행**). `win-package.bat` 은 검사를 통과한 패키지에 성공 표식을 남긴다.
- **찾은 것**
  - **Mac 에서 UAT 기본 쿡은 실패한다.** `UnrealEditor-Cmd` 가 `CesiumRuntime` 모듈을 읽지 못한다 — Cesium for Unreal v2.32.0 Mac 바이너리의 rpath 가 `.app` 안 실행 파일 기준이라서다. `-unrealexe=<UnrealEditor.app/Contents/MacOS/UnrealEditor>` 로 쿡하면 된다 (KI-43).
  - Mac 은 보관(`-archive`) 폴더에 껍데기 `.app` 만 놓인다. 내용 전체는 스테이징 폴더에 있다.
  - 패키지된 Mac 앱은 앱 샌드박스 + 네트워크 권한으로 서명된다. `sandbox-exec` 안에서는 시작하지 못한다(`_libsecinit_appsandbox`). 네트워크 권한 없는 앱 샌드박스로 다시 서명하면 실행되고, macOS 가 외부 통신을 막는다.
- **검증** (Mac, 증거 `Saved/Evidence/WD-013/`)
  - 정상: 엔진 로그 `Excluding config file …/Config/Secrets.ini`, 네 검사 모두 "없음", 도로 JSON 110,057 바이트, **패키지된 게임으로 자동화 60개 Success, 기대 목록과 일치** — 쿡된 내용·게임 타깃으로 실제로 돌고, 도로 JSON 을 패키지에서 읽는다. **패키지 실행은 이번이 처음이다.**
  - 음성 대조: 금지 규칙을 지우면 엔진 로그 `Including config file …Secrets.ini`, 매니페스트·pak 목록·가짜 값 글자 모두에서 발견 → `NEGATIVE CONTROL CONFIRMED`.
  - 동시 실행은 잠금으로 거부.
- **이 결과가 말해 주는 것 / 못 하는 것**: `DisallowedConfigFiles` 는 플랫폼 공통 스테이징 코드에서 동작한다 → WD-004 의 설정 수정은 실증됐다. **Windows 패키지에 비밀 파일이 없다는 것, Windows 에서 쿡·실행이 된다는 것은 여전히 미검증**(S-02).
- **미검증**: 화면(렌더링 없는 실행), 패키지 앱을 사람이 실행해 주행, 실제 지도(토큰은 환경변수로 줘야 함), Windows 전부, `win-package-test.bat`.
- **독립 리뷰 CONSULT-015** (GPT Astra 6.3): 1차 CHANGES_REQUESTED — **P0: `WD_PKG_DIR` 이 임의 폴더면 `rsync --delete`·`rm -rf` 가 그 안을 지울 수 있음**, P1: 검사 자체의 오류(grep·find 실패, 일부 pak 추출 실패)를 "없음" 으로 봄, 예전 산출물·예전 로그로 통과 가능. → 고정 전용 사본 + 표식, 삭제 없음, 실행마다 새 스테이징 폴더·새 로그, 검사 오류는 실패. 재심 CHANGES_REQUESTED — P0: 복사 뒤 링크 재검사 없음, P1: 실행 잠금 없음, 추출 완전성 → 반영(`f188d8b`). 실행마다 새 사본으로 하라는 권고는 받지 않았다(사본 약 7 GB, 첫 쿡 20분) — 자문도 재심에서 고정 사본에 동의.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-013-판정--2026-12-22)).
## WD-012 · 일시정지 중 소리 정지 탐침 · 2026-12-22

CTO 세션 직접 구현(`cdb732b`), 브랜치 `review/WD-012`. WD-011 에서 "멈춘 동안 소리가 멎는지 증거 없음" 으로 남긴 것을 메운다. 게임 동작 변경 없음 — 기본 자동화에 들어가지 않는 탐침 시험과 실행 스크립트뿐이라 독립 리뷰 없이 CTO 가 승인했다.

- **구현**: `WDAudioProbe.PauseStopsVehicleSynth` — 실제 시간 2초씩 세 구간(주행 중 / 일시정지 중 / 푼 뒤)에서 차량 소리 합성기가 만든 프레임 수를 잰다. 멈춘 직후와 푼 직후 0.7초는 버린다. `Scripts/mac-audio-probe.sh` — 오디오 장치를 열되 음소거(`-muteaudio`)로 `WDAudioProbe` 를 돌리고 공통 판정 도구로 판정. 로그는 `Saved/Logs/audio-probe.log`.
- **검증** (격리 사본, 외부 차단, 증거 `Saved/Evidence/WD-012/audio-probe.log`): 합성 프레임 **주행 중 96,256 / 일시정지 중 0 / 푼 뒤 96,256**. 탐침 2개 Success, `RESULT: PASS`.
- **뜻**: 엔진이 게임 일시정지 때 차량 소리(UI 소리가 아닌 합성 소리)의 생성을 멈추고, 풀면 다시 시작한다. 재생 경로의 증거다.
- **미검증**: 사람이 귀로 들은 적 없음(멎을 때 "뚝" 끊기는 소리나 풀릴 때 튀는 소리가 나는지), Windows.
- **상태**: DONE.
## WD-004 · Windows 첫 실행 준비 (Mac 에서 가능한 부분) · 2026-12-22

CTO 세션 직접 구현(`91c71f8`, 리뷰 반영 `aca5ab7`·`829baa8`·`c74b22d`·`9f9e49e`), 브랜치 `review/WD-004`. 지시: [WD-004](DEVELOPMENT_ORDERS.md#wd-004--windows-첫-실행-준비--2026-12-22).

- **구현**
  - 테스트 판정을 한 도구로: `Scripts/Dev/check_automation_log.py`(엔진에 든 Python 으로 실행) + `Scripts/Dev/expected-tests.txt`. `mac-test.sh` 와 `win-test.bat` 이 같이 쓴다. 성공 조건: 완료 표식, 엔진 종료 코드 0, 발견 수 = 완료 수 > 0, 실패 0, 접근 위반 0, 한 번의 실행, 로그의 필터 일치, 미완료 없음, 기본 전체 실행이면 테스트 이름이 기대 목록과 같음, 허용 목록(`WorldDrive.Capture.*`) 밖의 "본문 건너뜀" 없음. `--allow-skips`(`WD_ALLOW_SKIPS=1`)는 Cesium 없이 건너뛰는 4개만 허용. 실패하면 오류 줄과 로그 끝을 값 가림 뒤 출력.
  - 배치 파일: `win-test`·`win-build`(`game` 인자)·`win-package`·`import-engine-vehicle`·`install-cesium` 을 다시 쓰고 `win-first-run.bat` 을 추가. 0 이 아닌 모든 종료 코드를 실패로, 메시지는 ASCII, 괄호 블록 없이 `goto`. 패키지는 실행마다 새 폴더에 만들고 실행 파일·도로 JSON·비밀 파일 부재를 확인.
  - `import-engine-vehicle.sh/.bat`: 필수 에셋을 엔진 폴더 기준으로 존재·크기 대조(CR-04).
  - 소스: 유니티·PCH 없는 빌드에서 드러난 빠진 `#include` 6곳, 표준 헤더 `<limits>` 2곳. 동작 변경 없음.
  - `Config/DefaultGame.ini` `[Staging] +DisallowedConfigFiles=WorldDrive/Config/Secrets.ini`.
- **독립 리뷰가 찾은 것 (CONSULT-014, GPT Astra 6.3, 네 차례)**
  - **P0 — 패키징하면 `Config/Secrets.ini`(토큰)가 패키지에 들어간다.** UE 는 프로젝트 `Config` 의 `.ini` 를 허용·금지 목록에 없으면 경고만 하고 넣는다(엔진 `CopyBuildToStagingDirectory.Automation.cs` 로 확인). 금지 목록에 넣고 `win-package.bat` 이 전후로 확인하게 했다. **지금까지 패키지를 만든 적이 없어 유출은 없었다.** `KNOWN_ISSUES` KI-14 의 "자동으로 들어가지 않음" 은 틀린 기록이었다 → 고침.
  - P1: 음수 종료 코드가 성공으로 넘어감 / 예전 패키지로 통과 / 부분 실행 로그로 기대 목록이 줄어듦 / 보고서 하나로 원인을 볼 수 없음 / 예전 사본이 남아 있으면 원본 누락을 놓침 → 반영.
  - 재심들: 패키지 전 검사가 `Config` 직속만 봄, 값 가림이 `Bearer`·JSON 을 놓침, **CTO 가 고친 경로 비교가 정상 `Secrets.ini` 까지 거부함**(정규화 안 된 `Scripts\..`), pak 목록 실패를 통과로 봄, 파일 이름을 못 읽은 pak 목록(`FileNamesNotLoaded`) → 모두 반영. 마지막 반영분(`9f9e49e`)은 3차 재심 권고를 그대로 넣은 것이라 다시 리뷰받지 않았다.
- **검증** (Mac, 격리 사본, 외부 차단. 증거 `Saved/Evidence/WD-004/`)
  - 새 판정으로 기본 전체 통과(개수는 PROJECT_STATUS), 부분 필터 통과, 없는 필터는 실패, `WDNegative` 는 실패.
  - 판정 도구 합성 로그 시험: 실패 1개, 완료 표식 없음, 중간에 끊김, 한 개 빠짐, 빈 선택, 이름 바뀜, 접근 위반, 엔진 종료 코드 3, UTF-16, 로그 없음, 부분 로그로 기대 목록 쓰기 거부, 두 번 섞인 로그, 미완료, 알 수 없는 건너뜀, Cesium 건너뜀과 `--allow-skips`, 값 가림(Authorization·JSON·URL·긴 덩어리).
  - `import-engine-vehicle.sh`: 정상, 재실행, 엔진 없음, 쓰기 불가 대상, 예전 사본이 있는 상태에서 원본 누락.
  - 게임 타깃(`WorldDrive`) Mac 빌드 성공. `-DisableUnity -NoPCH` 에디터 빌드: 처음에 13개 오류(빠진 include) → 고친 뒤 성공.
  - UBT 가 MSVC 에 `/utf-8` 을 넘기는 것(한글 소스), 엔진 Python 의 Windows 경로, 패키지 보관 폴더 구조, 매니페스트 이름은 **엔진 소스로만** 확인.
- **미검증**
  - **배치 파일 7개는 한 줄도 실행되지 않았다** (Windows 없음). 문법은 리뷰어가 네 번 읽었지만 실행 증거는 0 이다.
  - **비밀 파일 차단은 실제 패키지로 확인되지 않았다.** Mac 패키징으로 확인하려 했으나 쿡 단계에서 `CesiumRuntime` 모듈 로드 실패로 끝났다(원인 미조사, `mac-package-attempt-failed.log`). 도로 JSON 이 패키지에 들어가는지도 같은 이유로 미확인.
  - MSVC 컴파일, Windows 에서의 테스트 수치, 패키지 실행.
- **과정의 실수**: 문서 갱신·수정 스크립트가 중간에 실패했는데 같은 명령 줄의 커밋이 그대로 실행된 일이 한 번 더 있었다(값 가림 정규식 한 줄이 빠진 채 커밋 → 다음 커밋에서 넣음). 수정 스크립트와 커밋은 `&&` 로만 잇는다.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-004-판정--2026-12-22)).
## WD-011 · 일시정지와 조작 안내 화면 · 2026-12-22

CTO 세션 직접 구현(`11d4fa6`, 리뷰 반영 `0b4f753`·`29fccb9`), 브랜치 `review/WD-011`. 지시: [WD-011](DEVELOPMENT_ORDERS.md#wd-011-일시정지와-조작-안내-화면--2026-12-22).

- **구현**
  - 입력: `IA_TogglePause` (Esc, P — 에디터 PIE 는 Esc 가 PIE 를 끝내서 P 를 함께 둠). 일시정지 중에도 동작(`bTriggerWhenPaused`). 한 번 누르면 한 번 실행되는 명령 다섯(C·R·F·Backspace·일시정지)에 `UInputTriggerPressed`.
  - 컨트롤러: `SetGamePaused`/`IsGamePaused`. 엔진 일시정지(`SetPause`)를 그대로 쓴다 → 월드 시간·물리·액터 틱·루트 시계·자동 복귀 판단이 함께 멈춘다. 화면은 `PostProcessInput`(일시정지 중에도 매 프레임 불림)에서 실제 월드 상태에 맞춘다. 정책: 월드가 멈춰 있으면 원인과 무관하게 일시정지 화면을 띄운다. 멈춘 동안 C·R·F·Backspace 는 실행하지 않는다.
  - HUD: 화면 가운데의 어두운 상자(전체를 덮지 않음)에 `일시정지` 와 키·설명 두 열. 보이는 동안 도착 화면은 숨긴다. 왼쪽 위 조작 줄 끝에 `Esc/P 일시정지·조작법`.
  - 페달·조향 보간 값은 바꾸지 않았다. 멈춘 동안 뗀 키는 풀린 뒤 평소 떼는 속도(액셀 약 0.125초)로 0 이 된다.
- **검증** (격리 사본, 외부 차단, macOS, 증거 `Saved/Evidence/WD-011/`): 빌드 성공, 기본 전체 통과(개수는 PROJECT_STATUS). 고정 30·120 fps 로 `WorldDrive.Functional` 통과. 오프라인 캡처 5장 성공.
  - 새 시험 `WorldDrive.Functional.Pause.FreezeAndResume`(키 주입): 멈춤·한 번만 전환·월드 시간/위치/루트 시계 고정 → 멈춘 동안 누른 C·R·Backspace 무시, 누른 채 풀어도 무반응 → 뗐다 누르면 한 번 → 멈추기 전부터 누르던 키 재실행 없음 → 멈춘 동안 뗀 액셀은 1초 뒤 0 → 엔진 경로(`SetPause`)로 멈추고 풀어도 화면이 따라감 → 일시정지와 같은 프레임에 누른 C·Backspace 무시.
  - 새 시험 `WorldDrive.UI.HUD.PauseHelp`: 키 열과 설명 열의 줄 수·내용.
  - **음성 확인 2건**: Pressed 트리거를 뺀 빌드에서 위 시험이 6개 단언으로 실패(누른 채 풀면 리셋·다시 시작·카메라 전환이 실제로 실행됨). 멈춘 동안 실행 금지를 뺀 빌드에서 "같은 프레임" 단언 2개가 실패. 둘 다 복원 뒤 통과. (두 번째는 처음에 임시 코드가 빌드 오류를 내서 무효였고, 다시 했다.)
- **눈으로 확인 (사람 아님, CTO 가 PNG 를 봄)**: `05_pause.png` — 가운데 상자에 제목과 10줄(Esc·P 계속하기 / W·↑ / S·↓ / A D·← → / Space / C / R / Backspace / F). 화살표 글자가 깨지지 않고, 도착 화면과 겹치지 않으며, 조작 줄·속도계·화면 모서리는 그대로 보인다. 상자가 추적 카메라의 차량을 덮는다(멈춘 동안이라 문제로 보지 않음).
- **미검증**: 실제 키보드의 Esc·P(시험은 액션 주입), 에디터 PIE, 창 포커스를 잃었다 돌아올 때의 키 상태, **멈춘 동안 소리가 멎는지**(엔진 코드로는 게임 소리를 멈추게 돼 있으나 `-nosound` 실행뿐이라 증거 없음), F 키의 풀림 시험(같은 트리거 구조, 가짜 휠 필요), 실제 지도 위에서의 화면과 출처 표시, 좁은 해상도, Windows.
- **독립 리뷰 CONSULT-013** (GPT Astra 6.3 — 이번에는 Codex 가 응답): 1차 CHANGES_REQUESTED (P1 2건·P2 4건·P3 2건) → `0b4f753` 반영 → 재심 APPROVE_WITH_CONDITIONS (P2 3건) → `29fccb9` 에서 3건 모두 반영.
  - P1-01 누른 채 일시정지를 풀면 Backspace·R·C·F 가 실행됨 → Pressed 트리거. P1-02 콘솔 `Pause` 등 다른 경로로 멈추거나 풀면 화면이 어긋남 → 매 프레임 동기화.
  - P2: 전체 암막이 출처 표시를 어둡게 함 → 가운데 상자로. 객체 소실 시 조용한 성공·일시정지 잔류 → 오류 기록 + 독립 정리. 캡처가 화면 상태를 보장하지 않음 → 찍기 전후 단언.
  - 재심 P2-05: CTO 가 "같은 프레임이면 단발 명령이 먼저 실행된 뒤 멈춘다, 해가 없다" 고 적은 것은 **틀렸다** — 엔진은 나중에 바인딩한 일시정지를 먼저 실행하고 이어서 Backspace 를 실행한다(멈춘 채 차가 시작 위치로 감). 음성 확인으로 재현했고, 멈춘 동안 실행 금지로 고쳤다.
- **남긴 것**: 종료·설정·키 재지정 메뉴 없음(TD-21 나머지), 멈춘 동안 휠이 뽑혔다 꽂히면 이전 주행 방향이 남을 수 있음(장치 없음, M-02 때), 일시정지 중 월드 소스 재열기 타이머는 풀린 뒤에 돈다.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-011-판정--2026-12-22)).
## WD-010 · 캡처에 드라이브 루트 화면 · 2026-12-22

CTO 세션 직접 구현(`ba19a02`), 브랜치 `review/WD-010`. 지시: [WD-010](DEVELOPMENT_ORDERS.md#wd-010-캡처에-드라이브-루트-화면--2026-12-22).

- **구현**: 새 시험 `WorldDrive.Capture.TestTrackRouteScreens` — 루트를 새로 시작하고 테스트 트랙 직선을 키 입력으로 달려, 첫 체크포인트 통과 직후 `03_route_checkpoint.png`, 도착 뒤 `04_route_arrived.png`. 시간 초과(40·60초)·대상 소실은 오류. 캡처 시험의 공통 부분(출력 폴더, 월드 소스 대조, 덮어쓰기 거부, 파일 확인)을 함수로 묶었다. `mac-capture.sh` 는 오프라인에서 PNG 4장을 요구한다.
- **검증** (격리 사본, 외부 차단, macOS, 증거 `Saved/Evidence/WD-010/`): 빌드 성공, 기본 전체 통과(개수는 PROJECT_STATUS — 새 시험 1개는 렌더링 없는 실행에서 경고 뒤 건너뜀). 오프라인 캡처 1회 성공, PNG 4장.
- **눈으로 확인 (사람 아님, CTO 가 PNG 를 봄)**:
  - 주행 중: 위 가운데 `목적지 테스트 트랙 직선 끝 · 남은 거리 150 m · 체크포인트 1/6 · 00:04`, 그 아래 노란 `체크포인트 1/6 통과`. 읽히고, 조작 줄·속도계와 겹치지 않는다. 다음 체크포인트의 기둥 한 쌍이 보인다.
  - 도착: 화면 가운데 위쪽에 초록 `도착`, 목적지 이름, `걸린 시간 00:13`, `평균 속도 47 km/h · 도로 복귀 0회`, `다시 시작: Backspace`. 읽힌다. 추적 카메라에서는 차량 위쪽에 놓여 차를 가리지 않지만 **진행 방향의 지평선 부근을 덮는다**. 기둥 표식은 사라졌다.
  - 글자에 배경이 없어 밝은 하늘 위에서는 대비가 낮다(읽을 수는 있다). 실제 지도 화면 위에서는 다를 수 있다 — 미확인.
- **미검증**: 사람의 확인, 운전석 카메라에서의 두 장면, 실제 지도에서의 같은 장면, 좁은 해상도, Windows.
- **독립 리뷰 CONSULT-012** (Codex 사용 한도 초과 → **Fable 5.2 대체 검토**): APPROVE WITH CONDITIONS, P0·P1 없음, P2 2건·P3 4건 → `714039a` 에서 반영.
  - P2: 루트 시험이 도착 상태·직선 끝·추적 카메라로 끝나 실행 순서가 바뀌면 카메라 시험이 도착 화면을 찍고도 성공으로 보고될 수 있었다 → 두 시험이 장면을 스스로 초기화하고, 스크립트는 개수 대신 파일 이름을 확인한다.
  - P2: 인자 없이 같은 프로세스에서 두 번 돌리면 두 번째가 "이미 있는 파일" 로 실패 → 덮어쓰지 않는 쪽이 맞으므로 그대로 두고 주석에 적었다(위험 수용).
  - P3 3건 반영(건너뛰기 판단 순서, 오프라인 요청 불일치는 오류, 통과 화면은 주행 상태에서만). 1건 미반영: 1단계 시간 초과 뒤 제동하지 않음(캡처 전용 실행이고 그 뒤 장면 초기화가 돈다).
- **재검증**: 기본 전체 통과 · 캡처 4장 성공(초기화 뒤 첫 장이 대기 화면 그대로인 것을 눈으로 확인) · 루트 시험 단독 실행 성공 · 같은 폴더 재실행은 덮어쓰기 거부로 Fail, 기존 파일 해시 불변.
- **반영 뒤에도 미검증**: 실제 지도 실행에서 새 시험이 건너뛰고 2장으로 통과하는지(코드로만 확인), 체크포인트 미도달 시간 초과의 실제 실행, 역순 실행.
- **상태**: APPROVED ([판정](CODE_REVIEW.md#wd-010-판정--2026-12-22)).

## WD-028 · 누워 있던 바퀴 세우기 · 2026-12-23

CTO 세션 직접 구현(`2c36a85`), 브랜치 `review/WD-028`. 계기: CEO 직접 주행 피드백 "바퀴가 세로가 아닌 가로로 배치". 기존 스크린샷에도 찍혀 있었는데 CTO·UX 팀이 놓쳤다.
- **원인**: 휠 메시(차축 = 메시 Y)를 `Phys_Wheel_*` 본에 회전 없이 붙였는데 본의 Y 축이 위를 본다. **수정**: 본의 기준 자세 회전을 되돌려 붙이고(`BoneInVehicle.Inverse() * Wanted`), 메시 +Y(림)가 바깥을 보게 왼쪽을 뒤집는다(엔진 원본 템플릿 BP 와 같은 방향).
- **시험**: 새 `WorldDrive.Functional.TestTrack.WheelVisualOrientation` — 차축이 좌우와 나란한지, 림 면이 바깥인지(부호), 휠 본에 붙었는지. 수정 전 실패 재현 두 번(누움: 좌우 성분 0.000 / 림 안쪽: 바깥 성분 -1.000). 캡처에 `07_vehicle_side.png` 추가.
- **확인**: Mac 격리 80개 Success, Windows 에디터 80개, Windows 패키지 게임 80개(`Build\Win64-20261223-091133-25426`) 모두 `RESULT: PASS`. 캡처는 CTO 가 봄(증거 `Saved/Evidence/WD-028/`) — 1차 판단(림 방향)은 틀렸고 자문이 바로잡았다.
- **함께 고친 것**: `win-first-run.bat` 이 "Cesium 미설치" 안내를 항상 출력하던 줄을 실패 분기로 옮김.
- **미검증**: 주행 중 바퀴의 회전·조향·서스펜션 화면(WD-029 캡처 확대에서), Mac 패키지 확인(이번에 돌리지 않음), 사람 확인.

## WD-031 · 도로망 일반화 1단계 (데이터) · 2026-12-23

구현 서브에이전트(R 레인), worktree 브랜치. 런타임 C++ 변경 없음. 상세와 수치: [ROAD_NETWORK_PLAN.md](../ROAD_NETWORK_PLAN.md) 2장.

- **구현**: `Scripts/Data/build_road_network.py` — 캐시된 원본(`ocean_ave_osm.json`, `usgs_3dep_elevation_cache.json`)만으로 도로망 그래프 `Content/WorldData/Roads/santa_monica_network.json`(형식 `worlddrive-road-network-v1`: 노드=교차점·이음점·끝, 엣지=도로 구간, 차로·폭·이름·제한속도·고도)을 만든다. `build_roads.py` 의 범위 규칙·샘플링을 그대로 불러 같은 캐시 키를 쓴다(수정하지 않음). 프로세스 안에서 소켓 연결·이름 조회를 막는다. 고도 누락 구간은 만들지 않고 보고.
- **검증** (macOS, `sandbox-exec -f Scripts/Dev/nonet.sb` 외부 통신 차단): `Scripts/Data/test_road_network.py` 14개 통과 — 재생성 바이트 동일, 참조 무결성, 노드 중심선 높이 차 0, 영길이·중복 없음, 좌표·높이 범위, 요약 재계산, 고립 조각 0, `build_roads.py` 가 임시 폴더에서 커밋된 `ocean_ave_roads.json` 과 같은 바이트를 만듦. 실행 전후 SHA-256 으로 기존 세 파일 불변 확인.
- **수치**: 노드 74, 엣지 74, 총 6,253.0 m, 고립 조각 0, 강연결 요소 13, 교차로 겹침 턱 추정 최대 0.423 m(중앙값 0.112), 고도 누락 0.
- **미검증**: 게임이 이 파일을 읽지 않는다(2단계). 겹침 턱은 계산 추정이지 충돌 실측이 아니다. 패키지에 새 JSON(약 136 KB)이 같이 들어가지만(`WorldData/Roads` 통째 스테이징) 패키지 확인은 돌리지 않았다. 범위 확장 요청 수는 추정.
- **상태**: REVIEW_REQUIRED.

## WD-034 · Windows 실제 지도 첫 실행과 패키지 결함 · 2026-12-23

CTO 세션 직접(`8420761`), 브랜치 `review/WD-034`. 계기: CEO 가 Windows 에서 실제 지도를 띄우는 것을 승인(2026-12-23).
- **에디터 실행(-game, 창 없는 GPU 렌더링)으로 Windows 에서 실제 지도가 처음 열렸다**: 월드 소스 CesiumIonGoogleTiles, 타일 로드 100%, 캡처 2장(`Saved/Screenshots/WorldDrive/windows-map-20261223/`), 출처 표시 양쪽 보임. 화면은 Mac 때와 같이 길 높이에서 건물·나무가 뭉개져 보인다. Google 루트 요청 1회.
- **패키지 게임에서는 열리지 않았다(결함)**: Cesium 플러그인이 출처 표시 위젯(`CesiumCreditSystemBP`)을 경로로 불러오는데 패키지에 쿡되지 않아 `SpawnActor failed because no class was specified` → 플러그인이 타일셋 로드를 매 프레임 되풀이. **수정**: `Config/DefaultGame.ini` 에 `+DirectoriesToAlwaysCook=(Path="/CesiumForUnreal")`. 수정 뒤 패키지(`Build\Win64-20261223-091912-27216`)에서는 그 경고와 반복이 사라졌다(로그 `Saved/Evidence/WD-034/pkgmap2-capture.log`: 타일셋 로드 1회).
- **사고 — 요청 폭주**: 수정 전 패키지 실행 한 번(51초)에서 타일셋 로드가 **7,362회** 되풀이됐다(`pkgmap-capture.log`). 그 뒤 수정본 실행에서 Google 이 `root.json` 에 **HTTP 429** 를 돌려줘 연습 코스로 대체됐다. 무료 월 한도(루트 요청 1,000회)를 소진했을 가능성이 크다 — 일시 제한인지 월 한도인지는 확인하지 못했다(Cesium ion 사용량 화면에서 확인 필요). 과금 없는 계정. 이후 실제 지도 요청 중단.
- **정리**: 토큰 파일은 Windows 체크아웃의 `Config/Secrets.ini`(Git 무시)에만 남김. 패키지 폴더에 복사했던 것은 실행 직후 삭제(확인). 패키지 폴더에 생긴 `cesium-request-cache.sqlite*` 삭제.
- **교훈**: ① 패키지에서 실제 지도를 한 번도 열어 보지 않은 채 "지도는 된다" 고 적어 왔다 — 패키지 실제 지도는 지금도 미확인이다. ② 외부 요청을 내는 첫 실행에는 시간 제한·반복 감시를 걸고 들어간다. 지도 연결 감시(WD-005, 기본 꺼짐)가 켜져 있었으면 수십 초 안에 끊겼을 것 — 기본값을 켜는 안을 협의한다(TD-31). ③ 패키지 폴더에 플러그인의 요청 캐시가 생긴다 — 남에게 건네기 전에 지운다(`win-package.bat` 은 새 폴더라 해당 없음, 실행한 패키지를 건넬 때만).
- **미검증**: 패키지에서 지도가 끝까지 열리는 것, Mac 패키지 확인(`mac-package-check.sh` — 쿡 대상이 늘어 용량·시간이 달라진다), 패키지 용량 증가분.

## WD-029 · 캡처 장면 확대와 화면 검수 절차 · 2026-12-23

구현 서브에이전트(opus, `5977598`), 브랜치 `review/WD-029`. 계기: 바퀴가 누운 것을 기존 6장(정지 뒤모습·UI)에서 아무도 못 봤다.
- 새 캡처 시험 `WorldDrive.Capture.TestTrackVehicleCloseups`(08 앞 3/4, 09 뒤 3/4, 10 왼쪽 끝 조향), `WorldDrive.Capture.TestTrackDriving`(11 주행 중 추적, 12 주행 중 운전석, 13 곡선). 캡처는 13장.
- `docs/management/SCREEN_REVIEW.md`: 만든 사람이 아닌 눈이 체크리스트 16항목으로 본다. 결과는 "에이전트 눈 확인" — 사람 확인과 구분.
- **확인**: 최신 main(바퀴 수정 포함)과 합쳐 Mac 격리 82개 Success(건너뜀은 캡처 4개), 캡처 13장 생성. 구현자가 수정 전 코드의 근접 화면에서 "림이 안쪽" 의심을 스스로 짚었다 — 근접 장면이 그 결함을 드러낸다는 방증.
- **첫 독립 검수**(sonnet, `Saved/Evidence/WD-029/screen-review.md`): 바퀴 방향·림·조향 OK. NG 1건 — 04·05·06 의 지면 질감이 고대비 조각무늬로 깨짐(격자 머티리얼의 밉 문제로 추정, WD-033 에서 노면을 교체). 모름 — 오프라인의 출처 표시(오프라인에는 OSM 데이터가 없어 표시하지 않는 것이 의도), 밝은 하늘 위 흰 글자 대비(WD-030 HUD 에서).
- **미검증**: Windows `win-capture.bat`(통합 때), 오른쪽 조향·주행 중 옆모습 장면(검수 팀 제안), 사람 확인.

## WD-030 · 계기판 HUD 재구성 + 맵 표시 · 2026-12-23

구현 서브에이전트(opus), 브랜치 `review/WD-030` (`dd0de7f`). 계기: CEO "90년대 게임 같다", 그리고 실제 지도 대신 연습 코스가 말없이 뜬 것.
- **화면**: 오른쪽 아래 어두운 판에 큰 속도 숫자·주황 기어 글자·rpm 막대(높은 회전에서 색 변화)·액셀/브레이크 막대. 위 가운데 루트 판. 왼쪽 위 상시 "맵: 연습 코스 (오프라인)" / "맵: 실제 지도 · …" 와, 대체됐을 때 사용자 말로 된 사유 한 줄. 조작 안내는 키캡 모양으로 처음에만(처음 20초와 처음 움직인 뒤 5초 중 늦은 쪽). 도착 화면은 시간이 가장 크고 최고 기록 비교, "Backspace 다시 달리기". 색 5개·글자 크기 5단계 상수. 엔진의 DPI 곡선(짧은 변 비례)이라 별도 배율 없음.
- **코드**: 새 `WorldDriveMapStatus.h`(열거형), `AWorldDriveGameMode::ClassifyMapFallback`(순수 함수). 차량·입력은 읽기만.
- **시험**: 새 `WorldDrive.UI.HUD.ControlsHint`·`.Gauge`·`.MapLabel`·`.Arrival`·`.MapFallbackClassify`. main 과 합쳐 Mac 격리 87개 Success, Windows 에디터 87개·패키지 게임 87개(`Build\Win64-20261223-094529-32013`) `RESULT: PASS`. Windows 캡처 13장(`Saved/Screenshots/WorldDrive/windows-wd030/`) — CTO 가 Mac 3·4번과 Windows 11번을 봄.
- **리뷰**: CONSULT-030 — P1(로컬 준비 실패를 서버 탓으로 표시) 수정 뒤 APPROVE.
- **미검증**: 2560x1440 실제 모니터에서의 글자 크기, 실제 지도 모드의 맵 표시, 실제 대체 경로 화면, 휠 연결 시 줄, 4:3 에서 루트 줄이 단어 중간에서 끊김, 독립 화면 검수(그래픽 개편 뒤 통합 캡처로 한 번에), 사람 확인.

## WD-032 · 그래픽 개편 1차 (빛·하늘·후처리·품질 단계) · 2026-12-23

구현 서브에이전트(fable), 브랜치 `review/WD-032` (`d4e5897`). 계기: CEO "90년대 게임 같다, 2026년답게". 설계 `Saved/Evidence/PRODUCT-002/art-direction.md` G1.
- **원인**: 프로젝트에 렌더링 설정이 사실상 없었다(전역 조명·구름·후처리 없음).
- **바꾼 것**: `DefaultEngine.ini`(거리장 생성, 정적 조명 끔, SSR, CSM, TSR, 이방성 8 등), 맵(태양 고도 13° 역광, SkyAtmosphere, 볼류메트릭 구름, 높이 안개, 실시간 스카이라이트, PostProcessVolume — 모션 블러 0.3, 비네트, 노출 범위), 품질 단계 `-WDGraphics=low|medium|high` / `[WorldDrive.Graphics] Quality`(콘솔 변수 16개, 시작 로그 `그래픽 품질=`). Lumen 은 모든 단계에서 끔.
- **확인**: main 과 합쳐 Mac 격리 90개 Success, Windows 에디터·패키지 게임 90개 Success(`Build\Win64-20261223-100724-3640`), 주행 수치 불변(0→100 9.32 s). 캡처 13장 Mac·Windows(`Saved/Screenshots/WorldDrive/windows-wd032/`) — CTO 가 봄: 구름·낮은 태양·긴 그림자, 글자 읽힘.
- **RX 590 실측** (Windows 패키지, 2560x1440, 출발선 정지 장면, 창 없는 GPU 렌더링, CSV 프로파일러 1,200프레임 중앙값 — `Saved/Evidence/WD-032/perf*/`): 개편 전 14.1 ms / Low 11.4 / Medium 25.8 / High 38.7. Medium 에서 구름 전체를 끄면 13.5, **구름 그림자만 끄면 17.5**, 그 밖의 항목은 2.5 ms 이하. → 기본(Medium)은 구름 그림자를 끈다(약 57 fps). 측정 방법: 패키지 `WorldDrive.exe ... -RenderOffscreen -ResX=2560 -ResY=1440 -ForceRes -csvCaptureFrames=1500 -ExitAfterCsvProfiling`, 변형은 `-ExecCmds`.
- **미검증**: 주행 중·곡선·실제 지도에서의 프레임, 최종 Medium 설정 그대로의 패키지 재측정(같은 변수 조합을 `-ExecCmds` 로 잰 값이다), 움직이는 화면의 TSR 잔상, 실제 지도 화면에서의 노출·그림자, 사람 확인(모션 블러 정도는 취향).

## WD-033 · 그래픽 개편 2차 (노면·방호벽·트랙 주변) · 2026-12-23

구현 서브에이전트(fable), 브랜치 `review/WD-033` (`30976f0`). 설계 `art-direction.md` G2.
- **노면**: 바닥 큐브는 그대로, 머티리얼 `M_WD_Track`(Custom HLSL)이 트랙 치수를 받아 아스팔트·주행선 자국·흰 실선·중앙 점선·곡선 적백 연석·출발 체커·자갈·잔디를 그린다. 텍스처 10장은 순수 Python 생성기(`Scripts/Art/gen_track_textures.py`)가 만들고 `Scripts/mac-create-track-assets.sh` 로 임포트(에셋은 `Content/Track/`, LFS).
- **주변**(전부 충돌 없음, 새 `ATrackSceneryActor`, 실제 지도에서는 만들지 않음): 방호벽 겉모습(충돌 큐브와 같은 자리·크기, 곡선 적백), 가드레일, 잔디 둔덕, 조명탑, 출발선 문형 구조물, 바깥 지형·절벽·바다, 먼 산.
- **불변 확인**: `WorldDrive.Track.BarrierSkinMatchesCollision`(겉모습과 충돌 불일치 0), `WorldDrive.Track.SurfacePhysicalMaterials`(바닥·경사로 기본 물리 재질, 방호벽 0.05·Min), `SceneryHasNoCollision`, `MaterialAssets`. main 과 기준선 CSV 동일.
- **확인**: main(그래픽 1차 포함)과 합쳐 Mac 격리 94개 Success, Windows 에디터·패키지 게임 94개 Success(`Build\Win64-20261223-102638-7291`). 캡처 13장 Mac·Windows(`Saved/Screenshots/WorldDrive/windows-wd033/`) — CTO 가 봄.
- **RX 590 실측**(같은 방법, 2560x1440, 정지 장면): Low 11.4 ms / **Medium 17.2 ms(약 58 fps)** / High 38.1 ms. 노면·장식의 추가 비용은 측정 오차 안.
- **미검증**: 주행 중 프레임, 독립 화면 검수(통합 때), Mac 패키지(구현자가 재심 전 커밋으로 PASS — 최종은 통합 때), 사람 확인. 잔디 둔덕이 역광에서 어둡게 보인다(취향·조정 여지).

## WD-035 · 운전 과제 목록 (직선·한 바퀴·정지선 정지) · 2026-12-23

구현 서브에이전트(opus) + 마지막 시험 수정은 CTO, 브랜치 `review/WD-035` (`9ea3bb7`). 계기: CEO "한 길에서만 왔다갔다"(루트가 11초짜리 직선 하나). 기획 `Saved/Evidence/PRODUCT-002/content.md`.
- **과제**(연습 코스, Enter 로 다음, Backspace 로 다시): `track.sprint` 직선 180 m(기본 — 기존 시험·캡처가 같은 루트를 달린다) / `track.lap` 타원 한 바퀴 976.9 m, 체크포인트 8개를 순서대로·앞 방향으로 넘어야 인정, 복귀·순간이동이 있으면 그 바퀴는 무효 / `track.stopline` 150 m 지점 정지선 — 수평 속도 2 km/h 미만 1초, 도로 폭 안, 바로 선 자세에서 차 앞끝과 선의 거리(m, 작을수록 좋음). 넘으면 실패, 시도 중 리셋·복귀는 무효. 실제 지도의 루트는 `oceanave.north` 로 같은 틀(동작 불변).
- **기록**: 키 `id|10 m 길이|차량 해시|r2`, 새 파일 `Saved/Records/drill-best-v2.tsv`(단위 열 s/m). 옛 `route-best.tsv`(또는 그 `.bak`)는 한 번 읽어 옮기고 지우지 않는다. 저장은 시스템 전역 뮤텍스 안에서 재읽기·키별 병합·임시 파일·백업 교체.
- **화면**: 도착 화면이 과제별 값(시간 또는 거리)과 "Enter 다음 과제" 를 보인다. 일시정지 목록에 Enter. 주행 기록 START 에 `drill=`, 정지선은 STOPPED/OVERRAN/VOID 사건.
- **확인**: Mac 격리 103개 Success(60 fps), `WorldDrive.Functional` 30·120 fps 26개씩, Windows 에디터·패키지 게임 103개 Success(`Build\Win64-20261223-111107-16069`), Windows 캡처 13장. 자동 주행 수치(60/30/120 fps): 한 바퀴 76.20/76.20/76.26 s, 정지선 앞 19.14/18.77/19.18 m.
- **미검증**: **사람이 해 본 적 없음** — 2 km/h·1초·150 m·판정 구역은 제안값이다. 키보드로 S 를 계속 누르면 멈춘 뒤 후진이 걸린다(안내문에 "멈추면 S 를 떼고 Space" 로 적음, 차량 동작은 바꾸지 않음). 실제 Enter 키(시험은 입력 액션 주입), Windows 에서의 잠금·한글 경로의 옛 기록 이전, 한 바퀴 도착 화면의 통합 캡처.

## WD-036 · 그래픽 개편 3차 (톤·주변 채움·구조물·차량 마감) · 2026-12-23

구현 서브에이전트(fable), 브랜치 `review/WD-036` (`9fa71f6`). 계기: 독립 화면 검수(`Saved/Evidence/WD-033/screen-review.md`)가 짚은 "지금도 요즘 게임으로 안 보이게 하는 것" 일곱 가지.
- **톤**: 스카이라이트·아래 반구·거리장 AO 최소값·로컬 노출·노출 범위 조정으로 그늘이 검은 덩어리에서 계조로, 해 주변 번짐 억제. 렌즈 플레어 끔, 모션 블러 0.15.
- **주변**: 나무(엔진 템플릿 ArchVis `HillTree_02` — 저장소에 넣지 않고 `Scripts/import-engine-vehicle.*` 가 각 PC 에서 복사, 없으면 나무 없이 실행), 피트 건물·관중석, 먼 건물 윤곽, 잔디 색 변화. 문형 구조물은 트러스 + 체커 간판 + 신호등, 조명탑 등기구 발광, 체크포인트 기둥 마감.
- **노면**: 아스팔트 노멀·대비 완화, 두 타일 혼합, 보수 자국, 거리 페이드.
- **차량**(겉모습만): 도장 Metallic, 유리 불투명도, 후미등 막대(제동 시 밝아짐), 차 밑 그림자 데칼. 물리·입력·카메라는 그대로.
- **새 품질 변수**: `r.WorldDrive.Scenery.TreeShadows`, `TreeDensity`(장식을 만들 때 한 번 읽음).
- **확인**: main 과 합쳐 Mac 격리 106개 Success, Windows 에디터·패키지 게임 106개 Success(`Build\Win64-20261223-113318-20419`, 패키지 로그 "나무 106그루, 컴포넌트 25개, 없는 머티리얼 0개"), 캡처 13장 Mac·Windows(`Saved/Screenshots/WorldDrive/windows-wd036/`) — CTO 가 봄. 주행 로그는 기준과 동일(구현자 대조), 방호벽 정합 불일치 0.
- **RX 590 실측**(같은 방법): Low 11.1 ms / **Medium 17.0 ms(약 59 fps)** / High 37.4 ms — 나무·건물을 넣고도 2차 때(17.2)와 같다.
- **함께 고친 것**: `VehicleDriveFunctionalTests.cpp` 의 `FindGameWorld` 가 공용 도우미와 이름이 겹쳐, 새 시험 파일로 유니티 빌드 묶음이 바뀌자 Windows 와 Mac 공유 빌드에서 "모호한 호출" 컴파일 오류 → 이름 변경. (격리 사본 빌드는 묶음이 달라 통과했었다 — 격리 통과가 공유·Windows 빌드 통과를 뜻하지 않는다.)
- **미검증**: 나무 에셋이 없는 PC 에서의 빌드·쿠킹, 실제 지도(Cesium) 화면에서의 새 톤과 차량 손질, 주행 중 프레임, Epic 템플릿 나무의 외부 배포 라이선스, 사람 확인(신호등이 늘 붉게 켜져 있음·모션 블러 양은 취향).

## WD-039 · 캡처 장면 보강 (14~22) · 2026-12-23

구현 서브에이전트(opus), 브랜치 `review/WD-039` (`b517699`). 계기: 화면 검수가 두 번 연속 "모름" 으로 남긴 것(두 앞바퀴가 같은 방향인지 등)과 오늘 생겼는데 캡처에 없던 화면(과제 결과).
- 새 캡처 시험 `WorldDrive.Capture.TestTrackSteering`(14 정면 조향, 15 오른쪽 조향), `TestTrackBrakingAndReverse`(16 주행 중 옆모습, 17 제동 중·18 제동 없음의 뒤 근접, 19 후진), `TestTrackDrills`(20 한 바퀴 도착, 21 정지선 결과, 22 정지선 실패 — 실제로 달려서 찍고 기록 저장소는 임시 경로로 격리). 촬영 직전 뷰 타깃 검사(기존 07~10 포함 — CONSULT-029 의 묵은 지적 해소). 장면마다 속도·조향·기어·후미등 밝기·과제 상태를 `capture.log` 에 남긴다.
- `SCREEN_REVIEW.md` 에 장면 14~22 와 체크 항목 V17~V26.
- **확인**: main 과 합쳐 Mac 격리 109개 Success(건너뜀은 캡처 7개), 공유 체크아웃 `mac-build.sh` 성공, 캡처 22장 — CTO 가 14·21 을 봄(두 앞바퀴가 같은 방향으로 꺾임, "정지선 앞 19.0 m · 첫 기록"). 캡처 시간은 약 90초 → 약 300초(한 바퀴 주행 84초 포함).
- **이 장면들이 드러낸 것 (고치지 않음, KI 로 기록)**: 브레이크로 세운 뒤 멈춰 있을 때 계기판 기어가 **R** 로 표시된다(20·21·22). 키보드의 "서서 브레이크 = 후진" 동작에서 목표 기어가 후진으로 남는 것으로 보인다 — 조작 동작과 얽혀 있어 사람 확인 뒤 판단한다. 후진 중(19)에도 브레이크 입력 때문에 후미등이 밝다. 정지선 과제의 정지선이 화면에서 눈에 띄지 않는다(21 에서 선 표식이 안 보임 — 19 m 앞이라 그런지 표식 자체가 약한지 미확인).
- **미검증**: Windows `win-capture.bat` 22장, 새 장면의 독립 화면 검수.

## WD-037 · 일시정지 메뉴와 게임 끝내기 · 2026-12-23

구현 서브에이전트(opus), 브랜치 `review/WD-037` (`cf7c2f7`).
- 메뉴: 계속하기 / 과제 다시 시작 / 다음 과제 / 조작 방법 / 게임 끝내기(확인 단계). W·S·화살표로 고르고 **Enter 로 결정**(Space 는 결정하지 않는다 — 풀릴 때 핸드브레이크로 새던 결함, CONSULT-036), Esc·P 로 계속. HUD 판 불투명도 상향.
- 확인: Mac 격리 전체 PASS(113개), 공유 체크아웃 빌드 성공, 캡처 22장. Windows 에디터 113개 PASS, 패키지 게임 113개 — **첫 실행은 완료 표식(TEST COMPLETE) 없이 로그가 끝나 FAIL, 같은 패키지로 다시 돌려 PASS**(간헐, 원인 미확인 — 로그는 `Build\Win64-20261223-122827-31166\packaged-game-tests-*.log` 두 개). Windows 캡처 22장은 실행 중이었고 결과를 확인하지 못했다.
- **미검증**: 실제 종료(QuitGame)의 정리 경로(주행 기록 QUIT → END, 종료 코드), 사람의 키보드 조작, 휠로는 메뉴 조작 불가.

## WD-038 · 실제 지도 요청 폭주 차단기 · 2026-12-23

구현 서브에이전트(opus) + 마지막 수정은 CTO, 브랜치 `review/WD-038` (`62239df`). 계기: WD-034 사고(패키지 실행 한 번에 타일셋 로드 7,362회 → Google HTTP 429).
- **원인 경로(플러그인 소스로 확인)**: `ACesium3DTileset::Tick` → `ResolveCreditSystem()` → 출처 표시 BP 가 없으면 `DestroyTileset()` → 같은 틱에 `LoadTileset()`. 프레임마다 한 번씩 되풀이된다.
- **세 겹의 방어**: ① **요청 전 점검** — 타일셋을 만들기 전에 `ACesiumCreditSystem::GetDefaultCreditSystem` 이 되는지 보고, 안 되면 타일셋을 만들지 않는다(요청 0회, 사유 "지도 표시 준비 실패"). ② **차단기** — 로드 시작이 60초 안에 5회 또는 프로세스 합계 20회면 타일셋을 파괴하고 연습 코스로("지도 요청이 되풀이되어 멈춤"). 신호는 둘: `LogCesium` 의 로드 줄 수와, 로그와 무관한 타일셋 세대 관찰. ③ **신호 없음** — 타일셋이 있는데 이 액터가 두 신호를 하나도 못 받으면 멈춘다(로그가 없는 빌드에서도 보호가 꺼진 채 진행하지 않는다).
- 지도 연결 감시(WD-005)는 기본 꺼짐 유지 — 시간 제한은 한도 보호가 아니라 화면 편의이고, 실제 네트워크에서 루트 도착 시간을 잰 뒤 켠다.
- `Scripts/win-map-check.bat`(초안, **Windows 미실행**): 승인 환경변수와 토큰 환경변수가 없으면 거부, 시간 제한, 실행 전후 요청 캐시 삭제, `Scripts/Dev/summarize_map_check.py` 로 로드 횟수·HTTP 상태·신호를 숫자로만 요약(사고 로그에서 7,362회·429 를 FAIL 로 판정하는 것을 확인).
- **확인**: main 과 합쳐 Mac 격리 전체 PASS, 공유 체크아웃 빌드 성공, Windows 에디터·패키지 게임 117개 PASS(`Build\Win64-20261223-131112-6728`).
- **미검증 — 실제 네트워크가 있어야 하는 것 전부**: 실제 타일셋에서 두 신호가 1 이상 나오는지, 실제 반복 상황에서 끊기는지, 타일셋을 파괴하면 나간 요청이 멈추는지, 패키지에서 지도가 끝까지 열리는지. 절차: CEO 가 Cesium ion 한도를 확인한 뒤 `win-map-check.bat` 1회(추정 루트 요청 1회).

## WD-041 · 정지선 표식과 과제 결과 화면 · 2026-12-23

구현 서브에이전트(opus), 브랜치 `review/WD-041` (`9c3b830`). 계기: 독립 화면 검수의 NG — 정지선 과제에서 정지선이 화면에 보이지 않는다(`Saved/Evidence/WD-039/screen-review.md`).
- 새 `AStopLineMarkerActor`: 판정과 같은 값(`StopLineJudge.GetLineS()`)의 위치에 흰 정지선(차가 오는 쪽 가장자리가 판정선), 정지선 문(기둥·붉은 팔각 표지·적백 가로대), 선 앞 50·30·10 m 접근 표지(붉은 띠 3·2·1). 전부 충돌 없음, 정지선 과제에서만 보임.
- 결과 화면: "정지 성공 / 선까지 남은 거리 N m", "실패 · 선을 넘음 / 초과 N m". 세 결과 판(도착·성공·실패)의 구성과 높이 통일, 판 위치를 조금 위로.
- 캡처 24장(23 정지선 접근, 24 같은 상황의 운전석), `SCREEN_REVIEW.md` 갱신.
- **확인**: main 과 합쳐 Mac 격리 118개 PASS, 공유 체크아웃 빌드 성공, Windows 에디터·패키지 게임 118개 PASS(`Build\Win64-20261223-134759-13978`), Windows 캡처 24장(`Saved/Screenshots/WorldDrive/windows-wd041/`). 정지 거리 수치는 전과 같음(19.14/18.77/19.18 m). CTO 가 Mac 캡처 21·23 을 봄.
- **미검증**: 새 장면의 독립 화면 검수, 사람 확인. 노면의 흰 선은 낮은 시점·먼 거리에서 거의 안 보여 문과 접근 표지로 위치를 안다. 실패 화면에서는 선이 차 뒤라 보이지 않는다.

## WD-040 · 그래픽 개편 4차 (CC0 공개 에셋) · 2026-12-23

구현 서브에이전트(fable), 브랜치 `review/WD-040` (`6d4cc95`). 계기: 화면 검수의 총평 "코드로 만든 형태의 한계" + CEO 의 CC0 에셋 내려받기 승인(Poly Haven·ambientCG 두 곳만).
- **내려받은 것**(전부 CC0 1.0, 2026-12-23, 목록 `Art/ThirdParty/MANIFEST.md`): Poly Haven — asphalt_track, gravel_floor_02, concrete_wall_007(2K 텍스처), painted_metal_shutter, corrugated_iron_03(1K 텍스처), searsia_lucida(덤불 7변형), boulder_01, old_tyre(모델). ambientCG — Grass005(2K). 원본 9종 35파일 89.8 MB, 임포트 `Content/ThirdParty` 약 83 MB(LFS). 받았다 뺀 것: shrub_02(앙상해 보여 삭제). 접속한 곳: polyhaven.com 계열과 ambientcg.com(내려받기는 그 사이트의 서버 acg-download.struffelproductions.com 으로 넘어감). 로그인·키·개인 정보 없음.
- **바뀐 것**: 노면 아스팔트·자갈·잔디·방호벽 콘크리트가 PBR 텍스처로(차선·연석을 그리는 구조와 충돌·마찰은 그대로), 피트 건물(거푸집 콘크리트·셔터·난간·골함석 지붕)과 관중석(3색 좌석·난간·보), 둔덕과 안쪽의 덤불·관목·바위, 곡선 바깥 타이어 방벽.
- **품질 변수 추가**: `r.WorldDrive.Scenery.PlantDensity`, `TyreWalls`(단 수 0/2/3), `PropShadows`(0/0/1), `PropCullMeters`(200/300/600).
- **확인**: main 과 합쳐 Mac 격리 119개 PASS(주행 수치 불변), 공유 체크아웃 빌드 성공, Mac 패키지 확인 PASS(구현자 실행), Windows 에디터·패키지 게임 119개 PASS(`Build\Win64-20261223-143658-23562`), Windows 캡처 24장에 머티리얼 컴파일 실패 0(`Saved/Screenshots/WorldDrive/windows-wd040-final/`). 패키지 로그: "없는 CC0 에셋 0개(불러온 것 12개), 나무 111그루, 덤불·관목·바위 315개, 타이어 860개(2단), 소품 그림자·거리장 끔, 소품 컬 거리 300 m".
- **RX 590 실측**(같은 방법): 첫 판은 Medium 19.2 ms 로 예산 초과 → 소품 그림자 분리·타이어 2단·컬 거리 뒤 **Low 11.8 / Medium 18.3(약 55 fps) / High 39.6 ms**. 3차 때 Medium 17.0.
- **미검증**: 독립 화면 검수(이번 최종 캡처), 300 m 컬에서 덤불·타이어가 튀어나와 보이는지(움직이는 화면), 주행 중 프레임, 실제 지도 모드(장식을 만들지 않으므로 영향 없어야 함 — 코드로만 확인), 사람 확인.

- **WD-040 추가 (2026-12-23 오후)**: 최종 Windows 캡처의 독립 화면 검수(`Saved/Evidence/WD-040/screen-review.md`)가 주행 장면의 가로 줄 번짐·색 깨짐을 NG 로 냈다. 같은 빌드로 다시 찍은 세 번(단독 1, 전체 2)은 깨끗 — 새 빌드 직후 첫 실행에서만 난 것으로 보고 KNOWN_ISSUES 에 기록, 캡처 절차를 "두 번 찍어 두 번째를 검수" 로 바꿨다. 그 밖의 지적: 노면의 흰 정지선이 가늘어 문과 접근 표지에 기댄다, 차량 후드의 각짐·검은 유리, 관중석 계단과 큰 벽면의 단조로움은 그대로. 총평 "90년대 인상은 사라졌고 한 곳의 서킷이라는 장소감이 늘었다".

## 실제 지도 재확인 · 2026-12-23 오후 (WD-034·038 의 미검증 해소)

CEO 지시로 CTO 가 Cesium ion 사용량 화면을 직접 확인(브라우저에 로그인된 계정)하고, 패키지 게임으로 실제 지도를 다시 열었다.
- **한도**: 12월 Google Photorealistic 3D Tiles 사용은 **16세션**(12/21 7, 12/23 9 — 확인 시점). 월 한도(문서 기준 1,000)는 소진되지 않았다. 사고 때의 7,362회 로드는 세션 수로는 거의 세지 않았고, HTTP 429 는 짧은 시간에 몰린 요청에 대한 **일시 제한**이었다(몇 시간 뒤 풀려 있었다. 언제 풀렸는지는 모른다 — 사용량 화면에 제한 상태나 재충전 시각 표시는 없다. 세션 집계는 달 단위로 보인다).
- **패키지 게임에서 실제 지도가 처음으로 끝까지 열렸다**(`Scripts\win-map-check.bat`, 패키지 `Build\Win64-20261223-143658-23562`, 토큰은 환경변수로만): 월드 소스 CesiumIonGoogleTiles, 타일셋 로드 시작 1회, 루트 타일셋 도착 1.0초, 차단기 신호 로그 줄 1·세대 1, 실패 없음, `RESULT: PASS`. → WD-034(패키지에서 지도가 열리는가)와 WD-038(실제 타일셋에서 두 신호가 나오는가)의 미검증이 풀렸다. 실행 뒤 토큰이 섞일 수 있는 로그와 요청 캐시는 지웠다. 이 스크립트는 이제 Windows 에서 한 번 실행됐다.
- **새 그래픽에서의 실제 지도 화면**(에디터 `-game`, 창 없는 렌더링, 캡처 2장 `Saved/Screenshots/WorldDrive/windows-map-20261223-new/`): 맵 표시 "실제 지도 · 산타모니카 Ocean Ave", 새 계기판, 출처 표시(왼쪽 아래 Cesium·Google, 오른쪽 위 OSM·USGS) 확인. 사진측량 타일은 여전히 길 높이에서 건물·나무가 뭉개져 보이고, 낮은 태양 때문에 오른쪽 건물 덩어리가 짙은 파랑으로 그늘진다. **위 가운데 루트 안내 판의 오른쪽 끝이 오른쪽 위 출처 표시("도로: © OpenStreetMap …")의 첫 글자에 닿는다 — 출처 표시를 가리면 안 되므로 고쳐야 한다.**
- 사용한 세션: 2 (패키지 확인 1, 캡처 1). 아직 안 한 것: 실제 지도 주행 중 프레임, 일부러 깨뜨린 패키지로 차단기가 끊는지, 사람 주행.

## WD-042 · 다운타운 블록 도로 데이터와 도로망 v2 · 2026-12-23

구현 서브에이전트(opus, `09a3c45`). 계기: CEO "한 길에서만 왔다갔다" — 1단계 데이터로는 블록을 한 바퀴 도는 길이 없었다. CEO 승인: OSM 질의 1회 + USGS 고도 조회 약 1,200회.
- **실제로 보낸 요청**: Overpass(`overpass-api.de`) **2회**(304,528 바이트 — 첫 요청은 파이썬 기본 User-Agent 라 HTTP 406 으로 데이터 없이 거부됐고, 일반 User-Agent 로 한 번 다시 보내 성공. **승인은 1회였다 — CEO 에게 보고**), USGS EPQS(`epqs.nationalmap.gov`) **526회**(성공 390여 점, 실패 129 — 서버가 느리고 504 가 많았다. 상한 1,300 안). 그 밖의 외부 요청·키·로그인·개인 정보 없음.
- **범위**: bbox 34.0100, -118.5030, 34.0220, -118.4890. 원본 `Data/Roads/santa_monica_downtown_osm.json`, 고도 `usgs_3dep_elevation_cache_downtown.json`(기존 캐시 파일은 바이트 불변). ODbL 고지 갱신.
- **도로망** `Content/WorldData/Roads/santa_monica_network.json`(v2): 노드 124, 엣지 132, 총 9,460.8 m(1단계 6,253 m), **독립 고리 9개**(1단계 1개), 고립 조각 0, 강연결 요소 15(최대 106/124 노드), 교차로 겹침 턱 추정 최대 0.423 m, 고도 누락 0.
- **한 바퀴 후보**(일방통행 준수, Ocean Ave 출발·복귀, 회전 4번): Ocean → Wilshire → 2nd → Broadway 1,510 m / Ocean → Arizona → 2nd → Colorado 1,494 m / Ocean → Santa Monica Blvd → 4th → Wilshire 1,582 m.
- **교차로 통계**(2단계 설계 입력): 36곳(3갈래 23, 4갈래 12, 6갈래 1), 교차각 75° 이상 29곳·45° 미만 2곳, 30 m 안에 붙은 쌍 6개(Ocean Ave 의 분리 차로·램프 — 패드 병합 규칙 필요), 신호 18·없음 5·모름 13, 일방통행 엣지 24/132, 고가·터널 없음(I-10 터널 제외), 경사 15% 초과 1엣지. 폭은 전부 추정(차로 수 × 3.5 m).
- **확인(CTO 가 네트워크를 막고 재실행)**: `build_road_network.py --check` 일치, `test_road_network.py` 통과, 기존 `ocean_ave_roads.json`·원본·고도 캐시 불변.
- **미검증**: 런타임 주행(2단계가 없다 — 교차로 턱은 추정), OSM 신호 태그의 정확성, 폭.

## WD-044 · 도로망 2단계 ① 주행면 데이터 계약 + 난제 교차로 여섯 형태 · 2026-12-23

- **구현**(서브에이전트, 파이썬만 — C++·게임 설정 불변): `Scripts/Data/road_surface.py`(생성·기하 검사·SVG), `build_road_surface.py`, `compare_surface_v1.py`, `scan_report.py`, `test_road_surface.py`, 고정 표본 `Data/Roads/SurfaceCases/*.json` 7개(ODbL), `docs/ROAD_NETWORK_PLAN.md` 8장(형식 `worlddrive-road-surface-v1`: 원점 기준 ENU 정수 mm, 언리얼 변환 `X=east/10, Y=-north/10, Z=up/10` cm, 정점·삼각형·면 종류·군집·경계 엣지·품질 요약).
- **CTO 재실행**(네트워크 차단 `sandbox-exec -f Scripts/Dev/nonet.sb`): `test_road_surface.py` 19개 통과, `test_road_network.py` 19개 통과, `build_road_surface.py --check` 7개 모두 "같음"(결정적), 기존 산출물 SHA-256 불변. 증거 `Saved/Evidence/WD-044/`(SVG 7장 — CTO 가 ③⑤-b 를 봄: 한 장으로 이어진 면).
- **여섯 형태**: 구멍·겹침·T 접합·중복 정점·퇴화 0. 바퀴선 5 cm 단차 최대 9.4 mm(④), 1 m 경사 변화 최대 4.9%p(③, 기준 5%p 바로 아래). 목표 미달(거부선 안): 최소 내각 5° 미만 4개(최소 2.44°), ⑥ 횡단 경사 3.7%. 노드별 예외 규칙 0.
- **v1 대비 Ocean Ave**: 중심선 표본 442개 중 높이 불일치 6개(최대 13 mm), 폭 불일치 0. 새 면과의 높이 차 — 일반 띠 최대 15.1 mm, 전이 최대 86 mm, 교차로 내부 최대 68 mm. **자문 기준(일반 5 mm·교차로 20 mm) 미달** — 평면이 종단 곡률을 편다. 교차 도로 쪽 코어는 DEM 에서 최대 0.39 m. → D-17 로 높이 모델을 바꾼다(WD-045).
- **전체 훑기(참고)**: 군집 77개 중 72 통과·5 실패(Seaside Terrace 경사 99% DEM 의심 / Moomat Ahiko 구멍 있는 군집 / 폭 전환 이음 최소 내각 1.06° / 4th·Colorado 법선 3.05° / 바퀴선 접지 누락 10표본) — WD-045 의 일.
- **미검증**: UE 안의 전부(충돌 쿠킹·바퀴 쿼리·주행·성능), 좌표 변환식과 Cesium `GeoToUnreal` 의 수치 일치, 추정 폭이 실제 노면과 맞는지, 기준 수치의 주행 적절성, Windows 에서 도구 실행.
- 상태: **DONE** (도구·데이터·문서뿐 — CTO 승인, CR 기록).

## WD-043 · 출처 표시를 가리지 않는 HUD 배치 + 정지선 가시성 · 2026-12-23

- **구현**(서브에이전트, 커밋 `5797cbd`·`abb8460`·`4f01740`): 출처 표시와 위 가운데 열을 화면 폭 전체의 세로 상자 하나에 넣어 같은 프레임의 측정으로 위아래를 나눈다(출처 유무는 그 프레임의 `DataAttribution`, 측정 전에는 보수적 크기). 배치를 `NativeTick` 에서도 갱신(일시정지 중 창 크기 변경). 실제 지도에서는 키캡·계기를 크레딧 줄 위로(아래 62 단위). 줄바꿈 폭이 바뀐 프레임에는 두 띠를 그 자리에서 다시 잰다 + 키캡 판 경계 자르기. 정지선 흰 선 60 → 90 cm(판정선 쪽 가장자리 불변), 약한 발광, 앞뒤 어두운 띠. 캡처 장면 `25_attribution_layout`(시험 전용 주입은 `WITH_DEV_AUTOMATION_TESTS` 헤더), `SCREEN_REVIEW.md` V30.
- **시험**: 새 `WorldDrive.UI.HUD.LayoutNoOverlap` — 실제 위젯 트리를 게임과 같은 순서로 프레임을 돌려 131건 검사(화면 9종, 장면 6종, 수렴·새 HUD 첫 프레임·출처 없음→있음·일시정지 중 크기 변경·축소 직후 첫 프레임, 키캡 자식 전부). 고치기 전 코드에서 각 묶음이 실패함을 확인.
- **검증(최종본 `9616013`)**: Mac 격리 120개 PASS, 공유 체크아웃 `mac-build.sh` 성공, Windows 에디터 120·패키지 게임 120 PASS(`Win64-20261223-192703-14828`), Windows 캡처 두 번(두 번째 `20261223-193510-26091-offline` — CTO 가 24·25 확인: 번짐 없음, 출처 표시 온전). 사본 `Saved/Screenshots/WorldDrive/windows-wd043/`.
- **독립 리뷰 CONSULT-040**: 1차 반려(CR-043-01 출처가 처음 뜨는 프레임에 옛 배치) → 2차 반려(CR-043-02 창을 좁힌 첫 프레임에 키캡 줄이 크레딧 영역으로) → 3차 APPROVE(P0·P1 0).
- **독립 화면 검수**(sonnet, Mac 25장 + Windows 4장): 출처 표시·HUD 겹침 전부 OK(출처 글자와 판 사이 약 10 px). **정지선은 약 19 m 안에서만 뚜렷하고 44~50 m 에서는 1 px 안팎** — 90 cm 선을 눈높이 1.2 m 에서 44 m 밖으로 보면 720p 에서 1 px 이 안 되는 기하 한계. 먼 거리는 문·표지가 맡는다(한계로 둠). 출처 글자가 작고 옅다는 지적(경미).
- **미검증**: 실제 지도 화면에서의 확인(다음 실제 지도 실행 때), Cesium·Google 크레딧의 실제 크기(추정 띠 45 단위 — TD-39), 사람이 본 화면.
- 상태: **DONE**.

## WD-045 · 도로망 2단계 ② 전체 오프라인 주행면 생성기 · 2026-12-23

- **구현**(서브에이전트, 파이썬만. 커밋 `222f8c9`…`61cd55b`): 통과 도로 높이 모델(D-17 — 등급 → 폭 → 곧음으로 판정, `legacy_role` 미사용), 전체 훑기 실패 5건을 일반 규칙으로(경사 20% 초과 엣지 제외 / 구멍 있는 군집의 삼각분할 / 폭 전환 / 범위 끝의 짧은 갈래에서 전이 자르기 / 자른 끝의 검사 처리), 전체 면 `Content/WorldData/Roads/santa_monica_surface.json`(431 KB, 정점 6,212·삼각형 7,228·군집 77), 연결 검증 `road_surface_connect.py`, 표본 7개 재생성, `docs/ROAD_NETWORK_PLAN.md` 9장. 형식에 더한 필드: `junction_groups[].through`·`.holes`·`.planes[].role`, `width_tapers`, `excluded_edges`(객체 배열), `coverage.kind`, `generator_version` 2.
- **CTO 재실행**(네트워크 차단): `test_road_surface.py` 30개·`test_road_network.py` 19개 통과, `--check` 8개 같은 바이트, 기존 산출물 SHA-256 불변. 전체 평면도 SVG 확인(`Saved/Evidence/WD-045/network_plan.svg`).
- **결과**: 미피복·겹침·T 접합·중복·퇴화 0. 바퀴선 경로 198개(뺀 7쌍은 사유 기록) 누락 0, 5 cm 높이 차 8.5 mm, 경사 변화 4.6%p. 연결 성분 1, 고리 8개 표본 누락 0. 제외 엣지 하나(Seaside Terrace 144 m, 27.1% — 막다른 길). 통과 도로 중심선 vs DEM 코어 안 최대 5.3 mm.
- **D-18 횡단 기울기 상한 1%**(3% 에서 변경): UE 실측(WD-046 담당, 약 38 km/h 직진 관통 3회씩) — 표본 ③ 노면 법선 속도 최대 0%/1%/2%/3% = 5.0 / 10.2 / 17.7 / 25.5 cm/s, ⑤-b 1.7 / 7.4 / 14.3 / 21.9(v1 직선 기준선 2.4~7.5, 주행 시험 한계 22.5). 1% 에서: 통과 갈래 전이 DEM 편차 최대 11.3 mm, 교차 도로 코어 36 / 147 / 351 mm(중앙/95%/최대), 전이 오버슈트 23 mm, v1 대비 최대 전이 142·교차로 166 mm.
- **남은 목표 미달**(거부선 안): 최소 내각 3.62°(목표 5°), 법선 변화 2.64°(목표 2°), 횡단 경사 교차로 4.5%(교차 갈래 방향에서 본 값). 폭 전환 26곳 중 10곳은 계단. 분리 차로의 짧은 연결 44·93 mm.
- **독립 리뷰 CONSULT-042**: 1차 CHANGES_REQUESTED(바퀴선 검사가 실제 진입 경로를 빠뜨림 / 전이 편차 보고 범위 불완전 / `excluded_edges` 계약 — WD-046 에서) → 2차 APPROVE. 자문은 3% 유지를 권했고 CTO 가 실측으로 1% 를 골랐다(D-18).
- **WD-047 인계**(문서 9.9): 전이를 길게(20 → 40 m) 해 뒤틀림을 줄이고 상한을 다시 올려 보기, 폭 전환 못 한 10곳의 바깥 차로, 빠졌던 진입 방향의 실제 주행, Seaside Terrace 입구에서의 복귀, 분리 차도 짧은 연결.
- **미검증**: UE 안의 전체 면(쿠킹·주행·성능 — WD-046·047), Google 화면 노면과의 정합, 추정 폭, Windows 에서 파이썬 도구 실행.
- 상태: **DONE**.

## WD-046 · 도로망 2단계 ③ 새 주행면 런타임(로더·옵션·충돌·위치 검색·복귀) · 2026-12-23

- **구현**(서브에이전트, 최종 `430adbd`): `Source/WorldDriveRoad/` 의 `RoadSurfaceData`(로더 — 형식·좌표·개수 상한·퇴화·경계 정합·그래프 SHA-256·흡수 엣지 무결성, 파싱 전 깊이·값 수 훑기, 실패 시 v1 로 떨어지지 않고 `RoadSurfaceFailed` 로 연습 코스), `RoadSurfaceIndex`(5 m 격자 위치 검색, 방향 있는 도달성으로 복귀 지점 선택, 자원 예산), `RoadNetworkSurfaceActor`(ProceduralMesh 복합 충돌, `CreateMeshSection` 한 번, 보이지 않음), `OffRoadRecovery` 의 새 면 갈래(v1 갈래 불변), GameMode 옵션 `?RoadSurface=`·`[WorldDrive.World] RoadSurface=`(기본 꺼짐 = v1), 검증된 시작 자세, 재스폰. 새 면에서는 루트·과제·기록 없음(자유 주행만). 표본 스테이징, 도로 JSON `eol=lf`. 문서 `docs/ROAD_NETWORK_PLAN.md` 10장, `ARCHITECTURE.md`.
- **시험 16개 추가**(합계 136): `WorldDrive.Road.Surface.{LoadSamples, RejectBroken, Selection, IndexAndRecovery, RecoveryLogic, IndexBudget, IndexBoundaries, RecoveryConnectivity, FullNetwork}`, `WorldDrive.Functional.Surface.{Collision, GameModeIsolation, DriveCross, DriveSixway, FullNetwork, DriveOceanAveNetwork}`, `WorldDrive.World.Cesium.SurfaceTransform`.
- **검증(최종본)**: Mac 격리 136개 PASS, 공유 체크아웃 `mac-build.sh` 성공, **Mac 패키지 확인 PASS**(패키지 게임 136개), **Windows 에디터·패키지 게임 136개 PASS**(`Win64-20261223-202642-26535`). Windows 패키지를 월드 소스 지정 없이 실행: 시작 로그 "월드 소스=OfflineTestTrack(토큰 없음)", "주행면=v1 (기본)" — 기본 동작 불변.
- **실측**: 좌표식 vs Cesium `GeoToUnreal` 최대 0.040 mm(±5 km). 전체 면(삼각형 7,228) 읽기·검증 21 ms, 색인 2 ms, 충돌 등록 4 ms, 시작 자세까지 28 ms(Mac). 실제 차량 약 38 km/h 직진 관통 — ① 법선 속도 6.2 cm/s, ③ 10.2 cm/s(한계 21.2), 전체 면 Ocean Ave 463 m·이음 6곳 8.1 cm/s·높이 범위 0.7 cm·미접지 0틱(v1 직선 기준선 7.5 cm/s·1.3 cm). 전체 면 복귀 질의 2,838건 전부 자리 찾음.
- **독립 리뷰 CONSULT-041**: 4회 — 반려(P1 5) → 반려(P1 3) → 반려(P1 2, 손상·조작 파일 방어) → APPROVE(P0·P1 0).
- **미검증**: 실제 지도에서 `?RoadSurface=santa_monica_surface` 로 시작하는 갈래의 실제 실행(지도 요청이 나감 — 함수 단위 시험만), 회전·다른 속도·바깥 차로, 한 바퀴 고리 주행(WD-047), 표본 ②④⑤⑥의 차량 관통, 화면(Google 타일)과의 정합, 사람 주행, Shipping.
- **남긴 것**(TD-40): 복귀가 계속 실패할 때의 탈출, 되풀이 복귀의 시작 자세 제외 반경, `excluded_edges[].ends` 미사용, 공유 변 위 영역 판정이 입력 순서를 따름, 주행 기준선의 흔들림(2.4~9.6 cm/s), 패키지 스크립트가 표본·고지 파일 존재를 확인하지 않음.
- 상태: **DONE**.

## WD-049 · 실제 지도 화면 프리셋 + 실제 지도 실행 스크립트 + 안내문 · 2026-12-23

- **구현**(서브에이전트, 커밋 `c6dc890`·`5d2022b`·`6ffe9da`): (A) `Source/WorldDrive/…/WorldDriveMapLook.*` — 실제 지도 시작이 성공했을 때만 조명·후처리를 바꾸는 프리셋(`[WorldDrive.MapLook]`, **전부 제안값**: 태양 고도 13 → 26°, 세기 8 → 6 lux, 그림자 진하기 1 → 0.5, 스카이라이트 2.2 → 3.0, 노출 0.2 → 0.3, 안개 0.006 → 0.015, 대비 1.05 → 0.95, 채도 1.10 → 1.0), 연습 코스로 대체되면 스냅숏으로 복원, 콘솔 `WorldDrive.MapLook on|off`. 캡처 장면 `29_map_look_preset`. (B) `Scripts/win-play-map.bat` + `Scripts/Dev/play_map.py`: 저장소 `Config\Secrets.ini` 의 토큰을 게임 프로세스 환경에만 넣어 패키지를 창 모드로 띄움(`map`/`network`/`offline`), 실제 지도 전 Y/N 확인, 결과 구분과 종료 코드, 공유용 `share\` 폴더(토큰이 들어갈 수 있는 `play.log` 는 빼고). **패키지 안전 표식 `worlddrive-map-safe.txt`**(`win-package.bat` 이 씀) — 표식이 없거나 낮은 패키지는 토큰을 읽기 전에 거부(`win-map-check.bat` 도 같은 검사, 검사가 명시적으로 통과를 돌려줄 때만 진행). `collect-feedback.bat` 이 실제 지도 실행의 게임 로그를 zip 에서 뺌. `mac-play.sh network`. (C) `Packaging/README_PLAY.txt`·`docs/FIRST_DRIVE.md`.
- **검증**: Mac 격리 139개 PASS, 공유 빌드 성공, Mac 패키지 확인 PASS, Windows 에디터·패키지 게임 139개 PASS, Windows 캡처 두 번 PASS(`5d2022b` 기준 — 이후 `6ffe9da` 는 스크립트만). `test_play_map.py` 24개. **Windows 에서 직접 확인(CTO)**: 최종본으로 패키징 → 새 패키지 `Win64-20261223-225213-22674` 에 표식 생성 / 표식 없는 옛 패키지(12월 22일 판 포함)는 `win-play-map.bat map`·`win-map-check.bat`·`check-package` 모두 거부하고 게임이 뜨지 않음 / 새 패키지는 map·network 통과. 가짜 토큰 값으로 거부 순서만 확인했고 지도 요청은 0회.
- **독립 리뷰 CONSULT-043**: 3회 — 반려(구형 패키지에 토큰 전달 가능 / 로그 공유 안내가 KI-40 과 불일치 / 실패를 성공 종료로) → 반려(점검 스크립트가 검사 프로세스 비정상 종료 시 통과) → APPROVE.
- **독립 화면 검수**(sonnet): 연습 코스 01·02·11·12·05·25 전후 동일(눈으로), 29 는 그림자가 옅고 깨짐 없음. 그늘 면이 여전히 푸르게 보여 실제 타일에서의 효과는 불확실.
- **미검증**: 실제 지도에서의 프리셋 효과 전부(다음 실제 지도 실행 때 `WorldDrive.MapLook off/on` 으로 전후 비교), `win-play-map.bat` 의 **창 모드 실행**(SSH 세션에는 화면이 없어 D3D12 뷰포트 생성에서 종료 코드 3 — 스크립트는 "비정상 종료" 로 정확히 보고함. 모니터 앞에서 사람이 확인해야 한다), 사람이 본 화면.
- 상태: **DONE**.

## WD-047 · 도로망 2단계 ④ 새 주행면의 UE 통합 검증 · 2026-12-24

- **구현**(서브에이전트, 최종 `2e3709c`): 시험 전용 경로 추종 운전자(`Source/WorldDrive/Private/Tests/SurfaceRouteDriver.h`·`SurfaceDriveSession.h` — 가짜 핸들 장치로 정상 입력 경로만 사용, 물리 우회 없음), 통합 시험 `WorldDrive.Functional.Surface.Integration.{JunctionTraces, Loops, Junctions, WidthSteps, EndsAndRecovery, Performance}`, 경로 목록 `Data/Roads/SurfaceCases/Routes/santa_monica_routes.json`(생성기에서 뽑은 198 경로·고리 8·폭 계단 10)과 도구 `Scripts/Data/export_surface_routes.py`. **게임 코드**: `OffRoadRecovery` 에 가장자리 걸림 복귀(새 주행면에서만 — 바퀴 뜸 + 가장자리 1.5 m 안 + 0.5 m/s 미만 3초. 수치는 사람 확인 전 초기값), CSV 프로파일러 항목. 문서 `docs/ROAD_NETWORK_PLAN.md` 11장.
- **결과(자동 운전, 목표 40 km/h)**: 고리 8개를 30·60·120 fps 에서 모두 완주, 도로 이탈 복귀 0회, 네 바퀴 뜸 0, 바퀴 하나 미접지 0. 직선 노면 법선 속도 최대 19.9 / 16.6 / 15.9 cm/s(v1 직선 기준선 2.3), 회전 구간 최대 21.1(120 fps, 상한 22.5). 교차로: 트레이스 198 경로 누락 0(생성기 수치와 일치), 차량 관통 대표 79개 + 전체 방향 396 중 324 완주(뺀 것: 120° 초과 18, 일방통행 역방향 50, 차로를 지키며 돌 수 없음 4). 끝 34곳 + Seaside 입구 2 = 36/36 복귀. 복귀 질의 141,140건 실패 0.
- **찾은 결함**: ① 차가 가장자리에 걸쳐 멈추면 자동 복귀가 영영 안 일어남 → 걸림 복귀로 고침. ② **폭 계단 8곳·갈림 2곳에서 바깥 차로를 그대로 가면 면 밖으로 떨어짐**(복귀는 됨) → 기본 전환을 막는 결함, WD-050(생성기 폭 전환). ③ 기준선 흔들림(TD-40)의 원인: 키보드식 켜고 끄는 입력(연속 입력 운전자로는 항상 2.4).
- **전이 길이 실험**(측정만): 횡단 기울기 3% 는 전이를 40 m 로 늘려도 1%/20 m 수준을 못 되찾는다 → **D-18(1%) 유지, 전이 30 m 는 채택하지 않음**("짧은 몸통" 규칙과 사람 주행이 먼저).
- **성능(Mac, -nullrhi)**: 전체 면 읽기부터 시작 자세까지 27~32 ms(예산 500), 주행 중 위치 검색 P95 0.33~0.58 µs, 색인 메모리 0.54 MB. GPU 프레임은 미측정.
- **검증(최종본 main + `2e3709c`)**: Mac 격리 145개 PASS, 공유 빌드 성공, Windows 에디터·패키지 게임 145개 PASS(`Win64-20261223-233230-29571`). Mac 패키지 확인은 직전판 `2f551d5` 에서 PASS(그 뒤 변경은 시험·도구·문서). 30·120 fps 와 전체 관통(`WDExtended.Surface.AllJunctionDrives`)은 구현자가 worktree 에서 PASS — 주행면·복귀·차량 값을 바꾸는 지시서의 필수 실행으로 문서에 명령을 적음.
- **독립 검토 CONSULT-045**(Codex 한도 → Fable 5.2): 1차 CHANGES_REQUESTED(승차감 목표 미달이 실패가 아님) → 2차 APPROVE(조건이던 Windows·패키지 실행은 CTO 가 충족).
- **미검증**: 실제 지도 위 정합, 사람 주행, 20·60 km/h·가감속 통과, 차로 조합 전부, 후진·유턴, GPU 프레임. 걸림 복귀의 3초·입력 무관은 사람 확인 항목.
- 상태: **DONE**. 도로망 2단계(WD-044~047) 완료 — 기본 전환은 PRODUCT-003 조건(WD-050·실제 지도 캡처·WD-048)이 찬 뒤.

## WD-048 · 도로망 위 안내와 한 바퀴 과제 · 2026-12-24

- **구현**(서브에이전트, 최종 `609ee1b`): `Source/WorldDriveRoad/…/RoadGuide.*`(길 이름·8방위, 진행 방향으로 갈 수 있는 가장 먼 길이 100 m 미만이면 끝 경고, 회전 안내 문구, 과제 정의 로드·검증), 과제 정의 `Content/WorldData/Roads/santa_monica_drills.json`(한 바퀴 A: Ocean Ave → Wilshire Blvd → 2nd St → Broadway → Ocean Ave, 엣지 18개, 일방통행 0, 게임 루트 선 1,483.8 m, 체크포인트 8), GameMode(새 면이면 맵 표시줄 "실제 지도 · 산타모니카 다운타운 블록", 과제 [한 바퀴, 자유 주행] 전환, 복귀 안내, 이 과제에 한해 기록 — 도착 상태일 때만·값은 루트에서·키 `downtown.loop.a#c8-…`), HUD(맵 표시 둘째 줄, 안내 한 줄의 우선순위: 끝 경고 → 반대 방향 → 경로 이탈 → 회전 안내), 설정 `[WorldDrive.Guidance]`(**전부 제안값**: 끝 경고 100 m, 회전 안내 300 m 앞 등), 캡처 장면 26~28, 안내문(`Packaging/README_PLAY.txt`·`docs/FIRST_DRIVE.md`), 문서 `docs/ROAD_NETWORK_PLAN.md` 12장. v1·연습 코스의 동작과 화면은 불변. 도로 데이터를 지도로 그리지 않는다(글자 한 줄).
- **실제 차량 완주**(WD-047 의 자동 운전자, `WorldDrive.Functional.Guide.LoopFullDrive`): 30·60·120 fps 모두 도착·체크포인트 8/8, 150.8초·평균 35.4 km/h(60 fps), 달리는 동안 무효·복귀·전복 0, 기준 경로 이탈 최대 16~20 cm. 회전 안내가 네 곳(Wilshire Blvd·2nd St·Broadway·Ocean Ave 우회전)에서 차례로 나오고 결승선 안내로 끝남. 기록 "첫 기록 150.8초".
- **검증(최종본 main + `609ee1b`)**: Mac 격리 158개 PASS, 공유 빌드 성공, Mac 패키지 확인 PASS, Windows 에디터 158개 PASS, Windows 패키지 게임 **3회 중 2회 158개 PASS·1회는 마지막 시험의 로그가 "시작" 줄에서 끊겨 FAIL**(실패한 시험 0, 완료 표식 없음 — TD-37 의 간헐 현상 재발, 원인 미확인), Windows 캡처 두 번 PASS(`Saved/Screenshots/WorldDrive/windows-wd048/` — CTO 가 27 확인).
- **독립 검토 CONSULT-044**: 1차(GPT) CHANGES_REQUESTED — P1 넷(설정 구역이 밀려 지도 요청 차단기 키 네 개가 엉뚱한 구역에 / 출발선 왕복으로 완주·기록 / 과제 id 소유 범위 / 끝 경고가 가려짐) + Windows 에서 시험 1건 실패(부동소수 비교 추정). 2차(Fable 5.2 — CEO 지시로 GPT 호출 중단) APPROVE. 그 뒤 더해진 것(WD-047 병합·완주 시험)은 시험 코드와 문서뿐이라 CTO 가 재검증으로 승인.
- **독립 화면 검수**(sonnet, 직전판): 26·27·28 과 기존 장면 회귀 모두 OK. 지적: "한 바퀴 A" 의 A 가 무엇인지 모를 수 있다, 길 이름이 왼쪽 위 작은 글씨라 시선이 늦게 간다(사람 확인 항목).
- **미검증**: 실제 지도 화면(건물과 글자 대비, 크레딧과의 실제 겹침, 체크포인트 기둥), 사람 주행(안내 거리·문구·판정은 제안값), 캡처 28 은 차를 옮겨 만든 도착 화면(실제 완주는 위 시험이 확인).
- **남긴 것**(TD-41): 끝 경고 탐색에 방문 집합·총 예산 없음(도로망을 넓히기 전에), 교차로 안·면 밖에서 길 이름·끝 경고가 직전 값으로 남음, 체크포인트를 놓친 뒤에도 회전 안내가 나옴, 기록 자격이 투영 진행거리만 봄, 과제 정의가 손으로 쓴 파일이라 그래프를 다시 만들면 과제가 안 걸림.
- 상태: **DONE**.

## 실제 지도에서 새 주행면 첫 실행 · 2026-12-24 01시 (WD-046·048·049 의 미검증 일부 해소)

- **무엇을**: Windows 에디터(`-game -RenderOffscreen`)로 `/Game/Maps/TestTrack?RoadSurface=santa_monica_surface` 를 실제 지도(Cesium ion → Google 3D Tiles)로 한 번 열어 `WorldDrive.Capture` 를 돌렸다(CEO 가 승인한 Windows 실제 지도 실행 범위. main `9f402fe` 의 게임 코드). 시작 감시 120초.
- **결과**: 에디터 종료 코드 0. 타일셋 로드 줄 2, HTTP 429 0, 접근 위반 표식 0, 차단기 신호 1·1, 루트 타일셋 도착 1.3초, 타일 로드 완료 10초. 시작 로그 — "월드 소스=CesiumIonGoogleTiles", "주행면=새 주행면 … santa_monica_surface.json", "새 주행면 생성: 정점 6212, 삼각형 7228 … 충돌 등록 12.5 ms, 전체 18.7 ms"(Windows 실측), "새 주행면 과제: downtown.loop.a … (충돌 지지 확인됨)", "맵 표시: 실제 지도 · 산타모니카 다운타운 블록", "실제 지도 화면 프리셋: 적용". **Google 요청: 1세션.**
- **화면**: `Saved/Screenshots/WorldDrive/windows-map-20261224-network/`(추적·운전석 2장 + 토큰 없는 로그 줄 `safe-lines.txt`. 원본 로그는 토큰이 들어갈 수 있어 그 PC 에서 지웠다). CTO 가 본 것: 차가 Ocean Ave 차도 위, 왼쪽 위 "Ocean Ave · 북서", 위 가운데 한 바퀴 과제 대기 문구, 오른쪽 위 출처 표시와 왼쪽 아래 Cesium·Google 크레딧이 온전하고 키캡이 크레딧 위에 있다(WD-043 의 배치가 실제 지도에서 처음 확인됨), 건물이 이전보다 덜 검푸르다. 만든 쪽이 아닌 눈의 검수는 아래 기록.
- **미검증으로 남은 것**: 실제 지도 위에서의 주행(정지 장면 2장뿐), 조명 프리셋의 켬/끔 직접 비교(`WorldDrive.MapLook off`), 다른 구간의 정합(교차로·폭이 달라지는 곳), 프레임.
- **독립 화면 검수**(sonnet, 이전 `windows-map-20261223-new` 대비): 정합 OK — 차가 차도 위·차로 안, 방향이 길과 맞음(이전 v1 은 차선을 걸쳤다). 빛 — 개선(그늘이 검푸른 덩어리 → 창문 격자가 읽히는 청회색)이나 아직 푸른 기가 강하고 대비가 약해 약간 뿌옇다, 차가 타일보다 채도·대비가 높아 따로 논다. HUD·출처 — 겹침 없음(출처 글자와 과제 판 20 px 이상, 키캡과 크레딧 약 10 px), 다만 **오른쪽 위 OSM·USGS 출처 글자가 밝은 건물 위에서 읽기 어렵다**. 차 밑 그림자가 약해 살짝 떠 보인다(프리셋이 그림자 진하기를 0.5 로 낮춘 영향으로 추정). 나무·건물이 뭉개진 조각은 지도 데이터의 한계. → 다음 지시서 WD-051(실제 지도 화면 2차: 출처 글자 가독성·차 밑 그림자·푸른 기).
- **PRODUCT-003 의 기본 전환 조건**: ① 고리 자동 주행 통과(WD-047) ✓ ② 실제 지도 위 새 면 캡처를 만든 쪽이 아닌 눈이 봄 ✓(정합 OK) ③ 화면이 어느 면인지 말하고 v1 로 돌아갈 수 있음(WD-048 표시줄·옵션) ✓. **남은 차단: WD-050**(폭 계단·갈림의 바깥 차로 낙하). WD-050 병합 뒤 기본 전환 지시서를 낸다.

## WD-051 · 실제 지도 화면 2차 (출처 글자 가독성·타일 그림자·그늘의 푸른 기) · 2026-12-24

- **구현**(서브에이전트, `3230691`): (A) 오른쪽 위 출처 표시에 어두운 바탕 판 + 불투명 흰 글자(배치 계산·시험이 판 사각형을 봄, 새 시험 `WorldDrive.UI.HUD.AttributionContrast` — 흰 배경에서 대비 12.4(감마 합성)/5.4(선형), 모두 4.5 이상). (B) 실제 지도 프리셋 동안 타일 부품의 그림자 드리우기 끔(새 부품은 틱마다), 태양 그림자 진하기 1.0, 차 밑 데칼 세기 0.75 → 0.9·깊이 70 → 120 cm(프리셋 안에서만, 겉모습뿐). (C) 프리셋 v2 — 스카이라이트 5500 K, 화이트 밸런스 6500 K, 색 보정 중성, 대비 1.0, 안개 0.012(전부 제안값, `[WorldDrive.MapLook]`). 콘솔 `WorldDrive.MapLook off|on|v1|v2`, 실제 지도 모드의 비교 캡처 `WorldDrive.Capture.MapLookVariants`(`cesium_03_look_off`·`04_look_v1`·`05_look_v2`). 기본 적용은 v2. 연습 코스 화면·동작 불변.
- **검증**: Mac 격리 162개 PASS, 공유 빌드 성공, Windows 에디터·패키지 게임 162개 PASS(`Win64-20261224-013825-20475`), Windows 캡처 두 번 PASS. Mac 패키지 확인은 돌리지 않음(스테이징·모듈 변경 없음 — Windows 패키지 게임 시험으로 갈음).
- **실제 지도 1세션**(Windows 에디터, 새 주행면): 종료 코드 0, 타일셋 로드 줄 2, HTTP 429 0, 접근 위반 0. 시작 로그 "실제 지도 화면 프리셋 v2: 적용 … 타일 그림자 끔". 화면 `Saved/Screenshots/WorldDrive/windows-map-20261224-look/`(5장 + 토큰 없는 로그 줄). **Google 요청: 1세션**(오늘 새벽 합계 2세션).
- **독립 검토 CONSULT-046**(Fable 5.2): APPROVE, P0·P1 없음. P2: 타일 부품 Sweep 이 매 틱 전체 순회(비용 미측정), 데칼 깊이가 위쪽으로도 늘어남, 캡처 분기의 셰이더 대기에 상한 없음. 검토가 의심한 "Google 타일이 원래 그림자를 드리우지 않는다면 효과 없음" 은 화면으로 가려짐 — 끔 화면에는 타일이 땅에 드리운 큰 그림자가 있고 v2 에서 사라졌다.
- **독립 화면 검수**(sonnet, 끔·v1·v2 비교): **v2 를 기본으로 권고**. 그늘의 푸른 기 해소, 타일 이중 그림자 얼룩 해소, 출처 글자 전부 읽힘. **해소 안 됨: 차 밑 접지 그림자**(추적 시점에서 거의 안 보임 — 차가 여전히 살짝 떠 보인다. 끔에서는 타일 그림자 덕에 오히려 더 붙어 보였다). 새로 생긴 것(느낌): 건물 하단이 회갈색으로 탁해짐, 입체감 감소, 그늘 속인데 차만 밝음. 위 가운데 판과 출처 판의 가로 간격이 빠듯해 보인다는 지적(불확실 — 두 판은 세로로 떨어져 있고 배치 시험이 최소 간격을 본다).
- **미검증·남은 것**: 차 밑 그림자(KI-50 — 데칼이 타일에 그려지지 않는 것으로 보임, 원인 미확인), 타일 부품 Sweep 의 프레임 비용, 실제 지도 위 주행 중 화면, 사람이 본 화면(값은 전부 제안값).
- 상태: **DONE**.

## WD-050 · 주행면 생성기 "차로 이음" — 폭 계단·갈림의 바깥 차로 낙하 수정 · 2026-12-24

- **구현**(서브에이전트, 최종 `ad8e30e`): 생성기에 "차로 이음" 규칙 — 모든 합법 직진(135° 이상)에서 넓은 쪽 가장자리를 30 m 유지한 뒤 1:10 으로 좁힌다(짧으면 다음 엣지로, 교차로를 건너서도 이어 감. 갈림은 쐐기 삼각형을 교차로 면에 더함. 넓힘은 차도 가장자리까지 — 갓길 제외. 겹치면 단계를 낮춘다). 새 파이썬 검사 `check_lane_keep`(바깥 차로 바퀴선 1.9 m + 여유 0.3 m, 노드 뒤 30 m). 주행면·표본·경로 목록 재생성(`generator_version` 3, `width_tapers` 에 조각·`fills` 추가 — 런타임은 읽지 않음). UE 통합 시험: 폭 계단 대상 10 → 26곳, **낙하 시험의 주 판정을 "40 m 직선으로 밀고 간다" → "차로를 지키며 길을 따라 30 m" 로**(직선 방식은 참고로 남김), 고정값 갱신. 제품(C++) 코드 변경 없음. 문서 `docs/ROAD_NETWORK_PLAN.md` 13장.
- **결과**: 파이썬 — 바깥 차로 이탈 직진 40 → 0(187개 중). UE — 차로 유지 23/23 면 위·완주(바퀴 여유 최소 45 cm). 직선 40 m 방식의 낙하 8 → 5곳(남은 5곳은 굽은 길이라 직선이 길 밖으로 나가는 것 — 복귀 5/5). 한 바퀴 과제의 기록 키·루트 선·완주 시간 불변.
- **나빠진 것(받아들임)**: 승차감 목표 미달 고정값 — 교차로 대표 3·4·4 → 5·5·5, 전부 8·8·8 → 11·11·10(30·60·120 fps. 폭 계단은 0·1·1 → 0·0·0). 넓힌 4th St 엣지 전이의 법선 속도 최대 20.4~20.6 cm/s(확장 시험, 상한 22.5), 교차로 법선 가속 161 → 169 cm/s²(기준 490). 파이썬 회귀 고정값 4개 상향(교차 갈래 전이 DEM 376.4 → 390.0 mm 등 — 합격 기준 LIMITS 는 불변). 첫 시도(갓길까지 넓힘)는 UE 에서 바퀴 미접지 0.050 s 로 기준에 걸려 버렸다.
- **CTO 판단**: 세계 밖으로 떨어지는 것이 한 엣지의 +2~3 cm/s 보다 나쁘다 — 병합. 더 나은 방법(한쪽만 넓히기 — 런타임이 중심선을 그래프에서 쓰게 해야 함)은 후속 후보.
- **검증(main + `ad8e30e`)**: 파이썬 32개·`--check` 8개 같음(네트워크 차단), Mac 격리 162개 PASS, 공유 빌드 성공, Mac 패키지 확인 PASS, Windows 에디터·패키지 게임 162개 PASS(`Win64-20261224-020821-27241` — 고정값이 Windows 에서도 맞음). 구현자 쪽: 30·120 fps 통합 6/6, `WDExtended` 324/324.
- **독립 검토 CONSULT-047**(Fable 5.2): APPROVE — "기준을 느슨하게 한 곳 없음, 시험이 재던 것을 고친 쪽". 기본 전환 전 조건: 갈림 3곳을 실제 차량으로 차로 유지 주행 + 187 경로를 런타임 색인으로 트레이스(지금 UE 확인은 차수 2 이음 23곳뿐), 넓힌 30 m 구간과 갈림 입구가 실제 지도에서 보도·건물로 얼마나 들어가는지 다른 눈으로, 30 m 뒤 36~48 m 에서 바깥 바퀴가 나가는 자리의 차로가 실제로 끝나는지.
- **미검증**: 실제 지도에서 넓힌 면의 정합, 사람 주행, 갈림의 차로 유지 실제 주행. 증거 일부(`report_after.txt`·`ue_straight_40m_sim.txt`)는 첫 시도의 것(다음 지시서에서 정리).
- 상태: **DONE**.

## WD-052 · 새 주행면을 실제 지도의 기본으로 전환 · 2026-12-24

- **구현**(서브에이전트, 1부 `78a1c41`·2부 `27d50d7`·문서 `b96c175`). **1부(CONSULT-047 의 조건)**: 갈림 4곳을 실제 차량이 바깥 차로를 지키며 통과하는 시험 `…Integration.ForkLaneKeep`, 차로 유지 경로 187개를 런타임 색인·충돌로 트레이스하는 `…Integration.LaneKeepTraces`, WD-050 증거·문서 정리. **2부**: `Config/DefaultGame.ini [WorldDrive.World] RoadSurface=santa_monica_surface`(이 줄을 주석 처리하면 v1), `?RoadSurface=v1`(`legacy`·`oceanave`·빈 값) = 예전 한 길, `default` = 설정의 기본, 시작 로그 "주행면=… (기본 — 설정 …)" / "(URL 옵션 …)". 기본 면의 준비에 실패하면 v1 이 아니라 `RoadSurfaceFailed`(지도 요청 앞에서 멈추고 연습 코스 + 사유). 연습 코스·격리 자동화는 주행면을 만들지 않는다(그대로). 새 시험 `WorldDrive.World.DefaultRoadSurface`. 패키지 검사 `play_map.py check-staged`(주행면·그래프·과제 정의·README(ODbL)·표본·경로 목록이 원본과 같은 바이트, 설정의 기본 면이 실렸는지)를 `mac-package-check.sh`·`win-package.bat` 에 연결, `network_surface_level` 2(차로 이음 뒤의 면 — 그 전 패키지의 `map` 은 토큰을 읽기 전에 거부, `v1` 은 허용). 실행 도구: `win-play-map.bat` 인자 없음/`map`/`network` = 새 도로망, `v1`/`oceanave` = 한 길, `offline` = 연습 코스. `mac-capture.sh cesium`/`cesium-v1`. 안내문·`docs/FIRST_DRIVE.md`·계획 문서 14장.
- **1부 결과**: 갈림 4곳 모두 30·60·120 fps 에서 면 위·복귀 0, 실제 바퀴 중심의 가장자리 여유 최소 59.7 cm. 187 경로 트레이스 표본 216,573, 누락 0, 바깥 바퀴 옆 남은 면 최소 40 cm.
- **검증(main + `b96c175`)**: Mac 격리 165개 PASS, 공유 빌드 성공, **Mac 패키지 확인 PASS**(스테이징 검사 OK, pak 의 기본 주행면 설정 일치, 패키지 게임이 기본으로 새 면을 고름), Windows 에디터·패키지 게임 165개 PASS(`Win64-20261224-030057-4672`, 스테이징 검사 OK, 표식 `network_surface_level=2`). **Windows 패키지를 월드 소스·주행면 지정 없이 실행**: "월드 소스=OfflineTestTrack(토큰 없음)", "주행면=새 주행면 … (기본 — 설정 …) [연습 코스에서는 주행면을 만들지 않습니다]". 구현자 쪽: `Surface.Integration` 8/8 @ 30·120 fps, 파이썬 33, `test_play_map` 42.
- **실제 지도 2세션**(Windows 에디터, CEO 승인 범위): ① 옵션 없이 — "주행면=새 주행면 … 기본 — 설정", "새 주행면 생성: 정점 6202, 삼각형 7175 … 충돌 등록 9.3 ms"(WD-050 의 면), 과제 `downtown.loop.a` 걸림, 주행면 준비가 지도 요청보다 앞, 타일셋 로드 줄 2·HTTP 429 0·접근 위반 0(`Saved/Screenshots/WorldDrive/windows-map-20261224-default/` — CTO 가 01 확인: 다운타운 블록 표시줄·한 바퀴 과제·출처 표시 온전). ② `?RoadSurface=v1` — "주행면=v1 … URL 옵션", 과제 `oceanave.north` 2,124 m(예전 한 길이 살아 있음, `…-v1/`). **오늘 새벽 Google 요청 합계 4세션.**
- **독립 검토 CONSULT-048**(Fable 5.2): APPROVE — 코드에서 필수 수정 없음. 조건(패키지 경로 실행, MSVC)은 위 검증으로 충족.
- **CTO 판단(CONSULT-047 의 남은 조건 하나를 채우지 못한 채 전환)**: "넓힌 30 m 구간과 갈림 입구가 실제 지도에서 보도·건물로 얼마나 들어가는지를 다른 눈으로" 는 **확인하지 못했다** — 지금 캡처 도구는 차를 임의 자리에 놓지 못한다. 그래도 전환한 이유: 넓힘은 몸통 최대 +3.5 m·갈림 입구 +7 m(교차로 면 안)로 한정되고 면은 보이지 않으며 폭 자체가 추정이라 남는 위험은 "차가 보도처럼 보이는 곳 위를 달릴 수 있다" 는 화면상의 그럴듯함이다(떨어지거나 막히는 결함이 아님). 반대로 전환하지 않으면 CEO 의 첫 지적("한 길에서만")이 기본 상태로 남는다. 다음 지시서(WD-053)로 실제 지도 전용 자리 지정 캡처를 만들어 확인한다.
- **미검증**: 넓힌 구간의 실제 지도 정합(위), 실제 지도 위 주행(정지 장면뿐), `win-play-map.bat` 의 창 모드 실행(원격 불가), 사람 주행, 30 m 뒤 36~48 m 에서 바깥 바퀴가 나가는 자리의 차로가 실제로 끝나는지.
- 상태: **DONE**.

## WD-053 · 실제 지도 전용 자리 지정 캡처와 그 결과 · 2026-12-24

- **구현**(서브에이전트, `e59ddf9`·`a00ae87`·`d2d4810` — 시험 코드·도구·문서뿐, 제품 코드 변경 없음): `WorldDrive.Capture.MapSpots`(실제 지도 + 새 주행면에서 `-WDCaptureSpots` 를 줬을 때만. 자리 25곳을 주행면 `width_tapers`·차로 유지 경로·과제 경로에서 런타임에 뽑아 차를 놓고 추적·위에서 본 시점을 찍는다. 화면에 도로 데이터는 그리지 않고 로그에 숫자로), 그림자 진단 캡처(`cesium_shadow_a|b|c`), 오프라인 시험 `Functional.MapSpots.List`·`DryRun`, `mac-capture.sh cesium-spots`, 판정 도구 `Scripts/Dev/check_spot_capture.py`, `SCREEN_REVIEW.md` 7절.
- **검증**: Mac 격리 168개 PASS, 공유 빌드 성공, Windows 빌드·에디터 168개 PASS. (패키지는 제품 코드·스테이징 변경이 없어 다시 돌리지 않음.)
- **실제 지도 1세션**(Windows 에디터): 53장 전부, 타일셋 로드 시작 1회 → 1회(증가 없음), HTTP 429 0, 접근 위반 0. `Saved/Screenshots/WorldDrive/windows-map-20261224-spots/`. **오늘 새벽 Google 요청 합계 5세션.**
- **독립 화면 검수 결과**(`Saved/Evidence/WD-053/screen-review-spots.md`): ① 넓힌 이음에서 **차가 차도 밖으로 나가 보이는 곳 3곳**(자전거 도로·콘크리트 띠, 차 폭 1~2배) ② **넓히지 않은 보통 자리 4곳 중 1곳도 차도 밖** — 넓힘만의 문제가 아니라 폭 추정(차로 수 × 3.5 m)이 실제보다 넓은 곳이 있다 ③ 넓힘이 끝난 뒤 자리 두 곳은 화면에서 길이 끝나 보이지 않는다(차선은 계속되는데 충돌면만 끝남) ④ 갈림 11곳은 차도 위(4곳은 자전거 도로 경계에 걸침) ⑤ 높이: 파묻힌 곳 없음, 모든 자리에서 살짝 떠 보임(틈은 바퀴 지름의 약 1/10~1/5 — 불확실).
- **KI-50(차 밑 그림자)**: 코드·진단 로그로는 타일이 데칼을 받는다(타일 부품 711개 모두 데칼 수신, 머티리얼 DefaultLit·Masked, `r.DBuffer=1`). 원인은 "데칼이 안 그려진다" 가 아니라 **데칼의 닿는 깊이·세기가 모자라고 차가 실제로 조금 떠 있다** 쪽 — 진단 b(깊이 300 cm·세기 1.0)에서 그림자가 보이고 가장 붙어 보였다.
- **D-19 에 대한 영향(CTO)**: 전환 때 "화면상의 그럴듯함 문제" 로 본 것이 실제로 있다 — 바깥 차로를 달리면 일부 구간에서 보도·자전거 도로 위로 보인다. 떨어지거나 막히는 결함은 아니고 안쪽 차로는 맞으므로 기본 전환은 유지하되, **WD-054** 로 고친다: 한쪽만 넓히기(넓힘 면적 절반), 차로 폭 추정값 재검토(측정 실험), 프리셋의 그림자 데칼을 진단 b 값으로.
- 상태: **DONE**.

## WD-054 · 차로 모델 분리(D-20)와 실제 지도 전후 비교 · 2026-12-24

- **구현**(서브에이전트, `018ed15`…`d176687` 13개 커밋): 새 모듈 파일 `RoadLaneModel.*` — 차를 놓는 차로(시작·복귀·안내)를 충돌면의 폭과 분리해 방향별 차로 수(`lanes:forward/backward`)와 회전 전용 차로(`turn:lanes`)로 계산한다. **놓는 자리는 "OSM 선 = 방향 경계" 와 "포장 한가운데" 두 가정 중 안쪽 값** — 238개 (엣지, 방향) 중 37개가 안쪽으로 옮겨졌고(1.75 m 21개, 3.5 m 16개) 바깥으로 옮겨진 것은 없다. 차로 폭은 설정 `[WorldDrive.Guidance] LaneWidthM=3.5`(충돌 폭과 별개). 생성기: 차로 수 태그 없는 짧은 조각의 물려받기(`lane_model.overrides`, 한 곳), 차로 표 `lane_table`(238줄 — C++ 시험이 전부 대조), `generator_version` 4. **충돌면의 정점·삼각형은 WD-054 전과 좌표까지 같다**(독립 검토가 MD5 로 확인). v1·연습 코스 불변, 한 바퀴 A 의 루트 선·체크포인트·기록 키 불변(키를 리터럴로 고정하는 시험 추가), 시작 자세만 가운데 선에서 7.0 → 5.25 m.
- **검증(최종 `f57068b` = 코드, `d176687` 은 문서·주석)**: Mac 격리 172개 PASS, 공유 체크아웃 빌드 성공, 오프라인 캡처 성공, `mac-package-check.sh` PASS(172개, 스테이징 검사 OK — 도로 데이터 13개 원본과 동일). Windows 빌드·에디터 172개 PASS, 패키지 `Win64-20261224-064318-15470`(스테이징 검사 통과), 패키지 게임 시험 172개 PASS. 구현자: 파이썬 주행면 38·도로망 19·`--check` 같음, Integration 30·120 fps, `WDExtended` 30·60·120 통과(고정값: loops 0·1·0, junctions 5·6·6, width-steps 0·0·0, junctions-all 8·10·9, fork 0·0·0 — 상한 22.5 cm/s 초과 없음. loops·junctions 의 ±1 은 시험 운전자의 차로가 바뀐 결과로, 면은 같다).
- **실제 지도 1세션**(Windows 에디터, 첫 구현 `14b5ade` — 최종 코드와 25곳의 차 좌표가 같음을 로그로 대조): 68장(자리 25곳 × 2 + 차로 폭 비교 18장), 207초, 타일셋 로드 시작 1 → 1, HTTP 429 0, 위반 0. `Saved/Screenshots/WorldDrive/windows-map-20261224-spots2/`. **오늘 새벽 Google 요청 합계 6세션.**
- **독립 화면 검수**(`Saved/Evidence/WD-054/screen-review-spots2.md`): 나아짐 — 13·19·25(차도 밖 → 차로 안 또는 반 걸침), 갈림 06~11(자전거 도로 걸침 해소). 그대로 — 21(콘크리트 띠 위). **나빠짐 — 17·24(Pico Blvd, 한 방향 1차로: 차가 황색 선 위, 유력), 15(차선 걸침)**. 원인: OSM 선의 위치가 길마다 다르다(4th St 는 방향 경계에 가깝고 Pico·Ocean·Wilshire 는 포장 한가운데 쪽) — 규칙 하나로는 다 맞지 않는다. 차로 폭은 화면으로 가를 수 없었다(3.0 부적합, 3.5 와 3.2 득실 비슷) → **3.5 유지**. 접지 그림자 진단 b(세기 1.0·깊이 300 cm)는 21곳에서 차 뒤 아래의 새까만 얼룩으로 보여 **되돌렸다**(0.9·120 — KI-50 열린 채).
- **미검증**: 안쪽 값 코드로 실제 지도를 다시 찍지 않았다(자리 좌표가 같다는 것만 확인). 한 바퀴 A 경로의 Wilshire f1/b3 두 조각·2nd St 역방향의 복귀 자리는 화면 미검증. 사람 주행.
- **남긴 것**: KI-51(열린 채 — 내용 갱신), KI-50, TD-42.
- 상태: **DONE**.

## WD-055 · 실제 지도에서 한 바퀴 A 자동 주행 측정 · 2026-12-24

- **구현**(서브에이전트, `4be4489`…`e46fd60` — 시험 코드·도구·문서뿐, 제품 코드 변경 없음): `WorldDrive.Capture.MapDrive`(실제 지도 + 새 주행면에서 `-WDCaptureDrive` 일 때만: 조향 보정 → 한 바퀴 A 주행 중 프레임 시간 기록·회전마다 세 장 → 복귀 자리 3곳 × 2장), 지도 없는 연습 `WorldDrive.Capture.MapDriveRehearsal`(`-WDCaptureDriveRehearsal`), 화면 없는 시험 `MapDrive.FrameStats`·`Functional.MapDrive.Plan`·`DryRun`, `mac-capture.sh cesium-drive`·`drive-rehearsal`, 판정 도구 `Scripts/Dev/check_drive_capture.py`, `SCREEN_REVIEW.md` 8절.
- **검증**: Mac 격리 177개 PASS, 공유 빌드 성공, Windows 빌드·에디터 177개 PASS, Windows 에서 지도 없는 연습 실행 성공(18장 + CSV). 패키지는 제품 코드·스테이징 변경이 없어 다시 돌리지 않음.
- **실제 지도 1세션**(Windows 에디터 오프스크린 1280×720, RX 590): **자동 운전자가 실제 지도 위에서 한 바퀴 A 를 처음 완주** — 게임 판정 도착 152.7초, 복귀 0회, 기준 경로 이탈 최대 15 cm. 타일셋 로드 시작 1 → 1, HTTP 429 0, 위반 0, 274초. `Saved/Screenshots/WorldDrive/windows-map-20261224-drive/`. **오늘 Google 요청 합계 7세션.** 프레임 수치는 `PROJECT_STATUS.md`. 주행 프레임의 절반가량(10,886 / 20,588)에서 타일이 아직 들어오는 중이었다.
- **독립 화면 검수**(`Saved/Evidence/WD-055/screen-review-drive.md`): 12장 모두 차도 위, 회전 네 번 모두 연석·보도를 밟지 않음, 출처 표시 정상. **Wilshire Blvd 에서 차로 위치가 틀렸다** — 복귀 자리 첫 블록은 차 전체가 황색 선 왼쪽(반대 차로), 둘째 블록은 선 걸침(유력), 달리는 차(운전자의 기준 경로)도 첫 블록에서 황색 선이 오른쪽 바퀴 밑. 2nd St 는 나무 타일이 덮어 판정 불가. 그 밖: 2nd St 의 나무 타일 터널, 차가 바닥에 붙어 보이지 않음(KI-50), HUD — 변속 순간 기어 칸 "N", 회전 중 안내 줄이 비거나 앞질러 감, 결승 직전 "남은 거리 0 m" 와 "결승선 · 10 m" 동시 표시(TD-43).
- **CTO 판단**: WD-054 의 "두 가정의 안쪽 값" 은 한 바퀴 A 의 Wilshire 에서 이전(5.25 m)보다 나빠졌다(1.75 m = 반대 차로). 재심이 지적했던 위험(CONSULT-050 재심 B)이 화면으로 확인됨 → **WD-056** 으로 고친다(D-20 보충 2).
- 상태: **DONE**.

## WD-056 · 차를 놓는 차로 — 반대 차로에 놓지 않기 (D-20 보충 2) · 2026-12-24

- **구현**(서브에이전트, `655b0c6`…`b01725e`): `RoadLaneModel::OffsetCm`(Default)과 파이썬 `lane_offset` 의 식을 `max(min(b, c), lo, inner + 0.5)` 로 — b 경계 가정, c 한가운데 가정(WD-054 전의 식), lo = 한가운데 가정에서 그 방향의 가장 안쪽 차로, 마지막 항은 경계 가정에서 OSM 선 오른쪽을 지키는 받침(지금 데이터에서는 일하지 않음). **238개 (엣지, 방향) 중 20개가 1.75 m → 3.5 / 5.25 m 로 돌아갔다**(모두 "그 방향 1차로, 반대 방향 2차로 이상": Wilshire 5, 4th St 7, 2nd St 4, Broadway 2, Ocean Ave 1, California Incline 1 — 목록은 계획 문서 15.12). WD-054 가 안쪽으로 옮긴 37개 중 17개는 그대로. 충돌면·`keep_m`·주행면 파일은 바이트까지 같고 `lane_table` 의 `default_m` 20줄만 바뀌었다. 한 바퀴 A 의 기록 키·루트 선·체크포인트·시작 자세 불변. 자리 캡처 25곳은 하나도 옮겨지지 않는다(Pico 17·24 는 방향 태그 없는 2차로라 이 규칙의 대상이 아니다 — 그대로 황색 선 위).
- **검증(`b01725e`)**: Mac 격리 177개 PASS, 공유 빌드 성공, `mac-package-check.sh` PASS(스테이징 검사 OK). Windows 빌드·에디터 177개 PASS, 패키지 `Win64-20261224-090720-10978`, 패키지 게임 177개 PASS. 구현자: 파이썬 주행면 40·도로망 19·`--check` 같음, Integration 30·120 fps, `WDExtended` 30·60·120 통과. 고정값: loops 0·1·0 → 1·0·0, junctions-all 8·10·9 → 9·10·9(시험 운전자의 차로가 바뀐 결과 — 실측 최대 20.6 · 21.1 cm/s 그대로, 상한 22.5 초과 없음).
- **실제 지도 1세션**(주행 캡처, Windows 에디터 오프스크린): 완주 153.0초·복귀 0회, 프레임 중앙값 7.39 ms · 95% 9.15 ms(전과 같음), 타일셋 로드 1 → 1, HTTP 429 0, 위반 0. `Saved/Screenshots/WorldDrive/windows-map-20261224-drive2/`. **오늘 Google 요청 합계 8세션.**
- **독립 화면 검수**(`Saved/Evidence/WD-056/screen-review-drive2.md`): Wilshire 의 복귀 자리 두 곳 모두 **반대 차로 → 황색 선 오른쪽 자기 방향 차로**(나아짐). 남은 어긋남: 첫 블록은 오른쪽 바퀴가 흰 선 위(차로 가운데보다 약 0.4 m 오른쪽), 둘째 블록은 흰 점선을 약 0.6 m 넘어 콘크리트 띠에 걸침. 2nd St 는 나무 타일에 가려 판정 불가(오른쪽 옆면이 녹색 자전거 도로 경계 자리로 보임 — 유력). 회전 네 번 연석·보도 안 밟음, 둘째 회전은 모서리 쪽으로 약 3 m 가까워짐(여유 254 → 213 cm). **고쳐지지 않은 것: 주행 장면 03(Wilshire 첫 블록, 회전 1 을 나온 직후 42 m 지점)은 전과 같이 황색 선이 오른쪽 바퀴 밑** — 시험 운전자의 기준 경로가 회전을 빠져나오는 구간에서 아직 안쪽에 있다(복귀 자리와 약 3 m 어긋남). 게임의 복귀·시작 자리가 아니라 시험 운전자 경로의 문제이고 원인은 미확인(TD-44).
- **미검증**: 달라진 20개 방향 중 화면으로 본 것은 Wilshire 2곳·2nd St 1곳뿐(나머지 17개는 어느 형인지 근거 없음, 4th St 7개는 WD-054 전처럼 콘크리트 띠 쪽일 것 — 알고 감수). 사람 주행.
- 상태: **DONE**.

## 실제 지도 주행 중 프레임 — 모니터 해상도 측정 · 2026-12-24

- WD-055 의 주행 캡처를 2560×1440 으로 돌려 CEO 의 모니터 해상도에서의 주행 중 프레임을 쟀다(코드 변경 없음, main `e3b1ee2`). 수치는 `PROJECT_STATUS.md`. 자동 운전자는 이 프레임에서도 완주했다(155.6초, 복귀 0회, 기준 경로 이탈 최대 16 cm).
- **헛돈 세션 1회(CTO 실수)**: 처음에는 `-ResX=2560 -ResY=1440` 만 주었는데 에디터 `-game` 오프스크린은 그 값을 따르지 않고 1280×720 으로 돌았다(결과가 이전과 같은 7.4 ms — 스크린샷 크기로 확인). 지도 없는 연습 실행으로 `-ForceRes` 를 붙이면 바뀌는 것을 확인한 뒤 다시 쟀다. **해상도를 바꾸는 측정은 지도 없는 연습 실행으로 스크린샷 크기부터 확인한다.** 오늘 Google 요청 합계 **10세션**(이 측정에 2세션, 그중 1세션은 새 정보 없음).
- 사진·기록: `Saved/Screenshots/WorldDrive/windows-map-20261224-drive-1440/`(통계 줄, `drive-frames.csv`, 장면 2장만 가져옴).

## WD-057 · HUD 의 작은 어긋남 세 가지 (TD-43) · 2026-12-24

- **구현**(서브에이전트, `da88da2`…`489cbad`): ① 변속 중(Chaos 가 현재 기어를 0 으로 내놓는 동안) 기어 칸은 목표 기어를 보인다 — `ShiftScheduler::DisplayGear`·`GetDisplayGear()`, HUD 한 곳만 쓴다. 정지 중 N·후진 R 은 그대로. ② 교차로 안에서는 하고 있는 회전("2nd St 로 우회전" — 제안 문구)을 유지하고 새 길에 올라선 틱에 다음 안내로 — `FRoadLoopPlan::TurnInProgress`·`GuideLine`. ③ 달리는 중 남은 거리의 가장 작은 값을 안내 줄과 같은 10 m 로 — `DriveRouteText::FormatRemaining`(연습 코스·v1 에도 적용). `win-play-map.bat` 머리말을 사실대로. 변속 판단·물리·판정·기록 키·안내 거리·`drive.csv` 는 불변(독립 검토가 코드로 확인).
- **검증(`86ac5fe`, 그 뒤 커밋은 문서·주석뿐)**: Mac 격리 179개 PASS, 공유 빌드 성공, `mac-package-check.sh` PASS, Windows 빌드·에디터 179개 PASS, 패키지 `Win64-20261224-103401-27763`, 패키지 게임 179개 PASS, 오프라인 캡처 2회 성공. 구현자: Integration 30·120 fps 통과.
- **알려진 실패(이번 변경과 무관하다고 봄)**: `Functional.Guide.LoopRecordAndWarnings` 를 120 fps 로 돌리면 실패한다 — 시험이 "120 프레임 = 2초" 로 프레임 수를 센다. 구현자와 독립 검토가 코드로 같은 결론. 변경 전 커밋에서의 재현은 하지 않았다. WD-058 에서 월드 시간 대기로 고친다.
- **독립 화면 검수**(Opus 5.6, `Saved/Evidence/WD-057/screen-review.md`): 세 증상 모두 전·후 같은 장면에서 사라짐, 잘림·겹침·출처 가림 없음. 지도 없는 연습 화면에서 본 것이다.
- **검수가 찾은 다른 결함**: 2nd St 위에 옮겨 놓은 차의 남은 거리가 "1.3 km"(실제 약 330 m). 원인을 코드로 확인 — 닫힌 과제에서 복귀·순간이동이 일어나면 `FDriveRoute::Update` 가 처음부터 다시 세면서 투영을 첫 체크포인트 구간으로 묶는다. **실제 플레이의 도로 복귀에서도 생긴다** → WD-058.
- **미검증**: 실제 지도 배경 위의 새 문구, 좌회전·직진 문구의 화면, 사람이 읽는지.
- 상태: **DONE**.

## WD-058 · 한 바퀴 도중 복귀한 뒤의 안내 · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `cd42774`…`ea3856a`): 닫힌 과제가 복귀·순간이동으로 무효가 되면 "대기" 로 돌아가 틀린 거리와 완주할 수 없는 시계가 뜨던 것을, 별도의 무효 상태(`EDriveRouteState::Voided`)와 판정용과 분리된 안내용 진행거리(`GetGuideS`)로 바꿨다. 안내는 지금 자리 기준으로 이어지고, 출발선을 정방향으로 지나면 연습 바퀴가 시작된다. 바퀴 무효 규칙·체크포인트 비소급·기록 키·정지선·v1·물리·복귀 자리는 불변.
- **결정**: 출발선을 달리며 지나 시작한 바퀴는 **재되 기록에는 넣지 않는다**(정지 출발과 같은 키에 섞이면 나중에 가려낼 수 없고, 무효가 된 사람만 유리하다 — 자문 권고 (b) 채택). 시작 알림과 도착 화면에 까닭을 말한다. CEO 가 이어 달린 기록도 원하면 키 분리로 바꾼다.
- **주행 기록의 누락을 고침**: 닫힌 과제에서 자동 복귀가 `drive.csv` 에 `RECOVERY` 로 남지 않던 것(독립 검토가 코드로 추론 → 실제 차량 시험으로 재현: 복귀 1회에 사건 0개). 이제 대기·자유 주행의 복귀도 남고 `count` 는 그 파일 안의 누적이다. `LAP_VOID`·`LAP_START` 추가, 요약 도구가 한 줄로 보인다. 이 고침 전의 닫힌 과제 기록에는 자동 복귀가 빠져 있을 수 있다.
- **시험의 결함도 고침**: `LoopRecordAndWarnings` 의 120 fps 실패를 고치기 전 main 에서 재현한 뒤 월드 시간 대기로 바꿔 통과.
- **검증(`5047786`, 그 뒤 커밋은 주석뿐)**: Mac 격리 183개 PASS, 공유 빌드 성공, `mac-package-check.sh` PASS, Windows 빌드·에디터 183개 PASS, 패키지 `Win64-20261224-114808-9570`, 패키지 게임 183개 PASS. **Windows 오프라인 캡처는 첫 실행이 `RESULT: FAIL`** — 시험 13개 모두 Success, 사진 30장도 나왔고 엔진 종료 코드도 0 인데 로그 끝의 완료 표식이 없었다(TD-37 과 같은 모양, 에디터 캡처에서는 처음). 같은 코드로 다시 돌려 PASS. **CTO 실수**: 결과를 확인하는 명령과 병합을 한 번에 묶어 실행해, FAIL 을 보기 전에 "성공" 이라고 적고 병합했다(이 문장은 병합 뒤 고친 것). 판정 줄을 본 다음에 문서와 병합을 한다. 구현자: `Functional.Guide` 30·120 fps 통과. `Surface.Integration` 30·120 fps 는 첫 판에서만 돌렸다(그 뒤 변경은 기록·문구·로그).
- **화면**: 재심 검토자가 장면 30(무효 상태)을 직접 열어 OK. 출발선 통과 알림과 도착 화면의 제외 문구는 캡처가 없다(시험으로만 확인).
- **미검증**: 실제 지도 위의 화면, 사람 주행, 실제 차량이 연습 바퀴를 끝까지 달린 결과(완주 시험은 차를 옮기는 방식), 문구를 처음 보는 사람이 이해하는지.
- 상태: **DONE**.

## WD-059 · 두 번째 고리 과제 — 다운타운 한 바퀴 B · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `4ebfa2c`…`aa5ea3a`): `downtown.loop.b`(Ocean Ave 남동쪽 → Broadway → 4th St → Wilshire → Ocean Ave, 좌회전 넷, 1,970 m, 체크포인트 11). 게임이 도로망 과제를 여럿 준비하고 Enter·메뉴로 A → B → 자유 주행 → A. 자유 주행의 Backspace 는 마지막으로 건 한 바퀴의 출발선으로(CTO 결정). 달리며 시작한 바퀴는 윗줄에 "연습 바퀴". 주행 캡처가 과제를 고른다(`-WDCaptureDriveDrill=`, 없는 과제는 지도를 열기 전에 거부). 과제 A 의 정의·기록 키·체크포인트 불변(글자로 고정한 시험).
- **개발 중 찾은 결함**: 막다른 길에서 과제를 바꾸면 앞 자리의 끝 경고가 한 틱 남던 것 — 새 전환 시험(주행 중·무효·연습 바퀴·도착·이탈 다섯 경우)이 잡아 고침.
- **검증(`7dcf401`, 그 뒤 커밋은 문서·주석뿐)**: Mac 격리 187개 PASS, 공유 빌드 성공, `mac-package-check.sh` PASS, Windows 빌드·에디터 187개 PASS, 패키지 `Win64-20261224-131625-26890`, 패키지 게임 187개 PASS, 오프라인 캡처 PASS(체인 종료 코드 0). 구현자: `Functional.Guide` 30·120 fps, 연습 주행 B 통과. 완주(시험 운전자) 193.9 ~ 194.1초, 복귀 0.
- **실제 지도 1세션**(`d3163fa`, Windows 에디터 오프스크린 1280×720): B 완주 195.8초, 체크포인트 11/11, 복귀 0회, 프레임 중앙값 7.4 ms · 95% 9.1 ms, 타일셋 로드 1 → 1, 429 0, 위반 0. `Saved/Screenshots/WorldDrive/windows-map-20261224-drive-b/`. **오늘 Google 요청 합계 11세션.**
- **독립 화면 검수**(Opus 5.6, `Saved/Evidence/WD-059/screen-review-drive-b.md`): **4th St 는 2nd St 보다 낫지 않다** — 나무 덩어리가 길 위까지 덮고, 타일이 100% 들어온 상태의 모양이라 기다려도 나아지지 않는다. 한 바퀴의 약 30%(네 지점에서 미룬 값). 나머지 약 70% 는 트여 있고 Broadway 는 분명히 낫다. HUD(좌회전 안내·기어·거리)와 출처 표시는 실제 지도 위에서도 OK — WD-057 의 확인을 겸함. 복귀 자리에서 반대 차로로 보이는 곳은 없고 Wilshire 두 곳은 오른쪽으로 0.6 ~ 0.9 m 치우침. 시험 운전자는 세 장면에서 황색 선을 넘었다(TD-44).
- **CTO 판단**: B 는 좌회전과 거리(할 일이 3분이면 끝나는 문제)를 위한 과제로 남긴다. PRODUCT-004 ③ 의 다른 목적(나무 터널 회피)은 **이루지 못했다** — 고리로 돌면 2nd 나 4th 를 지날 수밖에 없다. 터널을 피하려면 Ocean Ave 를 따라가는 열린 과제가 후보인데, "기록" 과 "어디까지 가기" 중 무엇을 원하는지 CEO 의 답을 듣고 정한다.
- **미검증**: 사람 주행, 교차로 안 "… 로 좌회전" 문구와 연습 바퀴 줄의 화면, 4th St 의 차로.
- 상태: **DONE**.

## WD-060 · 첫 주행 10분 안내와 길별 주행 요약 · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `d8fdb1b` 까지 3개 커밋 — 도구·문서뿐, `Source/`·`Config/`·데이터 불변): `summarize_drive_log.py` 가 도로망 주행이면 길별 시간·거리·속도, 되돌려진 자리(길 이름·가까운 교차 길), 과제별 시도, M 표시의 길을 말한다. `win-play-map.bat` 을 끝내면 `share` 폴더에 한국어 `drive-summary.txt` 가 생긴다(전에는 요약 도구를 쓰지 않고 있었다). `docs/FIRST_DRIVE.md` 맨 위에 10분 순서·물어볼 것 다섯·미리 알릴 것.
- **결정(CTO)**: `share` 에 파일이 하나 느는 것(CR-043-02 의 목록 변경)을 받아들인다 — 이미 보내던 `drive*.csv` 와 저장소의 도로망·과제 이름만 읽고 `play.log`·토큰 파일은 읽지 않는 것을 코드로 확인했다. 토큰이 섞인 가짜 로그를 두고 `share` 에 토큰이 없음을 보는 시험이 있다.
- **검증**: 파이썬 시험 44개·요약 도구 자체 시험·안내서 대조 — Mac(CTO 재실행)과 Windows 엔진 파이썬에서 통과. CEO 의 첫 주행 기록(2026-12-22, 연습 코스)으로도 정상.
- **실제 차량 기록으로 확인(병합 뒤, CTO)**: 시험 운전자가 도로망에서 과제 A 를 완주하는 연습 주행을 사람 실행처럼 기록하게 해(지도 없음, 네트워크 차단, 저장 폴더 분리) 요약했다 — 길 순서·도착 153.0초·체크포인트가 게임의 기록과 같고, 한 바퀴 구간의 길별 거리 합 1,486 m(과제 1,484 m), 길 밖 0초. 증거 `Saved/Evidence/WD-060/drive-rehearsal-a.csv`. 이 기록은 연습 코스 위의 도로망이라 `--network` 로 강제했다.
- **미검증**: 실제 지도(`source=real_map`)로 사람이 달린 기록, 복귀·M 표시가 있는 실제 기록, 창 모드 실행 끝의 `drive-summary.txt` 생성.
- **남긴 것**: 주행 기록의 START 에 주행면 이름이 없어, 과제를 걸지 못한 도로망 실행은 요약이 v1 과 구별하지 못한다(다음에 주행 기록기를 손볼 때).
- 상태: **DONE**.

## WD-062 · 열린 과제 "Ocean Ave 끝까지" · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `9d9ea20` 까지 7개 커밋): 도로망의 첫 열린 과제 `ocean.northbound` — Pico Blvd 북쪽에서 Ocean Ave 북쪽 끝 근처까지 2,734 m, 체크포인트 16, 회전 0. 복귀해도 이어 감, 체크포인트는 선을 가로질러야 통과(지나치면 도착은 되고 기록 제외), 앞쪽으로 옮겨진 합이 30 m 를 넘으면 기록 제외. 도착 직후 "멈추세요 · 길 끝까지 N m"(검토의 중요 지적 — 갈래 때문에 끝 경고가 40 m 앞에서야 켜졌다). 전환 A → B → Ocean → 자유 주행. A·B 불변.
- **실제 지도**: 첫 두 세션에서 차가 228 m 지점에 멈췄다 → 제품 결함으로 확인(WD-063). 고친 뒤 **완주 254.8초, 16/16, 복귀 0회**, 타일셋 로드 1 → 1, 429 0. `Saved/Screenshots/WorldDrive/windows-map-20261224-drive-ocean3/`.
- **독립 화면 검수**(`Saved/Evidence/WD-062/screen-review-drive-ocean.md`): **앞길 합격** — 12장 모두 트였고 나무 터널 없음, 2nd·4th St 보다 분명히 낫다. 차의 옆 자리는 어긋남 — 시험 운전자가 6장에서 자전거 도로 선, 1장에서 중앙선을 밟고, 복귀 자리(Wilshire 북쪽 1곳)는 차의 약 1.7 m 가 자전거 도로 위(KI-51).
- **검증(`f9837d1` = WD-063 포함)**: Mac 격리 194개·공유 빌드·패키지 PASS, Windows 빌드·에디터 194개·패키지 `Win64-20261224-161547-30537`·패키지 게임 194개·오프라인 캡처 PASS(체인 종료 코드 0). `Surface.Integration` 30·120 fps 는 첫 판에서만.
- **미검증**: 사람 주행, 70 km/h 넘는 도착, 출발·도착 화면의 실제 지도 모습.
- 상태: **DONE**.

## WD-063 · 실제 지도에서 차가 보이지 않는 판에 끼던 결함 · 2026-12-24

- **증상**: 실제 지도에서 `ocean.northbound` 를 달리던 차가 두 번 다 같은 자리(경로 228 m)에서 차체가 9 cm 내려앉은 채 멈췄다. 지도 없는 같은 주행(Windows 2회, Mac)은 정상. 자동 복귀도 되지 않았다.
- **원인**: 실제 지도로 시작하면 연습 코스의 바닥(사방 600 m, 두께 1 m)을 숨기고 60 m 아래로 내린다(`UseAsSafetyFloor`). 바닥은 Static 이라 Movable 루트에 붙지 않고(엔진이 거부), 액터만 내려가 **충돌은 Z = -1~0 m 에 남았다.** 노면이 약 -2.3~0 m 인 길(면적의 약 13%: Ocean Ave 남쪽, Colorado Ave 등)에서 차 지붕이 판 밑에 낀다. 노면이 0~3 m 인 곳(과제 A·B 의 약 3할)에서는 길을 벗어나도 판에 얹혀 자동 복귀가 발동하지 않았다.
- **찾은 방법**: 주행 캡처에 멈춤 진단(`31974e7`)을 넣어 실제 지도 1세션 — 뒷바퀴 서스펜션이 0 까지 눌리고 `TestTrackActor / Ground` 가 차와 겹친 것이 바로 나왔다.
- **고침**(CTO 직접 구현, `8aea7b0`): 바닥을 Movable 로 바꿔 직접 옮긴다. 시험 `WorldDrive.World.SafetyFloor` 는 물리 몸체에 쏘아 본다 — 고치기 전 코드에서 실패, 고친 뒤 통과(`Saved/Evidence/WD-063/before-after.txt`).
- **독립 검토**(CONSULT-056 B): 승인. **실제 지도 확인**: 같은 자리를 지나 완주.
- **체감 변화**: 이제 그 구간에서 길을 벗어나면 설계대로 떨어졌다가 복귀하고, 한 바퀴 과제는 무효가 된다(전에는 보이지 않는 판 위를 달려 돌아올 수 있었다).
- **왜 못 잡았나**: 오프라인 시험은 주행면을 500 m 위에 띄워 절대 높이의 결함을 가렸고, 과제 A·B 는 가장 낮은 곳이 +0.8 m 라 판 위로만 달렸다 → WD-064. **2026-12-21 이후 실제 지도로 만든 모든 패키지에 이 결함이 있다.**
- 상태: **DONE**. 오늘 Google 요청 합계 **14세션**(이 결함에 3세션).

## WD-064 · 실제 지도 조건의 오프라인 시험 · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `e18589b`·`370ca92`): 주행면을 실제 높이(원점)에 놓고 실제 지도의 시작 처리를 지도 없이 도는 시험 넷 — 길 위 훑기 73,093 표본(막는 것 0, 구멍 0), 연습 코스 흔적 0, 시작 순서대로 과제 A 645 m·Ocean Ave 828 m 주행, 노면 0.25·1.72·2.62 m 세 곳의 이탈 복귀(약 0.8초). 이를 위해 `StartCesiumWorld` 에서 `PrepareRealMapGround`·`PlaceVehiclesOnRealMapStart` 를 떼어 냄(동작 불변 — 독립 검토가 대조). 열린 과제에서 결승 앞 체크포인트를 복귀로 조금 넘은 주행이 기록에서 빠지던 것 고침(결승만 본다). 멈춤 진단은 달리는 동안 값만 모은다.
- **결함을 정말 잡는가**: WD-063 의 고침을 되돌리면 넷 다 실패하고, 자동 운전자가 실제 지도와 같은 228 m 에서 멈춘다(조금 앞선 시험 코드로 돌린 결과 — `Saved/Evidence/WD-064/before-fix/`). 다른 결함은 찾지 못했다.
- **검증**: `e18589b` 로 Mac 격리 198개·공유 빌드·패키지, Windows 빌드·에디터 198개·패키지 `Win64-20261224-164451-1991`·패키지 게임 198개·캡처 모두 PASS(종료 코드 0). 최종 `370ca92`(시험 한 줄·주석)로 Mac 격리·빌드, Windows 빌드·에디터 198개 다시 PASS.
- **실제 지도와 여전히 다른 것**: Cesium 액터·타일이 없다(타일에 충돌이 켜지는 결함은 못 잡는다), 화면 프리셋과 타일로 인한 끊김, v1 갈래, 노면 위 2~30 cm 의 작은 물체(약 2 m 간격의 쏘기만), 주행은 40 km/h 로 앞부분만.
- 상태: **DONE**.

## WD-065 · 막혔을 때의 안내와 주행 기록 보강 · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `580b6c0`…`df95cb1`): 페달을 0.5 이상 밟은 채 4초 동안 1 km/h·0.5 m 도 움직이지 않으면 "차가 움직이지 않나요? R 을 누르면 길 위로 되돌립니다" 한 줄(`FStuckWatch`, 설정 `[WorldDrive.StuckNotice]` — 제안값). 연습 코스, 되돌려진 뒤 15 m 안에서 또 막혔을 때, R 이 자리를 못 찾았을 때는 Backspace 를 말한다. 페달을 떼거나 앞뒤로 바꾸는 틈 1.5초까지는 세던 시간을 멈춰 둔다. 차를 스스로 옮기지 않는다. 주행 기록에 `STUCK`(접지·기어·높이·닿은 물체 이름)과 START 의 `surface=`, 요약 도구 반영.
- **잰 값**: 정상 조작 16가지에서 가장 길게 "밟은 채 서 있는" 시간 0.47초(문턱 4초). 앞뒤가 막힌 채 W/S 2초 교대 → 4.4초에 안내. 차 지붕이 판에 낀 모양(KI-53, 227 m 에서 낌) → 약 4.0초에 안내, `touch=` 에 판 이름. 기존 완주·주행 시험에서 안내 0회. 떨림 최고 0.85 km/h 는 문턱 1 km/h 에 가깝다 — 더 크게 떠는 막힘이면 늦을 수 있다.
- **독립 검토**(CONSULT-058): 1차 조건부 승인 — 번갈아 밟으면 영영 뜨지 않던 빈틈 지적 → 고침. 재심 승인. 화면(장면 34) 통과.
- **Windows 에서만 난 실패 1회**(`d6ab83e` 패키지 게임, `WorldDrive.Road.StuckWatch`): 한 식 안의 두 호출(`Feed(…) + Feed(…)`)은 순서가 정해져 있지 않아 패키지 빌드에서 거꾸로 불린 것 — 시험 코드의 결함이고 게임과 무관(CTO 의 첫 추정 "부동소수" 는 틀렸다). 고친 뒤 통과. 설정 시험을 "값을 바꿔 읽기" 로 바꾸자 새 설정 하나(`GapSeconds`)를 게임이 읽지 않던 것이 드러나 고쳤다.
- **검증(최종 `df95cb1`)**: Mac 격리 205개·공유 빌드(CTO), Mac 패키지 205개(구현자), Windows 빌드·에디터 205개·패키지 `Win64-20261224-183734-23247`·패키지 게임 205개·캡처 모두 PASS(종료 코드 0). 30·120 fps 19개씩.
- **미검증**: 실제 지도 화면에서의 안내와 기록, 사람 주행, 뒤집힌 차, 실제 G29. KI-53 처럼 낀 차는 첫 안내(R)로는 풀리지 않고 약 6초 뒤의 Backspace 로 풀린다.
- 상태: **DONE**.

## WD-066 · 수직 기준 보정(NAD83 → WGS84, 0.68 m) · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `7f3c816`…`9e27619`): Cesium 에 넘기는 원점 높이에서만 0.68 m 를 뺀다(-16.40 → -17.08 m). 화면의 지도가 그만큼 올라온다. 주행면·물리·시작·복귀 자리는 그대로(정점 6,202개·복귀 115곳 비교). 설정 `[WorldDrive.World] VerticalDatumCorrection`(기본 켬). 실제 지도의 접지 데칼은 기본 끔 `[WorldDrive.MapLook] ContactShadowEnabled`(연습 코스 불변).
- **실제 지도 1차(비교 78장, 1세션)**: 판 이름을 가린 독립 검수에서 **여섯 자리 모두 보정을 끈 판이 가장 떠 보인다**고 나왔다. 데칼 0.9/120 은 20·24 에서 검은 얼룩, 18 에서는 근소하게 가장 좋았다(반례). 0.5 는 끈 것과 거의 구별되지 않았다(검수자 1명).
- **실제 지도 2차(접지 100장, 1세션, 최종 설정)**: 기준(D-22 보충)을 사진을 보기 전에 적었다. 25곳 바퀴 100개 가운데 **묻힘 0, 모름 0** → 채택. **그러나 25곳 모두 접지감 0** — 차는 여전히 떠 보인다(17·24·16 이 가장 심함). 문제를 줄였을 뿐 풀지 못했다.
- **독립 검토**(CONSULT-060) 3회: 1차에서 비교 캡처의 첫 판만 추적 카메라가 덜 돌아온 채 찍히는 결함을 찾아 실제 지도 세션을 쓰기 전에 멈추고 고쳤다. 3차에서 20번 자리의 오른쪽 바퀴가 또 안 보일 위험을 지적해 위에서 보는 시점을 더했다.
- **실패 1회**: `4453702` 가 Windows 에서 C4458(인자 이름 `bHidden` 이 `AActor` 멤버와 겹침)로 빌드 실패 → 이름 변경 `3c713d0`. Mac 컴파일러는 잡지 못한다.
- **검증**: `9e27619` — Mac 격리 212개·공유 빌드·Windows 에디터 212개. `f1946d8`(문서만 다름) — Mac 패키지 확인, Windows 패키지 `Win64-20261224-215456-31455`·패키지 게임 212개·오프라인 캡처. 모두 PASS(캡처 시험 15개는 화면 없는 실행이라 본문을 건너뜀).
- **미검증**: 25곳 밖, 사람 주행, NGS 원문의 계수(EPSG 공개 목록의 값을 씀), Google 타일의 수직 기준(가정). 남은 틈의 원인은 모른다(KI-50).
- 상태: **DONE**.

## WD-067 · 첫 주행의 안내·기록 어긋남 · 2026-12-24

- **구현**(서브에이전트 Opus 5.6, `eab4abf`·`4a36242`): 한 바퀴에서 체크포인트를 놓치면 놓침 안내만 말하고(켬 = 너머 10 m, 끔 = 앞 5 m 또는 통과), 놓친 채 결승선을 지나면 까닭을 한 번 알린다. 끝 경고는 교차로 안에서 매 틱 다시 판단하고 135° 이상 돌아선 동안에만 끈다. 면 밖 1초 뒤 길 이름·끝 경고를 숨기고, Backspace 뒤 바로 다시 본다. 연습 코스 R 에 `LAP_VOID`, 무효 때의 `to_start_m` 은 실제 거리. 통과·도착·기록 판정과 물리는 불변.
- **재현되지 않아 고치지 않은 것**: R(도로 복귀) 뒤에 남는 안내(막다른 길 한 자리에서만 봄).
- **검증**: `26a5d39` — Mac 격리·공유 빌드·Windows 에디터 215개. `13420b2`(문서만 다름) — Mac 패키지 확인, 오프라인 캡처 35장, Windows 패키지 `Win64-20261224-233438-18219`·패키지 게임 215개·오프라인 캡처. 모두 PASS. 패키지를 옵션 없이 띄워 월드 소스=OfflineTestTrack, 새 주행면 확인(종료 코드 777003 은 KI-54).
- **미검증**: 사람 주행, 실제 지도 위의 문구, 실제로 돌아서 되돌아가는 운전(시험은 차를 옮긴다), Windows 캡처 그림은 눈으로 보지 않음.
- 상태: **DONE**.

## WD-068 · 안내 문구가 할 일을 말하게 · 2026-12-25

- **구현**(서브에이전트 Opus 5.6 `924ad88`, 문구 수정 CTO `751793f`): 놓침 안내에 경로를 따라 잰 거리("뒤로 N m" — 등지고 있을 때만, 경로 밖이면 거리 없음), 선을 되넘고 아직 거꾸로 보는 동안 "돌아서 체크포인트 N을 지나세요", 길 끝 경고 "돌아가세요 · N m 앞에서 길이 끝납니다 (지도 범위 끝)", 교차로 안 끝 경고의 범위 120 m 분리. 판정·기록·물리 불변.
- **검증**: `3566634` — Mac 격리 216개·공유 빌드·오프라인 캡처 36장·Mac 패키지, Windows 에디터 216개·패키지 `Win64-20261225-005112-31728`·패키지 게임 216개·오프라인 캡처. 모두 PASS. 패키지를 옵션 없이 띄워 월드 소스=OfflineTestTrack, 새 주행면 확인.
- **미검증**: 사람 주행, 실제 지도 위의 문구, 움직이는 화면에서 거리가 줄어드는 모습(시험의 값으로만 확인), Windows 캡처 그림은 눈으로 보지 않음.
- 상태: **DONE**.

## WD-070 · 매끄러운 시작 · 2026-12-25

- **구현**(서브에이전트 Opus 5.6 `5d04fc6`~`d212bad`, 문구 CTO `314354f`): `PLAY_REAL_MAP.bat`(더블클릭용), 더블클릭·PowerShell 이면 창이 남음, 마지막 줄이 무슨 일과 할 일을 말함(콘솔이면 한국어도), 지도를 불러오는 동안·20초 무응답의 주황 안내, 그동안 "출발하면 시간이 시작됩니다" 를 뺌.
- **검증**: `9a53f4d` — Mac 격리 219개·공유 빌드, Windows 에디터 219개. `314354f` — 파이썬 55개, Mac 캡처 38장·Mac 패키지, Windows 패키지 `Win64-20261225-021446-16826`·패키지 게임 219개·오프라인 캡처. 모두 PASS(캡처 시험 15개는 화면 없는 실행이라 본문 건너뜀). Windows 배치 7가지를 원격으로 실행(`Saved/Evidence/WD-070/windows-bat.txt`): SSH 는 안 기다림, 더블클릭과 같은 `cmd /c` 꼴은 기다림, 스위치, 엔진 없음, 모르는 옵션, 확인 질문에 N — 종료 코드 모두 1. 패키지를 옵션 없이 띄워 월드 소스=OfflineTestTrack, 새 주행면 확인(종료 코드 777003 은 KI-54).
- **미검증**: 탐색기의 실제 더블클릭, Windows 창의 한국어, 정상으로 달린 뒤의 마지막 줄, 실제 지도에서 안내가 뜨고 사라지는 때와 300 m·99%·20초 기준.
- 상태: **DONE**.

## WD-069 · 지도 세밀도 비교 · 2026-12-25

- **구현**(서브에이전트 Opus 5.6 `987b445`~`82cade5`, MSVC 수정 CTO `7dc69bb`): 화면 오차·타일 캐시를 설정으로(기본값 불변), 한 세션에 세 값을 견주는 캡처와 주행, 돌리기 전 관문, 기준 판정 도구, 눈가림 도구, `Scripts\win-capture-detail.bat`.
- **검증**: Mac 격리 224개·공유 빌드·패키지 게임 224개(`82cade5`), 오프라인 캡처 38장(`acd411f`), Windows 에디터 224개·패키지 게임 224개·오프라인 캡처(`82cade5`), Windows 1440p 연습(`acd411f`). 모두 PASS. 패키지에서만 두 시험의 타일 본문을 건너뛴다.
- **실제 지도 1세션**(합계 17, `acd411f`, 42장·주행 6번, 폐기 0): 결과와 결정은 D-24, 증거 `Saved/Evidence/WD-069/map/`, 사진 `Saved/Screenshots/WorldDrive/windows-map-20261225-detail/`.
- **실패 기록**: Windows 첫 빌드 C2487(쉼표로 이은 static constexpr), Mac 패키지 크래시(KI-55), 채택 기준 1·2판의 치우침.
- **미검증**: 움직이는 화면에서의 차이(타일이 바뀌며 튀는 모습), 여섯 자리 밖, 사람 주행.
- 상태: **DONE**.

## WD-071 · 더 거친 타일로 더 빨리 채우기 · 2026-12-25

- **구현**(서브에이전트 Opus 5.6 `494ecd3`~`7ff3517`, 막힘 중단·경고 CTO `c8ed4c6`·`7461715`): 값 묶음 `coarse`(16·24·32), 도착만 재는 자리 13곳, 빈 자리·실패·일시 실패 세기, 막힘 중단, 기준 5판의 판정, 세션 앞뒤의 지도 요청 캐시 삭제.
- **검증**: 시험 결과는 `PROJECT_STATUS.md`. `rehearsal coarse` 1440p 는 `7461715` 로 Windows 통과.
- **실제 지도 1세션**(합계 18, `7461715`, 약 19분, 도착 13·사진 42장·주행 6번, 폐기 0, 상한에 걸린 도착 0): 결과와 결정은 D-25. 증거 `Saved/Evidence/WD-071/map/`, `windows-map-7461715.txt`, 사진 `Saved/Screenshots/WorldDrive/windows-20261225-121752-3926-detail-map-coarse/`(로그는 URL·토큰 줄을 뺀 사본).
- **배치는 `RESULT: FAIL`(엔진 255)로 끝났다**: 구간 1 의 24 주행 중 타일 하나에 503 이 와서 `LogCesium: Error` 한 줄이 남았고, 자동화 틀이 그것을 시험 실패로 적었다(KI-56). 기준에 걸리는 것은 없고 5차 검토도 세션을 유효로 보았다. 503 이 났는데도 "실패" 칸은 0 이다 — 이 칸은 그릴 목록의 타일만 센다.
- **실패 기록**: 기준 1~4판의 치우침, Windows 연습이 `cache-before.txt` 때문에 시작 전에 멈춤(고침), WD-069 세션이 남긴 요청 캐시 약 6.4 GB(지움, 이제 자동 삭제).
- **미검증**: 달릴 때 타일이 바뀌며 튀는 모습, 사람이 달리며 보는 차이, 여섯 자리 밖.
- 상태: **DONE**.

## WD-072 · 작은 설정 화면 · 2026-12-26
- **구현**: `Esc` → "설정". 소리 크기(0~100%, 바로 적용), 화면 품질(낮음·보통·높음, 다시 켜면 적용), 시작 시점(추적·운전석). 순수 상태 기계(`FWorldDrivePauseMenu`)와 저장소(`FWorldDriveUserSettingsStore`)를 나눴다. 품질 우선순위: `-WDGraphics` → 사용자 설정 → `DefaultGame.ini` → Medium. 소리는 합성 출력에만 곱해 음색이 그대로다. 파일이 없고 바꾸지 않으면 예전과 같다.
- **격리**: 무인·`-WDIsolatedAutomation`·커맨들릿은 실제 파일을 읽지도 쓰지도 않고, 시험 중에는 저장소가 실제 경로 쓰기를 거부한다.
- **확인**: Mac 격리 PASS, `mac-build`, 소리 확인, 오프라인 캡처(39~43번), 연결을 끊은 14건 모두 해당 시험이 실패. 화면 검수 NG 0. 증거 `Saved/Evidence/WD-072/`.
- **미검증**: Windows, 패키지에서 메뉴로 바꾸고 다시 켜기, 사람의 귀로 들은 소리 크기 단계.
- 상태: **REVIEW 통과, 병합 전**(CEO 의 오늘 오후 주행 뒤 Windows 확인).

## WD-073 · 설정과 최고 기록이 새 패키지에서도 남게 · 2026-12-26
- **구현**: 저장 위치를 `%LOCALAPPDATA%\WorldDrive`(Mac `~/Library/Application Support/Epic/WorldDrive`)로(D-26). 이 실행의 옛 `Saved` 에서 설정은 새 위치에 없을 때만, 기록은 켤 때마다 더 좋은 것을 가져온다. 옛 파일은 바꾸지 않는다. 모르는 줄·열을 보존하고, 쓰다 끊긴(빈) 파일은 옆에 두고 `.bak` 에서 이어 간다. 머리말이 다른 판은 건드리지 않는다.
- **확인**: Mac 격리 PASS, Mac 패키지(최종 `077b27c`, 건너뜀 18) PASS. **Mac 패키지를 사람 실행으로** 서로 다른 두 폴더에서 켬(시험용 앱 이름, 화면·소리 없음): 첫 폴더가 옛 위치의 설정과 기록을 가져왔고, 옛 파일을 치운 뒤 둘째 폴더가 "출처: 사용자 설정"·기록 1개로 읽었다(`mac-package-human/`, 메뉴로 바꾼 것이 아니라 파일을 놓고 봄). 임시 홈에서 에디터를 사람처럼 켠 실행 5번(이전·되풀이·새 폴더·폴백·끊긴 파일), 연결을 끊은 35건 가운데 34건 실패(나머지 1건은 다른 확인이 같은 것을 막아 동작이 바뀌지 않음). 증거 `Saved/Evidence/WD-073/`.
- **찾은 것**: Mac 패키지는 앱 샌드박스라 위치가 컨테이너 안이다. 안내문 두 곳을 고쳤다. 로그의 `~` 는 컨테이너의 홈을 뜻한다.
- **미검증**: Windows 전부(`%LOCALAPPDATA%`, `collect-feedback.bat`), 메뉴에서 바꾸고 다시 켜기.
- **알아둘 것**: 옛 패키지의 기록은 저절로 오지 않는다. 물리나 시계 규칙을 코드로 바꾸면 `RulesVersion` 을 올려야 한다(이제 옛 기록이 계속 남는다). 사람 실행의 fps 를 견줄 때는 시작 로그의 "그래픽 품질=" 줄을 함께 본다.
- 상태: **REVIEW 통과, 병합 전**.

## WD-074 · 시험 도구의 결함 둘(KI-56, TD-35 의 잠금 파일) · 2026-12-26
- **구현**: ① 실제 지도 캡처(자리·기준·접지·세밀도·주행)가 `LogCesium` 의 "타일 한 장을 받지 못함" 한 줄만 따로 센다. 5건까지 경고, 넘으면 실패. 400·401·403·429, 루트 실패, 다른 오류는 하나라도 실패. 판정 도구는 게임의 요약을 믿지 않고 로그에서 다시 세고, 새 실행의 래퍼는 요약 줄이 없으면 실패시킨다. ② 시험이 만든 기록 잠금 파일을 그 시험이 치운다. 제품 파일의 변경은 `DriveRouteRecords.cpp` 의 `TryLock` 에서 시험에 이름을 알리는 호출 하나(시험 빌드에만, 시험 중이 아니면 바로 돌아감).
- **확인**: Mac 격리 PASS(`38782fe`; 그 뒤의 `cd32762` 는 판정 스크립트만 바뀜), 전체 시험 앞뒤의 잠금 파일 목록이 같음, `mac-build`, 오프라인 캡처 정상 종료(`357c43d`), 세 작업을 합친 코드(`cd32762`)의 Mac 패키지 PASS(`mac-package-cd32762.log`), 파이썬 시험, 끊어 보기 모두 잡힘. 실제 503 한 줄의 원문이 무늬와 맞음(`real-503-line.txt`). 증거 `Saved/Evidence/WD-074/`.
- **미검증**: Windows, 실제 지도에서 요약 줄이 나오는지.
- **남은 것**: `cesium`·`cesium-v1` 캡처는 예전처럼 503 한 건이면 실패한다. Windows 에서 자리·주행 캡처를 손으로 판정할 때는 `--require-lost-summary` 를 직접 준다. 이미 쌓인 잠금 파일은 지우지 않았다.
- 상태: **REVIEW 통과, 병합 전**.

## WD-076 · 직접 만든 거리 견본 (Ocean Ave) · 2026-12-26
- **구현**: 맵 옵션 `?StreetSample=1`(기본 꺼짐). 게임 모드가 오프라인을 강제하고(자격을 읽지 않음) 실제 지도와 같은 땅 준비를 한 뒤 `AStreetSampleActor` 가 보이는 거리를 짓는다. 부품 메시는 실행 중에 코드로 만들어 인스턴스로 깐다. 건물 파일은 `Scripts/Data/build_buildings.py`(범위 인자), 런타임 범위는 `FStreetSampleScope`. HUD 에 "직접 만든 거리 견본", 출처에 "도로·건물: © OpenStreetMap".
- **실제 데이터**: 도로의 자리·폭·높이·차로 수·좌회전 차로·신호 교차로(주행면·그래프), 건물의 자리·외곽선·높이·용도·지은 해(OSM), 해변 땅의 높이(건물 `ele` - `height` 에서 맞춘 직선).
- **지어낸 것**: 건물의 겉모습 전부(외벽·창·색·지붕 꼴·가게 앞·간판 낱말 — 용도·높이·지은 해로 고르는 규칙), 횡단보도·정지선·화살표의 자리, 보도 폭, 나무·야자·가로등·신호등 기둥·의자의 자리, 공원·산책로·난간, 절벽·물가의 모양, 먼 산. Google 화면·사진을 보고 만들지 않았다.
- **도로와의 겹침**: 견본 범위 0채. 받은 범위 전체에서는 3채(`w357144501` 9.61 m², `w357144509` 5.17 m², `r20416816.3` 0.09 m², 모두 견본 중심에서 남동쪽 약 550 m). 빼거나 옮기지 않고 파일과 로그에 적는다.
- **확인**: Mac 격리 전체 시험 PASS(`a6842a3` 의 코드, 새 시험 5개 포함), 작업 트리 `mac-build` 성공, 오프라인 캡처 10장 성공, `test_buildings.py` 통과. 캡처는 만든 쪽이 직접 열어 보며 세 번 고쳤다. **격리 시험의 `WorldDrive.Capture.StreetSample` 은 사진을 찍지 않고 바로 성공으로 끝난다**(건너뜀 수에도 들어가지 않음) — 화면의 증거는 `mac-capture.sh street` 실행뿐이다. 증거 `Saved/Evidence/WD-076/impl/`(`capture-final/`, `capture-first/`, `iso-full/`, `full-extent-overlaps.txt`)
- **미검증**: Windows 빌드·RX 590 성능, 패키지, 사람 주행, 독립 검토. 프레임 시간은 이 Mac 의 참고값(캡처 로그)뿐이다.
- **부족한 점**: ① 보도·잔디·건물에 충돌이 없다(차가 벽을 뚫고, 도로 밖은 WD-075 의 땅 처리에 달렸다) ② 주차된 차·사람·다른 차가 없어 거리가 비어 보인다 ③ 외벽이 규칙의 되풀이라 큰 옆면이 밋밋하고, 실제 그 건물처럼 보이지 않는다 ④ 부두(피어)의 갑판과 절벽 아래 해안 도로가 없다(주행면 데이터 밖) ⑤ 뒷골목·주차장·마당이 한 가지 포장이다 ⑥ 견본 범위 밖은 건물 없는 빈 땅이다 ⑦ 가로수가 한 종류의 모양이고 가까이서 잎이 크다 ⑧ 밤·날씨 없음, 창에는 하늘과 실내만 비친다.

### WD-076 수정 1차 (2026-12-26, CONSULT-071 의 지적)
- **건물 자리 시험(P2-2)**: 알려진 건물 셋의 모서리를 생성기와 따로 셈한 좌표와 대조(0.5 cm 안), 노면 삼각형의 중심이 건물 안에 0개(남북을 뒤집으면 50개 넘게 걸리는 것까지 확인), 실제로 놓인 벽·난간·지붕의 자리와 꼭대기 = 바닥 + 데이터 높이(1 cm 안).
- **캡처 시험(P2-3)**: 찍지 않으면 "건너뜀" 으로 세고, 찍은 그림은 밝기의 흩어짐과 색 수로 단색이 아닌지 본다. 장면 시간 줄에 실제 GPU 이름과 해상도를 적는다.
- **배포(P2-4)**: 건물 파일과 ODbL 고지(`Content/WorldData/Buildings/README.md`)가 `check-staged` 의 필수다. `WD_PKG_STREET_CAPTURE=1 ./Scripts/mac-package-check.sh` 가 패키지에서 견본 사진 10장까지 찍는다.
- **난수(P2-5)**: 한 문장에 하나씩 뽑는다. 시작 로그의 "배치 해시 · 부품 해시" 를 Mac 과 Windows 에서 견준다(Windows 미확인).
- **실패 사유(P2-6)**: `StreetSampleFailed` — "거리 견본을 만들지 못해 연습 코스로 시작했습니다". 없는 건물 파일로 실제 시작 경로를 끝까지 지나는 시험 `WorldDrive.Street.FailureFallback`.
- **층(P2-7)**: 배율이 0.75~1.35 를 벗어나는 층수 태그는 버리고 높이로 나눈다. 남는 높이는 맨 위 민벽. 견본에서 태그를 버린 건물 1채(`w351956004`), 한 층보다 낮아 민벽인 건물 1채.
- **화면**: 가로수 잎을 약 1/3 크기로, 나무 모양을 셋으로. 그늘의 푸른 기를 줄임(스카이라이트 4600 → 4200 K, 그늘에 푸른 기를 더하던 후처리 끔). 노면 균열을 잡음의 등고선에서 곧은 균열로. 위 "부족한 점" ⑦ 은 이것으로 줄었다.
- **고치지 않고 적은 것**: P2-1 의 땅, 해변 끝의 직선, 북쪽 절벽의 어두운 사각형, `roof:shape`, 산책로와 건물 — `KNOWN_ISSUES.md` KI-58.
- **패키지에서 새로 드러난 것 둘(고침)**: ① 견본 코드가 **패키지(게임 타깃)에서는 컴파일되지 않았다** — 에디터 빌드에만 있는 `FStaticMaterial` 인자를 썼다. 1차 구현은 에디터로만 확인해 몰랐다. ② 화면 없는 패키지는 실행 중에 메시를 만들면 엔진이 죽는다(KI-55 와 같은 원인, 코드로 확인). 그 실행에서는 견본을 만들지 않고, `WorldDrive.Street.OfflineWorld` 는 정해진 문구로 건너뛴다(`check_automation_log.py --packaged-headless` 에서만 허용). 그래서 패키지의 견본은 6단계의 사진으로만 확인된다.
- **확인**: Mac 격리 전체 시험 PASS, `mac-build` 성공, 오프라인 캡처 10장, Mac 패키지 점검 PASS(패키지 사진 10장 포함), 파이썬 시험 통과. 에디터·격리 시험·패키지의 해시가 같다(배치 `dd7f335b`, 부품 `9f5e6161`). 증거 `Saved/Evidence/WD-076/impl-fix1/`. 전 사진은 `impl/capture-final/`.
- **원인을 모르는 것**: 패키지의 첫 실행에서 일곱 장면이 프레임당 0.4~1.4초로 느렸다가 마지막 장면에서 정상으로 돌아왔다. 같은 패키지를 한 번 더 돌리니 처음부터 18~35 ms 였다. 처음 그릴 때의 셰이더 준비로 추정하지만 확인하지 못했다. Windows 패키지의 첫 실행에서 볼 것.
- 상태: 승인 (CONSULT-071 재심). 병합 조건은 아래 2차에서 채운다.

### WD-076 2차 (2026-12-26, CEO 가 견본을 직접 달릴 수 있게 + CONSULT-071 재심의 N1~N4)
- **지도**: 견본은 도로망 주행면을 쓰므로 미니맵과 `Tab` 전체 지도가 고칠 것 없이 나온다. 새 시험 `WorldDrive.Street.StartAndMap` 이 진짜 키로 확인하고, 캡처 `street_11`(달리는 중의 미니맵)·`street_12`(전체 지도)가 거리를 배경으로 찍는다.
- **출발 자리**: 바꾸지 않았다. 한 바퀴 A 의 출발선이 견본 구간 안(Broadway 에서 30 m)이고 거리를 똑바로 바라보며(축과 0.2도) 앞으로 178 m 가 자세한 거리다. 같은 시험이 지킨다. 다른 과제(B, Ocean Ave 끝까지)의 출발선은 확인하지 않았다.
- **실행**: `Scripts\PLAY_STREET.bat` → `win-play-map.bat street` → `play_map.py` 의 `street` 모드. 열쇠 파일을 열지 않고, 묻지 않고, 바깥 환경의 열쇠도 지우고 켠다(시험). 견본이 지어졌다는 로그 줄이 없으면 5, 연습 코스로 바뀌었으면 3.
- **견본 밖**: `street_13`(Ocean × Wilshire 45 m 앞), `street_14`(Wilshire × 2nd 45 m 앞). **거리가 끊긴다** — 첫 모퉁이부터 오른쪽에 건물이 없고, Wilshire 에서는 도로와 빈 땅뿐이다. KI-58, WD-078 이 채운다.
- **N1**: 재질 칸마다 텍스처 한 장이 덮는 크기를 넣었다 — 벽 260 cm, 콘크리트 300 cm(재질의 월드 타일과 같은 값), 잎·줄기는 UV 에서 잰 값. 에디터도 같은 값을 쓰도록 고정했다. `mac-package-check.sh` 6단계가 ensure 0건을 확인한다.
- **N2**: 먼 단계의 창에도 창틀·창살의 앞면을 남겼다(부품 해시가 바뀐다). 이 Mac 의 장면 시간은 늘지 않았다.
- **N3**: 보도에 차를 세워 찍었다(`street_15`). 충돌면이 도로 높이라 바퀴가 보도의 높이만큼(15 cm) 잠긴다. 밟는 땅은 바꾸지 않고 설명과 KI-58 만 고쳤다.
- **N4**: 견본의 준비 로그를 "거리 견본의 주행면" 으로, "연습 코스에서는 주행면을 만들지 않습니다" 도 견본에서는 뺐다.
- **시험의 빈 곳**: 벽 인스턴스의 끝점도 외곽선 위인지, 벽의 앞이 건물 밖인지 본다. 변의 일부 칸만 빠진 것과 땅에 묻힌 건물은 여전히 못 잡는다.
- **확인**: Mac 격리 전체 시험, `mac-build`, 오프라인 캡처 15장, Mac 패키지 점검(패키지 사진 15장), 파이썬 시험. 결과와 로그는 `Saved/Evidence/WD-076/impl-fix2/`.
- **미검증**: Windows 전부(더블클릭, 창이 남는 것, 해시, 첫 실행의 느린 프레임), 사람 주행.
- 상태: **REVIEW_REQUIRED**.

### WD-076 3차 (2026-12-26, CONSULT-074 의 병합 조건)
- **배치 결정성**: Windows 패키지만 배치 해시와 도색 수가 달랐다. Mac 에서 견본의 두 파일만 빠른 부동소수점(`float_control(precise, off)`)으로 컴파일하니 도색 25195 가 그대로 재현됐다. 고친 곳: 띠의 칸 수(3.0 m 횡단보도 ÷ 1.5 m), 넓이가 같은 지붕 조각의 순서(0.01 m² 눈금, 같으면 삼각형 번호). 같은 꼴이 될 수 있는 점선의 시작·끝, 갓길 선, 화살표, 횡단보도 막대 수, 간판 변, 볼록 모서리, 모임지붕의 긴 변에도 여유를 넣었다. 나머지 건물 판정(칸 수·층수·맞닿은 벽·가게 높이)은 데이터 194채에서 문턱과의 거리를 계산해 비기는 것이 없음을 확인하고 두었다.
- **새 기준값**: 배치 `a147d016`, 부품 `5f21f5f6`(그대로), 도색 삼각형 24973. 고친 뒤에는 빠른·정밀 두 설정의 종류별 해시가 전부 같다(`Saved/Evidence/WD-076/impl-fix3/fastfp/`). **Windows 패키지에서 같은지는 미확인.** 다르면 로그의 "거리 견본의 종류별 배치 해시" 줄로 종류를 가른다.
- **캡처의 프레임 시간**: 이동 평균 대신 장면마다 마지막 2초의 프레임으로 평균·95%·최대를 낸다. 앞의 두 장면과 주행 장면(11)도 잰다. 12~15 는 재지 않는다. 예전 숫자와 재는 법이 다르다.
- **실패 사유**: 견본이 연습 코스로 대체되면 길 데이터 / 건물 데이터 / 재질 / 화면 없음 / 그 밖을 가려 말한다.
- **다른 과제의 출발선**(시험 `StartAndMap`): B 는 자세한 거리 안(171 m, 남동쪽을 봄), "Ocean Ave 끝까지" 는 약 790 m 남쪽. 자유 주행은 차를 옮기지 않는다. 배포 안내를 고쳤다.
- **street_14 의 길 이름**: 결함이 아니다. 옮겨 놓은 자리가 교차로 면 안이라 앞의 이름을 지킨 것이다. 실제로 돌아 들어가는 완주 시험(과제 A·B)에서 새 길의 이름이 모퉁이를 지나 20 m 안에 나오는지를 단언으로 더했다. 캡처는 교차로 밖의 자리로 물려 찍는다.
- **확인**: 결과와 로그는 `Saved/Evidence/WD-076/impl-fix3/`.
- 상태: **REVIEW_REQUIRED**.

## WD-077 · 미니맵과 전체 지도 · 2026-12-26
- **어디에 나오나**: **자체 도시 실행에서만 나온다.** Google 타일을 쓰는 실행(지금의 실제 지도)에는 약관(3.2.3(e), D-27) 때문에 만들지도 보이지도 않고, 도로망이 없는 연습 코스에도 없다. 지금 사용자가 켤 수 있는 실행에는 아직 하나도 나오지 않는다 — WD-076·078 이 Google 없이 도로망을 켜면 나온다. CEO 의 요구("미니맵이라던지, 전체 맵")는 그때 풀린다.
- **구현** (`3d8617f`): 왼쪽 아래 미니맵(달리는 방향이 위, 세로 320 m, 경로와 다음 체크포인트), `Tab` 전체 지도(북쪽이 위, 길 이름·경로·출발·도착·내 위치·축척, 여는 동안 일시정지, `Tab`·`Esc`·`P` 로 닫음). 판정은 `AWorldDriveGameMode::UsesGoogleTiles` 한 곳, 자료는 `FDriveMapSource` 한 곳(주행면·과제가 바뀔 때만 만든다). 새 데이터와 외부 요청 없음, 지도에도 OSM 출처.
- **수정 1차** (CONSULT-072 조건부 승인):
  - P2-1: 첫 화면과 도로망 전체에서 다운타운의 주요 길 이름 여덟이 모두 나온다. 짧은 길부터 자리를 고르고, 점을 피해 조금 더 떨어진 자리와 길 끝의 바깥도 본다. Santa Monica Blvd 가 빠진 까닭은 순서만이 아니었다 — 순서를 바꾼 뒤에도 빠졌고, 길 선이 교차로마다 끊겨 있어 길이를 짧게 재 "이름이 길보다 너무 길다" 에 걸린 것이었다(끝에서 끝까지로 잰다). 실제 도로망의 시험 `WorldDrive.Functional.Map.StreetNames`.
  - P2-2: `Scripts/Dev/check_no_map_on_google.py`. Google 타일 실행의 로그에 `지도: 도로 정점` 이 있으면 `mac-capture.sh cesium*`, 자리·주행 판정(Windows 의 `win-capture-detail.bat` 포함), `win-map-check.bat` 이 실패한다. 가짜 로그와 가짜 엔진으로 확인했다(`test_check_no_map_on_google.py`).
  - P3-1 `NAN` 매크로 제거, P3-2 경로선의 꺾이는 곳을 원으로 메움(선 굵기가 창 크기를 따르지 않던 것도 함께 고침), P3-3 미니맵 선을 가늘게, P3-4 "출발 · 도착" 글자는 경로가 없는 쪽, P3-5 주행 기록 `PAUSE` 의 text `map` 과 요약의 "전체 지도 N회 시간".
  - 과제가 있으면 전체 지도가 경로와 내 차에 맞춰 열리고, `F` 가 도로망 전체와 오간다(반대 의견 2). 화면의 키 안내에 있다.
- **확인**: Mac 격리 전체 시험, `mac-build`, 지도 캡처 1920×1080·2560×1440 을 직접 열어 봄, 파이썬 시험. 증거 `Saved/Evidence/WD-077/impl/`(1차)·`impl-fix1/`(수정 1차).
- **미검증**: Windows, 실제 Google 실행에서 "없음"(다음에 승인된 실제 지도 실행이 함께 확인한다), 자체 도시 실행에서 켜지는지(WD-076·078 과 합친 뒤), RX 590 의 그리는 시간, 사람의 사용.
- **남은 것**: 닫자마자 원래 속도로 이어진다(CONSULT-072 P3-6 — 사람이 써 본 뒤 정한다). 도로망 전체의 배율에서는 북쪽의 짧은 길 가운데 이름이 짧은 Alta Ave 만 적히기도 한다(칸 크기에 따라).
- 상태: **REVIEW_REQUIRED** (수정 1차 제출).

## WD-075 · 도로 밖에도 땅이 있게 한다 · 2026-12-26
- **원인(코드로 확인, 지시서의 추정과 같음)**: `ARoadNetworkSurfaceActor` 가 도로 삼각망만 충돌로 등록했다. 가장자리를 넘은 차는 떨어지고 3 m 아래에서 자동 복귀했다.
- **구현**(`659f37f`): ① 바깥 땅 `FRoadOuterGround` — 시작할 때 주행면 경계의 정점을 그대로 이음으로 써서 250 m 폭으로 만든다(충돌만). 도로면·데이터 파일·생성기는 그대로다. 높이는 도로 가장자리의 높이를 이은 것이다. ② 땅 위에서는 자동 복귀하지 않는다. 땅의 끝을 넘으면 마지막으로 딛던 면에서 3 m 아래로 떨어졌을 때 복귀한다. ③ 한 시도에서 네 바퀴가 모두 도로 밖인 채 달린 거리의 합이 15 m 를 넘으면 그 시도만 기록에서 뺀다. 기록 규칙 판 r3, r2 기록은 이어받는다.
- **런타임에 만드는 까닭**: 도로면이 바뀌지 않는 것이 저절로 보장되고, 정점을 공유해 이음에 틈이 없다. 도로 밖의 고도 자료가 없어 생성기에서 만들어도 더 정확해지지 않는다. 시작이 약 0.3초 길어진다(이 Mac).
- **폭 250 m 의 까닭**: 처음의 120 m 에서는 여덟 자리 가운데 둘(134·185 km/h)이 끝을 넘어 떨어졌다. 250 m 에서 가장 멀리 간 것은 195 m 다.
- **기록 규칙의 까닭**: 거리로 재면 질러서 **줄어드는 길**의 상한이 속도와 무관하다(직각 모퉁이를 15 m 직선으로 자르면 많아야 약 6 m). 크게 돌아 빨리 지나는 시간의 이득은 막지 못한다(한 모퉁이에 1초 안팎으로 어림, 재지 않음). 잠깐 밟거나 넘은 시도는 남는다. 다만 40 km/h 가 넘으면 1.4초 안에 돌아와야 해서 빡빡할 수 있다 — 사람 주행 전의 제안값이다.
- **확인**: 여덟 자리에서 같은 빠르기로 나가는 실제 차량 시험(같은 주행의 재현은 아니다 — 속도를 차 방향으로만 주어 미끄러짐이 빠진다. 자리 6 은 실제 진행 방향이 차 방향과 약 40° 달랐다)이 고치기 전 코드(`3dea827`)에서 여덟 번 모두 떨어져 실패하고, 고친 뒤에는 복귀 없이 모두 스스로 도로로 돌아온다. 이음 통과 48번(깨끗하고 완만한 가장자리만 — 가파른 곳은 아래 수정 1차)에서 네 바퀴가 함께 뜬 적이 없고 차체 높이 변화는 최대 4.4 cm. 전체 도로망에서 땅이 도로를 덮는 곳·폭 안의 빈틈 없음. Mac 격리 전체 시험 PASS, 워크트리 `mac-build` 성공, Mac 패키지 점검 PASS. 증거 `Saved/Evidence/WD-075/impl/`.
- **바뀐 기존 시험**: 떨어져 복귀하는 것 자체를 보는 시험은 바깥 땅을 끄고 그대로 본다. `Guide.MissedCheckpoint` 의 20 m 비켜 간 바퀴는 새 규칙으로 기록에서 빠져 기대값을 1 → 0 으로 고쳤다. `RealMapClearance` 의 상자 검사는 바깥 땅을 세지 않는다(길 가장자리의 상자가 옆 비탈에 닿은 8곳). 대신 쏘기로 길 위를 덮는지 보고, 비탈의 기울기는 새 시험이 50% 로 막는다(지금 32%).
- **미검증**: Windows 빌드·시험(새 엔진 모듈 `GeometryCore`), 실제 지도 화면, 사람 주행, RX 590 에서의 시작 시간. 화면 캡처와 화면 검수는 하지 않았다(새로 보이는 것은 안내 문구 두 줄뿐).
- **남은 것**: KI-57(땅은 실제 지형이 아니다).
- **수정 1차 (CONSULT-070 조건부 승인 + Windows 시작 시간, `2732a18`)** — 증거 `Saved/Evidence/WD-075/impl-fix1/`
  - **가파른 이음(P2-1)**: 기준을 먼저 적고(`steep-seam-criteria.txt`) 실제 차량으로 달렸다. 처음 땅에서는 32번 가운데 2번이 기준을 넘었다: Pacific Terrace 두 자리(꺾임 16.7°·16.0°)를 땅에서 도로로 20 km/h 에 내려올 때 속도 손실 10.4·9.1 km/h(기준 8). 멈추거나 튀지는 않았다. 적어 둔 대로 땅을 눕혔다: 도로 가장자리에서 12% 보다 가파르게 벗어나는 정점(전체 도로망에서 73개)만 당긴다. 도로면은 그대로다. 막다른 끝도 넣어 열 자리 40번을 다시 달려 모두 통과했다(꺾임 최대 10.1°, 속도 손실 최대 4.0 km/h, 뜬 시간 0초, 차체 높이 변화 최대 13.2 cm).
  - **시작 시간**: Windows 에서 땅이 약 720 ms 라 500 ms 예산을 넘었다. 재 보니 이 Mac 에서 높이 풀이 142 · 삼각분할 72 · 점의 거리 재기 69 · 충돌 등록 59 · 도로 위 빼기 17 · 마무리 10 · 가중치 7 ms 였다. 거의 모두 점의 수를 따라가므로 도로에서 멀수록 간격을 넓혔다(24 m 안 8 m, 80 m 안 16 m, 그 밖 32 m, 바깥 끝의 띠는 8 m). 정점 49,291 → 17,516. 거리도 성긴 격자만 멀리까지 잰다. 뒤에는 23 · 20 · 21 · 18 · 5 · 4 · 2 ms, 합쳐 약 95 ms 다. 같은 비율이면 Windows 에서 땅 약 200 ms, 읽기부터 시작까지 약 260 ms 로 어림한다(**Windows 미검증**).
  - **도로 밖 안내(P2-2)**: 네 바퀴가 도로 밖인 채 3초(제안값)면 돌아가는 방법을 말한다. 막힘 안내 다음, 회전·이탈 안내보다 먼저다. 지도를 불러오는 중의 안내와 결과가 겹치면 지도 안내가 먼저다(전과 같은 순서).
  - **P3**: 이득의 상한·r2 를 이어받는 까닭·여덟 자리의 설명을 사실대로 고쳤다. `Guide.MissedCheckpoint` 에 도로 밖 15 m 안으로 비켜 갔다 되돌아가 완주한 바퀴가 기록되는 경우를 더했다. `above_m` 은 땅 위에서는 땅에서 잰다.
  - **P2-3(실제 지도 화면)**: 하지 않았다, **미확인**. D-27 로 화면이 직접 만든 도시로 바뀌므로 그 화면에서 본다.
  - 새 시험 `OffRoad.SteepSeams`, `OffRoad.ReturnNotice`. 땅의 기울기 한계를 50% → 35% 로 조였다(지금 22%).
- 상태: **REVIEW_REQUIRED**.

## WD-078 1단계 · 다운타운 전체의 땅 자료 · 2026-12-26

상태: REVIEW_REQUIRED. 브랜치 `review/WD-078-ground`(기준 `ed9038c`). 게임 코드·주행면·도로망·건물 파일은 바꾸지 않았다.

- **만든 것**: `Scripts/Data/build_ground.py`(생성·`--check`·`--report`·`--cross-validate`·`--figures`), `ground_mesh.py`(정수 좌표의 제약 들로네, 막 풀이), `ground_figures.py`, `test_ground.py`, `Content/WorldData/Ground/`(자료와 형식 설명 README), `.gitattributes` 두 줄.
- **방법**: 주행면의 경계 변을 고정선으로 넣은 삼각망(길 안은 비움). 높이는 도로 가장자리를 고정하고 건물 바닥의 평균을 자료에 당기는 라플라스 막. 길 둘레 12 m 는 기울기 0.15 까지, 건물 둘레는 땅 높이 ±2.5 m 상자. 부딪히면 길이 이긴다.
- **통과 기준** (`report.txt`, 파일에서 다시 잰 값): 노면을 덮는 면 0 m²(정수 넓이의 합이 정확히 맞고, 직접 겹쳐 본 값은 반올림 오차 2e-13 m²). 이음 정점 5,249개의 높이 차 0, 이음 변 5,249개에 땅의 변이 하나씩, 구역 사이의 틈 0. 기단 3 m 초과 8채는 모두 예외 목록에 있다(목록 밖 0채).
- **예외 8채**: Pacific Terrace 부근의 비탈. 길 옆 기울기 제한에 진 것 `w194210112`(Loews 호텔, 6.4 m) · `w357144508` · `w357144509`, 비탈에 붙어 선 이웃끼리 땅 높이가 다른 것 `w357144491` · `492` · `493` · `496` · `497`.
- **땅 자료로 쓰지 않은 5채**: `r20416817` · `w336889636`(원본에서 ele 에 소수점이 없는 세 채 가운데 둘. 손으로 적은 땅의 표고로 보인다), `w422268412` · `w440292199` · `w440292216`(절벽 위 길가인데 땅이 절벽 아래. 까닭 모름).
- **교차 검증** (`cross_validate.txt`, 2,615채): 흩어서 10묶음 — 중앙값 0.16 m, 95% 0.71 m, 최대 5.8 m. 100 m 칸을 통째로 — 0.19 / 0.85 / 12.0 m(큰 오차는 북서쪽 끝과 Pacific Terrace). 절벽 아래 선은 뺀 집의 높이도 쓰므로 그 둘레의 오차는 조금 작게 나온다. 건물 상자 없이 풀면 3 m 초과는 12채다.
- **이음의 꺾임**: 최대 9.2°(WD-075 의 실제 차량이 통과한 13.2° 안). 이 땅 위를 차로 달려 본 것은 아니다.
- **증거**: `Saved/Evidence/WD-078/ground/`(`report.txt`, `cross_validate.txt`, `test_ground.txt`, `check.txt`, `height_map.svg`·`height_map_labeled.png`, `ocean_ave_sections.svg`·`.png`).
- **미검증·남은 것**: 게임에서 읽기와 읽는 시간(파이썬 0.015초, 언리얼은 재지 않음), Windows 에서 생성 결과가 바이트까지 같은지, 실제 지형과의 대조(독립 고도 자료 없음). 절벽의 기울기 45° 는 지어낸 값, 해변은 바다로 낮아지지 않고 평평하다, 고속도로의 파인 길·PCH 비탈·부두 구조가 없다.

## WD-078 1b · 나머지 길·물가·공원·가로수의 자료 · 2026-12-26

상태: REVIEW_REQUIRED. 브랜치 `review/WD-078-osm`(기준 `4409197`). 외부 요청 0회. 게임 코드·주행면·도로망·건물 파일은 바꾸지 않았다. 언리얼은 실행하지 않았다.

- **만든 것**: `Scripts/Data/build_streets.py`(생성·`--check`·`--report`·`--survey`·`--figures`), `city_osm.py`, `street_figures.py`, `test_streets.py`, `Content/WorldData/Streets/`(새 형식 `worlddrive-streets-v1` 과 README). 고친 것: `build_ground.py`(2판, 형식 v1 유지), `ground_mesh.py`(겹침 삼각망 `Overlay`), `ground_figures.py`, `test_ground.py`, 땅 파일과 README.
- **방법**: 땅의 삼각형에 길·보도·공원의 경계선을 더 그어 나누고 조각마다 종류를 하나 매겼다. 조각의 합이 땅과 같으므로 겹침·틈·뜬 길이 생기지 않는다. 땅은 절벽·PCH·California Incline·Moomat Ahiko Way·물가의 높이를 정해 두고 다시 풀었다.
- **길의 통과 기준** (`streets_report.txt`): 주행면을 덮는 면 2e-13 m²(반올림 오차), 같은 방향으로 두 번 쓴 변 0, 가운데가 두 면에 드는 조각 0, 넓이의 합과 땅의 차 -0.0036 m²(608만 m² 가운데), 안쪽의 열린 변 0, 땅과의 높이 차 최대 3.8 mm(기준 2 cm). 못 넣은 경계선 38 / 24,469개.
- **건물과의 겹침**: 골목·진입로 1,982 m²(106채), 보도 973(108), 광장 756(12), 주차장 480(17), 차도 127(1채, `r6112079`), 나머지 27. 원본의 중심선과 외곽선이 겹치는 곳과 어림한 폭 때문이다.
- **경사**: 차도 표본 5,872개 가운데 10% 초과 44, 15% 초과 8, 20% 초과 3. 가장 심한 곳은 Ocean Avenue 북쪽 끝(-1779, 1748) 24.5% 와 Appian Way(169, -315) 21.7%.
- **땅의 통과 기준** (`ground_report.txt`): 1단계의 기준 모두 통과. 이음 5,249개의 높이 차 0, 꺾임 최대 9.9°, 예외 8채(1단계와 같은 목록, 목록 밖 0), 부두 위 38채는 땅에서 뺐다. 길에서 땅의 끝까지 최소 305 m. 교차 검증 2,604채: 흩어서 중앙 0.16 / 95% 0.67 / 최대 5.1 m, 100 m 칸 0.19 / 0.79 / 9.0 m.
- **시험이 잡은 오류**: 이음의 기울기 제한이 PCH 가장자리의 고정점 하나를 15 m 끌어올려 (-705, 630)에 벽이 서 있었다. `--report` 는 이것을 못 보고 통과로 적었다. 고정점이 0.3 m 넘게 밀리면 생성이 실패하게 했고, 가로 기울기를 7 m 간격으로 재는 시험을 더했다. `--report` 에는 이 검사가 여전히 없다.
- **1단계의 잘못**: 절벽 아래 선으로 쓴 PCH 는 "육지 쪽 차도" 라고 적었지만 바다 쪽이었다. 이번에 육지 쪽 차도로 바로잡았다.
- **실제와 어림**: 자리(길·보도·공원·해안선·신호·나무 332그루)는 OSM. 차도의 폭, 잔디 띠와 포장, 주차장의 면, PCH·비탈길·부두의 높이는 어림. 나무 5,769그루의 자리는 지어낸 것(`invented`)이다.
- **뺀 길 105개**: I-10 20, 부두 위 50, 부두로 내려가는 다리 6, PCH·Incline 을 넘는 보행자 다리 10, 땅 아래 7, 절반 넘게 건물 안 9, 길이 아닌 것 3. 까닭은 파일의 `omitted_ways`.
- **도로망 확장 조사** (`road_network_survey.txt`, 요청하지 않음): 간선 26.6 km(USGS 요청 2,284번), 주택가 23.8 km(2,661), 골목 22.7 km(2,527), PCH 등 trunk 4.3 km(462), 고속도로 2.5 km(272). 점을 함께 쓰는 것을 빼면 간선 + 주택가 4,870번, 골목까지 7,290번, 간선 + 주택가 + trunk 5,329번. 길이에는 이미 도로망에 있는 way 124개가 들어 있다. 다리·터널인 way 10개는 지금 조건으로 못 만든다.
- **증거**: `Saved/Evidence/WD-078/streets/`(`check.txt`, `*_report.txt`, `ground_cross_validate.txt`, `test_*.txt`, `existing_checks.txt`, `road_network_survey.txt`, `streets_*.png`, `beach_sections.png`, `ground/`).
- **미검증·남은 것**: 게임에서 읽기와 읽는 시간(7.3 MB), 삼각형 약 23만 개의 그리기 비용, Windows 에서 생성 결과가 바이트까지 같은지, 실제 지형과의 대조. 폭 5 mm 미만의 조각 101개(법선을 땅에서 가져와야 한다). 부두로 내려가는 다리는 시작 부분에서 땅과의 사이가 0.3 m 뿐이다. 동쪽 가장자리의 칸 (4, 0)이 비어 있다. I-10 의 자리는 메워진 땅이다.

### WD-078 1b 수정 1차 · 2026-12-26 (CONSULT-076 조건부 승인의 병합 전 조건)

상태: REVIEW_REQUIRED. `816e175` 위. 외부 요청 0회, 언리얼 실행 없음, 게임 코드·주행면 불변.

- **바로잡음 1**: 위 1b 의 "땅과의 높이 차 최대 3.8 mm(기준 2 cm)" 는 **길의 모양을 시험하지 않는다.** 면의 높이를 땅에서 읽으므로 늘 통과한다.
- **바로잡음 2**: "땅 파일은 v1 그대로라 호환된다" 는 틀린 말이었다. **읽히지만 부두 건물 38채가 공중에 뜬다. 읽는 쪽을 고쳐야 한다.**
- **새 검사**: `--report` 가 차도를 따라 2 m 마다 폭 전체의 가로 기울기를 잰다. 12% 초과는 까닭이 있는 예외 목록에 있어야 한다. 고치기 전 자료에 돌리면 실패했다: 12% 초과 1,256 m, 20% 초과 742 m(가운데와 차도 끝만 비교하면 521 m, 검토의 값은 약 570 m), 최대는 Moomat 바깥 차도의 옹벽.
- **고친 뒤**: 12% 초과 870 m, 20% 초과 436 m, 최대 53%. 모두 예외 13개 way 안이다: 북서쪽 끝(Adelaide Drive, Ocean Avenue 끝) 407 m, Appian Way 382 m, Seaside Terrace 45 m, Moomat 위쪽 연결로 20 m, 부두 다리 아래 12 m, Arcadia Terrace 4 m. 자리는 `Content/WorldData/Streets/README.md` 의 표.
- **모양**: PCH (-724, 639) 의 쐐기와 Moomat·Incline 의 폭 불일치를 없앴다. 두 비탈길에는 길가 주차 폭을 두지 않는다(Moomat 은 `expressway=yes`, Incline 은 다리).
- **새 기록이 찾은 결함**: "못 넣은 경계선 38개" 는 모두 더해 292 m 였고 하나는 101 m 였다. 끝점이 주행면에 1~3 mm 로 붙은 선을 통째로 버리고 있었다. 고친 뒤 33 m, 가장 긴 것 3.1 m.
- 고정점 밀림과 못 넣은 띠의 변도 파일에 남아 `--report` 가 본다(밀림 0). 동쪽 빈 칸 (4, 0)을 채웠다. 차도 위에 서던 실제 나무 19그루(줄의 나무 3 포함)는 1그루가 남았고 `trees_on_assumed_road` 에 있다.
- 길 높이의 근거(`height_source`), 종류의 근거(`kind_basis`), 채운 면(`filled`)을 파일에 적었다.
- **시험**: 땅 19개, 길 15개, 두 `--check`, 기존 주행면·도로망·건물 검사 통과. 증거 `Saved/Evidence/WD-078/streets-fix1/`(`crossfall_before.txt`, `crossfall_after.txt` 포함).
- **한계**: 예외인 way 안에서 적힌 최대값보다 작은 새 결함은 잡지 못한다.
### WD-078 1c · 2026-12-26 (USGS 3DEP 격자로 땅과 길을 다시 만듦)

상태: REVIEW_REQUIRED. `7f4c2c9` 위. 이 작업에서 외부 요청 0회(격자는 CTO 가 받아 둔 것), 언리얼 실행 없음, 게임 코드·주행면·도로망 파일 불변.

- **격자**: 28 MB TIFF 를 정수 cm + zlib 3 MB 로 저장(손실 최대 5 mm). 기존 점 조회 1,168점과 절대 중앙 0.6 cm, 95% 2.1 cm. 출처와 확인한 것은 `Data/Elevation/README.md`. 원본 DEM 의 해상도와 측량 연도는 미확인.
- **땅과 격자의 차** (차도·건물·값 없는 곳 제외): 중앙 6 cm, 95% 23 cm (기준 10 / 40 cm). 삼각형 69,999개(1b 의 1.43배, 기준 1.5배).
- **이음**: 주행면과 mm 까지 같고 꺾임 최대 10.7°(기준 13.2°). 벽이 주행면에 붙은 자리에서는 땅이 격자와 최대 5.0 m 다르다(기울기 한도를 지키려고).
- **차도의 가로 기울기 12% 초과**: 870 m → 212 m. 20% 초과 436 m → 143 m. 최대는 53% → 59% 로 줄지 않았다. 예외 way 는 13개로 수가 같지만 내용이 바뀌었다: Appian Way 382 m 와 Seaside Terrace, Arcadia Terrace, 부두 다리 아래가 없어지고 북서쪽 끝은 407 m → 184 m(격자의 끝에 걸친 곳), 나머지는 2 ~ 8 m 짜리 28 m.
- **건물**: 바닥을 격자에서 정했다. 자료와 1 m 넘게 어긋난 13채는 격자를 따랐다. 기단 3 m 초과 예외가 29채로 늘었다. 지어낸 평평함이 없어지고 실제 비탈이 나온 것이다.
- **고친 결함**: 고정선에 1 ~ 3 mm 로 붙은 점에서 시작하는 경계선을 통째로 버리던 것(최장 39 m)을 고쳤다. 못 넣은 경계선 27 m, 최장 2.5 m.
- **바꾼 검사**: 넓이의 합의 한도를 0.01 → 0.05 m² 로 늘렸다. 차이 0.014 m² 전부가 비스듬한 바깥 둘레를 나눈 점의 mm 반올림에서 나온다는 것을 따로 재서 확인했다. 새 검사로 땅과 격자의 차, 한 자리의 혹(2 m)이 들어갔다. 막으로 푼 땅이 없어져 교차 검증은 뺐고, 대신 건물 자료와의 차이를 잰다.
- **시험**: 땅·길 시험, 두 `--check`, 기존 주행면·도로망·건물 검사. 결과와 그림은 `Saved/Evidence/WD-078/real-ground/`.

**달릴 수 있는 길을 넓히는 조사** (`build_streets.py --survey`, 요청 없음, 주행면은 바꾸지 않음): 격자만으로 간선·주택가의 종단을 모두 낼 수 있다. 지금 도로망의 조건(다리·터널·통행 불가 제외, 경사 15%)으로 간선 24.8 km, 주택가 21.8 km, 골목 20.4 km 이고 모두 지금의 9.5 km 와 이어진다. 경사로 빠지는 길은 없다. 분리된 차도는 양쪽을 따로 센 길이다. **주행면 생성기에 실제로 넣어 보지는 않았다.**

- 첫 묶음 제안은 아래 "1c 마무리"에서 고쳤다(Colorado Ave 는 일방통행).

**남은 문제**: 두 다리의 둑이 파인 I-10 을 가로막는다. I-10 은 길로 칠해지지 않았다. 격자 밖의 땅과 부두의 높이는 어림이다. 실제 차량으로 지나 보지 않았고 게임 화면으로 본 적이 없다.

### WD-078 1c 마무리 · 2026-12-26 (CONSULT-076 재심의 병합 전 조건)

상태: REVIEW_REQUIRED. `1c29ed7` 위. 외부 요청 0회, 언리얼 실행 없음, 주행면·도로망·게임 코드 불변.

- **P2-1 Olympic Blvd**: "차도의 중심선과 격자의 차 0.3 m 이하" 검사를 먼저 넣자 고치기 전 자료가 실패했다(68곳, 최대 0.71 m, Olympic 86 m). 벽 아래의 표본을 뺀 맞춤으로 바꾼 뒤 최대 0.29 m. 격자의 끝에서 밖의 지어낸 높이가 안쪽 노면에 섞이던 것도 고쳤다. 어림한 폭이 벽 너머로 나간 것은 그대로다: 차도의 끝이 벽 아래보다 최대 3.9 m 높다.
- **P2-2 기단**: 까닭을 원본 격자로 재서 쓴다. 28채는 실제 비탈, `w357144508` 은 이음이 만든 것이다.
- **P2-3**: "기울기 15% 한도"를 "높이를 15% 원뿔 안에 둔다"로 고쳤다. 원뿔 안의 기울기는 막지 않는다.
- **P3**: 넓이 한도를 0.01 m² 로 되돌리고 바깥 둘레의 반올림을 따로 뺀다. 안쪽 구멍은 여전히 잡힌다(시험으로 확인). NAD83/WGS84 를 다루지 않는 것과 EPQS 대조가 독립된 검증이 아닌 것을 README 에 적었다.
- **P2-4 조사**: 일방통행을 지키며 두 방향을 따로 본다(회전 금지는 보지 않는다). 이미 달릴 수 있는 길이는 주행면 위인지로 다시 쟀다.

| 고리 | 길이 | 이미 주행면 | 두 방향 | 최대 경사 |
|---|---|---|---|---|
| **1 (첫 묶음 제안)** Ocean → Wilshire → Lincoln → Santa Monica Blvd | 2.56 km | 1.19 km | 된다, 전 구간 양방향 | 2.3% |
| 2 Ocean → Wilshire → Lincoln → Colorado | 3.37 km | 1.60 km | **적힌 순서로만** (0.86 km 가 일방통행) | 2.7% |
| 북쪽 Ocean → Montana → Lincoln → Santa Monica Blvd | 4.23 km | 1.79 km | 된다 | 2.3% |
| 남쪽 Ocean → Colorado → 4th St → Pico | - | - | 안 된다 (I-10 다리의 자료 없음) | - |

- **가로 기울기**: 12% 초과 212 → 224 m, 최대 59 → 65%. 조금 늘었다. 북서쪽 끝(184 → 188 m)과 새로 적힌 땅의 동쪽 끝(12 m) 때문이고 둘 다 격자의 끝이다.
- 증거 `Saved/Evidence/WD-078/real-ground-fix1/`.

## WD-078 2단계 · 다운타운 전체의 건물 껍데기와 구역 · 2026-12-26

상태: REVIEW_REQUIRED (Opus 5.6 서브에이전트가 구현). 브랜치 `review/WD-078-shell`(기준 `8b542f4`). 주행면·밟는 땅·차량·카메라·거리 견본의 파일은 바꾸지 않았다.

- **만든 것**: 맵 옵션 `?CityDistrict=1`(기본 꺼짐, 오프라인 강제) → `ACityDistrictActor`. 200 m 구역마다 땅·노면·차선·연석 메시 하나와 건물 껍데기 메시 하나(`UStaticMesh::BuildFromMeshDescriptions`). 둘을 나눈 까닭은 껍데기만 켜고 꺼 비용을 재기 위해서다(지시서의 "합친다" 와 다른 점). 창·층은 재질 무늬(`Scripts/Editor/create_city_materials.py`)이고 벽의 실제 크기를 UV 로 준다. 자료를 읽지 못하면 테스트 트랙으로 돌아가고 화면에 알린다.
- **실제 데이터**: 건물의 자리·외곽선·높이(어림 114채: 1채는 층수에서, 113채는 가정), 용도, 도로의 자리·폭·높이·차로 수, 신호 교차로의 자리(OSM, USGS). **지어낸 것**: 외벽 색·재료·창·가게 앞·지붕 꼴·지붕 설비, 공원·마당·모래·절벽의 색 구분, 보도 폭, 차선·횡단보도의 자리, 바다와 먼 산.
- **통과 기준** (Mac M3 Pro): 2,739채 모두 있음(뺀 것 0, 도로 위로 나온 3채는 로그에 적음). 꼭대기 높이 오차 최대 0.000 cm. 벽 점 68,514 가운데 바깥 방향을 판정하지 못한 것 18. 만드는 시간 0.42~0.49초(기준 3초). 구역 166 + 136, 정점 498,987, 섹션 413, 메시 43.6 MB + 텍스처 5.0 MB(계산값).
- **비용** (첫 판의 값. 재는 방법이 틀려 아래 수정 1차의 절대값으로 바꿨다. 1920x1080, 켬 - 끔 중앙값, `cost-final.txt`): 거리 높이 8곳 -1.15 ~ -2.75 ms, 위에서 2곳 +0.48 / +0.41 ms. **거리 높이의 음수는 껍데기가 공짜라는 뜻이 아니다** — 건물이 뒤의 땅·바다·하늘을 가려 그 비용이 준 것이다. RX 590 에서는 재지 않았다.
- **거리장**: 만든 조각 308개 모두 거리장이 없다(KI-59).
- **남은 화면 결함**(첫 판. 만든 쪽이 직접 본 것. 중앙선과 Pico 는 수정 1차에서 고쳤다): 길가 부품·나무·신호등이 없어 비어 보인다(3단계) · 중앙선이 신호 없는 갈림에서 끊긴다(2nd St 와 Broadway 앞) · Pico 갈래에서 연석이 계단처럼 끊기고 배수로 끝이 뾰족하다 · 해변 집 둘레가 모두 모래이고 PCH 가 없다 · 공원과 포장의 경계가 삼각망 모양대로 각지다 · 절벽의 흙·덤불 무늬가 얼룩처럼 딱딱하다 · 큰 유리에 잔 점무늬 · 자료 범위 밖은 건물 없는 갈색 벌판 · 가게 진열대가 가까이서 네모 조각으로 보인다.
- **확인**: Mac 격리 전체 시험 250개 통과(`200a7eb`, 새 시험 6개 포함, 본문 건너뜀 16), `mac-build` 성공, 오프라인 캡처 성공, `mac-play.sh city` 40초 실행 종료 코드 0. 실행 메모리의 최대 상주 크기는 연습 코스 2,521 MB, 구역 도시 2,630 MB(한 번씩만 잰 값). **`WorldDrive.Capture.CityDistrict` 는 `-WDCaptureCity` 없이는 아무것도 찍지 않고 성공으로 끝나며 건너뜀 수에도 들어가지 않았다**(수정 1차에서 고침) — 화면의 증거는 `mac-capture.sh city` 뿐이다. 증거 `Saved/Evidence/WD-078/shell/`(`capture-final/` 이 마지막 사진 12장, `capture-first/`·`capture-second/` 는 고치기 전).
- **측정의 흠**: 두 번째 캡처는 다른 작업의 UE 가 도는 동안 시작했다. 비용은 UE 가 없는 것을 확인하고 시작한 세 번째 값만 쓴다.
- **미검증**: Windows 빌드(MSVC)·시작 시간·RX 590, 패키지(첫 판은 패키지에서 컴파일되지 않았다. 수정 1차에서 고침), 사람 주행, 독립 검토와 화면 검수.

### WD-078 2단계 수정 1차 (2026-12-26, CONSULT-075 의 조건)

상태: REVIEW_REQUIRED. 구현 `6208717`, WD-076 병합 `6ef40ea`(b8b888a)·`8773007`(3차 3fd9a20 포함). 아래 확인은 모두 `8773007` 의 코드로 했다.

- **메시 만들기**: 견본과 도시가 `RuntimeStaticMesh::Build` 하나를 쓴다. 패키지에서 컴파일되지 않던 생성자, 화면 없는 패키지의 크래시, 비어 있던 UV 밀도(`UVChannelData`)를 여기서 고쳤다. 층 나누기 한도도 한 곳이다. 견본의 값은 그대로다(배치 `a147d016`, 부품 `5f21f5f6`, 도색 24973). 화면 없는 패키지는 까닭을 말하고 연습 코스로 간다.
- **시험**: 캡처 시험이 건너뜀으로 세어지고, 사진의 밝기와 색 수를 본다. `play_map.py` 필수 목록에 도시 자료를 넣었다. `Parse` 의 `Sources` 이름을 바꿨다(MSVC C4458).
- **화면**: 주차장 옆벽을 단색으로 바꿔 유령 그림자를 없앴다. 연석이 갑자기 어긋나는 57곳을 비스듬히 잇고 사이를 보도로 메웠다(보이기만 한다. 밟는 땅은 그대로). 가지가 둘뿐인 이음매에서 노란 중앙선을 이었다. 도색 높이를 실제 노면에서 읽어 정지선 앞 차선이 노면에 묻히던 것도 고쳤다.
- **그 밖**: "맵 표시" 문구, `r.VSync` 되돌리기, 로그의 껍데기 해시 `ef525d70`·도색 해시 `1c1b85a2`, 주택가 사진(`city_13`), KI-59 갱신, KI-60 추가.
- **비용** (Mac M3 Pro, 1920x1080, Medium, 화면 비율 67%, ms. **통과 판정이 아니다** — 기준은 RX 590 2560x1440 에서 자리마다 95% 16.7 ms 이하이고 재지 않았다):

| 자리 | 프레임 중앙 / 95% | GPU 중앙 / 95% | 게임 스레드 중앙 / 95% | RHI | 재질 몫(GPU) | 그림자 몫(GPU) |
|---|---|---|---|---|---|---|
| 03 Wilshire·2nd | 15.59 / 23.33 | 15.51 / 22.27 | 2.02 / 2.27 | 1.50 | +0.25 | +0.53 |
| 04 2nd·Broadway | 14.64 / 22.32 | 14.48 / 21.42 | 2.04 / 2.28 | 1.46 | +0.14 | +0.54 |
| 05 Broadway·Ocean | 15.33 / 23.09 | 15.18 / 22.26 | 1.95 / 2.19 | 1.50 | +0.03 | +0.29 |
| 06 Ocean·Wilshire | 15.82 / 23.82 | 15.67 / 22.79 | 1.93 / 2.14 | 1.51 | +0.17 | +0.51 |
| 07 Ocean 북쪽 | 15.63 / 23.48 | 15.46 / 22.45 | 1.92 / 2.18 | 1.49 | +0.02 | +0.29 |
| 08 Pico | 15.73 / 23.54 | 15.55 / 22.60 | 1.99 / 2.23 | 1.44 | +0.09 | +0.30 |
| 11 외벽 | 15.47 / 23.23 | 15.31 / 22.29 | 1.98 / 2.23 | 1.43 | +0.02 | +0.43 |
| 13 주택가 | 14.21 / 21.89 | 14.00 / 20.92 | 1.96 / 2.17 | 1.42 | 0.00 | +0.31 |

  이 Mac 에서는 여덟 자리 모두 95% 가 16.7 ms 를 넘는다. 95% 가 중앙값보다 약 8 ms 큰 까닭은 확인하지 않았다. 렌더 스레드 값은 프레임과 거의 같아 GPU 를 기다린 시간이 섞인 것으로 보이므로 CPU 비용으로 읽지 않는다.
- **확인**: 격리 전체 시험 271개 통과(본문 건너뜀 19). `mac-build` 성공. 캡처는 도시 13장, 견본 통과, ensure 0건. `mac-package-check.sh` 통과: 화면 없는 패키지 시험 271개 통과(건너뜀 24, 그 가운데 5개는 패키지에서만), 패키지 사진은 견본 15장·도시 13장, ensure 0건, 해시 넷이 에디터와 같다. 증거 `Saved/Evidence/WD-078/shell-fix1/`.
- **남은 화면 결함**: Pico 는 짧은 구간이라 연석의 꺾임이 아직 보이고 배수로 모서리가 각지다 · 흰 차선은 차로 수가 달라지는 이음매에서 끊긴다(일부러 잇지 않음) · 먼 그림자 없음(KI-59) · 위 첫 판 목록의 나머지.
- **미검증**: Windows 전부(MSVC 빌드, `win-capture.bat city`·`city-cost`), RX 590 의 비용, 사람 주행, 재심과 화면 검수.

### WD-080 생성기 시험 · 2026-12-26 (첫 묶음 Ocean → Wilshire → Lincoln → Santa Monica Blvd)

상태: REVIEW_REQUIRED. 브랜치 `review/WD-080`(`fa5e231` 위). 시험 스크립트 `Scripts/Data/experiment_first_loop.py`(2단계에서 생성기로 옮기고 지웠다. `5c1deee` 에 있다). **달리는 주행면·도로망과 생성기는 바꾸지 않았다**(앞뒤 해시 같음). 외부 요청 0회, 언리얼 실행 없음.

- **결론**: 기존 생성기로 새 교차로 12곳 가운데 11곳이 그대로 통과한다. 고리가 지나는 새 교차로 9곳(곧게 지나는 7곳, 모퉁이 2곳)은 모두 통과한다. 실패는 고리 안쪽의 7th St × Arizona Ave 하나다.
- **실패의 까닭**: 땅이 아니라 높이를 고르게 하는 규칙이다. `build_road_network.py` 는 이웃 세 점의 값을 점 사이의 거리를 보지 않고 평균한다. OSM 의 점이 1.3 m 로 붙은 자리에서 실제 약 2% 인 길에 10.4% 가 생긴다. 새 엣지만 ±10 m 의 거리 평균으로 바꾼 판(`--even`)은 12곳과 전체 판정이 모두 통과했다. 이 규칙은 시험에만 있다.
- 범위는 4th St ~ Lincoln, Santa Monica Blvd ~ Wilshire 의 다각형이다. 안쪽의 5th ~ 7th St 와 Arizona Ave 도 들어간다. 새 길 약 3.3 km, 엣지 56개. 고도 점 405개는 격자에서 읽었다(격자와 기존 캐시의 차 중앙 0.6 cm, 최대 6.5 cm).

| 교차로 | 자리 (동, 북 m) | 새것인가 | 통제 | 차로 | 폭 m (어림) | 종단 경사 % 기존 → 거리 평균 | 교차로 면 경사 % | 결과 기존 → 거리 평균 | 최소 내각 ° |
|---|---|---|---|---|---|---|---|---|---|
| 4th Street × Wilshire Boulevard | -241, 788 | 바뀜 | traffic_signals | 4/3/4/2 | 14/10.5/14/7 | 2.8 → 2.8 | 2.1 → 2.1 | 통과 → 통과 | 5.711 |
| 4th Street × Arizona Avenue | -94, 637 | 바뀜 | traffic_signals | 2/3/2/3 | 7/10.5/7/10.5 | 2.8 → 2.8 | 2.7 → 2.7 | 통과 → 통과 | 5.712 |
| 4th Street × Santa Monica Boulevard | 50, 489 | 바뀜 | traffic_signals | 4/3/4/3 | 14/10.5/14/10.5 | 2.4 → 2.4 | 2.8 → 2.8 | 통과 → 통과 | 5.704 |
| Lincoln Boulevard × Wilshire Boulevard | 108, 1127 | 새것 | traffic_signals | 5/5/5/3 | 17.5/17.5/17.5/10.5 | 2.2 → 2.0 | 2.4 → 2.4 | 통과 → 통과 | 6.077 |
| Arizona Avenue × Lincoln Boulevard | 256, 977 | 새것 | traffic_signals | 2/5/2/5 | 7/17.5/7/17.5 | 9.2 → 1.9 | 2.2 → 2.1 | 통과 → 통과 | 5.704 |
| Lincoln Boulevard × Santa Monica Boulevard | 401, 828 | 새것 | traffic_signals | 4/5/5/5 | 14/17.5/17.5/17.5 | 5.3 → 2.5 | 5.4 → 3.1 | 통과 → 통과 | 5.286 |
| 7th Street × Wilshire Boulevard | 22, 1043 | 새것 | traffic_signals | 4/2/6/2 | 14/7/21/7 | 2.8 → 2.8 | 1.6 → 1.6 | 통과 → 통과 | 4.58 |
| 6th Street × Wilshire Boulevard | -66, 957 | 새것 | traffic_signals | 4/2/6/2 | 14/7/21/7 | 2.1 → 2.1 | 2.0 → 1.8 | 통과 → 통과 | 4.612 |
| 5th Street × Wilshire Boulevard | -155, 871 | 새것 | traffic_signals | 4/4/5/2 | 14/14/17.5/7 | 4.0 → 2.5 | 1.6 → 1.4 | 통과 → 통과 | 5.28 |
| 5th Street × Arizona Avenue | -7, 721 | 새것 | traffic_signals | 2/3/2/4 | 7/10.5/7/14 | 2.7 → 2.4 | 2.1 → 2.4 | 통과 → 통과 | 5.269 |
| 5th Street × Santa Monica Boulevard | 137, 574 | 새것 | traffic_signals | 4/4/5/4 | 14/14/17.5/14 | 2.5 → 2.2 | 3.1 → 2.9 | 통과 → 통과 | 6.002 |
| 6th Street × Santa Monica Boulevard | 224, 659 | 새것 | traffic_signals | 4/2/5/2 | 14/7/17.5/7 | 5.7 → 2.3 | 1.5 → 1.5 | 통과 → 통과 | 5.585 |
| 7th Street × Santa Monica Boulevard | 312, 744 | 새것 | traffic_signals | 4/3/5/3 | 14/10.5/17.5/10.5 | 3.6 → 2.0 | 2.2 → 2.2 | 통과 → 통과 | 5.897 |
| 6th Street × Arizona Avenue | 81, 804 | 새것 | traffic_signals | 2/2/2/2 | 7/7/7/7 | 5.7 → 2.4 | 2.6 → 2.2 | 통과 → 통과 | 6.139 |
| 7th Street × Arizona Avenue | 169, 890 | 새것 | traffic_signals | 2/2/2/2 | 7/7/7/7 | 10.4 → 2.8 | 2.9 → 3.5 | **실패** → 통과 | 6.34 |

차로와 폭은 그 교차로에 닿는 엣지마다의 값이다. 폭은 모두 차로 수 × 3.5 m 의 어림이고, 차로 수는 7th St 의 일부만 어림이다.

- **고리**: 두 방향 모두 이어진다. 2.56 km, 일방통행 0 m, 새로 만든 길이 1.39 km. 중심선과 좌우 바퀴선의 표본 15,336개가 모두 면 위에 있다. 최대 경사 5.2%(거리 평균 3.4%).
- **회전 제한**: 모퉁이 넷 모두 OSM 자료가 **있다**. 전부 U턴 금지(`no_u_turn`)라 고리를 막지 않는다. 고리의 길에 걸린 좌회전 금지 둘은 Santa Monica Blvd 에서 4th St 로 꺾는 것이라 직진하는 고리와 상관없다. OSM 에 적힌 것만 본 것이고 현장 표지와 대조하지는 않았다.
- **기존 부분**: 넓히지 않고 돌리면 두 파일 모두 커밋된 것과 같은 바이트다. 넓히면 **파일 전체는 달라지고 정점 번호도 처음부터 밀린다.**

| 기존 자료 | 전체 | 그대로 | 달라진 것 |
|---|---|---|---|
| 도로망 엣지 (기록의 바이트) | 132 | 128 | 4th St 에서 밖으로 12 m 나가던 토막 넷 |
| 도로망 노드 | 124 | 119 | 토막의 끝 넷, Montana Ave 의 통제 값(모름 → 없음) |
| 주행면 삼각형 (좌표) | 7,175 | 7,025 (거리 평균 7,019) | 모두 4th St 의 세 교차로(Wilshire, Arizona, Santa Monica Blvd)와 그 진입부 |

- 바뀌거나 사라진 id 를 `santa_monica_drills.json` 은 쓰지 않고, 경로 목록 `santa_monica_routes.json` 은 쓴다. 합칠 때 다시 만들어야 한다.
- 새 면에 걸리는 건물 외곽선은 없다. 가장 가까운 것은 0.8 m (238, 1010). 새 정점과 격자의 높이 차는 중앙 0.08 m, 최대 0.38 m.
- **새 끝**: 바깥 둘레의 길은 교차로에서 12 m 만 나가고 끊긴다. 더 가면 땅이다.
- **미검증**: 게임에서 읽기, 실제 차량, 땅·길 자료(`Content/WorldData/Ground`, `Streets`)를 새 가장자리에 맞춰 다시 만드는 것, 차선·신호의 화면, Windows.
- 증거 `Saved/Evidence/WD-080/`: `as_is/`(기존 규칙), `even/`(거리 평균). 각각 `report.txt`, 시험 도로망·주행면, `plan.svg`.

### WD-080 2단계 · 2026-12-26 (첫 묶음을 실제 주행면에)

상태: REVIEW_REQUIRED. 브랜치 `review/WD-080`(`95700f9` 위). 외부 요청 0회. 언리얼은 이 단계에서 돌리지 않았다(결과는 아래 "수정 1차").

- **기록 열쇠**: 세 과제 모두 그대로다(`downtown.loop.a#c8-f7c2028e|1480m`, `downtown.loop.b#c11-2a7ebe0f|1970m`, `ocean.northbound#c16-bba67993|2730m`). 게임의 셈을 `Scripts/Data/drill_record_keys.py` 로 옮겨 바꾸기 전 자료에서 게임 시험에 적힌 값 셋이 나오는 것을 먼저 확인했다.
- **높이 규칙**: 새 엣지 58개는 거리 ±10 m 평균(`height_smoothing`), 기존 129개는 예전 규칙.
- **새 과제** `downtown.loop.lincoln`(링컨 한 바퀴): 우회전 넷, 약 2.53 km, 체크포인트 18. 일방통행 없음, OSM 의 회전 제한에 걸리는 것 없음. 목록의 끝에 더해 앞 과제들의 순서는 같다.

| 기존 자료 | 전체 | 그대로 | 달라진 것 |
|---|---|---|---|
| 도로망 엣지 | 132 | 129 | 4th St 밖으로 나가던 토막 셋이 길게 이어짐 |
| 도로망 노드 | 124 | 121 | 그 토막의 끝 셋 |
| 주행면 삼각형(좌표) | 7,175 | 7,021 | 4th St 의 세 교차로(Wilshire, Arizona, Santa Monica Blvd)와 진입부 |
| 바퀴선 경로 | 198 | 189 | 위 세 교차로 |
| 폭이 바뀌는 이음 | 26 | 26 | |
| 차로 유지 경로 | 187 | 181 | 위 세 교차로 |
| 고리 후보(시험용, 8개) | 8 | 5 | 셋이 5th · 6th St 를 도는 것으로 바뀜 |

고친 기대값(허용 오차는 그대로):

| 무엇 | 전 → 뒤 | 자리 |
|---|---|---|
| 정점 / 삼각형 / 군집 | 6202 / 7175 / 77 → 8284 / 9622 / 116 | `test_road_surface.py` |
| 도로망 SHA-256 | fbd47ace… → 566d9360… | `test_road_surface.py`, 과제 파일 |
| 바퀴선 경로 | 198 → 297 | `test_road_surface.py`, `RoadSurfaceIntegrationTests.cpp` |
| 차로 유지 경로 / 차로 이음을 끄면 나가는 것 | 187 / 44 → 289 / 63 | `test_road_surface.py`, (경로) `RoadSurfaceIntegrationTests.cpp` |
| (엣지, 방향) / 기본 차로가 달라진 방향 | 238 / 20 → 348 / 36 | 같은 두 곳 |
| 폭이 바뀌는 이음 / 넓은→좁은 | 26 / 23 → 39 / 36 | `RoadSurfaceIntegrationTests.cpp` |
| 끝 노드 / 통과 도로가 있는 군집 / 회전 전용을 건너뛰는 방향 | 34 / 31 / 5 → 42 / 43 / 10 | `test_road_surface.py` |
| 과제 수(자유 주행 포함) | 3(4) → 4(5) | `RoadGuideTests`, `RoadGuideDrivingTests`, `RealMapStartTests`, `StreetSampleTests`, `DriveMapFunctionalTests`, `VisualCaptureTests` |
| 새 시험 | `WorldDrive.Functional.Guide.LoopLincolnFullDrive` | `expected-tests.txt` |

- **형식이 바뀐 검사 셋** (검토할 것): ① 표본이 면의 끝 1 mm 에 걸려 못 읽은 자리의 한도 10개를 진입부 수의 5% 로(전 7/201, 지금 12/292. 안쪽은 계속 0) ② "지키는 차로가 줄어든 곳이 없다" 를 다섯 방향의 목록으로(KI-61) ③ 방향별 차로 합이 전체보다 작은 엣지 0 → 1개(Wilshire Blvd 30 m, OSM 의 1+1/4).
- **땅·길**: 다시 만들어 판정 통과. 처음에는 "못 넣은 경계선" 이 44.7 m 로 한도 40 m 를 넘었다. 잃은 선의 거의 전부가 주행면 가장자리와 6 mm 안에서 겹친 선, 곧 이미 있는 경계였다. 겹친 선을 세지 않게 고쳐 4.9 m 다. 바깥 땅(WD-075)은 게임이 주행면에서 실행 중에 만들므로 자료가 없다.
- **건물**: 외곽선 자료 둘도 다시 만들었다. 지시서에는 없던 것인데, 변마다 적힌 "길까지의 거리" 가 주행면에서 나오기 때문이다. 달라진 것은 그 값뿐이다(견본 2채, 구역 115채). 외곽선·높이는 같고 새 길에 걸리는 건물은 없다. 새 길가의 벽이 가게 앞면으로 바뀌는지는 화면으로 봐야 한다.
- **스테이징**: 파일 이름이 같아 목록은 그대로다. 길 자료(`Streets`)는 전처럼 게임이 읽지 않고 싣지도 않는다.
- **언리얼에서 재야 하는 값**(바꾸지 않고 남김): 곧게 40 m 가면 나가는 폭 계단 5곳, `WDExtended` 의 교차로 관통 324/4, 회전 중 안내의 예외 목록, 지도 글자의 겹침, 바깥 땅의 크기·시간, 읽기·색인 500 ms.
- **증거** `Saved/Evidence/WD-080/real/`.

### WD-080 수정 1차 · 2026-12-26 (노면, 언리얼 시험, CONSULT-078)

상태: REVIEW_REQUIRED. 브랜치 `review/WD-080`(`932ddd7` 위). 외부 요청 0회. Windows 재시험은 CTO.

위 2단계 절에서 바뀐 것: 못 읽은 끝의 "5% 한도" 는 자리마다 경계까지 1 mm 이하로, 경계선 한도 40 m 는 10 m(길 자료 전체)로 바꿨다. 정점·삼각형은 아래 값이 최신이다.

- **노면** (Windows 첫 시험의 실패). 자리는 Santa Monica Blvd × **Lincoln**(g122925016)과 5th 앞(e406467535)이다. 법선 속도는 차 가운데 아래 삼각형의 기울기로 재는데, 가로로 평평한 띠가 12 ~ 21 m 안에 1 ~ 2.1% 로 비틀려 들어가 이웃 삼각형의 기울기가 갈렸다. 새 길에만 규칙 셋을 넣었다(`docs/ROAD_NETWORK_PLAN.md` 16장): 전이 30 m, 짧은 몸통에서는 이음을 지나 이어지는 전이(다섯 곳), 볼록한 교차로 둘의 노드 높이(7th × Arizona -35 mm, 5th × Wilshire -24 mm. 도로망 파일이 아니라 주행면에서. 실제 땅보다 약 3.5 · 2.7 cm 낮춘 것이다).

| 법선 속도의 목표를 넘은 과제 (60 fps) | 넓히기 전 | 고치기 전 | 고친 뒤 | 고정값(그대로) |
|---|---|---|---|---|
| 대표 관통 | 6 | 8 | 6 | 6 |
| 고리 | 0 | 1 | 0 | 0 |
| 폭 계단 | 0 | 0 | 0 | 0 |
| 전부 관통(`WDExtended`) | 10 | 20 | 10 | 10 |

  대표의 여섯은 넓히기 전의 여섯과 자리·값이 같다(4th × Colorado, Moomat Ahiko, 근접 군집 g3260392217 의 넷).
- **그대로인 것**: 도로망·과제 파일의 해시, 옛 삼각형 7,021개, 네 과제의 열쇠(게임 로그에서 확인). 정점 / 삼각형은 8284 / 9622 → 8692 / 10030.
- **완주** (60 fps, 복귀·전복 0): 링컨 246.7초 18/18, 이탈 최대 17 cm, 법선 속도 최대 12.8(고치기 전 17.2). A 151.2초, B 193.9초, Ocean 252.9초는 전과 같다.
- **놓친 모퉁이** `WorldDrive.Functional.OffRoad.LincolnMissedTurns`: 링컨 한 바퀴의 두 모퉁이에서 40 · 65 km/h 로 직진해 나갔다. 떨어지지 않고 자동 복귀 0회. 가장 멀리 40.4 m 밖. 스스로 돌아오기 6.4 ~ 10.6초, R 로 바로.
- **늘어난 과제**(이름으로 확인):
  - 대표 79 → 141. 옛 79개는 그대로이고 62개는 모두 새 교차로 아홉이다: g122925012 · g122925016 각 10, g122925014 · g123138338 · g123138340 · g123138343 · g123261712 · g123519175 · g123519178 각 6. 시험 시간 15초 → 23초.
  - 전부 324 → 522. 198개 모두 새 군집 39곳. 돌지 못하는 넷은 그대로.
  - 곧게 40 m 가면 나가는 폭 계단 5 → 7. 둘은 새 Lincoln Blvd 의 이음 4002816355 · 4002816360.
  - 끝 34 → 42. 전에도 42곳을 모두 달렸다(기록 `ends-recovery-60fps.csv` 의 42줄 모두 통과). 낡은 것은 고정 숫자뿐이었다. 시험 시간 10초 → 13초.
- **체크포인트 528 / 529**: 셈의 차이가 아니다. 파이썬도 528.267 → 528 이고, 시험에 529 로 잘못 옮겨 적었다. 반올림의 경계까지 가까운 것은 한 바퀴 B 의 960.490 m(10 mm), 링컨의 1546.524 m(24 mm), A 의 198.474 m(26 mm)다. 셈은 mm 정수에서 시작하는 배정밀도라 컴퓨터마다 갈리지 않지만, 주행면이 그만큼 움직이면 열쇠가 바뀐다. 5 mm 안으로 들어오면 실패하는 검사를 넣었다. B 의 여유는 기록을 지키려고 늘리지 않았다.
- **길 이름**: Arizona Ave 는 자리가 있었는데 먼저 놓인 이름이 막고 있었다. 막은 이름 하나를 제 길의 다른 자리로 옮기게 고쳤다(한 바퀴 A 와 자유 주행 포함). 링컨의 경로 화면에서 Colorado Ave 는 화면 끝에 짧게만 보여 규칙대로 적지 않는다. 시험에 그 한 화면만 예외로 적고 보이는 길이를 함께 단언한다.

| 시간 (Mac, 화면 없음) | 넓히기 전 | 고치기 전 | 고친 뒤 |
|---|---|---|---|
| 읽기·검증 | 20.8 ms | 27.8 ms | 29.7 ms |
| 색인 + 충돌 + 시작 자세 | 101.3 ms | 130.9 ms | 137.9 ms |
| 바깥 땅 기하 / 충돌 | 76 / 18 ms | 101 / 22 ms | 105 / 23 ms |
| 바깥 땅 정점 / 삼각형 | 17,516 / 29,320 | 22,060 / 36,601 | 22,468 / 37,009 |

- **시험**: 격리 전체 273개 통과. `WDExtended` 통과(522개 완주). 30 · 120 fps 의 `Surface.Integration`(8개)과 `WDExtended` 통과, 초과는 30 fps 5 · 1 · 0 · 9, 120 fps 6 · 0 · 0 · 9 로 모두 고정값 안. 작업 폴더의 `mac-build.sh` 성공. 파이썬 검사 다섯 묶음과 `--check` 통과. 언리얼 시험 뒤에 바뀐 코드는 파이썬 검사 하나(반올림 여유)뿐이다.
- **화면** (`capture/`, 임시 자리 다섯은 커밋하지 않음): 새 교차로 둘에 차선·연석·보도가 이어지고 Arizona Ave 이름이 보인다. 만든 쪽이 본 것이고 독립 검수는 받지 않았다. 고칠 것으로 보이는 것 둘: 두 모퉁이의 바깥쪽에 보도가 둥근 원판으로 삐져나온다. 12 m 에서 끊긴 길의 끝이 바로 맨땅이라 길이 더 있는지 멀리서 알기 어렵다.
- **증거** `Saved/Evidence/WD-080/fix1/`: `run1`(고치기 전), `run4-full`, `run4-extended`, `fps30-*`, `fps120-*`, `capture`, `real`.
- **남은 것**: Windows 재시험, 패키지, 사람의 주행.

### WD-080 마무리 · 2026-12-26 (CONSULT-078 재심, 화면 검수, main 합침)

상태: DONE(병합 `2f32b0b`, Windows 277개·RX 590 은 `Saved/Evidence/WD-080/windows-3/`). **마지막 판은 이 절의 끝 "다섯째 지시".** main `bf74546`(WD-079)과 `888eb6e`(WD-081)을 합쳤다. 외부 요청 0회. 생성 결과 파일·네 과제의 기록 열쇠는 바이트까지 그대로다.

- **재심의 P3**: 노드를 옮기는 양의 상한 50 mm(넘으면 생성 실패, 시험 추가). 낮춘 두 교차로는 잡음이 아니라 실제로 볼록한 땅이라고 고쳐 적었다. 대표 관통을 옛 군집 79·새 군집 62 로 나눠 단언한다. 정정: 수정 1차에서 옛 관통 324개가 "모두 그대로" 라고 본 것은 정확하지 않다 — 여섯(`g122898681`)은 엣지가 `e404024407_35_0` 에서 `e404024407_0_0` 으로 바뀐 과제다.
- **화살표 (검수 N1)**: 도색은 OSM 의 차로 표시만 보고 좌회전 화살표를 그렸다. 이제 그 방향으로 달려 만나는 교차로에서 왼쪽으로 들어갈 주행면이 있을 때만 그린다(일방통행을 지키고, 꺾이지 않는 이음매는 지나서 본다). 그린 진입로 39, 뺀 진입로 14:
  - Wilshire Blvd: 2nd(`e404024417` 앞), 5th(`e404024412` 뒤), 6th(`e404024413` 뒤), 7th(`e404024404` 뒤), **Lincoln(`e404024415` 뒤)**
  - Lincoln Blvd: Arizona(`e397487931` 앞), **Santa Monica Blvd(`e397487933` 앞)**
  - Santa Monica Blvd: 5th(`e406467545` 뒤), 6th(`e406467527` 뒤), 7th(`e406467544`·`e406467528` 뒤)
  - Ocean Ave, Colorado Ave 앞: `e197409446` 앞, `e384964552`·`e997222832` 뒤 (부두 쪽과 일방통행 Colorado)
  - 시험 `WorldDrive.City.LeftArrows` 가 생성기의 진입·진출 쌍으로 따로 대조한다. 거리 견본도 같은 규칙을 쓴다. 길 자료의 좌회전 금지와 손으로 대조해 그린 화살표에 걸리는 것이 없었다.
  - 좌회전 차로를 가르는 굵은 흰 선은 그대로 남는다. 막음판과 우회전 화살표는 WD-081 과 합친 뒤에 한다.
- **횡단보도·정지선 (검수 R2)**: 자료의 누락이 아니라 규칙의 문제였다. 두 모퉁이에는 신호등(노드 `122925012`·`122925016`)과 횡단 자리(모퉁이에서 약 13.6 m, zebra)가 자료에 있다. 그런데 주행면이 두 길만 덮어 가지가 둘이라 "같은 길의 이음매" 로 보고 건너뛰었다. 30도 넘게 꺾이면 교차로로 보게 고쳐 둘 다 그린다. 가지 둘인 74곳 가운데 꺾이는 것은 이 둘뿐이다.
- **캡처**: `city_30`~`38`(35~38 은 두 모퉁이 100 m·50 m 앞, 길 위 1.2 m 에 놓은 카메라이고 차 안의 시점은 아니다), `48`~`51`(링컨 한 바퀴를 실제로 달려 두 모퉁이 80 m 앞의 미니맵, 경로, 도로망 전체. 시험 `WorldDrive.Capture.NetworkMapLincoln`). 만든 쪽만 보았고 독립 검수가 필요하다.
- **도시의 값** (WD-081 을 합치기 전): 건물 2739, 땅 73244 · 노면 10030 · 연석 59040 · 껍데기 175027 삼각형은 합치기 전과 같다. 도색 39248 → 39202. 껍데기 해시 `9ee43795` → `971ea318` 은 삼각형 수가 같으므로 WD-079 가 해시에 UV 를 모두 넣은 까닭으로 본다(옛 계산으로 되돌려 대조하지는 않았다). 도색 해시 `2d854e18`. 해시를 단언하는 시험은 없다.
- **사람이 달릴 때 먼저 볼 자리** (재심 P3-G): `e406467536`(Santa Monica Blvd, Lincoln 앞), `e1073985590`(Arizona Ave, 5th 앞).
- **시험, WD-081 을 합치기 전 판(`f645ff1`)**: Mac 격리 전체 276개 통과(본문 건너뜀 21), 교차로 관통 522개 완주(`WDExtended`), `mac-build` 성공. 증거 `Saved/Evidence/WD-080/merge/`.

#### main `888eb6e`(WD-081)까지 합친 판 (`9fbd78c`)

(이 판의 한도와 결함은 아래 "다섯째 지시" 에서 풀었다.) Mac 격리 전체 277개 가운데 276개 통과, `WorldDrive.City.OfflineWorld` 하나가 실패한다. 한도 둘을 넘었고, 한도는 올리지 않았다.

| 항목 | WD-081 (병합판) | 합친 판 | 한도 | |
|---|---|---|---|---|
| 전체 섹션 | 418 | **446** | 430 | 넘음 |
| 연석 밑에서 뒤집힌 땅의 면 | 210 | **283** | 260 미만 | 넘음 |
| 뒤집힌 면의 두께 | - | 최대 3.72 cm | 4.1 cm 미만 | 안 |
| 남긴 연석이 보이는 차도를 막는 길이 | 3.0 m | 5.7 m | 10 m 미만 | 안 |
| 부두 바닥판 위로 나온 땅 | 0 | 실패 없음 | 0 | 안 |
| 연석이 남았는데 잇지 못한 단 | 0 | 0 (고치기 전 1) | 0 | 안 |

- **섹션이 는 까닭**: 주행면이 있는 200 m 구역이 35곳에서 45곳이 되었고, 구역마다 노면·연석·도색 섹션이 더 든다. 446 의 내역은 땅 170·부두 1·자료 밖의 땅 4, 건물 껍데기 136, 연석 46, 노면 45, 도색 42, 바다·산 2 다.
- **새 구역 열 곳** (남서 모서리의 동, 북 m): (-400, 800) (-200, 800) (-200, 1000) (0, 600) (0, 800) (0, 1000) (200, 600) (200, 800) (200, 1000) (400, 800).
- **뒤집힌 면의 자리**: 새 구역 열 곳에 94개, 나머지 구역에 189개. 많은 곳은 (0, 1000) 22, (-200, 800) 20, (200, 800) 16, (0, -200) 14, (0, 400) 13. 땅이 연석 밑으로 물러나는 변이 4,521 → 6,445 로 43% 늘 때 뒤집힌 면은 35% 늘었다. 새 종류의 결함이 아니라 길이 늘어난 만큼 는 것으로 본다. 화면에서 하나씩 보지는 않았다.
- **고친 것**: 잇지 못한 단은 Lincoln Blvd(동 272, 북 947 m, 깊이 1 m)였다. 앞 20 cm 만 열린 단을 다 연 것으로 보고 건너뛰어 나머지 80 cm 가 서 있었다. 일부만 열린 단도 마저 연다(`CityLandCurbs.cpp`).
- **자료**: 주행면·땅·길·건물 네 파일은 WD-080 의 것 한 벌이고 땅의 SHA-256 검사를 지난다.
- **해시**: 껍데기 `971ea318`, 도색 `2d854e18`, 땅 `82b59931`. 정점 932,673, 메시 81.9 MB. 해시를 단언하는 시험은 없다.
- **`mac-build`** 성공. **Mac 패키지 점검** 통과: 도시 사진 31장(기대 장수도 31), ensure 0. 화면 없는 패키지 시험은 `OfflineWorld` 를 건너뛰므로 **이 통과는 위의 한도 초과를 덮지 않는다.**
- **교차로 관통(`WDExtended.Surface`)** 통과.
- **만든 쪽이 사진에서 본 것**: 막힌 쪽을 가리키는 화살표는 없고 두 모퉁이의 횡단보도·정지선이 나온다. **나쁜 것**: Lincoln Blvd 의 Santa Monica Blvd 50 m 앞(`city_38`) 오른쪽에서, 합치기 전에는 이어지던 연석이 끊기고 작은 연석 토막 하나가 혼자 서 있다. (**정정**: 연석이 아니라 땅 조각이었다. 아래 "다섯째 지시".)
- **미검증**: 이 판의 Windows, 독립 화면 검수, 비용(RX 590), 사람 주행.
- **증거** `Saved/Evidence/WD-080/merge2/` (`full/`, `package/`, `capture/`, 자리를 센 로그 `city-where/`, `extended/`).

#### 다섯째 지시: 한도 둘과 홀로 솟은 토막 · 2026-12-27 (`950d478`, main `83b9aa2` 까지)

- **섹션의 한도**: 종류마다 따로 본다. 땅·부두 ≤ 땅의 구역 + 1, 노면 = 주행면이 있는 구역, 연석 ≤ 그 구역 + 1, 도색 ≤ 그 구역, 껍데기 ≤ 136, 자료 밖의 땅 ≤ 4, 바다·산 2, 전체 ≤ 450. 지금 땅 170 · 부두 1 · 노면 45 · 연석 46 · 도색 42 · 껍데기 136 · 자료 밖의 땅 4 · 바다·산 2 = 446. 지시에 없던 "자료 밖의 땅 4" 는 앞에서 땅·부두에 섞어 세었던 것이다. 연석이 하나 많은 까닭: (-200, -200) 구역에는 연석만 있다. 노면은 삼각형의 가운데로, 연석은 변의 가운데로 구역을 정해서다.
- **뒤집힌 면의 한도**: 연석이 선 변의 5.5% 이하. 두께 4.1 cm 미만은 그대로.
- **`city_38` 의 토막은 연석이 아니었다**: 그 자리에 그린 연석은 없다. 주행면과 진입로 사이에 남은 0.04 m² 의 땅 조각이 15 cm 솟아 있었다. 열린 두 끝 사이의 연석은 고치기 전에도 가장 짧은 것이 2.2 m 였다. 그래서 규칙을 땅에 두었다: **사방이 차도나 주행면인 1 m² 미만의 땅은 맞닿은 차도로 바꾼다**(`CityLandCurbs.cpp`). 지시한 연석 길이의 시험(1.5 m 이상)도 더했다.
- **없어진 조각 19개** (동, 북 m, 괄호 뒤는 m²): (-1227, 1375) 0.35, (-1235, 1381) 0.39, (-1363, 1467) 0.05, (-1370, 1473) 0.04, (-1497, 1560) 0.03, (-1504, 1566) 0.04, (-192, 728) 0.07, (-491, 602) 0.74, (-564, 777) 0.01, (140, 1084) 0.14, (360, 859) 0.16, **(368, 849) 0.04**, (379, 819) 0.02, (430, -415) 0.01, (458, -523) 0.02, (467, 229) 0.19, (536, -532) 0.02, (696, -69) 0.21, (74, -149) 0.02. 다음으로 작은 것은 1.23 m² 이고 그대로 둔다.
- **충돌**: 보이는 연석과 땅에는 처음부터 충돌이 없고, 밟는 땅은 노면 가장자리에서 턱 없이 이어진다. 조각을 낮춰도 남는 충돌이 없다.
- **시험이 잡는가**: 규칙을 끈 판에서 `OfflineWorld` 가 "19" 로 실패한다(`neg-island/`).
- **뒤집힌 면의 가까운 사진** (세 구역에서 두께가 큰 것 하나씩, 0.7 m 와 1.6 m 높이, `look1/city_ta`~`tc`): 뒤집힌 면은 보이지 않고 구멍도 없다. 그러나 **다 가려지지는 않는다**: 바로 옆 땅의 끝이 연석 윗면의 길 쪽으로 몇 cm 쐐기 모양으로 나와 있다. 가장자리에서 4 cm 안에 있는 땅의 점이 연석 밑으로 함께 물러나지 않아서로 본다(코드로 확인하지는 않았다). 1 m 안에서 보이고 거리 사진에서는 알아보지 못했다. 고치지 않았다.
- **결과** (Mac): 격리 전체 277개 통과(본문 건너뜀 21), `mac-build` 성공, 도시 사진 31장(1920x1080) 통과. 뒤집힌 면 281 / 6,445 = 4.4%, 두께 최대 3.72 cm. 막는 연석 5.7 m, 잇지 못한 단 0, 열린 두 끝 사이의 연석은 가장 짧은 것이 2.2 m. 땅의 해시 `64302e5f` 만 바뀌었다(껍데기 `971ea318`, 도색 `2d854e18` 그대로).
- 만든 쪽이 본 사진: `city_38` 의 토막이 없어졌다. `city_06`(잘린 연석)과 `city_08`(Pico 의 외톨이 보도, 톱니 연석)의 결함은 그대로이고 WD-082 에서 한다. 지도 코드는 바뀌지 않아 48~51 은 다시 찍지 않았다.
- **미검증**: Windows, RX 590 비용, 독립 화면 검수, 이 판의 Mac 패키지(앞 판 `9fbd78c` 는 통과), 사람 주행.
- **증거** `Saved/Evidence/WD-080/merge3/`.

## WD-081 · 새 땅과 나머지 길을 화면에 보이기 · 2026-12-26

상태: REVIEW_REQUIRED (Opus 5.6 서브에이전트가 구현). 브랜치 `review/WD-081`(기준 `fa5e231`), 구현 `08a4e44`. 주행면·밟는 땅·충돌·차량·카메라 값은 바꾸지 않았다.

- **만든 것**: `Content/WorldData/Streets/santa_monica_streets.json` 의 면을 읽어 땅의 삼각망 **대신** 그린다(`CityLand.cpp`). 이 면을 모두 합치면 땅과 같아 겹쳐 그리는 곳이 없다. 종류 19가지는 정점 색의 바이트로 넘기고 재질 하나(`create_city_materials.py` 의 GROUND)가 골라 칠한다. **구역마다 땅의 섹션 하나**다.
- **높이**: 차도·골목·주차장은 자료의 땅 그대로, 보도·길가 잔디·포장·광장은 15 cm 위, 공원·모래·맨땅 등은 맞닿은 것에 맞춘다. 높이가 다른 두 면 사이에는 같은 점으로 옆면을 세운다.
- **주행면과의 이음**: 보이는 차도·골목·주차장과 맞닿은 가장자리 545변(1,499 m)에서는 연석을 세우지 않는다. 그 변은 두 면의 점이 1 mm 까지 같다(틈 0, 턱 0). 나머지 4,704변은 땅이 연석 밑으로 4 cm 들어간다.
- **부두**: 바닥판·다리·기둥·난간을 그려 `deck` 건물 38채가 바닥판 위에 선다. 외곽선과 건물 자리는 자료(OSM), **높이는 어림**이고 **두께·기둥·난간·다리의 폭과 난간벽은 지어낸 것**이다. 땅이 바닥판보다 최대 4.4 cm 올라온 곳이 있어 바닥판을 6 cm 올렸다.
- **바다**: 평평한 판을 자료의 물 높이(접평면)를 따르는 격자로 바꿨다.
- **달릴 수 없는 길**: 새 차도에는 차선도 정지선도 없다. 미니맵과 전체 지도의 코드는 고치지 않았다.
- **자료가 없거나 틀릴 때**: 형식·원점·종류의 이름·점 번호·땅 파일의 SHA-256 을 보고, 어긋나면 까닭을 말하고 도시를 짓지 않는다(원래의 실패 처리로 연습 코스). 스테이징과 `play_map.py` 의 필수 목록에 넣었다.

**크기와 시간** (Mac M3 Pro, 로그의 "구역 도시" 줄. 메모리는 계산값):

| | 전 `fa5e231` | 후 `08a4e44` |
|---|---|---|
| 섹션 | 417 | 418 (부두 1) |
| 땅·길의 삼각형 | 73,243 | 283,645 + 옆면 45,408 + 부두 13,136 |
| 연석의 삼각형 | 41,887 | 38,564 |
| 정점 | 520,290 | 862,122 |
| 메시 | 45.5 MB | 75.7 MB |
| 만드는 시간 | 0.51초 | 0.89초 |

**비용** (`mac-capture.sh city-cost`, 1920x1080, 화면 비율 67%, 같은 날 이어서 한 번씩, ms. 전 → 후):

| 자리 | GPU 중앙 | GPU 95% |
|---|---|---|
| 03 Wilshire·2nd | 15.58 → 15.54 | 22.05 → 22.12 |
| 04 2nd·Broadway | 14.30 → 14.48 | 26.43 → 21.68 |
| 05 Broadway·Ocean | 15.37 → 15.42 | 22.55 → 22.74 |
| 06 Ocean·Wilshire | 15.63 → 15.75 | 22.59 → 22.52 |
| 07 Ocean 북쪽 | 15.50 → 15.55 | 22.10 → 22.15 |
| 08 Pico | 15.63 → 15.61 | 22.59 → 22.62 |
| 11 외벽 | 15.13 → 15.23 | 22.12 → 22.19 |
| 13 주택가 | 14.07 → 14.15 | 20.97 → 21.06 |

  중앙값의 차이는 -0.04 ~ +0.18 ms 다. **목표(0.5 ms 이하)를 지켰다는 증거로 쓰지 않는다**: 목표 PC 는 RX 590 이고, 이 Mac 의 값은 장면이 달라도 14~16 ms 에 몰려 있어 작은 차이를 가려낼 수 있는지 확인하지 않았다. 새 자리 일곱 곳(PCH·부두·해안선 등)의 비용은 재지 않았다.

- **확인**: Mac 격리 전체 시험 272개 통과(본문 건너뜀 19). 새 시험 `WorldDrive.City.LandData`(읽기, 겹친 면 0, 넓이의 합, 이음 변, 틀린 자료의 거부, UV 까지 보는 해시), `OfflineWorld` 에 실제 메시의 대조(섹션 수 한도, 종류별 넓이 = 자료, 이음의 틈·턱, 부두 건물, 다리의 시작, 바다의 높이). `mac-build` 성공. 오프라인 캡처 20장. Mac 패키지(`WD_PKG_CITY_CAPTURE=1 mac-package-check.sh`) 통과: 화면 없는 시험, 도시 사진 20장, ensure 0건, 해시 셋이 에디터와 같다. **그 앞의 첫 실행은 실패했다**: 시험 전체는 통과했지만 이어지는 차량 설정 대조 실행이 로그를 한 줄도 남기지 않고 Segmentation fault 로 끝났다. 같은 코드로 다시 돌린 두 번째에서는 통과했다(`package/run1-FAIL.log`). **정정**: 처음에 "원인은 찾지 못했다, 크래시 보고서 없음" 이라고 적었는데 틀렸다. 보고서가 있었고(`package/WorldDrive-2026-12-26-215630.ips`), 엔진 시작의 경합이다(KI-62). 증거 `Saved/Evidence/WD-081/`(`isolated/`, `cap-city/`, `cost-before1/`, `cost-after1/`, 먼저 한 번 더 잰 `cost-after0/`, `package/`).
- **바꾼 시험 기준**: "비스듬히 이은 연석의 단" 을 40곳 초과에서 1곳 이상으로 낮췄다. 57곳 가운데 2곳만 남았다. **정정**: 처음에 "나머지 55곳은 모두 차도와 맞닿아 연석이 없어졌다" 고 적었는데 51곳만 그랬고, 4곳은 연석이 남았는데 잇지 못한 단이었다(수정 1차에서 고침). 연석 뒤 땅의 높이 허용은 1.05 cm 다(단을 메운 보도의 점이 1 cm 높다). 연석 밑으로 물리며 뒤집힌 면 190개는 뒷면이라 보이지 않는다(두께 4.1 cm 미만을 시험이 본다).
- **만든 쪽이 사진에서 본 것**: 좋은 것 — PCH·California Incline·골목·공원의 산책로·부두가 제자리에 보이고, 물가가 이어지고, 보도와 잔디 띠의 경계가 또렷하다. 나쁜 것 —
  1. Pico(`city_08`)에서 주행면이 좁아지는 곳: 연석과 배수로가 혼자 서 있고 그 **뒤에 아스팔트 주머니**가 보인다. OSM 폭의 차도가 주행면보다 넓고 사이에 얇은 포장 조각이 끼어서다. **정정**: Pico 한 곳의 결함처럼 적었는데 도시 전체에 약 326 m 있었다(CONSULT-079 의 계산. 수정 1차에서 고침).
  2. 바닷가 주차장(`city_17`)에 밝은 줄이 남아 **주차선처럼 보인다.** 차선이 아니라 주차장 조각 사이의 종류 없는 땅이다.
  3. California Incline(`city_15`)의 바다 쪽 비탈은 잔디·포장·모래의 경계가 삼각망 모양대로 각지고 번진다.
  4. 부두의 바닥판은 빛을 받으면 모래와 비슷해 판자로 읽히지 않고, 건물은 다른 곳과 같은 아파트 껍데기라 부두답지 않다.
  5. 주택가(`city_13`)의 잔디 띠가 한 뼘 폭의 초록 줄로 보이는 곳이 있다(자료의 폭 그대로). 나무·길가 부품이 없어 PCH 와 주차장이 비어 보인다.
- **미검증**: 사람 주행, 화면 검수, Windows 의 설치 버전(게임 타깃). Windows 의 첫 결과는 아래에 따로 적었다.
- **남은 문제**: 보이는 땅과 밟는 땅이 다르다(KI-60). 새 차도로 나가면 차는 밟는 땅을 따르므로 뜨거나 묻혀 보인다. 터널 입구 두 곳에는 벽이나 어둠이 없다(지시서에 없어 하지 않았고 사진도 찍지 않았다). `roads`·`controls`·`objects` 는 아직 읽지 않는다.
- **패키지 점검**: 도시 사진의 기대 장수를 13에서 20으로 고쳤다(`mac-package-check.sh`).
- **합칠 때**: `CityMeshes.cpp` 의 `HashSection` 은 WD-079 와 글자까지 같은 수정이다. 해시가 바뀐다: 껍데기 `9fc5ec3d`, 도색 `0add0e38`, 땅(새로) `9f649ece`. `mac-capture.sh`·`win-capture.bat` 의 도시 사진 이름 줄, `CityDistrictTests.cpp` 의 캡처 부분은 WD-079 와 겹칠 수 있다.

### WD-081 Windows 첫 결과 (`bdab8b2`, CTO 가 실행, 2026-12-26)

수정 1차 **전**의 코드다. 원문 `Saved/Evidence/WD-081/windows-1/summary.md`.

- 에디터 빌드 성공(경고 C4701 하나). 전체 시험 272개 통과(본문 건너뜀 19), 도시 사진 20장, ensure 0. 해시 셋이 Mac 과 같다. 만드는 시간 2.52초.
- **비용** (RX 590, 1440p Medium, 화면 비율 67%, 거리 8곳, WD-078 의 실측과 한 번씩 비교): GPU 평균 +0.13~+0.31 ms 로 조건(0.5 ms 이하)을 지켰다. 프레임 평균은 +0.38~+0.56 ms 로 GPU 보다 더 늘었고 까닭은 확인하지 않았다.
- **프레임 95% 의 최대는 17.37 ms(`city_06`)로 기준 16.7 ms 를 넘었다**(이전 최대 16.58). 넘은 자리는 06·07·08·11, 05 는 16.70 으로 경계다.
- CTO 결정: WD-079(화면 고정 비용, 약 -4 ms)를 먼저 병합하고, WD-081 을 합쳐 다시 잰다. 95% 가 16.7 ms 이하일 때만 병합한다.

### WD-081 수정 1차 · 2026-12-26

상태: REVIEW_REQUIRED (Opus 5.6 서브에이전트가 구현). 지시 `Saved/Evidence/WD-081/order-fix1.md`, 검토 CONSULT-079. 구현 `4db9b76`. 자료 파일과 생성기, 주행면·밟는 땅·충돌·차량·카메라 값은 바꾸지 않았다.

**시험을 먼저 바꿔 고치기 전 코드에서 실패하는 것을 봤다** (`fix1/before-fix-FAIL.log`):

| 시험 | 고치기 전 | 고친 뒤 | 기준 |
|---|---|---|---|
| 남긴 연석이 보이는 차도를 막는 길이 (25 cm 마다, 뒤 20·60·100 cm 가 모두 차도) | 299.2 m | 3.2 m | 10 m 미만 |
| 부두 바닥판·다리 위로 나온 땅 | 35.41 m², 최대 14.2 cm | 0 | 0 |
| 연석이 남았는데 비스듬히 잇지 못한 단 | 4 (단을 여는 코드만 끈 실행. 아래) | 0 | 0 |

- **막던 연석**(P1-1): 자료를 읽은 뒤 연석의 뒤를 20 cm 마다 짚어, 60 cm 와 100 cm 뒤가 모두 차도면 그 구간을 연다. 사이의 얇은 조각은 1 m 폭으로 잘라 차도로 바꾼다. 180구간 356 m 를 열었고 차도로 바뀐 넓이는 약 50 m² 다. 열린 곳 사이에 1.5 m 못 되게 남는 토막도 뺀다. 자를 때 이웃 삼각형도 같은 점에서 나눠 겹침과 틈이 없다(`LandData` 가 본다). 검토의 326 m 와 시험의 299 m 는 재는 방법이 다르다. 남은 3.2 m 는 20~30 cm 짜리 끝토막이다.
- **잇지 못한 단**(P1-2): 네 곳 모두 한쪽 연석이 없어져 비스듬히 이을 상대가 없었다. 단의 연석도 빼고 뒤를 22 cm 만 낮췄다. 시험의 첫 판은 도로 끝의 변(`BoundaryEnd`)을 이웃으로 보지 않아 이 네 곳을 놓쳤다(고치기 전 로그에는 다른 한 곳만 있다). 고친 시험으로, 단을 여는 코드만 끄고 돌리면 검토의 네 곳을 위치와 깊이까지 그대로 잡고 실패한다(`fix1/negative-steps-not-opened.log`). 첫 판이 잡았던 한 곳(동 81, 북 -57 m)은 폭의 단이 아니라 되돌아 나오는 뾰족한 땅의 끝(폭 약 20 cm)이라 시험의 정의에서 뺐다: 이웃이 30 cm 못 되는 토막이면 그 너머의 방향을 본다. 게임의 `SmoothSteps` 에는 이 규칙이 없어 그 자리를 단으로 보고 연석을 약 4 m 비스듬히 잇는다("비스듬히 이은 단 2곳" 가운데 하나. 처음에 "그대로다" 라고 적은 것은 틀렸다).
- **부두와 다리**(P2-1): 바닥판 밑의 보도·포장은 15 cm 올리지 않는다. 다리의 바닥이 땅에 닿아 있는 첫머리에서는 그 자리의 땅 83.6 m² 를 뺐다.
- **다리 입구**(P2-2): 콘크리트 턱(높이 84 cm)으로 막았다. **지어낸 것이고 충돌이 없어 차는 통과한다.** 나머지 길 끝 37곳은 4단계에서 정한다.
- **P3**: 1(C4701), 2(거부한 까닭도 본다. "모르는 종류" 시험은 실제로는 구역을 읽다가 거부된 것이라 종류의 차례를 바꾼 시험을 더했다), 3(한도 60), 4(바다 높이를 재질 매개변수로), 5(재질의 글과 종류 번호를 스크립트와 대조, 에디터에서만), 6(주차장 사이의 좁은 틈 4,499 m² 를 주차장으로. 종류 없는 땅을 어림해 바꾼 것이다) 모두 했다.
- **높이 규칙**: `CityLand::MakeHeights` / `FHeights::At(종류, 점)` 으로 꺼냈다. 부두 밑의 예외가 더해진 것 말고는 같은 규칙이다.
- **재질**: 부두 바닥은 어두운 판자에 3 m 마다 이은 자리. 비탈의 풀·흙·모래 경계를 잡음으로 흩었고, 비탈에는 포장이 나오지 않는다.

**크기** (Mac, 로그의 "구역 도시" 줄): 섹션 418 → 418, 땅·길의 삼각형 283,645 → 287,496(+1.4%), 옆면 45,408 → 46,409, 부두 13,136 → 13,154, 연석 38,564 → 38,670, 정점 862,122 → 866,175(+0.5%), 메시 75.7 → 76.1 MB, 만드는 시간 0.89 → 0.98초(한 번씩). 해시: 껍데기 `9fc5ec3d`·도색 `0add0e38` 은 그대로, 땅은 `9f649ece` → **`6e24d5a7`**. GPU 비용은 다시 재지 않았다.

- **만든 쪽이 사진에서 본 것**(22장, `fix1/cap-city/`): 좋은 것 — 부두가 모래와 구별되고, 주차장의 밝은 줄이 없어지고, 비탈의 경계가 자연스럽고, 다리 입구가 막혀 보인다. 나쁜 것 —
  1. Pico(`city_08`): 뒤가 차도인 외톨이 연석은 없어졌지만, 남은 보도가 톱니 모양의 섬으로 서 있고 배수로의 끝이 세모로 삐져나온다. 주행면과 OSM 폭이 어긋난 자료의 모양이다.
  2. 다리 입구의 턱은 창고 문턱처럼 단순하다. 부두 건물은 여전히 아파트 껍데기다.
  3. Incline(`city_15`)의 길 바로 옆에는 종류가 바뀌는 선이 아직 곧게 보인다.
- **확인**: Mac 격리 전체 시험 272개 통과, 본문 건너뜀 19(`fix1/isolated/`). `mac-build` 성공. 도시 캡처 22장. Mac 패키지 점검 통과: 화면 없는 시험, 도시 사진 22장, ensure 0(`fix1/package/`). 이번에는 재시도가 일어나지 않았다. 재시도의 조건은 가짜 게임으로 세 경우를 확인했다(둘 다 맞으면 한 번 다시, 보고서가 다르거나 로그가 있으면 그대로 실패). 진짜 KI-62 로 다시 띄운 적은 없다.
- **미검증**: 이 판의 Windows 전부(빌드, 새 땅 해시의 일치, RX 590 의 비용과 프레임 95%), `win-capture.bat` 의 새 사진 이름 둘, 독립 화면 검수, 사람 주행.

### WD-081 확인 뒤의 고침과 WD-079 합치기 · 2026-12-26

CONSULT-079 확인에서 승인됐다(P0~P2 없음. 검토자의 계산으로 막는 연석 326.4 → 1.5 m). 고침 `569e9b9`, 합치기 `6bf0b8d`(`review/WD-079` 의 `c39c64a`, main `bd7ee4d` 포함. WD-080 은 합치지 않았다).

- 자른 점의 반올림 경계를 0.5 mm 에서 옮겼다: 새 점 9개가 정확히 0.5 mm 에 놓여 Mac 과 Windows 의 해시가 갈릴 수 있었다. 빠진 `Algo/Reverse.h` 를 넣었다.
- 충돌은 문서 셋뿐이고 양쪽을 살렸다. `HashSection` 은 두 가지가 같은 글이고, 도시 사진 이름은 두 스크립트 모두 22개다.
- **해시**: 껍데기 `9fc5ec3d`, 도색 `0add0e38`(둘 다 그대로), 땅 **`fbd0401a`**(위의 `6e24d5a7` 을 대신한다). 땅·길의 삼각형 287,500, 정점 866,177, 섹션 418, 메시 76.1 MB. 막는 연석 3.0 m, 바닥판 위의 땅 0, 잇지 못한 단 0.
- **확인**(합친 판, Mac): 격리 전체 시험 273개 통과(본문 건너뜀 20), `mac-build`, 도시 캡처 22장, `Scripts/Dev` 의 파이썬 시험. 증거 `Saved/Evidence/WD-081/merged-079/`. 패키지 점검은 합친 판으로 다시 돌리지 않았다.
- **미검증**: 합친 판의 Windows 전부(해시의 일치, RX 590 의 비용과 프레임 95%), 사람 주행.

## WD-079 1단계 · 화면 고정 비용을 재는 도구 · 2026-12-26

상태: REVIEW_REQUIRED (수정 1차 — CONSULT-077 조건부 승인의 지적과 RX 590 첫 측정 뒤의 추가 7·8 반영). 브랜치 `review/WD-079`(기준 `7d9449a`). 화면 값은 바꾸지 않았다. 아래 "수정 1차" 가 지금의 도구다 — 그 앞의 범위·방법·표는 첫 판(`4e2c8f7`)의 기록이다.

- **쓰는 법**: Windows `Scripts\win-capture.bat gpu-cost`(기본 2560x1440), Mac `./Scripts/mac-capture.sh gpu-cost`(1920x1080), 패키지는 맵 옵션 `?CityDistrict=1` 과 `-WDCaptureGpuCost -WDCaptureDir=<폴더>` 로 `WorldDrive.Capture.GpuCost` 를 돌린다. 결과는 `gpu-cost.csv`(자리 × 판의 프레임·GPU 와 "그대로" 와의 차), `gpu-passes.csv`(구간별 평균·중앙·95%), `raw/`("그대로" 판의 프레임별 원본), 로그의 `GPUBASE`·`GPUPASS`·`GPUSWITCH` 줄.
- **방법**: 엔진 CSV 프로파일러의 GPU 통계를 켜고, 자리마다 하나씩 끄며 2초 기다리고 2초 잰다. 자리와 판의 순서를 뒤집어 두 번. 잰 뒤 콘솔 변수와 재질을 되돌리고 확인한다. 구간은 그래픽 큐만이다 — RX 590(D3D12)에서 비동기 컴퓨트로 가는 일은 구간표에 나오지 않으니 그때는 "끈 차" 를 본다. 볼류메트릭 안개는 Medium 에서 이미 꺼져 있어 재지 않고 로그에 적는다.
- **범위와 시간**: 기본은 도시 3곳(03·06·11) + 견본 2곳(03·05) × 판 11, 재는 시간 7.3분에 시작과 맵 바꾸기를 더해 약 10분(셈한 값). 자리 하나 × 판 하나에 8초. `WD_GPU_MAPS`·`WD_GPU_SPOTS`·`WD_GPU_SWITCHES` 로 고른다(`+` 로 잇고 `all` = 전부). 전부는 도시 20.3분(실제) + 견본 약 13분(셈한 값).
- **첫 측정** (Mac M3 Pro, 1920x1080, Medium, 도시 8곳 평균, **참고값**. `Saved/Evidence/WD-079/mac-run1/`): 구간의 합 15.36 ms — 그림자 깊이 3.69, TSR 2.98, 구름 2.56, 하늘빛 캡처 0.94, 후처리 0.78, 지연 조명 0.60, 베이스 패스 0.51, 나머지는 0.4 아래.

| 끈 것 | GPU 평균 | GPU 95% |
|---|---|---|
| 구름 | -3.63 | -9.63 |
| 하늘빛 실시간 캡처 | -0.97 | -6.95 |
| 그림자 단계 4→2 | -1.90 | -1.85 |
| 그림자 해상도 2048→1024 | -2.46 | -2.37 |
| 그림자 모두 | -4.24 | -4.25 |
| TSR → TAA | -2.35 | -2.46 |
| TSR → 단순 확대 | -2.95 | -2.98 |
| 내부 해상도 67→50% | -2.91 | -2.93 |
| 블룸 / 국소 노출 / 모션 블러 | -0.41 / -0.33 / -0.30 | -0.46 / -0.36 / -0.32 |
| 화면 공간 AO / 거리장 AO | -0.38 / -0.31 | -0.37 / -0.34 |
| 화면 공간 반사 / 높이 안개 / 거리장 그림자 | -0.17 / -0.12 / -0.10 | -0.20 / -0.16 / -0.19 |
| 노면 재질 단색 / 모든 재질 단색 | -0.19 / -0.27 | -0.24 / -0.31 |

- **95% 가 튀는 까닭**: 하늘빛 실시간 캡처가 16프레임마다 이어진 세 프레임에 약 5.8 · 8.8 · 1.9 ms 를 쓴다(`raw/` 의 `CaptureConvolveSkyEnvMap`). WD-078 에서 "까닭을 확인하지 않았다" 고 적은 95% 와 중앙값의 약 8 ms 차이가 이것이다(이 Mac 에서. RX 590 은 재 봐야 안다). 구름을 끄면 이 캡처도 함께 싸진다.
- **그 실행은 견본에서 죽었다**: `r.ShadowQuality=0` 을 두 번째로 걸 때 엔진 단언(ShadowRendering.cpp:693, 품질 0 에서 `check(0)`). 콘솔 변수의 새 값은 렌더 명령으로 순서대로 전달되지만(ConsoleManager.cpp:487~490), 앞 프레임의 그림자 투영 패스는 작업 스레드에서 따로 돌며(ShadowRendering.cpp:1690) 품질을 다시 읽는다. 그 작업이 끝나기 전에 값이 0 이 된 것이다 — 도시와 견본 첫 회에서는 같은 판이 지나갔으므로 때를 타는 결함이다. `ShowFlag.DynamicShadows=0`(프레임을 만들 때 정해짐)으로 바꾸고, 값을 바꾸기 전에 렌더 명령을 비운다. 견본의 "끈 차" 는 이 실행에 없다. 고친 판은 Mac 과 RX 590 에서 견본의 2회째 `no_shadow` 까지 끝났다.
- **캡처 스크립트**: `mac-capture.sh` 는 로그에 치명적 오류가 나오고 30초 안에 엔진이 끝나지 않으면 자기가 띄운 그 프로세스만 끝내고 실패로 끝난다(가짜 엔진으로 확인). 배치 파일에는 이런 감시가 없다.
- **함께 고친 것**: `HashSection` 이 UV 넷을 모두 본다(시험 추가) — 해시가 껍데기 `ece203ac`, 도색 `0add0e38` 로 바뀌었다. 도시의 모양은 그대로다. `StreetSampleTests.cpp` 의 `Direction` 초기화(C4701 — Windows 에서 사라졌는지는 미확인). 사진 자리와 맵 다시 열기를 `Tests/CaptureViews.h` 로 모았다.
- **남는 파일**: 엔진이 CSV 를 닫을 때마다 `Saved/Profiling/AsyncLoadRequests_*` 를 하나씩 남긴다(첫 실행 446개, 1.8 MB). 지워도 된다. 도구는 지우지 않는다.

### 수정 1차 (2026-12-26)

- **잡음**: "그대로" 를 판 목록의 처음·가운데·끝에서 잰다. 견주는 값은 셋을 합친 것, 셋의 벌어짐이 잡음(`GPUNOISE`)이다. 평균의 잡음은 "그대로" 의 1회와 2회의 차와 견주어 큰 쪽을 쓴다. `GPUSWITCH` 에 1회·2회의 차와 중앙값 차를 함께 적고, 잡음보다 작으면 "구분 안 됨". CSV 에는 `noise_*`·`delta_run1/2`·`above_noise`.
- **표본**: 4초 이상이면서 하늘빛 캡처 주기의 배수(16프레임, 면을 하나씩 나누는 판은 22). 주기 평균의 중앙·95% 를 `cycle_*` 로. 재기 전에 모든 판을 1초씩 걸어 데운다.
- **비동기 컴퓨트**: 로그 `GPUASYNC` 와 CSV `gpu_minus_sum`. Windows 에서 `set WD_GPU_NO_ASYNC=1` 이면 `-DisableAsyncCompute` 로 돈다(폴더 이름에 `-noasync`). 결정은 기본 실행의 차로, 구간표는 이것으로 본다.
- **판**: 하나가 여러 변수를 건다. TSR 을 싸게(`tsr_update_1` · `tsr_update_0` · `tsr_flicker_0` · `tsr_field_0` · `tsr_resurrect_0` · `tsr_medium` · `tsr_low`), TAA 업샘플(`taa` · `taa_q2` · `taa_80` · `taa_100`), 구름(`cloud_34` · `cloud_24` · `cloud_dist` · `cloud_half`), 하늘빛(`sky_slice` · `sky_cloud_4`, 멈추기는 `sky_capture`), 조합(`csm_both` · `cloud_sky` · `pack_tsr` · `pack_taa`). 엔진 소스의 근거(파일:줄)는 `GpuCostTests.cpp` 의 표에 적었다. TSR 의 기록 해상도는 이미 가장 싼 100 이고, 거부 안티에일리어싱 품질은 1 아래로 내려가지 않아 판을 만들지 않았다.
- **기본 범위**: 도시 03 + 견본 03 × 판 17(그대로 셋 포함), 그림자 판은 뺐다. (2단계에서 판 7개로 더 줄였다.) 자리 하나 × 판 하나에 약 12초.
- **화질 사진** `gpu-quality`(Mac·Windows): 자리 3곳 × 판 8마다 멈춘 이어진 네 프레임과, 시속 50 km 로 길을 따라 나아가는 이어진 네 프레임. 게임 시간을 초당 60프레임으로 고정해 판마다 같은 자리·같은 걸음이고, 움직이는 마지막 장은 멈춘 장과 같은 자리다. 카메라만 움직인다 — 차 뒤의 잔상은 이 사진에 없다. 판정은 CTO 와 화면 검수가 한다.
- **그 밖**: 재는 중 거리가 사라지면 오류로 끝난다. 엔진이 끝나는 중이면 되돌리기를 건너뛴다. 한쪽 재기에만 있는 구간은 0 으로 채운다. `mac-capture.sh` 를 중단하면 엔진이 끝날 때까지 10초 기다리고 강제로 끝낸다(TERM 을 무시하는 가짜 엔진으로 확인). `win-capture.bat` 은 `WD_GPU_*` 의 글자를 검사한다. 배치 파일에 멈춤 감시는 없다 — 바깥에 시간 제한을 둔다.
- **RX 590 첫 측정** (첫 판 `4e2c8f7`, 2560x1440, CTO 가 잼, `Saved/Evidence/WD-079/windows-1/cost/`): 다섯 자리 합 15.3 ms, TSR 6.1, 구름 1.7. TSR→TAA -6.1, 구름 끔 -2.1, 내부 해상도 50% -4.3, 도시에서 그림자 단계·해상도 0. **Mac 의 순위(그림자)는 목표 PC 에 맞지 않는다.**
- **Mac 확인** (M3 Pro, 1920x1080, **참고값**. `Saved/Evidence/WD-079/fix1/`): 옛 기본 범위(도시 03·11, 견본 05, 판 14) 10.4분 — 견본 2회째 `no_shadow` 까지, 그 판에는 `ShadowDepths` 구간이 없고, 되돌림 오류 없음. 새 기본 범위(판 17) 8.8분. 화질 사진 192장 3.6분. "GPU 평균 - 구간의 합" 은 0.56~0.94 ms, 까닭은 모른다.

| 판 (Mac, 도시 03 / 견본 03) | GPU 평균 | TSR·TAA 구간 |
|---|---|---|
| 잡음 (자리마다 "그대로" 의 벌어짐 / 1회와 2회의 차) | 0.12·0.15 / 0.42·0.33 | |
| TSR 갱신 품질 1 / 재투영 장 끔 / 되살리기 끔 | -0.18·-0.12 / -0.06·-0.30 / +0.03·-0.29 (모두 잡음 안) | -0.02 / -0.13 / -0.06 |
| TSR 깜박임 억제 끔 | -0.47 · -0.50 | -0.4 |
| TSR 단계 1 의 값 / 단계 0 의 값 | -0.48·-0.60 / -0.73·-0.75 | -0.55 / -0.69 |
| TAA 67% / 품질 2 | -2.42·-2.56 / -2.17·-2.32 | -2.5 / -2.3 |
| TAA 80% / 100% (품질 2) | -0.97·-0.83 / **+2.23·+3.61** | -2.2 |
| 구름 표본 34 / 24 | -0.93·-0.93 / -1.32·-1.40 | |
| 묶음 TSR 단계 1 + 구름 34 / TAA 80% + 구름 34 | -1.46·-1.44 / -1.72·-1.62 | |

- **읽을 것**: 이 Mac 에서 TSR 은 가장 싼 값으로도 3.0 가운데 0.7 ms 만 준다. 구름을 1/8 로 쫓는 판(`cloud_half`)은 **오히려 비쌌다**(+0.36 도시, +1.06 견본) — 기본 범위에서 뺐다. 하늘빛 캡처를 면 하나씩 나누면 95% 가 -3.4 ms, 평균은 -0.4 ms. 단계 2 + 1024 를 함께 걸면 -3.19 로, 첫 측정에서 따로 뺀 값의 합 -4.36 보다 작다. RX 590 의 값은 새로 재야 한다.
- **사진에서 본 것** (만든 쪽의 눈, 판정 아님): 도시 03 의 움직이는 장에서 왼쪽 먼 흰 점선이 TAA 67% 는 토막토막 끊기고, 지금의 TSR 도 먼 쪽 절반은 끊긴다. TAA 80% 는 거의 이어진다. 다른 자리와 창살은 보지 않았다.
- **확인한 판**: `4d74bb2` 로 `mac-build`, 격리 전체 시험(기대 목록과 일치), 새 기본 범위와 화질 사진을 돌렸다. 그 뒤의 `196cae2`(평균의 잡음에 1회와 2회의 차를 넣음, 위 표의 "잡음 안" 은 이 기준)는 **문법 검사만** 했다 — Mac 의 UE 를 다른 작업이 쓰고 있었다.
- **남음**: 재심, Windows 빌드·시험, RX 590 에서 새 기본 범위(그대로 한 번, `WD_GPU_NO_ASYNC=1` 로 한 번)와 `gpu-quality`, 2단계.

## WD-079 2단계 · 낮음·중간의 TSR 을 싸게 · 2026-12-26

상태: REVIEW_REQUIRED. 브랜치 `review/WD-079`. 결정 D-28(CTO), 지시서 `Saved/Evidence/WD-079/order-2-tsr-low.md`.

- **바꾼 것**: `Config/DefaultGame.ini` 의 `sg.AntiAliasingQuality` 를 낮음 1→0, 중간 2→0. 높음(3), 내부 해상도, 그림자, SSAO, 구름은 그대로. 단계 0 은 기록 갱신을 가장 싸게 하고 깜박임 억제·재투영 장·되살리기를 끈다.
- **근거**: RX 590 2560x1440 에서 `tsr_low` 가 도시 03 -4.1 ms, 견본 03 -4.2 ms(TSR 구간 6.1 → 2.2, 잡음 0.2). 눈가림 검수 둘이 세 장면 모두에서 옛 값과 한 무리로 봤다(`windows-2/`).
- **옛 저장 설정**: 사용자 설정 파일에는 단계의 이름(`quality=Medium`)만 있고 값은 없다. 이미 저장한 사람도 다음 시작부터 새 값을 쓴다. 옮길 것이 없다. 설정 화면의 글도 단계 이름뿐이라 바뀌지 않는다.
- **시험**: `WorldDrive.Graphics.ConfigLevels` 가 세 단계의 TSR 값(0·0·3)과, 엔진의 단계 0 이 네 변수를 정말 0 으로 두는지(엔진을 올릴 때를 위해)를 본다. 시험 수는 그대로다.
- **`gpu-motion`** (Mac·Windows): 옛 값(`tsr_old`)과 새 값을 이어진 64프레임으로 견준다. 자리 셋 — 도시 03, 견본 03(멈춘 채와 시속 50 km), 견본에서 차가 키 입력으로 실제로 달리는 추적 카메라. 온 화면을 읽어 프레임 사이의 밝기 변화를 `gpu-motion.csv` 로 내고 그림은 자른 자리만 저장한다. `Scripts/Dev/motion_videos.sh` 가 영상으로 묶는다(ffmpeg 이 있을 때. Windows 결과는 폴더를 Mac 으로 가져와서). 지금 값과 같은 판은 저절로 빠지므로 설정을 바꾼 뒤에도 옛 값과 견준다. 필름 그레인은 끈다 — 켠 채로는 멈춘 화면의 깜박임이 0.47 로 두 판에서 똑같아 다른 것을 덮었다.
- **판의 정리**: 비용의 기본 판은 `tsr_old`·`tsr_medium`·`cloud_34`·`cloud_24`(그대로 셋을 더해 7). 후보 묶음 `pack_*` 은 뺐다. TAA 판은 남겼고 품질 1 을 직접 건다(단계 0 은 0 으로 바꾸기 때문).

- **새 기본값 = `tsr_low`** (Mac M3 Pro, 1920x1080, `Saved/Evidence/WD-079/stage2/mac-gpu-cost/`): 새 "그대로" 에서 TSR 변수 다섯이 모두 0 이고 `tsr_low` 판은 "처음부터 그 값" 으로 빠졌다. TSR 구간은 도시 2.30 · 견본 2.36 ms — 앞 실행의 `tsr_low` 2.29 · 2.35 와 같다(옛 "그대로" 는 2.97 · 3.05). 옛 값을 도로 걸면 +0.63 · +0.55 ms(잡음 0.13 · 0.31). Mac 의 차는 작고, RX 590 의 4 ms 는 이 기본값으로는 아직 재지 않았다.
- **이어진 화면** (Mac, 2560x1440, 그레인 끔, 62프레임 평균, `stage2/mac-gpu-motion/`. 밝기 0~255). 차는 세 번 모두 80.1 m 에서 46.9 km/h 로 찍기 시작했고, 빠지거나 겹친 프레임은 없다:

| 자리 · 자른 곳 | 앞 프레임과의 차: 옛 → 새 (새 둘째) | 깜박임 | 이웃 화소의 차(선명함) |
|---|---|---|---|
| 도시 03 멈춤 · 온 화면 | 0.232 → 0.233 (0.232) | 0.224 → 0.224 | 1.82 → 1.82 |
| 도시 03 이동 · 먼 차선 | 1.99 → 1.95 (1.95) | 1.41 → 1.38 | 2.57 → 2.53 |
| 도시 03 이동 · 벽과 창 | 5.61 → 5.58 (5.59) | 4.18 → 4.14 | 2.27 → 2.25 |
| 견본 03 멈춤 · 야자와 난간 | 0.530 → 0.500 (0.498) | 0.462 → 0.438 | 8.61 → 8.61 |
| 견본 03 이동 · 야자와 난간 | 13.8 → 13.6 (13.5) | 11.0 → 10.7 | 6.53 → 6.31 |
| 견본 03 이동 · 먼 차선 | 7.27 → 7.15 (7.12) | 4.84 → 4.73 | 5.53 → 5.34 |
| 달리는 차 · 차체와 바퀴 | 4.20 → 4.16 (4.14) | 2.92 → 2.87 | 4.44 → 4.36 |
| 달리는 차 · 야자와 난간 | 13.7 → 13.5 (13.4) | 11.7 → 11.4 | 4.99 → 4.81 |

- **정정 (2026-12-26 밤, KI-64)**: 아래 "새 값의 깜박임은 늘지 않았다" 는 **틀렸다.** 위 표의 자리에서만 그랬다. 도시 04 의 멈춘 화면에서는 먼 횡단보도가 흰 덩어리가 되고 바뀌는 화소가 0.02% → 0.76% 로 는다. 표의 자리에 그런 무늬(멀고 가는 밝은 줄의 되풀이)가 없었다. 이 절의 새 값은 더 쓰지 않는다 — "WD-079 3단계" 를 본다.
- **읽을 것**: 새 값의 깜박임은 늘지 않았다. 움직일 때 세부가 1~4% 무르다(숫자가 조금 작은 까닭의 일부도 이것이다). 만든 쪽의 눈(판정 아님)으로는 확대해도 바퀴·차체 가장자리·차선이 같고, 굵은 줄기가 막 지나간 자리의 난간에 어두운 점이 새 값에서 조금 더 남는다. 달리는 차의 차체에 점무늬가 도는데 두 판이 같다 — TSR 과 무관한 기존 결함이고 까닭은 보지 않았다.
- **한계**: Mac 의 화면이다. 견본 200 m 의 직선 한 번, 시속 47 km 뿐이고 곡선·급한 시점 변화·빠른 속도·실제 지도(Google 타일)·연습 코스는 이 판으로 견주지 않았다. 낮음 단계(내부 해상도 58%)에서 단계 1 과 0 의 화질은 아무도 견주지 않았다.
- **확인한 것**: Mac `mac-build`, 격리 전체 시험(기대 목록과 일치. 앞 단계의 `196cae2` 도 이것으로 함께 확인됐다), `gpu-cost` 와 `gpu-motion` 실행. 게임 코드는 바꾸지 않았다(설정과 시험만).
- **남음**: 독립 검토, Windows 빌드·시험, RX 590 에서 `win-capture.bat gpu-cost`(기본, 약 5분)와 `gpu-motion`, 사람 주행. 여유가 더 필요하면 구름 표본 34 (RX 590 에서 -0.5~-0.7 ms).

## WD-079 3단계 · 깜박임 억제를 도로 켠다 (KI-64) · 2026-12-26

상태: 원인은 찾았고, 이 고침은 4단계(D-29)가 대신했다. 브랜치 `review/WD-079-followup`(기준 `bf74546`). 지시서 `Saved/Evidence/WD-079/order-3-crosswalk.md`.

- **결함**: `4fecfea` 의 낮음·중간에서, 멈춘 카메라로 보면 먼 횡단보도의 줄이 흰 덩어리로 뭉쳤다 풀렸다 한다(도시 04, Mac 과 RX 590 둘 다).
- **원인**: 엔진의 안티에일리어싱 단계 0 이 끄는 `r.TSR.ShadingRejection.Flickering`. 양쪽에서 갈랐다 — 단계 0 에 하나씩 켜면 이것만 덩어리를 없애고, 옛 단계 2 에서 이것만 끄면 덩어리가 생긴다. 멈춘 화면 64프레임(480프레임 기다린 뒤), 16/255 넘게 바뀐 화소의 비율, Mac 1920x1080 중간, `Saved/Evidence/WD-079/crosswalk/step1-mac-1920/`:

| 판 | 바뀐 화소 |
|---|---|
| 단계 0 (두 번) | 0.78 · 0.79% |
| + 깜박임 억제 | **0.02%** |
| + 재투영 장 / 되살리기 / 거부 안티에일리어싱 / 갱신 품질 1 | 0.79 / 0.71 / 0.78 / 0.77% |
| 엔진 단계 1 의 값 | 0.69% |
| 옛 단계 2 / 거기서 억제만 끔 | 0.03 / 0.73% |

- **바꾼 것** (`d53cd5f`): 세 단계 모두 `r.TSR.ShadingRejection.Flickering=1` 을 `sg.AntiAliasingQuality` 뒤에 적는다. `WorldDrive.Graphics.ConfigLevels` 가 값과 차례를 본다. 새 기본값으로 다시 찍으면 0.02%(두 번), 그림에서 줄이 옛 단계 2 처럼 갈라져 보인다(`crosswalk/newdefault-mac-1920/`).
- **확인한 것**: Mac `mac-build`, 격리 전체 시험(기대 목록과 일치). **Windows 미검증.**
- **RX 590** (`d53cd5f`, 2560x1440 중간, CTO 가 잼, `windows-4/`). 이 절의 값(단계 0 + 억제)과 견준 GPU 평균의 차:

| 판 | 도시 03 | 견본 03 |
|---|---|---|
| 단계 2 (WD-079 전의 중간) | +0.62 ms | +0.60 ms |
| 단계 1 (WD-079 전의 낮음) | -1.13 | -1.15 |
| 억제 없는 단계 0 | -3.50 | -3.60 |
| 구름 표본 34 | -0.37 | -0.55 |

  잡음 0.12 · 0.25 ms. **억제를 켜면 이득이 거의 없어진다.** 그림에서 결함은 없어졌다: 도시 04 의 바뀐 화소가 60·45·30 걸음에서 0.01 · 0.01 · 0.03%, 억제 없는 단계 0 은 0.36 · 0.36 · 0.37%, 단계 2 는 0.02 · 0.02 · 0.04%.
- **60 fps 아래** (Mac, 도시 04, 멈춤, 고정 걸음. `crosswalk/fps45`·`fps30`, 그림 `fps-grid.png`). 엔진의 억제는 걸음이 길수록 약해진다. 1/45초는 60 과 같고, **1/30초에서는 덩어리가 얼마쯤 돌아온다 — 옛 중간(단계 2)도 같다**:

| 걸음 | 새 값 (두 번) | 억제 없음 | 옛 단계 2 |
|---|---|---|---|
| 1/60 | 0.02 · 0.02% | 0.76% | 0.02% |
| 1/45 | 0.03 · 0.02% | 0.75% | 0.02% |
| 1/30 | 0.22 · 0.23% | 0.78% | 0.17% |

- **다른 자리 훑기** (Mac 1920x1080 중간, 도시 9곳·견본 5곳, 멈춤과 시속 5 km, `crosswalk/sweep-city`·`sweep-street`). 화면을 32x18 칸으로 나눠 가장 많이 바뀐 칸을 견줬다(`gpu-motion-tiles.csv`). **억제 없는 값은 다른 자리에서도 같은 결함이 있었다** — 눈가림 검수가 본 도시 03 에도(자른 자리 밖이었다). 멈춘 화면, 칸 안의 바뀐 화소:

| 자리 (칸) | 새 값 | 억제 없음 | 옛 단계 2 |
|---|---|---|---|
| 도시 03 건너편의 납작하게 보이는 횡단보도 (22,10) | 0.00% | 6.71% | 0.00% |
| 도시 04 횡단보도 둘 (9,10)·(19,10) | 0.07 · 0.06% | 10.4 · 10.0% | 0.02 · 0.09% |
| 견본 07 발코니 난간 (27,8) | 0.53% | 3.09% | 0.41% |
| 견본 03 (21,2) · 견본 06 (22,8) | 0.40 · 0.07% | 2.72 · 1.81% | 0.42 · 0.10% |

  멈춘 화면에서 새 값이 옛 단계 2 보다 많이 바뀐 칸은 가장 커야 0.3%p 다(견본 07). 천천히 움직일 때도 도시 03·04 의 결함은 억제 없는 값에만 있다(5.7 · 10.0%). 움직이는 견본에서 새 값이 큰 칸은 견본 06 의 하나를 그림으로 봤고, 바람에 흔들리는 야자 그림자였다. 주차선은 이 자리들에 따로 자른 곳이 없어 칸의 숫자로만 봤다.
- **하지 않은 것**: 연습 코스와 낮음(58%)의 새 값 비교 — 값을 되돌려 필요가 없어졌다. 찍다 멈춘 것은 `followup/raw/new-low-city-stopped`.

## WD-079 4단계 · TSR 값을 되돌린다 (D-29) · 2026-12-27

상태: DONE(병합 `379fb96`). 브랜치 `review/WD-079-followup`, main `888eb6e`(WD-081)를 합친 위. 지시서 `Saved/Evidence/WD-079/order-4-revert.md`.

- **바꾼 것**: `sg.AntiAliasingQuality` 낮음 1, 중간 2(WD-079 전의 값). 따로 적었던 `r.TSR.ShadingRejection.Flickering` 줄을 뺐다. 게임의 화면 값은 WD-079 전과 같다.
- **시험** `WorldDrive.Graphics.ConfigLevels`: 세 단계의 TSR 값(1·2·3)과, 엔진의 그 단계에 깜박임 억제가 어떻게 적혀 있는지(0·1·1)를 본다. 중간이 억제 없는 값으로 다시 내려가면 여기서 막힌다.
- **남긴 것**: 재는 도구, 떨리는 칸의 표(`gpu-motion-tiles.csv`), 새 자리. 판의 이름을 엔진 단계로 바꿨다: `tsr_low` → `tsr_0`, `tsr_medium` → `tsr_1`, `tsr_old` → `tsr_2`, `add_*` → `tsr_0_*`, `old_no_flicker` → `tsr_2_no_flicker`. 앞의 절과 증거 폴더에는 옛 이름이 남아 있다.
- **낮음은 고친 것이 아니다**: 단계 1 도 억제가 꺼져 있어 KI-64 의 결함이 예전부터 있었다(67% 에서 0.69%. 58% 는 보지 않음).
- **성능 숫자**: WD-079 의 프레임 95% 최대 13.6 ms 와 WD-081 의 12.5 ms 는 억제를 끈 단계 0 으로 잰 것이라 이 판에는 맞지 않는다. 되돌린 값의 거리 8곳: 프레임 95% 최대 16.54 ms(`windows-5/city/`, 수치는 PROJECT_STATUS).
- **확인한 것** (WD-081 을 합친 판): Mac `mac-build`, 격리 전체 시험(기대 목록과 일치). Windows 빌드·전체 시험, RX 590 의 비용과 횡단보도 사진(CTO). **미검증**: `gpu-motion` 의 새 이름과 서 있는 차 자리의 실행.
