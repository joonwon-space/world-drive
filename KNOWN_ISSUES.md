# KNOWN_ISSUES — 알려진 문제와 해결 상태

기준: 2026-12-22, 커밋 `ce88832`. 실행 중 겪는 증상과 우회 방법을 모았다.
구조적 개선 항목은 [TECH_DEBT.md](TECH_DEBT.md), 환경·라이선스 세부는 [DEVELOPMENT.md](DEVELOPMENT.md).

상태: 🔴 미해결 · 🟡 우회 중 · 🟢 해결됨 · ⚪ 우리 쪽 문제 아님(엔진·플러그인)

## 실행·플레이

| ID | 상태 | 증상 | 원인 | 대응 |
|---|---|---|---|---|
| KI-01 | 🔴 | Windows 에서 빌드·실행되는지 모름 | 한 번도 시도하지 않음 | [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 첫 실행 체크리스트 |
| KI-02 | 🔴 | G29 를 연결해도 인식하지 않음 | 휠 백엔드가 "없음"(`FNullSteeringWheelDevice`)뿐. Logitech SDK 가 있어도 경고만 남기고 비활성 | Windows 백엔드 구현 필요 (ROADMAP M-01) |
| KI-03 | 🟡 | 실제 지도에서 Ocean Ave·교차 도로 밖으로 나가면 차가 떨어짐 | 주행면이 도로 58조각뿐 | 노면보다 3 m 아래로 떨어지면 **자동으로 도로 위에 복귀**한다(WD-009, 약 1초. 막다른 끝에서는 끝을 등지게). **R** 키도 가능. 자동 테스트로만 확인 — 실제 지도·사람 주행 미확인. 후진 입력을 계속 유지하면 다시 떨어질 수 있다 |
| KI-04 | 🔴 | 일부 교차로에 주행면이 없거나 모서리에 틈 | 45° 미만 분기(Neilson Way, East/North Ocean Ave, Ocean Way), 경사 15% 초과(Seaside Terrace), Colorado Ave 는 데이터에서 제외. 교차 도로끼리 겹침·T자 모서리 미처리 | 교차로 면 패치 필요 (TECH_DEBT TD-12) |
| KI-05 | 🔴 | 도로면과 화면의 Google 타일 노면 높이가 맞는지 수치로 모름 | Google 타일에서 값을 뽑으면 안 됨 → 눈으로만 확인 | 정지 스크린샷에서는 눈에 띄는 단차 없음. 주행 중 확인은 사람이 해야 함 |
| KI-06 | 🔴 | 운전석 시점에 실내가 없음 | 템플릿 차량에 실내 모델 없음 | 차량 에셋 교체 필요 |
| KI-07 | 🟡 | ~~소리가 전혀 없음~~ → 엔진·바람·스키드 소리 추가(WD-007). 사람이 들어 보지 않아 음색·음량 미확정 | 절차 합성, 귀로 맞추지 않은 계수 | PO 청취 뒤 조정. 변속음·배기음·공간 효과 없음 |
| KI-08 | 🟢 | ~~50 km/h 정속에서도 1단, 약 3800 rpm~~ | Chaos 자동변속은 업시프트 RPM 이 하나(6000) | 해결: 스로틀 연동 변속(WD-006) — 3단 1515 rpm |
| KI-16 | 🟡 | 키보드로 정속을 유지하면 2↔3단을 오감 (5초에 2~3회) | 키보드는 "누름 = 끝까지" 라 밟을 때마다 부하가 커짐 | 사람 주행 평가 뒤 판단. 페달 입력에서는 변속 0회 |
| KI-09 | 🟡 | 휠 사용 시 후진하려면 키보드 **F** 를 눌러야 함 | G29 버튼 매핑 없음(버튼 번호 미확인) | 실기기 확인 뒤 패들·버튼에 연결 |
| KI-10 | 🟡 | 키보드 S 를 계속 누르면 멈춘 뒤 후진 | 의도된 동작(아케이드식, `Direction=Arcade`) | 휠은 D/R 선택으로만 후진 |
| KI-11 | 🔴 | 아주 높은 FPS 에서 액셀이 안 먹을 수 있음 | 월드 dt 0.0005 s 에서 Chaos 차량이 멈춤(내부 원인 미확인) | 렌더링 실행(약 82 fps)에서는 정상. 보호 장치 없음 (TD-04) |
| KI-12 | 🟡 | Google 직접 키를 넣어도 실제 지도가 안 뜸 | 직접 키 경로 미구현 → 테스트 트랙으로 대체하고 로그에 이유 표시 | Cesium ion 토큰 사용 |
| KI-13 | ⚪ | 실제 지도 화면에 공중에 뜬 녹색 조각 | Google 사진측량 데이터의 야자수로 추정 | 로드 완료 뒤에도 같음 |
| KI-15 | 🔴 | 네트워크가 끊긴 채 정상 토큰으로 시작하면 테스트 트랙으로 대체되지 않고 타일 없는 화면에 머묾(코드·차단 시험 기반 추정, 게임 실행으로는 미확인) | 연결 실패 때 Cesium 이 로드 실패 이벤트를 주지 않고 로그만 남김 (2026-12-22, 네트워크 차단 상태의 통합 시험에서 30초 동안 이벤트 없음) | 없음. 인증 거부(401)는 정상 대체됨. 타임아웃·진행률 감시가 필요 — WD-001 결과의 잔여 문제 1 **2026-12-22 WD-005**: 시작 감시를 넣었다(제한 시간 안에 루트 타일셋이 없으면 대체). 기본은 꺼짐 — 실제 네트워크로 검증한 뒤 `MapConnectTimeoutSeconds=30` 으로 켠다. 루트는 왔는데 하위 타일이 전부 실패하는 경우는 여전히 복구하지 못한다 |
| KI-14 | 🟡 | 패키지 실행 파일은 그냥 실행하면 테스트 트랙으로 뜸 | 패키지에는 토큰이 없다(의도). UE 는 프로젝트 `Config` 의 `.ini` 를 금지 목록에 없으면 패키지에 넣으므로 `[Staging] DisallowedConfigFiles` 로 `Secrets.ini` 를 막았다 — **Mac 패키지로 실증(WD-013)**: 규칙이 있으면 없음, 지우면 들어감. Mac 패키지 게임으로 자동화 전체 통과 | 실제 지도는 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN` 으로. 패키지 `Config` 에 `Secrets.ini` 를 넣지 않는다(배포 시 유출). **Windows 패키지, 사람이 패키지를 실행해 주행하는 것은 미검증** (TD-08) |

## 빌드·테스트

| ID | 상태 | 증상 | 원인 | 대응 |
|---|---|---|---|---|
| KI-20 | 🟡 | 헤드리스 테스트가 프레임 0 에서 멈춤 | `-nullrhi -game` + `t.MaxFPS` (원인 미확인) | 테스트 실행 인자에 `t.MaxFPS` 를 넣지 않는다 |
| KI-21 | 🟢 | 헤드리스에서 차가 액셀에 반응 안 함, 측정값이 이상함 | 기본 월드 dt 0.0005 s → 월드 시간이 실제의 약 2.7배 | `mac-test.sh` 가 `-UseFixedTimeStep -FPS=60`, 테스트 대기는 `FWaitWorldSeconds`(월드 시간). `8dcf141` |
| KI-22 | 🔴 | `win-test.bat` 은 위 인자가 없음 | Mac 스크립트만 고침 | Windows 첫 실행 때 추가 (TD-03) |
| KI-23 | 🟡 | `p.Vehicle.DisableVehicleSleep=1` 을 켜면 오래 쉰 차가 항상 멈춤 | Chaos 동작 | 쓰지 않는다 |
| KI-24 | 🟡 | 테스트 순간이동 뒤 차가 영구히 어긋남 | Chaos 차량에 `ETeleportType::ResetPhysics` | 항상 `TeleportPhysics` |
| KI-25 | 🟡 | `IsMovingOnGround()` 가 항상 false | UE 5.8 Chaos 차량 | `GetWheelState(i).bInContact` 사용 |
| KI-26 | 🟡 | Cesium 을 프로젝트 `Plugins/` 에 두면 Mac 컴파일 실패 | Xcode 27.3 clang 이 플러그인 소스의 `-Wuninitialized` 를 오류 처리 | 엔진 `Plugins/Marketplace` 에 설치 (`install-cesium.sh`) |
| KI-27 | 🟡 | 주석 안의 `/*` 로 빌드 실패 | clang `-Werror,-Wcomment` | 주석에 `*.json` 같은 글로브를 쓰지 않는다 |
| KI-28 | ⚪ | 시작 로그의 `Condition failed`, `FCesiumMetadataPropertyStatisticValue … not initialized` | 엔진·Cesium 자체 로그 | 테스트 결과와 무관 |
| KI-29 | 🟡 | 잘못된 토큰 테스트가 Cesium 오류 로그 때문에 실패 | 예상된 오류를 등록하지 않음 | `AddExpectedMessage` |
| KI-30 | 🟡 | 앞 테스트의 차량 상태(기어 등)가 다음 테스트에 영향 | 한 월드·한 차량 공유 | 각 테스트가 시작·끝에 차량을 정리 (TD-15) |
| KI-31 | 🟡 | 셸 `grep` 이 UE 로그를 바이너리로 봄 | 로그에 비-UTF8 바이트 | `/usr/bin/grep -a` |
| KI-32 | 🟡 | 캡처가 타일 로드 전에 찍힘 | 진행률이 처음에 100% 로 보임 | 최소 10초 + 100% 3초 유지 후 캡처(구현됨) |
| KI-33 | 🟡 | Overpass API 502/504, "at capacity" | 공용 서버 부하 | `build_roads.py` 가 미러 3곳 시도. 1분 뒤 재시도 |
| KI-35 | 🟡 | `AddExpectedMessage` 에 넣은 문구가 로그에 있는데도 "0회 발견" 으로 실패 | 패턴이 정규식으로 해석됨 — 괄호가 그룹이 됨 | 패턴에 괄호 등 정규식 문자를 넣지 않는다 |
| KI-36 | 🟡 | 테스트 이름을 바꿔도 기본 실행에 계속 포함됨 | UE 자동화 필터는 부분 문자열 일치. 이름 어디에든 `WorldDrive` 가 있으면 `RunTests WorldDrive` 에 걸림 | 기본 실행에서 뺄 시험은 이름에 `WorldDrive` 를 넣지 않는다 (예: `WDIntegration.*`) |
| KI-37 | 🟡 | `sandbox-exec` 로 외부 통신을 막아도 이 Mac 의 LAN 주소에는 연결됨 | 프로파일의 localhost 허용이 자기 인터페이스 주소를 포함하는 것으로 보임 | 차단 근거로 쓰지 않는다. 외부 차단은 차단 상태 요청의 "Operation not permitted" 로그로 확인 |
| KI-34 | 🟡 | Codex CLI(`codex exec`)가 멈춤 | 표준입력 대기 | `< /dev/null` |

## 데이터·보안

| ID | 상태 | 증상 | 원인 | 대응 |
|---|---|---|---|---|
| KI-40 | ⚪ | 잘못된 토큰일 때 Cesium 자체 로그(`LogCesium`)에 `access_token=` 원문이 남음 | 플러그인 동작 | 우리 로그·화면은 `RedactSecrets` 로 가림. **`Saved/Logs` 를 공유할 때 주의** |
| KI-41 | 🟡 | 프로젝트 루트에 `cesium-request-cache.sqlite` (약 55 MB) | Cesium 기본 캐시 | ignore 처리. 만료 항목 처리 방식 미확인 (TD-19) |
| KI-42 | 🔴 | Google 약관 §3.2.3(e) 해석 미해결 | 공식 해석 없음 | 외부 공개 전 서면 확인 (TD-17) |
| KI-43 | 🟡 | Mac 에서 기본 `BuildCookRun` 이 쿡 단계에서 실패 (`CesiumRuntime` 모듈 로드 실패) | Cesium for Unreal v2.32.0 Mac 바이너리의 rpath 가 `.app` 안 실행 파일 기준이라 `UnrealEditor-Cmd` 에서 의존 라이브러리(SunPosition, Niagara)를 찾지 못한다 | `-unrealexe="$UE_ROOT/Engine/Binaries/Mac/UnrealEditor.app/Contents/MacOS/UnrealEditor"` 로 쿡 (`Scripts/mac-package-check.sh` 가 그렇게 한다). Windows 에서는 미확인 |
| KI-44 | ⚪ | 패키지된 Mac 앱은 `sandbox-exec` 안에서 시작하지 못함 (`_libsecinit_appsandbox` 에서 종료) | UE 가 Mac 패키지를 앱 샌드박스 + 네트워크 권한으로 서명한다. 샌드박스 안의 샌드박스는 안 된다 | 점검할 때는 네트워크 권한 없는 앱 샌드박스로 다시 서명해 실행 (`mac-package-check.sh`) |

## 해결된 것 (이력)

| 날짜 | 문제 | 해결 |
|---|---|---|
| 2026-12-22 | `AccelerateAndBrake` 간헐 실패 | 헤드리스 극소 dt 가 원인. 고정 1/60 s (`8dcf141`) |
| 2026-12-22 | "0→100 km/h 3.5초", "타력 50→17 km/h/2초" | 실제 시간으로 잰 측정 오류. 월드 시간 0→100 9.15 s |
| 2026-12-22 | 페달만 떼도 0.25 g 감속 | `EngineBrakeEffect` 0.2 → 0.03 (`ce88832`) |
| 2026-12-22 | 중립 전환이 안 먹음 | 스로틀이 남은 프레임에 넣으면 Chaos 가 1단으로 되돌림. 스로틀 0 뒤에 넣음 |
| 2026-12-22 | 휠 브레이크를 밟고 있으면 후진 | 휠은 D/R 선택 (`6b37f48`) |
| 2026-12-22 | 교차 도로가 Ocean Ave 위로 겹쳐 턱 | 주 도로 가장자리에서 자르고 높이 맞춤 (`f1b5a6e`) |
| 2026-12-21 | 템플릿 차량이 안 보임 | 차체·유리·바퀴 스태틱 메시를 본에 부착 |
| 2026-12-21 | 토크 커브가 비면 엔진 꺼짐 | C++ 에서 커브 키 입력 |

### KI-45 패키지에서 Cesium 콘텐츠가 빠지면 타일셋 요청이 폭주한다 (2026-12-23, WD-034)
- 증상: 패키지 게임에서 실제 지도가 0% 에서 멈추고, 로그에 `SpawnActor failed because no class was specified` 와 `Loading tileset for asset ID` 가 매 프레임 반복(51초에 7,362회). 그 뒤 Google 이 HTTP 429.
- 원인: `/CesiumForUnreal` 콘텐츠가 쿡되지 않음. 해결: `DirectoriesToAlwaysCook` (WD-034). 패키지에서 지도가 끝까지 열리는지는 429 때문에 아직 미확인.
- 남은 위험: 다른 이유로 플러그인이 같은 반복에 빠지면 다시 한도를 태운다. 지도 연결 감시를 기본으로 켜는 것을 검토(TD-31).

### KI-46 브레이크로 세우면 멈춘 상태에서 기어 표시가 R (2026-12-23, WD-039 캡처에서 발견)
- 증상: 키보드로 S(브레이크)를 눌러 완전히 세운 뒤(핸드브레이크를 걸어도) 계기판 기어가 R 로 남는다. 과제의 도착·결과 화면 캡처 20·21·22 에서 보인다.
- 원인(추정): "멈춘 상태에서 S 를 계속 누르면 후진" 동작이 목표 기어를 후진으로 바꾼 채 둔다. 표시만의 문제인지, 다음에 W 를 누를 때 반응이 늦어지는지는 미확인.
- 조치: 고치지 않음 — 변속·조작 동작과 얽혀 있어 사람이 달려 본 뒤 판단한다(CONSULT-026 의 변속 질문과 함께).
