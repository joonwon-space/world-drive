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
