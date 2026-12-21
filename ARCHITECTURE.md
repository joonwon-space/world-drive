# ARCHITECTURE — WORLD DRIVE

## 설계 원칙

1. **시스템 독립성**: 각 시스템은 인터페이스로만 통신한다. 차량은 입력 장치를 모르고, 입력 장치는 차량을 모른다.
2. **필요할 때 만든다**: 15개 시스템을 처음부터 모두 구현하지 않는다. 지금 필요한 시스템의 인터페이스부터 설계하고, 모듈은 실제 코드가 생길 때 만든다.
3. **플랫폼 격리**: Windows 전용 코드와 Logitech SDK 는 한 모듈의 한 폴더에 가둔다. macOS 에서도 전체 프로젝트가 컴파일되어야 한다.
4. **장치 없음이 정상**: G29 가 없어도 게임은 키보드로 정상 동작한다. 없는 장치를 있는 것처럼 꾸미지 않는다.
5. **표시용 지도와 주행용 도로 분리**: 화면의 도시(Cesium/Google 3D Tiles)와 차량이 달리는 도로·충돌은 별도 데이터로 관리한다.

## 입력 흐름

```
[키보드/게임패드]          [G29]
 Enhanced Input            ISteeringWheelDevice (Logitech SDK | RawInput/GameInput | Null)
       │                          │  FSteeringWheelRawState (장치 단위)
       │                          ▼
       │                   SteeringWheelSystem: VehicleInputMath 로 정규화·데드존·캘리브레이션
       ▼                          ▼
  IVehicleInputSource ◄───────────┘   (키보드와 휠이 같은 인터페이스)
       │  FVehicleControlInput (Normalized)
       ▼
  InputSystem: 활성 소스 선택(우선순위/마지막 사용 장치)
       │
       ▼
  IVehicleControllable  ◄── VehicleSystem (Chaos Vehicles 래핑)
                                   │ 차량 상태(속도, 조향 토크, 노면)
                                   ▼
                         ForceFeedbackSystem → ISteeringWheelDevice (FFB 출력)
```

### 입력 규약 (`WorldDriveCore/Public/VehicleControlInput.h`)

| 필드 | 범위 | 의미 |
|---|---|---|
| Steering | -1.0 ~ 1.0 | 왼쪽 끝 ~ 오른쪽 끝 |
| Throttle | 0.0 ~ 1.0 | 액셀 |
| Brake | 0.0 ~ 1.0 | 브레이크 |
| Clutch | 0.0 ~ 1.0 | 클러치 |
| bHandbrake | bool | 핸드브레이크 |
| Direction | Arcade / Forward / Reverse | 주행 방향. 키보드 = Arcade(정지 후 브레이크 유지 = 후진), 휠 = 선택한 D/R(브레이크는 항상 브레이크). 실제 기어 전환은 차량이 거의 멈췄을 때 |

NaN/Inf 는 0, 범위 밖 값은 경계로 고정한다(`Normalized()`). 이 규칙은 자동화 테스트로 검증한다.

## 모듈 구성

