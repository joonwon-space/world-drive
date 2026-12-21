# KNOWN_ISSUES — 알려진 문제와 해결 상태

기준: 2026-12-22, 커밋 `ce88832`. 실행 중 겪는 증상과 우회 방법을 모았다.
구조적 개선 항목은 [TECH_DEBT.md](TECH_DEBT.md), 환경·라이선스 세부는 [DEVELOPMENT.md](DEVELOPMENT.md).

상태: 🔴 미해결 · 🟡 우회 중 · 🟢 해결됨 · ⚪ 우리 쪽 문제 아님(엔진·플러그인)

## 실행·플레이

| ID | 상태 | 증상 | 원인 | 대응 |
|---|---|---|---|---|
| KI-01 | 🔴 | Windows 에서 빌드·실행되는지 모름 | 한 번도 시도하지 않음 | [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 첫 실행 체크리스트 |
| KI-02 | 🔴 | G29 를 연결해도 인식하지 않음 | 휠 백엔드가 "없음"(`FNullSteeringWheelDevice`)뿐. Logitech SDK 가 있어도 경고만 남기고 비활성 | Windows 백엔드 구현 필요 (ROADMAP M-01) |
| KI-03 | 🟡 | 실제 지도에서 Ocean Ave·교차 도로 밖으로 나가면 차가 떨어짐 | 주행면이 도로 58조각뿐 | 원점 60 m 아래 안전 바닥이 받음 — **단 1.2 × 1.2 km 뿐**이라 원점에서 600 m 넘게 떨어진 구간에서 벗어나면 계속 떨어진다. 어느 경우든 **R** 키로 가장 가까운 도로 위 복귀 |
| KI-04 | 🔴 | 일부 교차로에 주행면이 없거나 모서리에 틈 | 45° 미만 분기(Neilson Way, East/North Ocean Ave, Ocean Way), 경사 15% 초과(Seaside Terrace), Colorado Ave 는 데이터에서 제외. 교차 도로끼리 겹침·T자 모서리 미처리 | 교차로 면 패치 필요 (TECH_DEBT TD-12) |
| KI-05 | 🔴 | 도로면과 화면의 Google 타일 노면 높이가 맞는지 수치로 모름 | Google 타일에서 값을 뽑으면 안 됨 → 눈으로만 확인 | 정지 스크린샷에서는 눈에 띄는 단차 없음. 주행 중 확인은 사람이 해야 함 |
| KI-06 | 🔴 | 운전석 시점에 실내가 없음 | 템플릿 차량에 실내 모델 없음 | 차량 에셋 교체 필요 |
| KI-07 | 🔴 | 소리가 전혀 없음 | 미구현 | — |
| KI-08 | 🟡 | 50 km/h 정속에서도 1단, 약 3800 rpm | Chaos 자동변속은 업시프트 RPM 이 하나(6000) | 변속 로직 직접 제어 예정 (TD-10) |
| KI-09 | 🟡 | 휠 사용 시 후진하려면 키보드 **F** 를 눌러야 함 | G29 버튼 매핑 없음(버튼 번호 미확인) | 실기기 확인 뒤 패들·버튼에 연결 |
| KI-10 | 🟡 | 키보드 S 를 계속 누르면 멈춘 뒤 후진 | 의도된 동작(아케이드식, `Direction=Arcade`) | 휠은 D/R 선택으로만 후진 |
| KI-11 | 🔴 | 아주 높은 FPS 에서 액셀이 안 먹을 수 있음 | 월드 dt 0.0005 s 에서 Chaos 차량이 멈춤(내부 원인 미확인) | 렌더링 실행(약 82 fps)에서는 정상. 보호 장치 없음 (TD-04) |
| KI-12 | 🟡 | Google 직접 키를 넣어도 실제 지도가 안 뜸 | 직접 키 경로 미구현 → 테스트 트랙으로 대체하고 로그에 이유 표시 | Cesium ion 토큰 사용 |
| KI-13 | ⚪ | 실제 지도 화면에 공중에 뜬 녹색 조각 | Google 사진측량 데이터의 야자수로 추정 | 로드 완료 뒤에도 같음 |
| KI-14 | 🔴 | 패키지 실행 파일은 그냥 실행하면 테스트 트랙으로 뜸(추정) | `Secrets.ini` 는 패키지에 자동으로 들어가지 않음 | 환경변수를 주거나 패키지의 `Config` 폴더에 `Secrets.ini` 를 직접 넣으면 읽을 것으로 보이나 **패키징 자체가 미검증** (TD-08) |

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
| KI-34 | 🟡 | Codex CLI(`codex exec`)가 멈춤 | 표준입력 대기 | `< /dev/null` |

## 데이터·보안

| ID | 상태 | 증상 | 원인 | 대응 |
|---|---|---|---|---|
| KI-40 | ⚪ | 잘못된 토큰일 때 Cesium 자체 로그(`LogCesium`)에 `access_token=` 원문이 남음 | 플러그인 동작 | 우리 로그·화면은 `RedactSecrets` 로 가림. **`Saved/Logs` 를 공유할 때 주의** |
| KI-41 | 🟡 | 프로젝트 루트에 `cesium-request-cache.sqlite` (약 55 MB) | Cesium 기본 캐시 | ignore 처리. 만료 항목 처리 방식 미확인 (TD-19) |
| KI-42 | 🔴 | Google 약관 §3.2.3(e) 해석 미해결 | 공식 해석 없음 | 외부 공개 전 서면 확인 (TD-17) |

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
