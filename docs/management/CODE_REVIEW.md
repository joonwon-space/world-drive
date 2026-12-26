# 독립 코드 리뷰 · 2026-12-22

검토자 Codex CTO · `main` · `4cc6899ffa827ae274f2a5ae849a4774c5756f07` · **CHANGES REQUESTED**. 게임 코드와 설정은 `ce88832`에서 동일하다. [실행 증거 E-01](DEVELOPMENT_RESULTS.md)과 [판정 기준](QUALITY_GATE.md)을 적용했다. 아래 위치는 이 커밋의 저장소 상대 경로다. 코드로 확인한 결함과 아직 실행해 보지 않은 영향은 구분한다.

## 우선 대응 목록

**CR-01 · P0 · 도구 실행 시 기존 파일 손실**

- `Scripts/mac-capture.sh:9-17`, `Scripts/mac-create-map.sh:7-12`, `Scripts/win-create-map.bat:5-8`, `Scripts/Editor/create_test_track_map.py:20-23,42-50`. 새 결과를 확인하기 전에 캡처 폴더와 맵을 각각 삭제한다. Mac은 UE 실패 코드도 버린다. [이전 결산](../../PROJECT_STATUS.md#L19)에 실제 캡처 손실 기록이 있다. 로컬 맵 수정 손실은 가능성이다.
- 즉시 해당 도구의 공유 경로 실행을 보류한다. 캡처는 실행별 출력으로, 맵은 격리된 사본에서 생성·검증 후 명시적으로 교체하도록 별도 수정한다. 성공·실패·중단 및 재실행 시 이전 파일과 미커밋 맵 보존, 실패 종료 전파, 요청한 월드의 새 결과 확인이 완료 조건이다.

**CR-02 · P1 · 기본 자동화가 외부 요청 경로를 실행**

- `Scripts/mac-test.sh:12-18`, `Scripts/win-test.bat:6`, `Source/WorldDriveWorld/Private/Tests/CesiumWorldTests.cpp:110-158`. 맵 옵션과 독립적으로 테스트가 무효 자격으로 타일셋을 만든다. 기대한 인증 실패와 다른 오류도 경고로 통과할 수 있다. E-01에서 요청 시작을 확인했다. 실제 Google 사용량 차감은 미확인이다.
- `Source/WorldDrive/Private/WorldDriveGameMode.cpp:24-27,73-75`, `Source/WorldDriveWorld/Private/WorldSourceSelection.cpp:43-76`은 강제 오프라인에서도 로컬 자격을 읽고 일부를 출력한다. `Source/WorldDriveWorld/Private/WorldDriveCesiumWorld.cpp:18-32,120-125`의 가림은 플러그인 로그에 적용되지 않는다([KI-40](../../KNOWN_ISSUES.md#L51)).
- [WD-001](DEVELOPMENT_ORDERS.md)로 기본 실행의 자격 접근과 외부 요청을 분리한다. 승인된 통합 시험에서는 인증 거부·연결 실패·오프라인 재진입을 구별한다. 기본 실행에서 지도 요청·자격 읽기·값 조각 노출이 없고, 공유 가능한 진단에 민감 정보가 없는지 확인한다.

**CR-03 · P1 · 도로 이탈 복구 불완전**

- `Source/WorldDrive/Public/TestTrackActor.h:41`, `Source/WorldDrive/Private/TestTrackActor.cpp:57-61,138-154`, `Source/WorldDrive/Private/WorldDriveGameMode.cpp:87-93,137-144`, `Source/WorldDrive/Private/WorldDrivePlayerController.cpp:199-215`. 한정된 바닥 밖에서는 이탈 자동 복귀가 없다. R은 살아 있는 Pawn에 의존한다. `Source/WorldDriveRoad/Private/RoadSurfaceActor.cpp:110-148`은 낙하 높이까지 포함한 거리로 리셋 점을 찾고 끝단 바퀴 지지를 확인하지 않는다.
- 먼 구간의 갓길·교차로 끝에서 이탈 후 즉시 및 지연 리셋을 시험한다. 마지막 유효 위치와 바퀴 지지가 가능한 안쪽 후보를 사용하고 소실 시 재스폰 경로를 둔다. 반복 낙하 없이 정방향 재출발, 정상 경사·점프 오복귀 없음으로 닫는다. 월드 경계 이후 실제 동작은 미검증이다.

**CR-04 · P1 · Windows 준비 실패가 성공으로 처리될 수 있음**

- `Scripts/import-engine-vehicle.bat:7-14`는 각 복사 결과와 관계없이 성공 종료한다. `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp:16-20,34-68,145-151,240-243`의 준비 판정도 골격·차체만 검사한다. 일부 복사 실패 시 실행 환경이 불완전해도 준비 완료로 보인다.
- 복사별 실패 코드를 판정하고 필수 리소스를 검증한다. Windows 격리 경로의 누락·쓰기 불가에서 실패하고 정상 복사 및 재실행, 에디터와 패키지에서 차량·바퀴·애니메이션을 확인한다. 실제 Windows 결과는 미검증이다.

**CR-05 · P1 · 플랫폼별 테스트 결과가 동등하지 않음**

- `Scripts/win-test.bat:5-7`은 Mac의 고정 시간 인자가 없고 프로세스 종료값만 본다. `Scripts/mac-test.sh:15-18`은 완료 문자열에 의존한다. `Source/WorldDrive/Private/Tests/VisualCaptureTests.cpp:28-34`, `Source/WorldDrive/Private/Tests/RoadDrivingTests.cpp:24-30`, `Source/WorldDriveWorld/Private/Tests/CesiumWorldTests.cpp:47-53,112-118`은 조건에 따라 본문을 생략하고 성공한다.
- S-03을 S-02의 첫 테스트 전에 적용한다. 양쪽 동일 시간 설정, 기대 테스트 이름·실행·생략·오류·비정상 종료를 대조한다. 플러그인 유무별 실제 검사를 명시하고 빈 선택·실패·중단이 성공으로 보고되지 않아야 한다. 헤드리스 결과로 화면을 승인하지 않는다.

**CR-06 · P1 · 시작 차로의 근거 부족 (S-06)**

- `Source/WorldDriveWorld/Private/GeoOrigin.cpp:19-25`, `Source/WorldDrive/Private/WorldDriveGameMode.cpp:48-53,125-134`, `Source/WorldDriveRoad/Private/RoadSurfaceActor.cpp:102-148`. 원점 주변 저장 좌표를 국소 평면으로 근사해 선분 최근접점과 진행 방향을 대조한 결과 후보는 OSM way `197409446` 역방향이다. UE 런타임 선택은 미검증이다.
- `Data/Roads/ocean_ave_osm.json:1187-1244`에 좌우 자전거 시설과 비대칭 방향 차로가 있다. `Scripts/Data/build_roads.py:135-148,434-461`, `Content/WorldData/Roads/ocean_ave_roads.json:2867-2888`은 폭을 추정하고 이 시설 구분을 전달하지 않는다. `Source/WorldDriveRoad/Private/RoadNetwork.cpp:124-145`의 등폭 중심 가정과 E-01의 과거 화면 사이에 불일치가 의심된다. 원인은 미확인이다.
- 타일 없이 실제 선택 ID·방향·폭 출처를 검증한다. `Source/WorldDrive/Private/Tests/RoadDrivingTests.cpp:155-169,389-403`의 공용 산식과 다른 구간의 고정 기대값만으로 시작점을 보장할 수 없다. 시작·양방향 R·회전 전용·누락 태그 독립 사례와 PO의 여러 지점 주행 평가가 필요하다. 근거 부족 시 불확실로 남기고 Google 화면으로 좌표를 맞추지 않는다.

**CR-07 · P1 · Windows 게임 타깃과 성능 증거 부재**

- `Source/WorldDrive.Target.cs:7-10`, `Scripts/win-build.bat:5-7`, `Scripts/win-package.bat:5-7`, `Config/DefaultGame.ini:8-10`, `Config/DefaultEngine.ini:9-10`. 에디터와 게임 타깃이 다르다. 도로 데이터 스테이징 설정과 DX12 지정만 확인된다. 설치 후 실제 RHI, 조명·그림자 기본값, 목표 GPU와 처리 여력은 미확인이다.
- [Windows 절차](../../BUILD_WINDOWS.md#L64-L80)에 따라 깨끗한 Windows 사본에서 빌드·쿠킹·패키지 단독 실행, 로컬 도로 로드, 비밀·캐시 제외를 확인한다. [성능 관문](QUALITY_GATE.md)에 맞는 실측과 목표 판정이 있어야 닫는다. Windows 실패를 재현했다는 의미는 아니다.

**CR-08 · P1 · 직접 조작과 시간 간격 검증 공백**

- `Source/WorldDriveInput/Private/WorldDriveInputActions.cpp:28-41`, `Source/WorldDrive/Private/Tests/DriveTestUtils.h:47-92,113-132`, `Source/WorldDrive/Private/Tests/VehicleDriveFunctionalTests.cpp:92-94,140-157`. 액션 주입은 실제 키 경로를 우회하며 제동 판정은 순간 최저 절대속도다. `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp:154-165,175-206`에서 입력과 감쇠를 게임 프레임에서 처리한다. [극소 시간 간격 문제](../../KNOWN_ISSUES.md#L22)는 과거 기록으로 현재 렌더링 재현은 미검증이다.
- 트랙에서 실제 키·동시 입력·포커스 전환·정지 후 후진·휴지 후 가속을 확인하고 Ocean Ave에서 같은 항목과 차로·이탈을 기록한다. 고정·가변 시간 및 고프레임 렌더링에서 무반응이나 입력 잔류가 없고 PO가 조작감을 평가해야 한다. 재현 후에만 물리 서브스텝이나 상한을 검토한다.

**CR-09 · P1 · G29 실제 경로와 출력 안전 계약 부재**

- `Source/WorldDriveSteeringWheel/Private/WorldDriveSteeringWheel.cpp:11-16`, `Source/WorldDriveSteeringWheel/Public/SteeringWheelDevice.h:20-35`, `Source/WorldDrive/Private/WorldDrivePlayerController.cpp:54-75,118-139`. SDK가 있어도 Null이고 초기화 반환값을 확인하지 않는다. 출력·정지 기능이 없으며 현재 힘도 발생하지 않는다. `Source/WorldDriveSteeringWheel/Private/SteeringWheelDeviceTests.cpp:13-25`가 플랫폼 장치의 미연결을 전제한다.
- Null을 테스트에 명시 주입하고 M-01에서 초기화 실패, 연결 해제·재연결, 버튼 에지와 출력 중단부터 검증한다. M-02/03 실기기 입력·지연·폴백 검증 후에만 M-04를 진행한다. [안전 관문](QUALITY_GATE.md)을 실기기까지 통과해야 닫는다.

**CR-10 · P1 · 휠 보정 오류가 유효 입력처럼 전달될 수 있음**

- `Source/WorldDriveSteeringWheel/Public/SteeringWheelCalibration.h:9-18`, `Source/WorldDriveSteeringWheel/Private/SteeringWheelCalibration.cpp:63-86,96-120,157-171,180-197`, `Source/WorldDriveCore/Private/VehicleControlInput.cpp:3-9,36-45`. 페달 데드존은 유효성 검사에서 빠진다. 중앙이 양수인 축에 비유한 조향 값이 오면 원시 영점이 중앙과 달라 한쪽으로 꺾일 수 있다. Poll 성공만으로 우선권을 얻는다. 실제 장치 영향은 미검증이다.
- 손상된 보정과 비정상 샘플을 분리하고 안전한 중립·폴백 규칙을 정한다. 가짜 장치로 중앙 편향, NaN/Inf, 잘못된 데드존, 정상 재연결을 시험해 임의 조향·가속이 없고 오류가 구분돼야 한다.

## 후속 검토

| ID·등급 | 위치와 영향 근거 | 권고 및 완료 기준 |
|---|---|---|
| CR-11 P2 | `Source/WorldDriveRoad/Private/RoadNetwork.cpp:41-86,159-166`에서 깨진 점을 건너뛰면 앞뒤가 연결되고 중복점은 임의 접선을 얻는다. `Source/WorldDriveRoad/Private/Tests/RoadTests.cpp:77-89`는 일부 손상만 다룬다 | 중간점 누락·잘못된 형·범위·퇴화 선분·차로 수 검증. 잘못된 면 생성 없이 원인과 실패 반환, 정상 데이터 회귀 통과 |
| CR-12 P2 | `Source/WorldDrive/Private/Tests/DriveTestUtils.h:188-193`은 기어·입력을 초기화하지 않는다. `Source/WorldDrive/Private/Tests/WheelDrivingTests.cpp:38-59,114-124`는 장치 소유권 이전 후 비동기 명령에서 원시 포인터를 쓴다. 중도 교체 시 무효 참조 위험 | 장치 수명과 매 단계 유효성 검사, 상태 복원 공용화. 순서 변경·단독 실행·중간 파괴 시 오염이나 크래시 없이 명시적 판정 |
| CR-13 P2 | `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp:224-237`에서 설정 개수로 상태 배열을 읽는다. 로컬 엔진 `Engine/Plugins/Experimental/ChaosVehiclesPlugin/Source/ChaosVehicles/Public/ChaosWheeledVehicleMovementComponent.h:685-688,716-719`은 별도 배열을 직접 인덱싱한다. 초기화 불완전 시 위험, 크래시 미재현 | `Source/WorldDrive/Private/Tests/PhysicsBaselineTests.cpp:54-62`처럼 실제 상태 개수 사용. 물리 초기화 전·실패·재생성 및 정상 접지 검사 |
| CR-14 P2 | `Source/WorldDrive/Private/WorldDrivePlayerController.cpp:38-57,139-168`, `Source/WorldDriveUI/Private/WorldDriveHUDWidget.cpp:153-179`. 매 프레임 고정 문구도 재포맷하며 매핑 등록에 대응하는 명시적 해제가 없다. 누수·병목 미확정 | 맵 재진입 뒤 매핑·위젯 잔류 및 할당을 계측하고 필요한 경우 해제와 값 변경 시 갱신. 반복 전환 시 입력 중복·지속 증가 없음 확인 |
| CR-15 P2 | `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp:57-68`과 E-01의 양쪽 추적 화면에서 타이어가 옆으로 튀어나와 보인다. 모델·본 상대 회전 원인은 미확인 | 트랙 측면에서 정지·조향·구름을 분리 확인. 시각 중심과 물리축 정합 또는 정상 근거를 남긴다 |
| CR-16 P3 | `Source/WorldDriveUI/Private/WorldDriveHUDWidget.cpp:170-173`에 `Source/WorldDriveInput/Private/WorldDriveInputActions.cpp:40`의 F 안내가 없다 | 휠 활성 시에만 방향 키 안내를 보이고 키보드 안내·출처와 겹치지 않는지 확인 |

## 범위별 판정과 재심

E-01의 Mac 결과만 확인했다. 도구·자동화·도로 복구·보정은 CHANGES REQUESTED, Windows 패키지·사람 주행·성능·실기기·외부 배포 판정은 BLOCKED다. [TD-01/02](../../TECH_DEBT.md#L46-L55)의 P0는 기존 일정상 병목이며 이 리뷰에서는 해당 실증이 없어 승인을 보류한다. 후속 리뷰는 ID별 수정 커밋 또는 diff, 독립 검토자, 재시험 증거, 미검증, 판정과 남은 조건을 추가한다. 기존 기록을 지우지 않는다.

## WD-001 1차 독립 리뷰

2026-12-22 KST · Codex CTO · **CHANGES REQUESTED**. CR-02 유지. `review/WD-001`의 `7cce722..9f0f111` 전체, 구현 `bf6676d`, 문서 `9f0f111`. 원 지시 기준 `4cc6899` 이후 착수 전까지는 관리 문서만 바뀌었다. [E-02](DEVELOPMENT_RESULTS.md#e-02--wd-001-독립-대조--2026-12-22-kst)와 [품질 기준](QUALITY_GATE.md)을 적용했다. 아래 줄은 제출 HEAD 기준이다.

### 수정 및 재심 조건

소스 위치는 `Source/WorldDriveWorld/Private/` 기준이며 GameMode는 `Source/WorldDrive/` 아래다. UE 경로는 로컬 설치본 Engine 기준이다.

| ID·등급 | 위치와 영향 | 완료 기준 |
|---|---|---|
| CR-17 P1 | `Tests/CesiumWorldTests.cpp:220-222,246-255`, `WorldDriveCesiumWorld.cpp:35-45`. 예상 메시지에 ‘401’ 부분 일치를 등록해 HTTP 403이 와도 정확한 코드 비교 실패를 삼킬 수 있다. 두 코드 모두 AuthRejected라 종류 비교도 통과한다 | 숫자 단독과 포괄적인 오류 억제를 없애고 승인된 오류 형태만 좁게 허용한다. 응답 유무·정확한 상태·종류를 검사하는 같은 판정으로 합성 401만 수용하고 403·기타·무응답·시간 초과를 거부한다. 예상 로그 처리 중에도 불일치가 실제 실패로 남는 음성 대조를 제출한다 |
| CR-18 P1 | `Tests/CesiumWorldTests.cpp:193-218`, `Scripts/mac-test.sh:12-16`, UE `Source/Developer/AutomationController/Private/AutomationCommandline.cpp:95-100,376-418`. 기본 이름 분리는 성공했지만 일반 EngineFilter 시험이어서 광범위 선택이나 RunAll에서도 요청할 수 있다 | 승인된 통합 실행 전용 명시적 허용 조건을 시험 본문에서 확인한다. 기본·광범위 선택·통합 이름만으로는 요청 불가. 의도치 않은 선택은 요청 전에 사유와 함께 실패한다. 허용 분기는 오프라인 대역으로 검사한다 |
| CR-19 P1 | `WorldSourceSelection.cpp:68-85`, `Tests/WorldSourceSelectionTests.cpp:121-146`, `WorldDriveCesiumWorld.cpp:127-180`. 자격 카운터는 검사 순간까지만 유효하다. 기본 로그에서 그 뒤에도 시험이 실행된다. 빈 토큰을 거부하는 호출은 있으나 유효 요청 경계에는 감시가 없다. 로그 누락·요청 직전 실패를 구별할 수 없다 | 새 프로세스의 시작부터 기본 검사 종료까지 자격 읽기 및 타일 요청 시도를 감시한다. 빈 입력 조기 반환은 구분한다. 양쪽 모두 위반을 실제 I/O 전에 막고 실패로 남기며 늦은 시도까지 합성 음성 대조로 증명한다 |
| CR-20 P1 · 절차 | `DEVELOPMENT_RESULTS.md:69-76,128-133`, `Scripts/mac-test.sh:14-18`. 금지된 외부 접속을 구현자가 신고했다. 별도로 창구는 공유 사본에서 일반 실행했다. 전자는 외부 사용 통제 위반, 후자는 공유 로그 보존 위험이다. 실자격 유출·과금·복구 불가 손실은 확인되지 않았다 | 원기록을 보존하고 PO에게 알린다. 외부 주소로 차단을 확인하지 않는다. 격리·차단·실자격 제외가 확인된 실행별 신규 경로에서만 재검증하고 적용 근거와 실패 시 중지 기록을 제출한다. 과거 위반은 재시험 성공으로 소급 해소하지 않는다 |
| CR-21 P2 | `Tests/CesiumWorldTests.cpp:213-224,227-259`. 스폰 직후 약한 참조를 검사 없이 역참조한다. 준비 도중 실패하면 생성된 액터가 월드에 남을 수 있다. 기존 결함이 새 통합 시험에도 남았다 | 스폰 실패는 명시적으로 실패하고 부분 생성 시 소유 액터를 정리한다. 조기 반환·대기 중 소실·완료·재실행에서 충돌과 잔류가 없는지 확인한다 |
| CR-22 P2 | `Public/WorldDriveGameMode.h:26-28,52`, `Source/WorldDriveWorld/Public/WorldSourceSelection.h:6-9,59-65`. 사용처 없는 공개 getter가 자동 실행에서 원문 자격까지 반환한다. 실제 출력이나 유출 증거는 없다 | getter를 제거하거나 결정·상태만 노출한다. 강제 오프라인과 자동 로그 가림 회귀 유지 |
| CR-23 P2 | `DEVELOPMENT_RESULTS.md:76-98`, `CHANGELOG.md:7-13`, `PROJECT_STATUS.md:12-13`, `BUILD_WINDOWS.md:58,74`. 전체 경고·오류가 누락됐고 로그 기반 요청 부재를 확정했다. 수치 중복과 플러그인 미설치 시 생략 범위 오류가 있다 | 기존 제출을 보존하고 정정 내역을 추가한다. 수치는 [원본](../../PROJECT_STATUS.md)에 모으고 시험 성공·본문 생략·엔진 진단·실측 범위를 구분한다. 아래 문서 정정안 적용 |
| CR-24 P1 · 지도 후속 | `WorldDriveCesiumWorld.cpp:35-45,58-68,164-177`, `Private/WorldDriveGameMode.cpp:77-84,101-109,152-166`, `wd001-integration-blocked.log:185-198`. 이벤트가 없으면 대체를 예약하지 않는다. 정상 토큰 게임에서의 KI-15는 추정이다. 상태 0만으로 연결 실패도 단정할 수 없다 | 실제 지도 승인 전 별도 작업으로 무응답·비요청 실패·지연된 정상 로드·종료·늦은 콜백을 구분하고 중복 없이 트랙 재진입과 입력 복귀를 검증한다. WD-001에 런타임 시간 제한 구현을 섞지 않는다 |

**CR-17 판정 근거**. 설치본 `Source/Runtime/Core/Private/Misc/AutomationTest.cpp:2061-2068`에서 정수 비교 오류에는 기대값이 포함된다. `:1715-1722,1923-1929,2692-2713`은 AddError도 예상 메시지와 대조해 일치하면 오류를 기록하지 않는다. `Source/Runtime/Core/Public/Misc/AutomationTest.h:688-701`에서는 일치 수가 증가한다. `AutomationTest.cpp:1840-1862,1372-1376`상 횟수 인자 0은 일치가 있으면 충족된다. 따라서 다른 예상 문구도 충족되고 별도 오류가 없으면 403에서 실패한 TestEqual 자체가 ‘401’ 기대를 채울 수 있다. 반환값도 버린다. 정적 반례이며 실제 403 실행은 미검증이다.

### 지시서 대조

| [원 지시](DEVELOPMENT_ORDERS.md#wd-001) 항목 | 판정 | 코드·실행 근거 |
|---|---|---|
| 강제 오프라인 Load 전 분기와 자격 조각 비출력 | 충족 | `Private/WorldDriveGameMode.cpp:24-35,74-77`, `WorldSourceSelection.cpp:141-167`, `Tests/WorldSourceSelectionTests.cpp:72-84`, E-02 |
| 기본 필터 제외, 시험 유지·대역 격리 | 충족 | `Tests/CesiumWorldTests.cpp:8,113-190,200-207`, `Tests/WorldSourceSelectionTests.cpp:6,65-73`, `Scripts/win-test.bat:6`과 Mac 기본 목록. 실행 코드에 합성 응답 없음 |
| 명시적 선택만 요청 / 정확한 인증 거부 검증 | 미충족 | CR-18 / CR-17. 연결 실패·플러그인 부재는 경고 성공에서 명시적 실패로 개선됐다 |
| 합성 실패 전달·가림·중복 방지 | 충족 | `Tests/CesiumWorldTests.cpp:95-106,133-189`, `WorldDriveCesiumWorld.cpp:71-86`. 첫 상태·방송·메시지와 지정 쿼리 가림을 검사한다 |
| 자동 선택·강제 옵션 의미·대체 옵션 유지 | 충족 | `WorldSourceSelection.cpp:104-155`, `Private/WorldDriveGameMode.cpp:24-42,152-166`, `Public/WorldDriveGameMode.h:41`. 직접 키만 있으면 기존처럼 트랙으로 간다. 실제 재진입은 미검증 |
| 도로·차량·입력·물리·엔진·플러그인·맵·캡처·비밀 원본 변경 금지 | 충족 · Git 범위 | 전체 diff에 해당 변경 없음. 추적 밖 비밀 파일은 열람하지 않았다. 격리 사본 표식은 제출자 설명이다 |
| 외부 통신 금지 / 실자격·유료 호출 금지 | 미충족 / 미검증 | CR-20. 기본 실행에서 실자격 사용 정황은 없으며 계정·과금 기록은 조회하지 않았다 |
| 자격·요청 감시로 기본 전체 입증 | 미충족 | CR-19. 정적 경로와 E-02는 이번 실행의 무요청 판단을 뒷받침한다. `Tests/CesiumWorldTests.cpp:86-87`은 공백 토큰이고 `WorldDriveCesiumWorld.cpp:136-140`에서 반환한다 |
| 필터별 목록·결과 대조 및 독립 리뷰 요청 | 충족 | E-02, 제출 기록 `:145-154`. 통합 차단 실패는 인증 성공 증거에서 제외 |
| 강제·자격 부재·우선순위·플러그인 부재 합성 | 충족 | `Tests/WorldSourceSelectionTests.cpp:13-29,39-52,65-111` |
| 인증·연결 합성 구분 | 충족 · 입력 분류 | `Tests/CesiumWorldTests.cpp:118-126,152-186`. 실제 원인 식별 한계는 CR-24 |
| 정적 확인과 격리 Mac 에디터 빌드·기본 전체 | 충족 · 산출물 | E-02. 선행 정적 검사 시점, 각 프로세스 차단 적용과 병행 작업·원본 보존 절차는 미검증 |
| 도로·트랙·가짜 휠 회귀 / 생략·경고 기록 | 충족 / 미충족 | E-02, CR-23. `Source/WorldDrive/Private/Tests/VisualCaptureTests.cpp:28-34`는 헤드리스 생략. `RoadDrivingTests.cpp:24-40`과 `Tests/CesiumWorldTests.cpp:47-53`은 플러그인 부재 시 경고 성공 |
| Tick 비용·기동 대기 | 충족 · 정적 | `WorldDriveCesiumWorld.cpp:12-16,71-86`, `WorldSourceSelection.cpp:68-85,146-154`, `Private/WorldDriveGameMode.cpp:71-85`. 정상 주행에 분기·할당·폴링 추가 없음. 오프라인 기동은 서비스 대기 없음 |
| Windows·게임 타깃·플러그인 없는 빌드·실서비스·사람 주행 | 미검증 | 별도 판정 유지. 기존 실접속 검사 보류는 적절하다 |

### 수명·로그·범위 판단

- 실제 콜백은 설치본 `CesiumRuntime/Private/Cesium3DTileset.cpp:1099-1112`에서 게임 스레드로 예약한다. `WorldDriveCesiumWorld.cpp:164-177,210-233`은 약한 참조와 대상 일치 검사, EndPlay 해제를 유지한다. GameMode는 `Public/WorldDriveGameMode.h:52-56`의 UPROPERTY와 `Private/WorldDriveGameMode.cpp:101-106,154-166`의 약한 바인딩을 쓴다. 현재 액터당 타일셋 하나에 첫 실패 고정은 타당하다. 실제 이벤트 순서·파괴 경쟁은 미검증이다. 합성 시험은 동기 방송 후 지역 변수 참조를 해제한다.
- 설치본 `CesiumRuntime/Public/Cesium3DTilesetLoadFailureDetails.h:38-51`은 요청과 무관한 실패에도 상태 0을 허용한다. `WorldDriveCesiumWorld.h:72-74,88-90`의 초기값 때문에 이벤트 전에도 종류 조회 시 연결 실패로 보인다. 무응답과 이벤트 미수신을 구분하고 403은 권한 문제 가능성을 남긴다. 자동 로그는 기존처럼 일부 문자를 남긴다. `WorldDriveCesiumWorld.cpp:18-32,81-85`의 가림은 지정 쿼리에 한정되고 엔진 로그에는 적용되지 않는다. 원문 공유 금지 유지.
- 제출 기록 `:51-63`과 변경 파일이 일치한다. 미신고 파일·신규 파일·스크립트 변경은 없다. GameMode 헤더의 멤버 교체는 대응 변경으로 수용하며 공개 getter는 별개다. 지시서는 상태 칸만 수정됐다. `CLAUDE.md:7-18,53`의 역할·로컬 분리 커밋·격리와 필터 안내는 관련 문서다. 리뷰 호출 제한까지 일괄 PO 확정으로 표기할 근거는 부족하다. [결정 기록](DECISION_LOG.md)과 [PO 보고의 정정안](CTO_REPORT.md#wd-001-문서-정정안)을 따른다.
- 새 프로세스의 강제 오프라인 전제 위반을 실패 처리한 선택은 수용한다. 누적 카운터를 PIE 재진입 판정에 쓰지 않는다. CR-01은 미커밋 맵과 유일한 과거 캡처가 복구되지 않을 수 있어 P0를 유지한다.

## CTO 이관 뒤 재평가 · 2026-12-22

검토자 Fable 5.2 (CTO). 위 리뷰는 Codex 가 CTO 였을 때의 독립 판정이며 그대로 보존한다. 근거는 [CONSULT-001](TECHNICAL_CONSULTATIONS.md#consult-001), 결정은 [D-09~D-14](DECISION_LOG.md#새-결정).

**이해 충돌 고지**: WD-001 구현자는 현 CTO 와 같은 주체다. 그래서 WD-001 의 판정은 뒤집지 않는다 — **CHANGES REQUESTED 유지**. 재제출 뒤 GPT Astra 6.3 의 독립 리뷰를 받고 CTO 가 판정한다.

| ID | 기존 등급 | 재평가 | 처리 |
|---|---|---|---|
| CR-01 캡처·맵 도구가 기존 파일을 먼저 지움 | P0 | **P1** (자문은 맵을 P0 유지 의견 — D-11 에 기각 근거) | 실행 보류 유지. WD-002 로 작게 수정 |
| CR-02 기본 자동화의 외부 요청·자격 접근 | P1 | P1 유지 | WD-001 재제출 |
| CR-03 도로 이탈 복구 불완전 | P1 | P1 유지, **순서 앞당김** | WD-003 |
| CR-04 Windows 차량 복사 스크립트가 실패해도 성공 종료 | P1 | P1 유지 | WD-004 |
| CR-05 플랫폼별 테스트 결과 비동등 | P1 | P1 유지 | WD-004 (S-03 포함) |
| CR-06 시작 차로 근거 부족 | P1 | P1 유지, **순서 앞당김** | WD-003 |
| CR-07 Windows 게임 타깃·성능 증거 없음 | P1 | P1 유지 | Windows PC 필요 (S-02, S-04) |
| CR-08 직접 조작·시간 간격 검증 공백 | P1 | P1 유지 | S-01 (PO), S-07 |
| CR-09 G29 실제 경로·출력 안전 계약 없음 | P1 | P1 유지 | M-01 (협의 필수) |
| CR-10 휠 보정 오류가 유효 입력처럼 전달 | P1 | P1 유지 | M-01 과 함께 |
| CR-11~CR-15 | P2 | P2 유지 | 관련 작업 때 |
| CR-16 HUD 에 F 키 안내 없음 | P3 | P3 유지 | S-08 |
| CR-17 예상 메시지가 403 의 비교 실패를 흡수 | P1 | P1 유지 — 타당 | WD-001 재제출 |
| CR-18 광범위 선택에서 외부 요청 가능 | P1 | P1 유지 — 타당 | WD-001 재제출 (옵트인) |
| CR-19 전 구간 감시 증거 없음 | P1 | **P1 유지, 범위 축소** — 프로젝트 코드의 접근 경계 2곳 + 실행 뒤 위반 표식 검사로 충족 | WD-001 재제출 (B+) |
| CR-20 구현 중 외부 접속 금지 위반 | P1·절차 | 사실, 기록 유지. 소급 해소하지 않음 | 차단 확인은 로컬 방식으로 |
| CR-21 스폰 실패 시 정리 | P2 | P2 유지, WD-001 에 포함 | 〃 |
| CR-22 원문 자격을 돌려주는 공개 getter | P2 | P2 유지, WD-001 에 포함 | 〃 |
| CR-23 결과 문서의 경고 누락·수치 중복 | P2 | P2 유지 | 재제출 문서에서 정정 |
| CR-24 연결 실패 시 대체 없음 | P1·후속 | P1 유지, 별도 작업 | 실제 지도 승인 전 (WD-005 후보) |

**자문이 CONSULT-001 에서 새로 찾은 것** (WD-001 재제출에 포함): 통합 시험이 요청 시작 뒤에 예상 로그·방송 카운터를 등록함(빠른 실패 누락 가능) — CR-25 P2. 제한 시간 뒤 늦게 온 401 이 성공 처리될 수 있음 — CR-26 P2. 자격 검사 시험이 실행 순서상 끝에서 세 번째라 그 뒤 시험은 감시 밖 — CR-19 에 포함.

## WD-001 최종 판정 · 2026-12-22

**APPROVED** — CTO Fable 5.2. 대상 `review/WD-001` `b79c983` (기준 `7cce722`). 구현자가 CTO 와 같아 독립 리뷰를 전제로 했다: GPT Astra 6.3 CONSULT-003(CHANGES REQUESTED) → 수정 → CONSULT-004(**APPROVE**, 승인 차단 결함 없음). 근거와 증거는 [결과](DEVELOPMENT_RESULTS.md#wd-001--2차3차-제출--2026-12-22-cto-개정-지시-b-설계).

| 지적 | 상태 |
|---|---|
| CR-02, CR-17, CR-18, CR-19(범위 축소판), CR-21, CR-22, CR-25, CR-26 | 닫음 (오프라인 검증 범위) |
| CR-20 | 기록 유지 (절차 위반, 소급 해소 없음) |
| CR-23 | 결과 문서에 정정 추가 |
| CR-24 | 열림 — 실제 지도 안정성 승인 전 별도 작업 |

조건 없이 승인하되 다음은 **미검증으로 남는다**: 실제 네트워크의 401 응답, Windows 실행. 실제 지도 통합 시험을 처음 돌릴 때 예상 로그 횟수가 맞지 않으면 그 시험만 고친다.

## WD-006 판정 · 2026-12-22

**APPROVED** — CTO Fable 5.2, 대상 `review/WD-006` `dd808c6`. 독립 리뷰: CONSULT-005 가 P1(정지 판정이 공중·뒤로 밀림에서도 1단을 강제)을 찾아 수정, CONSULT-006 이 승인 차단 결함 없음으로 판정하고 낸 조건 2건(정지 시간 초기화, 뒤로 밀림 시험 강화)도 반영 후 전체 재실행. [결과](DEVELOPMENT_RESULTS.md#wd-006--스로틀-연동-변속--2026-12-22).
후속(P2): 변속 도중 리셋·구동륜 슬립 주입 시험, 키보드 정속의 2↔3단 왕복(사람 주행 평가 뒤 판단), 가짜 장치 포인터 수명(CR-12). CR-16 닫음.

## WD-026 판정 · 2026-12-23

**APPROVED (자동 시험·캡처로 확인. 사람이 써 본 적 없음)** — CTO Fable 5.2, 대상 `main..41ee49c`. 독립 리뷰 CONSULT-028(GPT Astra 6.3) 2차 재심 APPROVE, P1 0건. 근거는 [결과](DEVELOPMENT_RESULTS.md). 남긴 지적은 TD-30.

## WD-025 판정 · 2026-12-23

**APPROVED (자동 시험·캡처로 확인. CEO 가 실제 화면에서 본 확인은 대기)** — CTO Fable 5.2, 대상 `main..decc4d6`. 독립 리뷰 CONSULT-027(GPT Astra 6.3) 2차 재심 APPROVE, P1 0건. UX 팀 전후 비교: 다섯 항목 개선, 필수 수정 없음. 근거와 음성 대조는 [결과](DEVELOPMENT_RESULTS.md). 남긴 지적은 TD-29.

## WD-024 판정 · 2026-12-23

**APPROVED (자동 시험으로 확인. PO 의 재주행 확인은 대기)** — CTO Fable 5.2, 대상 `main..c57352c`. 독립 리뷰 CONSULT-025(GPT Astra 6.3) APPROVE, P1 0건. 근거: 표시 구간의 기록, 수정 전 실패 → 수정 후 Mac·Windows 에디터와 패키지 네 곳 통과([결과](DEVELOPMENT_RESULTS.md)). 남긴 지적은 TD-28.

## WD-023 판정 · 2026-12-23

**APPROVED (패키지에서의 플러그인 등록과 소스 선택까지. 실제 지도 접속·표시와 Shipping 은 미검증)** — CTO Fable 5.2, 대상 `main..a87b1fc`. 독립 리뷰 CONSULT-024(GPT Astra 6.3) APPROVE, P1 0건. 근거: 수정 전 패키지에서 새 시험 실패 → 수정 후 Windows·Mac 패키지에서 통과, 직접 실행 로그([결과](DEVELOPMENT_RESULTS.md)). 남긴 지적은 TD-27.

## WD-020 판정 · 2026-12-22

**APPROVED (Windows 오프라인 빌드·테스트·패키지까지. Cesium·렌더링·사람 주행·성능·G29 는 미검증)** — CTO Fable 5.2, 대상 `main..dcf7ef7`. 독립 리뷰 CONSULT-023(GPT Astra 6.3) 3차 재심 APPROVE, P1 0건. 근거: 실제 Windows PC 에서 6단계 통과·패키징·패키지 게임 테스트, 실패 주입 12가지, Mac 격리 통과([결과](DEVELOPMENT_RESULTS.md)). 남긴 지적 P2-06·P3-04 는 진단 도구의 한계로 기록(TECH_DEBT TD-26).

## WD-019 판정 · 2026-12-22

**APPROVED (사람이 운전한 기록은 아직 없음, Windows 미검증)** — CTO Fable 5.2, 대상 `review/WD-019` `216eb82`. CTO 세션 직접 구현 → 독립 코드 리뷰 CONSULT-022(GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1 3건: 쓰기 실패 뒤 종료 중 널 참조 / 월드 재진입 시 기록 유실 / 바퀴 상태 배열 범위) → 반영 → 재심 **APPROVE**(P2·P3: 요약 도구 보정·안내 — 반영, 도구·문서 수준이라 다시 리뷰받지 않음). 개인정보·라이선스: 기록은 게임 좌표와 차량 상태뿐이고 Google 타일 추출 경로는 없다는 데 자문 동의(프로젝트 규칙 기준, 법률 검토 아님). 결과: [WD-019](DEVELOPMENT_RESULTS.md#wd-019--주행-기록기와-표시-키--2026-12-22).
## WD-017 판정 · 2026-12-22

**APPROVED (Windows·Shipping 미검증)** — CTO Fable 5.2, 대상 `review/WD-017` `c67def7`. 독립 리뷰 CONSULT-021(GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1: 5단계가 시험 시작 줄만으로 통과 가능, P2 2건) → 반영 → 재심 **APPROVE**(P3: 토크 소수 비교 — 반영, 재실행 없이 기존 로그로 추출식만 확인). "Mac Development 패키지에서 Saved/Config 덮어쓰기 가능" 결론을 자문도 지지. 결과: [WD-017](DEVELOPMENT_RESULTS.md#wd-017--패키지-게임의-차량-설정--2026-12-22).
## WD-016 판정 · 2026-12-22

**APPROVED (실제 지도 화면·다른 해상도·사람 확인은 미검증)** — CTO Fable 5.2, 대상 `review/WD-016` `7ff49b0`. CTO 세션 직접 구현 → 독립 코드 리뷰 CONSULT-020(GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1: URL 옵션의 임의 글자가 화면·로그 문구에 그대로 들어감, P2: 코드 0 을 "HTTP 0·토큰 확인" 으로 오도 / 표시 중 교체 미검증 / 출처와의 공존 미검증) → 반영 → 재심 **APPROVE**. 출처 공존·좁은 화면은 부채(세로로 분리된 배치라 병합은 막지 않음 — 자문 동의). 결과: [WD-016](DEVELOPMENT_RESULTS.md#wd-016--화면-안내--2026-12-22).
## WD-015 판정 · 2026-12-22

**APPROVED (패키지·Saved/Config·Windows 에서의 덮어쓰기는 미검증)** — CTO Fable 5.2, 대상 `review/WD-015` `0428e74`. CTO 세션 직접 구현 → 설계 협의 CONSULT-018(안 B 조건부 권고: 값 구조체 분리, 단방향 CDO 의존, 전체 복구, 변경 전후 직접 비교 — 모두 채택), 독립 코드 리뷰 CONSULT-019(GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1 3건) → 재심 CHANGES_REQUESTED(P1 1건: 토크 표본 불일치, P2 1건) → 2차 재심 **APPROVE**(P2 2건: 0 나눗셈은 반영, 내려 변속 조합은 부채). 마지막 반영분(`0428e74`, 검사 한 개 추가와 주석)은 다시 리뷰받지 않았다 — 전체 시험 재통과로 확인.
동작 불변의 근거는 프레임별 CSV 동일(자문도 직접 대조). TD-09 는 닫는다. 결과: [WD-015](DEVELOPMENT_RESULTS.md#wd-015--차량-값을-설정으로-td-09--2026-12-22).
## WD-005 판정 · 2026-12-22

**APPROVED — 구현과 오프라인 검증까지. 기본 꺼짐, 실제 네트워크는 VALIDATION_REQUIRED** — CTO Fable 5.2, 대상 `review/WD-005` `b3b19a4`. CTO 세션 직접 구현 → 설계 협의 CONSULT-016, 독립 코드 리뷰 CONSULT-017(GPT Astra 6.3): 1차 CHANGES_REQUESTED(P1 2건: 일시정지 시간 합산, Cesium 보다 먼저 틱) → 반영 → 재심 APPROVE. 재심의 P3(시간 기반 시험의 여유)는 반영.
**CR-24 는 닫지 않는다.** 이번 것은 "루트 타일셋 미도착" 만 다룬다. 루트 이후 하위 타일이 전부 실패하는 경우는 복구하지 못하고, 실제 네트워크에서 켜 본 적도 없다. 자문의 반대 의견(첫 타일 표시까지 감시)은 기각 — 근거는 [결과](DEVELOPMENT_RESULTS.md#wd-005--실제-지도-시작-감시--2026-12-22)의 "자문과 달랐던 점".
후속: PO 가 실제 네트워크 시험을 승인하면 결과 문서의 최소 절차로 검증하고 `MapConnectTimeoutSeconds=30` 으로 켠다. 대체 안내의 HUD 표시(P2).
## WD-013 판정 · 2026-12-22

**APPROVED (Windows 패키지는 미검증)** — CTO Fable 5.2, 대상 `review/WD-013` `f188d8b`. 도구 스크립트뿐(게임 코드 변경 없음)이지만 비밀 값과 삭제가 걸려 있어 독립 리뷰를 받았다: CONSULT-015(GPT Astra 6.3) 1차·재심 모두 CHANGES_REQUESTED → P0 두 건(임의 폴더 삭제 가능, 복사 뒤 링크)·P1 들을 반영하고 정상·음성 대조를 다시 실행해 확인. 재심 반영분은 다시 리뷰받지 않았다 — 남은 위험은 이 스크립트가 개발자 Mac 의 임시 폴더에서만 도는 도구라는 범위 안이다.
이 작업으로 닫힌 것: WD-004 의 "비밀 파일 차단 미확인"(Mac 에서 실증), KI-14 의 "패키지 실행은 추정"(Mac 패키지 게임으로 자동화 통과). 남은 것: Windows 패키지(S-02), 사람이 패키지 앱을 실행.
## WD-004 판정 · 2026-12-22

**APPROVED — Mac 에서 가능한 부분만. Windows 실행은 전부 미검증(S-02)** — CTO Fable 5.2, 대상 `review/WD-004` `9f9e49e`. CTO 세션 직접 구현 → 독립 리뷰 CONSULT-014(GPT Astra 6.3) 네 차례: CHANGES_REQUESTED(P0 1·P1 5) → 재심 CHANGES_REQUESTED(P1 2) → 2차 CHANGES_REQUESTED(P1 2) → 3차 CHANGES_REQUESTED(P1 1) → 그 1건을 권고대로 반영하고 승인. 3차의 남은 P1 은 "pak 목록에서 파일 이름을 못 읽었을 때 통과로 봄" 한 건이고 권고(표식 검사 → 미확인 실패)를 그대로 넣었다. 다섯 번째 리뷰를 받지 않은 근거: 반영이 권고와 같고, 이 스크립트의 진짜 검증은 리뷰가 아니라 Windows 실행이다.
CR-04·CR-05: 코드 수준에서 반영(`CR-04` 복사 실패·누락 판정, `CR-05` 같은 시간 조건·같은 판정 도구·이름 대조). **Windows 에서 확인되기 전에는 닫지 않는다.**
후속: S-02 에서 `win-first-run.bat` 실행과 보고서 회수 → 배치 파일 오류 수정. 첫 패키지에서 `Secrets` 부재와 도로 JSON 을 사람이 직접 확인. Mac 패키징이 쿡에서 실패하는 원인 조사(P2 — 되면 비밀 파일 차단을 Mac 에서 실증할 수 있다).
## WD-011 판정 · 2026-12-22

**APPROVED (실제 키보드·소리·사람 확인은 PO 대기)** — CTO Fable 5.2, 대상 `review/WD-011` `29fccb9`. CTO 세션 직접 구현이라 독립 리뷰를 받았다: CONSULT-013, **GPT Astra 6.3 (Codex 응답)**. 1차 CHANGES_REQUESTED — P1 2건(누른 채 풀면 단발 명령 실행, 다른 경로의 일시정지와 화면 불일치) → 반영. 재심 APPROVE_WITH_CONDITIONS — P2 3건(같은 프레임 입력 순서, 키 주입 정리, 패널 실제 표시 검사) → 조건은 "후속 등록" 이었으나 작아서 모두 반영하고 재검증했다(전체·30·120 fps·캡처, 음성 확인 2건). 마지막 반영분(`29fccb9`)은 재심 권고를 그대로 구현한 것이라 3차 리뷰는 받지 않았다.
후속(P3): F 키 풀림 시험(가짜 휠), 오디오 장치가 있는 실행에서 멈춘 동안 합성 프레임이 멎는지(`WDAudioProbe` 확장). PO 판단 대상(S-01 때): 상자 위치·크기·문구.
## WD-010 판정 · 2026-12-22

**APPROVED (사람 확인은 PO 대기)** — CTO Fable 5.2, 대상 `review/WD-010` `714039a`. CTO 세션 직접 구현(테스트 도구만, 게임 동작 변경 없음). 독립 리뷰 CONSULT-012 는 Codex 사용 한도 초과로 **Fable 5.2 대체 검토**: APPROVE WITH CONDITIONS, P0·P1 없음 → P2 1건 수정·1건 위험 수용, P3 3건 수정·1건 미반영. [결과](DEVELOPMENT_RESULTS.md#wd-010--캡처에-드라이브-루트-화면--2026-12-22). WD-008 의 "화면을 눈으로 본 적 없음" 은 테스트 트랙·추적 카메라에 한해 풀렸다(CTO 가 PNG 확인). 실제 지도·운전석·사람 확인은 남는다.
PO 판단 대상(S-01 때): 도착 패널이 진행 방향 지평선을 덮는 위치, 글자에 배경이 없어 밝은 배경에서 대비가 낮은 점.

## WD-002 판정 · 2026-12-22

**APPROVED (실제 지도 캡처·Windows 는 미검증)** — CTO Fable 5.2, 대상 `review/WD-002` `f57a64d`. CTO 세션 직접 구현이라 독립 리뷰를 받았다: CONSULT-011 은 Codex 사용 한도 초과로 **Fable 5.2 대체 검토**, APPROVE WITH CONDITIONS(P1 1건: 실제 지도 캡처가 로드 실패를 성공으로 보고) → 11건 중 10건 반영, 1건 부분 반영(PNG 는 크기 안정만 확인). [결과](DEVELOPMENT_RESULTS.md#wd-002--캡처맵-생성-도구의-기존-결과-보존과-실패-전파--2026-12-22). **CR-01 닫음** — 세 스크립트의 공유 체크아웃 실행 보류를 푼다(실제 지도 캡처는 승인 표시 필요).
후속(P2): 로드 실패를 주입하는 캡처 시험, 공백·괄호 경로, `win-create-map.bat` Windows 실행(S-02 때). 캡처에 주행 중·도착 화면을 추가(WD-008 화면 확인의 나머지).

## WD-008 판정 · 2026-12-22

**APPROVED (화면·실제 지도 확인 보류)** — CTO Fable 5.2, 대상 `review/WD-008` `f86e6a2`. 구현은 서브에이전트, CTO 가 전체 테스트를 재실행해 보고와 대조. 독립 리뷰 CONSULT-010 은 Codex 한도 초과로 **Fable 5.2 대체 검토** — 루트 잇기를 독립 구현으로 실제 데이터에 돌려 길이·구성 일치 확인, P0·P1 없음, P2 3건·P3 5건. 필수 수정(결과 기록, 역방향 일방통행 시작 방어와 테스트, 월드 소스 검사 미실행 사유 기록) 반영. 도착 패널 상시 표시(P2-2)와 P3 는 PO 주행 뒤 판단으로 남김. 규칙 위반 없음(표식은 다음 체크포인트 한 곳뿐 — 도로를 지도로 그리지 않음).

## WD-009 판정 · 2026-12-22

**APPROVED (사람 주행·실제 지도 확인 보류)** — CTO Fable 5.2, 대상 `review/WD-009` `2e89c8b`. 독립 리뷰 CONSULT-009 는 Codex(GPT Astra 6.3)가 사용 한도 초과로 응답하지 못해 **Fable 5.2 서브에이전트 대체 검토**로 했다(PO 지시 2026-12-22, Astra 리뷰와 같은 것으로 취급하지 않음). 리뷰어는 알고리즘을 Python 으로 옮겨 실제 도로 데이터에 3만여 건 돌렸고 P0 없음, P1 2건(일방통행 사슬 종점 반복 낙하, 후진 이탈 반복 낙하)·P2 4건. 필수 수정 4건(P1-1, P1-2, 우회 경로 단언·범위, 수명 검사·무조건 정리)과 P2-1(반복 복귀 대체)·P2-2(수동 R)·P2-4 를 반영하고 전체·30·120 fps 재검증. 남긴 것: 실제 주행으로 끝을 넘는 시험, 경사 도로 장거리 오발동 시험, 시작 배치 실경로, Pawn 재스폰(CR-03 잔여 P1 → WD-003). CR-03 은 "자동 복귀·끝단 지지·3D 거리" 부분 해소.

## WD-007 판정 · 2026-12-22

**APPROVED (청취 판정 보류)** — CTO Fable 5.2, 대상 `review/WD-007` `32e9588`. CONSULT-007 은 재생 경로·스레드·수명에 P0/P1 없음, 출력 안전은 P2 로 보고 조건부 승인. 조건(출력 배율, 실제 재생 증거)을 반영하고 스키드 데드존·유효 스로틀도 함께 고쳤다. [결과](DEVELOPMENT_RESULTS.md#wd-007--엔진바람스키드-소리--2026-12-22).
후속(P2): 클램프 전 피크·RMS 측정, 합성 테스트의 블록 경계 클릭 검사 보강, Arcade 후진 때의 유효 구동 입력 연동. 소리 품질은 PO 청취 뒤 조정.

## WD-028 판정 — APPROVED (2026-12-23)
GPT Astra 6.3 독립 리뷰(CONSULT-029): 1차 CHANGES_REQUESTED(림이 안쪽) → 재심 APPROVE(`2c36a85`). CTO 최종 승인. 교훈: 화면을 본 사람의 "정상" 판단은 근거가 아니다 — 원본 에셋·수치와 대조한다. 화면 검수는 만든 사람이 아닌 눈으로(WD-029, `SCREEN_REVIEW.md`).

## WD-044 판정 — APPROVED (2026-12-23, CTO — 도구·데이터·문서뿐)
게임 코드가 없어 CTO 가 직접 재실행해 승인했다: 네트워크 차단 아래 주행면 시험 19개·도로망 시험 19개 통과, 고정 표본 7개 재생성 결과 같음, 기존 산출물 SHA-256 불변, SVG 2장 확인. 통과는 파이썬 기하 기준에 대한 것이고 UE 충돌·주행은 WD-046·047 에서 본다. v1 보존 기준 미달은 D-17 로 높이 모델을 바꿔 WD-045 에서 다시 잰다. 전체 생성기(WD-045)는 끝나면 GPT Astra 6.3 독립 리뷰를 받는다(E 범주).

## WD-043 판정 — APPROVED (2026-12-23)
GPT Astra 6.3 독립 리뷰(CONSULT-040) 3회: 반려(첫 프레임 배치) → 반려(축소 직후 키캡 줄) → APPROVE. 두 반려 모두 "수렴한 화면" 만 보는 시험·캡처가 놓친 한 프레임짜리 겹침이었다 — 배치 시험은 첫 프레임과 전환 직후를 본다. CTO 최종 승인(Mac·Windows 재검증, 독립 화면 검수 통과).

## WD-045 판정 — APPROVED (2026-12-23)
GPT Astra 6.3 독립 리뷰(CONSULT-042) 2회: 반려(검사 대상 누락·보고 범위) → APPROVE. CTO 가 네트워크 차단 아래 재실행해 확인. 높이 모델의 횡단 기울기 상한은 자문 권고(3%)와 달리 UE 실측으로 1% 를 골랐다(D-18) — 근거와 반대 의견은 CONSULT-042 기록.

## WD-046 판정 — APPROVED (2026-12-23)
GPT Astra 6.3 독립 리뷰(CONSULT-041) 4회 뒤 APPROVE. 1~2차는 복귀·시작 자세의 실제 결함, 3차는 손상·조작 파일 방어였다. CTO 가 Mac 격리·공유 빌드·Mac 패키지·Windows 에디터·패키지를 최종본으로 다시 돌려 확인. 새 주행면은 기본으로 꺼져 있고(v1 유지) 기본 전환은 WD-047 통합 검증과 사람 주행 뒤에 판단한다.

## WD-049 판정 — APPROVED (2026-12-23)
GPT Astra 6.3 독립 리뷰(CONSULT-043) 3회 뒤 APPROVE. 가장 값진 지적: 실행 스크립트가 요청 폭주 차단기 이전의 옛 패키지에도 토큰을 넘길 수 있었다 → 패키지 안전 표식으로 토큰을 읽기 전에 거부. CTO 가 Windows 에서 옛 패키지 거부와 새 패키지 통과를 직접 확인. 조명 값은 제안값이며 실제 지도에서의 확인이 남았다.

## WD-047 판정 — APPROVED (2026-12-24)
Fable 5.2 독립 검토(CONSULT-045, Codex 사용 불가) 2회: 반려(승차감 목표 미달 개수를 판정하지 않음) → APPROVE. 조건이던 최종 커밋의 Windows 에디터·패키지 실행은 CTO 가 돌려 통과를 확인했다. 게임 코드 변경(가장자리 걸림 복귀)은 새 주행면에서만 동작하고 v1·연습 코스는 불변.

## WD-048 판정 — APPROVED (2026-12-24)
독립 검토 CONSULT-044: 1차(GPT) 반려 → 2차(Fable 5.2) APPROVE. 1차가 잡은 것 중 가장 중요한 것은 기존 기능 회귀(설정 구역 밀림으로 지도 요청 차단기 설정이 읽히지 않게 된 것 — 코드 기본값이 같아 차단기가 꺼진 적은 없다)였고, 이제 설정 파일의 구역을 글자로 확인하는 시험이 있다. CTO 가 최종본을 Mac·Windows 로 재검증. Windows 패키지 게임 시험의 간헐 로그 잘림(TD-37)은 이 변경과 무관한 기존 현상으로 판단(같은 패키지 3회 중 1회, 실패한 시험 0) — 원인 추적은 별도.

## WD-051 판정 — APPROVED (2026-12-24)
Fable 5.2 독립 검토(CONSULT-046) APPROVE. 조건이던 Windows 통과와 실제 지도 1세션 확인을 CTO 가 수행 — 프리셋 v2 적용 로그, 끔·v1·v2 비교 화면, 독립 화면 검수(v2 권고). 차 밑 그림자는 해소되지 않아 KI-50 으로 남긴다.

## WD-050 판정 — APPROVED (2026-12-24)
Fable 5.2 독립 검토(CONSULT-047) APPROVE. 조건이던 Windows 실행은 CTO 가 수행(에디터·패키지 162개). 시험의 판정을 바꾼 변경이라 "기준을 느슨하게 했는가" 를 따로 물었고 답은 아니다였다(대상이 늘고 판정이 더 엄격, 옛 방식도 고정값으로 남음). 승차감 악화는 수치로 기록하고 받아들였다.

## WD-052 판정 — APPROVED (2026-12-24)
Fable 5.2 독립 검토(CONSULT-048) APPROVE(코드 필수 수정 없음). 조건이던 패키지 경로·MSVC 실행과 실제 지도 확인(기본·v1 각 1세션)을 CTO 가 수행. CONSULT-047 이 붙인 조건 중 "넓힌 구간의 실제 지도 확인" 은 도구가 없어 채우지 못했고, 그 사실과 전환을 결정한 근거를 결과 문서에 남겼다(WD-053 으로 확인).

## WD-053 판정 — APPROVED (2026-12-24, CTO — 시험 코드·도구·문서뿐)
제품 코드 변경이 없어 CTO 가 Mac 격리·공유 빌드·Windows 에디터 시험과 실제 지도 1세션으로 직접 확인해 승인했다. 이 도구로 얻은 화면은 독립 검수가 판정했다.

## WD-054 판정 — APPROVED (2026-12-24, Fable 5.2 독립 검토 CONSULT-050 2회)
1차 "수정 후 승인": 충돌면이 한 곳(Ocean Way, 차수 2 노드)에서 좁아졌고 그것을 잡던 시험이 같은 변경에서 정의를 바꿔 빠졌다(자기 확인) → 회전 전용 차로는 그 노드에 출구가 있을 때만 건너뛰게 고치고 검사를 독립 식으로, 파이썬·C++ 를 차로 표 전체로 묶음, overrides 계약 보강, 기록 키 고정. 재심 "수정 후 승인"(코드 차단 없음): 조건 — 최종 커밋의 Windows·패키지 검증(충족), 문서 정정(충족, `d176687`), KI-50·51 갱신과 CEO 보고(충족). 재심의 사소한 지적 D·E·G·H 는 TD-42 로. CTO 는 반대 의견을 기각한 것이 없다 — 다만 "두 가정의 안쪽 값" 은 한가운데형 길의 1차로 방향을 중앙선 쪽에 놓는다는 재심의 지적(B)을 알고 택했다(바깥으로 틀리는 것보다 낫다는 판단, 타일에서 재지 않는 규칙 아래의 한계 — KI-51).

## WD-055 판정 — APPROVED (2026-12-24, CTO — 시험 코드·도구·문서뿐)
제품 코드 변경이 없어 CTO 가 diff 범위(시험 폴더·스크립트·문서)를 확인하고 Mac 격리·공유 빌드·Windows 에디터 시험·지도 없는 연습·실제 지도 1세션으로 직접 확인해 승인했다. 구현자가 물은 것: 조향 보정을 실제 지도 위에서 하는 것(수용 — 표 없는 주행은 검증된 적이 없다), 게임의 도착 판정이 없을 때 NOTE 로 두는 것(수용), 연습 모드 추가(수용).

## WD-056 판정 — APPROVED (2026-12-24, Fable 5.2 독립 검토 CONSULT-051)
"수정 후 승인" — 식의 반례 없음(손 검산), 파이썬·C++ 일치, 불변 항목 확인. 조건: Windows·패키지 검증(충족), 결정문과 구현의 차이 정리(충족 — CTO 가 `lo` 를 채택해 D-20 보충 2 의 문구를 고침), KI-51·TD-42 문구(충족). 권고였던 시험 정리(받침이 일하는 엣지가 생기면 거짓 실패할 단언 세 곳, 헛도는 파이썬 `leftmost` 단언, 복귀 시험이 못 찾은 자리를 조용히 건너뜀)는 TD-42 로 넘긴다 — 시험 코드라 지금 데이터에서는 판정에 영향이 없다.

## WD-057 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-052)
"수정 후 승인" — 차단 0, 게임 코드는 이대로 병합 가능. 필수 조건(전체 시험·Windows 시험, 놓친 체크포인트의 남은 모순을 TD-41 에 기록, 낡은 안내 순서와 종료 코드 문구 정정, 결과 기록) 모두 충족. 권고(시험 단언 보강, 120 fps 시험의 대기)는 WD-058 에 넣었다. 새 문구와 남은 거리 최소 10 m 의 연습 코스·v1 적용은 검토와 CTO 의견이 같다(채택).

## WD-058 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-053 2회)
1차 "수정 후 승인"(중요 1: 달리며 시작한 바퀴가 정지 출발 기록과 섞임) → 기록 제외로 반영. 재심 "승인(조건부)" — 문서 셋(TD-41, SCREEN_REVIEW 장면 30, 기록기 설명)·공유 빌드·Windows 검증 모두 충족. 재심의 권고 중 "연습 바퀴인 동안 윗줄에 표시" 와 알림 문구는 WD-059 에 넣고, 나머지는 TD-45 로.

## WD-059 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-054 2회)
1차 "수정 후 승인"(차단 0, 중요 3: 캡처 판정이 복귀 자리 누락을 가림, 없는 과제 id 가 지도를 연 뒤 실패, 안내문의 "과제 하나") → 모두 반영. 재심 "승인(조건부)" — Windows·Mac 패키지 검증, 결과·장면 31 기록, 시험 운전자의 중앙선 침범 기록 모두 충족. HUD 배치 단언의 하한 완화(글자당 15, 실측 16.8)는 검토자와 CTO 모두 결함을 가리지 않는다고 봄. 남긴 것은 TD-46.

## WD-060 판정 — APPROVED (2026-12-24, CTO — 도구·문서뿐)
제품 코드 변경이 없어 CTO 가 공유 폴더 코드의 diff 를 읽고 시험을 Mac·Windows 에서 다시 돌려 승인했다.

## WD-062 · WD-063 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-056 2회)
WD-062: 1차 승인(중요 1: 도착 뒤 끝 경고가 늦음) → 반영 → 재심 승인. 남은 사소(마지막 앞 체크포인트가 결승처럼 묶임)는 WD-064 에. WD-063 은 CTO 가 구현해 스스로 승인하지 않고 독립 검토를 받았다: 원인·고침 모두 맞음, 같은 까닭으로 남는 다른 부품 없음, 자동 복귀는 오히려 정상화. 병합 조건(실제 지도 완주, 양쪽 전체 시험·패키지, 기록) 충족. "같은 종류를 막는 시험" 요구는 WD-064.

## WD-064 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-057)
"조건부 승인"(차단·중대 0) — 제품 코드 동작 불변과 시험이 결함을 잡는 것을 확인. 조건(병합할 커밋으로 Mac·Windows 전체 시험, 양쪽 패키지, 결과 기록) 충족. 시험 도중 맵을 다시 여는 방식은 네 곳에서 문제가 없어 받아들인다.

## WD-065 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-058 2회)
1차 "조건부 승인"(차단 0, 중간 1: 페달을 번갈아 밟으면 알아채지 못함) → 반영. 재심 "승인" — 조건(최종 커밋의 Windows 패키지 재시험, 기록) 충족. 남은 사소(시험의 오류 문구가 비어 나올 수 있음)는 그 파일을 다음에 만질 때.

## WD-066 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-060 3회)
1차 조건부 승인(비교 캡처의 카메라 결함) → 반영, 2차 승인, 3차(데칼 끔·접지 캡처) 조건부 승인 → 위에서 보는 시점·차 자세 판정·기준 사전 기록·Windows 통과로 조건 충족. 실제 지도 검수 묻힘 0. 남긴 것: 데칼을 끈 근거는 검수자 1명·6곳이고 18번은 반례다.

## WD-067 판정 — APPROVED (2026-12-24, Opus 5.6 독립 검토 CONSULT-062 2회)
1차 CHANGES_REQUESTED(놓침이 선 10 m 앞에서 풀려 반대되는 말이 나옴, 교차로 안 끝 경고가 꺼진 채 고정됨) → 둘 다 재현 시험을 더해 수정. 재심 승인, 조건(공유 체크아웃 빌드, Windows 통과) 충족. 화면 검수(만든 쪽이 아닌 서브에이전트, 오프라인 35장)에서 막을 문제 없음. 남긴 것은 TD-48.

## WD-068 판정 — APPROVED (2026-12-25, Opus 5.6 독립 검토 CONSULT-063 + 재확인)
조건부 승인(끝 경고의 "N m 뒤" 가 "뒤로 N m" 와 반대 뜻으로 읽힘) → "N m 앞에서" 로 고치고 재확인 승인. 조건(이 커밋의 Mac·Windows 재시험, 27번 재촬영, 문서) 충족. 화면 검수에서 막을 문제 없음. 구현자가 지시서의 5~30 m 를 "선을 되넘은 순간부터 거꾸로 보는 동안" 으로 넓힌 것을 받아들인다(30 m 에서 끊으면 회전 안내가 끼어든다). 남긴 것은 TD-49.

## WD-070 판정 — APPROVED (2026-12-25, Opus 5.6 독립 검토 CONSULT-064 + 재심)
조건부 승인(서버가 거절한 실패에 "인터넷을 확인하고 다시 켜라", PowerShell 에서 기다림을 적지 않음) → 반영 후 재심 승인. 조건(고친 커밋의 Windows 빌드·시험, 배치 재확인) 충족. 화면 검수 1차의 "안내가 약하다" 를 고쳐 재검수에서 막을 문제 없음. 재심 뒤의 `314354f` 는 문구 두 줄(재심 P3-1 의 권고)이고 파이썬 시험 55개로 확인했다. 남긴 것은 TD-50.

## WD-069 판정 — APPROVED (2026-12-25, Opus 5.6 독립 검토 CONSULT-065, 4회)
1·2차에서 측정 설계의 결함(새 값에 유리한 기준, 가짜 "첫 통과", 망 장애의 오독)을 찾아 실제 지도를 열기 전에 고쳤다. 3차 승인 뒤 Mac 패키지 게임이 새 시험에서 죽어 `82cade5` 로 고치고 4차 승인. 기본값(16)은 바뀌지 않았다(D-24).

## WD-071 판정 — APPROVED (2026-12-25, Opus 5.6 독립 검토 CONSULT-066, 5회)
1·2차에서 기준이 어느 한쪽을 저절로 이기게 하는 것을 찾아 사진 전에 고쳤다(기준 5판). 3차의 막힘 중단은 CTO 가 고치고(`c8ed4c6`) 4차 승인, 권고 셋은 `7461715`. 5차에서 세션의 유효성과 결정을 따로 맞춰 보고 병합에 동의. 게임의 기본값(16)과 `Config` 는 바뀌지 않았다. 남긴 것은 TD-51, KI-56.

## WD-072 · WD-073 판정 — APPROVED, 병합 전 Windows 확인 필요 (2026-12-26, Opus 5.6 독립 검토 CONSULT-067·068, 각 2회)
WD-072 는 시험이 사람의 설정 파일을 쓸 수 있는 구멍을, WD-073 은 깨진 기록 파일이 이후 저장을 계속 막는 문제를 1차에서 찾아 고쳤다. 둘 다 재심에서 승인, 새 P1·P2 없음. 화면 검수(만들지 않은 눈) NG 0, 권고 5건 반영. 조건: Windows 빌드·자동화 뒤 병합. 패키지를 사람 실행으로 두 폴더에서 켜 보기, `collect-feedback.bat` 실제 실행, 옛 기록 옮긴 뒤 확인까지 끝나야 DONE.

## WD-080(달릴 수 있는 길 확장, 링컨 한 바퀴) 판정 — APPROVED (2026-12-27, Opus 5.6 독립 검토 CONSULT-078, 3회)
대상 `review/WD-080` `0dc90af`(병합 `2f32b0b`). 병합 조건 셋을 CTO 가 확인했다: Windows 277개 통과·시작 347 ms, RX 590 거리 8곳 95% 최대 16.67·16.53 ms, 연석 위 쐐기를 WD-082 에 적음. 독립 화면 재검수 NG 0(`Saved/Evidence/WD-080/screen-review-2.md`). 넘은 한도 둘은 절댓값을 올리지 않고 길의 양에 견준 값으로 바꿨다. 남은 P3 는 WD-082 와 다음 길 묶음에 적었다.

## WD-079 되돌림 판정 — APPROVED (2026-12-27, Opus 5.6 독립 검토 CONSULT-077 3·4차)
대상 `b0d80dc`(병합 `379fb96`). 앞서 승인한 WD-079 의 TSR 값은 먼 횡단보도를 뭉갰고(KI-64), 고치면 이득이 0.6 ms 만 남아 되돌렸다(D-29). 놓친 까닭: 끄는 기능이 일하는 자리를 먼저 찾지 않았고, 사람이 고른 자리의 잘린 그림과 평균만 봤다. 다음부터는 모든 자리에서 가장 나쁜 칸을 숫자로 찾아 그것을 검수에 주고, 비용은 최종 묶음을 잰 뒤에 적는다.

## WD-081(나머지 길·공원·부두·바다를 화면에) 판정 — APPROVED (2026-12-27, Opus 5.6 독립 검토 CONSULT-079, 2회)
대상 `review/WD-081` `77fadca`(병합 `ed917ad`). 1차의 P1 둘(보이는 차도를 막는 연석 약 326 m, 그것을 못 잡는 시험)과 부두를 뚫는 땅을 고친 뒤 승인. 병합 조건 둘(합친 판의 Windows 시험, RX 590 거리 8곳 95% 16.7 ms 이하)을 CTO 가 확인했다.
독립 화면 검수(`Saved/Evidence/WD-081/screen-review.md`)는 NG 3: Pico 의 보도 조각, 달릴 수 없는 길이 달릴 수 있어 보임, 먼 횡단보도의 뭉개짐. **NG 를 남긴 채 병합한 근거**: 이 화면은 기본이 꺼져 있고, 셋을 고치기 전에는 새 패키지를 내지 않는다(앞의 둘 WD-082, 셋째는 WD-079 후속). 셋째는 이 작업이 아니라 WD-079 의 결함이고, CTO 가 WD-079 를 승인할 때 놓쳤다.

## WD-079(화면 비용 측정 도구, 낮음·중간의 TSR, PLAY_CITY.bat) 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-077, 2회)
대상 `review/WD-079` `c39c64a`(병합 `4fecfea`). 재심의 병합 전 조건 셋(합친 판의 Windows 272개, RX 590 에서 옛 값과의 차 3 ms 이상, 설정 주석·D-28·CHANGELOG)을 CTO 가 확인했다. 병합 뒤로 남긴 것: 연습 코스와 낮음(58%)의 비교(`review/WD-079-followup`, 다음 패키지를 CEO 에게 주기 전), RX 590 의 `gpu-motion` 검수, `PLAY_CITY.bat` 의 Windows 실행(새 패키지 뒤). 반대 의견으로 남김: 낮음의 변경은 비용의 논리일 뿐 화질의 근거가 없다.

## WD-078 1b·1c(실제 높이의 땅·길 자료) 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-076, 2회)
대상 `review/WD-078-osm` `fa5e231`. 재심의 병합 전 조건 넷(Olympic Blvd 높이, 기단의 까닭, 원뿔 표현, 일방통행)을 CTO 가 보고와 자료로 확인했다. 새 땅을 게임이 읽는 것은 Mac·Windows 에디터 271개와 사진으로 확인. "땅의 동쪽 끝" 예외 12 m 는 격자의 한계로 받아들인다. 남은 것: 어림한 폭이 옹벽을 넘는 Olympic Blvd (700, 200), I-10 의 두 다리, 북서쪽 끝, 부두 건물. 패키지·사람 주행 미확인.

## WD-078 2단계(건물 껍데기) 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-075, 2회)
대상 `review/WD-078-shell` `8773007`(병합 `7d9449a`). 1차의 P1 둘(패키지에서 컴파일되지 않음, 화면 없는 패키지 시험이 죽음)을 고친 뒤 승인. 남은 조건은 CTO 가 확인했다(`Saved/Evidence/WD-078/windows-shell/`): Windows 에디터·패키지 271개 통과, 패키지의 도시 사진 13장·ensure 0건·해시 일치, RX 590 비용. 기본 꺼짐(`?CityDistrict=1`). 미확인: 사람 주행, 달리는 동안의 프레임과 끊김. 남은 것: KI-59(먼 그림자), KI-60(보이는 땅과 밟는 땅), 08 Pico 의 연석. **기본 화면 전환은 이 승인에 들어 있지 않다.**

## WD-076 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-071 2회·CONSULT-074 3회)
대상 `review/WD-076` `3fd9a20`. 병합 조건 확인(CTO, `Saved/Evidence/WD-076/windows-final/`): Windows 에디터·패키지 265개 통과, 패키지 사진 15장×2, ensure 0건, 부품 해시·도색 수·도색 해시가 Mac 과 같음. 배치 해시는 풀포기(GrassTuft) 한 종류만 Mac 과 다르다(KI-58, 병합해도 된다는 판정). `PLAY_STREET` 경로는 SSH 에 화면이 없어 창을 만들지 못했고(엔진 종료 코드 3), 같은 `play_map.py` 경로에 `-RenderOffscreen` 만 더해 종료 코드 0·"자격 증명: 읽지 않음"·대체 없음을 확인했다. 미확인: 모니터에서의 더블클릭, 사람 주행, 달리는 동안의 프레임(42 km/h 한 장면만 쟀다).

## WD-077 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-072, 2회)
대상 `review/WD-077` `a2457ec`, main(WD-075)과 합친 `0254430` 에서 Mac·Windows 전체 시험 통과. 지도 모양과 내 위치는 검토자가 도로 원본으로 따로 계산해 확인했다. Google 타일 실행의 로그에 지도 자료 줄이 있으면 실패하는 검사가 있고, 실제 로그 19개로 확인했다. 미확인: 실제 Google 실행, 자체 도시와 합친 화면, 패키지.

## WD-075 판정 — APPROVED (2026-12-26, Opus 5.6 독립 검토 CONSULT-070, 2회)
대상 `review/WD-075` `dd7dc38`. 1차 조건(가파른 이음 시험, 도로 밖 안내)과 Windows 시작 시간 초과를 반영한 뒤 승인. 땅의 기하는 검토자가 따로 계산해 도로 겹침 0·빈틈 0·이음 끊김 0 을 확인했다. CTO 확인: Windows 248개 통과, 읽기~시작 자리 250 ms. 미확인: 사람 주행, 화면에 보이는 땅과의 어긋남, 이 코드의 패키지.

## WD-074 판정 — APPROVED, 병합 전 Windows 확인 필요 (2026-12-26, Opus 5.6 독립 검토 CONSULT-069, 2회)
인증·한도·루트 실패를 성공으로 바꾸는 길은 찾지 못했다. 상한 안의 유실은 통과시키되 어느 장면 사이인지, 세밀도 주행이면 어느 주행인지 결과 맨 끝에 적는다. 상한 5 는 표본 하나(약 19분에 1건)로 정한 임시값이다. 조건: Windows 빌드·자동화. 다음 실제 지도 캡처에서 요약 줄이 실제로 나오는지 본다.