| 모듈 | 상태 | 역할 | 의존 |
|---|---|---|---|
| `WorldDriveCore` | ✅ 있음 | 로그 카테고리, 입력 규약, `IVehicleInputSource`, `IVehicleControllable`, 정규화 수학 | Core, Engine |
| `WorldDriveSteeringWheel` | ✅ 공통 부분 | `ISteeringWheelDevice`, 플랫폼별 백엔드 팩토리(현재 Null 만), `FSteeringWheelCalibration`(원시 값 정규화·저장), `FSteeringWheelInputSource` | Core |
| `WorldDrive` | ✅ 있음 | 게임 모듈. GameMode, PlayerController(입력→차량 연결), `ATestTrackActor` | 아래 모듈 전부 |
| `WorldDriveVehicle` | ✅ 있음 | VehicleSystem + VehiclePhysics: `AWorldDriveVehiclePawn`(Chaos), 휠 클래스, 카메라 2종 | Core, ChaosVehicles |
| `WorldDriveInput` | ✅ 있음 | `FKeyboardVehicleInputSource`, Enhanced Input 액션·매핑(C++ 생성) | Core, EnhancedInput |
| `WorldDriveWorld` | ✅ 있음 | 자격 증명 로드·마스킹, 월드 소스 선택(`WorldSourceSelection`), 원점 좌표(`FGeoOrigin`), Cesium 제공자(`AWorldDriveCesiumWorld`) | Core, Projects, CesiumRuntime(플러그인 있을 때만, `WITH_CESIUM`) |
| `WorldDriveRoad` | ✅ 있음 | RoadSystem: `FRoadNetwork`(OSM+USGS JSON), `ARoadSurfaceActor`(보이지 않는 충돌 띠 메시, 오른쪽 차로 리셋 위치), `RoadLane`(차로 오프셋·회전 차로). 데이터는 Ocean Ave(main) + 교차 도로(cross, Ocean Ave 가장자리에서 잘림). 좌표 변환은 함수로 받아 Cesium 에 의존하지 않음 | Core, ProceduralMeshComponent, Json |
| `WorldDriveForceFeedback` | Phase 4 | 차량 상태 → FFB 효과 계산 | Core, SteeringWheel |
| `WorldDriveUI` | ✅ 있음 | `UWorldDriveHUDWidget` (UMG, 위젯 트리 C++ 생성). 출처 표시는 Phase 2 | Core, UMG |
| `WorldDriveTelemetry` | Phase 4 | 주행 기록·디버그 그래프 | Core |
| Navigation / Traffic / Audio / Weather / Save | Phase 5~6 | 필요 시 모듈 추가 | — |

모듈 표의 "Phase N" 은 아직 존재하지 않는다는 뜻이다.

## 15개 시스템과 모듈 매핑

| 시스템 | 담당 모듈 | 핵심 인터페이스(예정 포함) | 시작 Phase |
|---|---|---|---|
| VehicleSystem | WorldDriveVehicle | `IVehicleControllable` (있음) | 1 |
| VehiclePhysics | WorldDriveVehicle | Chaos 차량 파라미터 데이터 에셋 | 1 → 4 |
| InputSystem | WorldDriveInput | `IVehicleInputSource` (있음) | 1 |
| SteeringWheelSystem | WorldDriveSteeringWheel | `ISteeringWheelDevice` (있음) | 0(골격) → 3 |
| ForceFeedbackSystem | WorldDriveForceFeedback | `IForceFeedbackOutput` | 4 |
| WorldStreamingSystem | WorldDriveWorld | `IWorldStreamingProvider` (Cesium / 오프라인 테스트 트랙) | 2 |
| RoadSystem | WorldDriveRoad | `IRoadNetworkSource` | 2 |
| NavigationSystem | 미정 | — | 5 |
| TrafficSystem | 미정 | — | 5 |
| CameraSystem | WorldDriveVehicle (차량 부착 카메라) | 별도 모듈은 카메라 로직이 커지면 분리 | 1 |
| AudioSystem | 미정 | — | 4~5 |
| WeatherSystem | 미정 | — | 5 |
| SaveSystem | 미정 | — | 6 |
| UI | WorldDriveUI | — | 1 |
| TelemetrySystem | WorldDriveTelemetry | — | 4 |

## Phase 1 런타임 구성

```
AWorldDriveGameMode
 ├─ DefaultPawn = AWorldDriveVehiclePawn  (스폰 위치: ATestTrackActor::GetStartTransform)
 └─ PlayerController = AWorldDrivePlayerController
      ├─ UWorldDriveInputActions (IA_*, IMC_Keyboard — 런타임 생성, .uasset 없음)
      ├─ FKeyboardVehicleInputSource  ◄─ Enhanced Input Started/Completed
      ├─ ISteeringWheelDevice (현재 Null) ─► FSteeringWheelInputSource (보정: GameUserSettings.ini 또는 G29 기본값)
      ├─ PlayerTick: Poll(휠, 키보드) → SelectActiveSource{휠, 키보드} → Cast<IVehicleControllable>(Pawn)->ApplyControlInput
      └─ UWorldDriveHUDWidget ◄─ FWorldDriveHUDData (UI 는 차량·입력 모듈을 모른다)
```

### 에셋 정책
- 맵 `/Game/Maps/TestTrack` 은 `Scripts/Editor/create_test_track_map.py` 가 원본(재생성 가능). `.umap` 은 LFS 로 커밋.
- 트랙 지오메트리는 `ATestTrackActor` 가 엔진 기본 도형으로 절차 생성 — 별도 에셋 없음.
- 차량 에셋(`Content/Vehicles/`)은 엔진 Vehicle 템플릿 리소스를 `Scripts/import-engine-vehicle.*` 로 복사하며 **커밋하지 않는다**.
  템플릿의 `SKM_SportsCar` 는 물리 골격이고, 보이는 차체·유리·바퀴는 스태틱 메시를 C++ 에서 본에 붙인다.

## 플랫폼 격리 규칙

- `WorldDriveSteeringWheel.Build.cs` 는 **Win64 이고** `Source/ThirdParty/LogitechSteeringWheelSDK/Include/LogitechSteeringWheelLib.h` 와 `Lib/x64/LogitechSteeringWheelLib.lib` 가 모두 있을 때만 `WITH_LOGITECH_WHEEL_SDK=1` 을 정의한다. 그 외에는 0.
- Logitech 헤더 include 는 `#if PLATFORM_WINDOWS && WITH_LOGITECH_WHEEL_SDK` 안에서만 한다.
- `RawInput` 플러그인은 `.uproject` 에서 `PlatformAllowList: Win64` 로만 켠다. UE 5.8 문서에서 RawInput 은 Deprecated 표시이므로 Phase 3 에서 GameInputWindows(Beta) 와 비교 후 결정한다.
- 결과: macOS 빌드에서는 휠 백엔드가 항상 `None` 이고, 자동화 테스트 `WorldDrive.SteeringWheel.NoDeviceFallback` 이 이를 검증한다.

## 월드와 좌표 (Phase 2 설계 메모)

- Cesium `ACesiumGeoreference` 원점 = 1550 Ocean Ave (경도 -118.495715, 위도 34.012024, 타원체고 -16.4 m). 출처는 DEVELOPMENT.md "원점 좌표". Unreal 축: +X 동, +Y 남, +Z 위.
- 런타임 흐름:
  ```
  AWorldDriveGameMode::InitGame  ─ WorldSourceSelection::Choose (옵션 ?WorldSource=Offline 이면 강제 오프라인)
   ├─ OfflineTestTrack: ATestTrackActor 시작점에 차량
   └─ CesiumIonGoogleTiles:
        ├─ ATestTrackActor::UseAsInvisibleFlatGround (임시 주행면)
        ├─ AWorldDriveCesiumWorld: ACesiumGeoreference + ACesium3DTileset(ion 2275207, 물리 메시 끔)
        ├─ ARoadSurfaceActor: OSM + USGS 3DEP 도로 → 보이지 않는 충돌 (GeoToUnreal 로 배치)
        ├─ 차량: 원점에서 가장 가까운 도로 위, 도로 방향 / R 리셋도 가장 가까운 도로 위
        ├─ 테스트 트랙: 숨김, 바닥만 60 m 아래 안전 바닥
        └─ OnCesium3DTilesetLoadFailure → OpenLevel(같은 맵, ?WorldSource=Offline&WorldSourceFallbackHttp=코드)
  ```
- 출처 표시는 Cesium 기본 크레딧 시스템(`ACesiumCreditSystem`)이 화면에 띄운다. 숨기지 않는다. 화면 확인은 유효 토큰 필요(미검증).
- 차량은 Google 타일 메시와 충돌하지 않는다. 주행 표면은 RoadSystem 이 만든 별도 메시/콜리전이다.
- API 키가 없을 때는 WorldStreaming 이 "오프라인 테스트 트랙" 제공자로 대체된다(Phase 1 맵).
