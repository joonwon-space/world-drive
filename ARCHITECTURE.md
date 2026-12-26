# ARCHITECTURE — WORLD DRIVE

## 설계 원칙

1. **시스템 독립성**: 각 시스템은 인터페이스로만 통신한다. 차량은 입력 장치를 모르고, 입력 장치는 차량을 모른다.
2. **필요할 때 만든다**: 15개 시스템을 처음부터 모두 구현하지 않는다. 지금 필요한 시스템의 인터페이스부터 설계하고, 모듈은 실제 코드가 생길 때 만든다.
3. **플랫폼 격리**: Windows 전용 코드와 Logitech SDK 는 한 모듈의 한 폴더에 가둔다. macOS 에서도 전체 프로젝트가 컴파일되어야 한다.
4. **장치 없음이 정상**: G29 가 없어도 게임은 키보드로 정상 동작한다. 없는 장치를 있는 것처럼 꾸미지 않는다.
5. **표시용 지도와 주행용 도로 분리**: 화면의 도시(Cesium/Google 3D Tiles)와 차량이 달리는 도로·충돌은 별도 데이터로 관리한다.

## 한눈에 보기 (2026-12-22 결산, 커밋 `ce88832`)

아래 다이어그램은 **실제로 존재하는 코드만** 그렸다. 계획만 있고 코드가 없는 것은 뒤쪽 "미착수 시스템" 에 따로 모았다.

### 디렉터리 구조

```
world-drive/
├─ WorldDrive.uproject          모듈 8개, 플러그인 6개(Cesium 은 필수 — WD-023)
├─ Source/
│  ├─ WorldDriveCore/           입력 규약, 인터페이스 2개, 정규화 수학 (외부 의존 없음)
│  ├─ WorldDriveInput/          키보드 입력 소스, Enhanced Input 액션(C++ 생성)
│  ├─ WorldDriveSteeringWheel/  휠 장치 추상화(현재 "없음" 백엔드뿐), 보정, 휠 입력 소스
│  ├─ WorldDriveVehicle/        Chaos 차량 Pawn, 휠 클래스, 카메라 2종
│  ├─ WorldDriveRoad/           도로 JSON 로드, 보이지 않는 충돌 띠 메시, 차로 계산
│  ├─ WorldDriveWorld/          자격 증명, 월드 소스 선택, 원점 좌표, Cesium 래퍼
│  ├─ WorldDriveUI/             HUD (UMG, C++ 위젯 트리)
│  └─ WorldDrive/               게임 모듈: GameMode, PlayerController, 테스트 트랙, 기능 테스트
├─ Content/
│  ├─ Maps/TestTrack.umap       유일한 맵 (LFS). 실제 지도 모드도 이 맵 위에서 뜬다
│  ├─ WorldData/Roads/          주행용 도로 JSON (ODbL)
│  └─ Vehicles/                 엔진 템플릿 차량 (저장소 미포함, 스크립트로 복사)
├─ Data/Roads/                  OSM 원본·USGS 고도 캐시 (ODbL 고지)
├─ Scripts/                     mac-*.sh, win-*.bat(미검증), Data/build_roads.py, Editor/맵 생성
└─ Config/                      Default*.ini, Secrets.ini(ignore), Secrets.ini.example
```

### 모듈 의존성

```mermaid
graph TD
    Game[WorldDrive<br/>GameMode · PlayerController · TestTrack · 기능 테스트]
    Core[WorldDriveCore<br/>FVehicleControlInput · IVehicleInputSource · IVehicleControllable]
    Input[WorldDriveInput<br/>키보드 소스 · 입력 액션]
    Wheel[WorldDriveSteeringWheel<br/>ISteeringWheelDevice · 보정 · 휠 소스]
    Vehicle[WorldDriveVehicle<br/>AWorldDriveVehiclePawn]
    Road[WorldDriveRoad<br/>FRoadNetwork · ARoadSurfaceActor]
    World[WorldDriveWorld<br/>자격 증명 · 월드 소스 · AWorldDriveCesiumWorld]
    UI[WorldDriveUI<br/>UWorldDriveHUDWidget]
    Chaos[(ChaosVehicles)]
    Cesium[(CesiumRuntime<br/>있을 때만)]
    EI[(EnhancedInput)]
    PMC[(ProceduralMeshComponent)]

    Game --> Input & Wheel & Vehicle & Road & World & UI
    Input --> Core
    Wheel --> Core
    Vehicle --> Core
    UI --> Core
    Road --> Core
    World --> Core
    Input --> EI
    Vehicle --> Chaos
    Road --> PMC
    World -.WITH_CESIUM.-> Cesium
```

하위 모듈끼리는 서로 모른다(도로는 Cesium 을 모르고 좌표 변환 함수를 받는다). 조립은 게임 모듈만 한다.

### 핵심 클래스

| 클래스 | 파일 | 역할 |
|---|---|---|
| `FVehicleControlInput` | `WorldDriveCore/Public/VehicleControlInput.h` | 모든 장치가 차량에 넘기는 값 (조향·페달·핸드브레이크·주행 방향) |
| `IVehicleInputSource` / `IVehicleControllable` | `WorldDriveCore/Public/VehicleInputSource.h` | 장치 쪽 / 차량 쪽 인터페이스 |
| `FKeyboardVehicleInputSource` | `WorldDriveInput/` | 키 눌림 → 서서히 오르내리는 페달·조향 값 |
| `ISteeringWheelDevice` | `WorldDriveSteeringWheel/Public/SteeringWheelDevice.h` | 플랫폼 휠 백엔드 추상화. **입력 전용(출력 없음)** |
| `FSteeringWheelCalibration`, `FSteeringWheelInputSource` | `WorldDriveSteeringWheel/` | 원시 값 정규화·저장, D/R 선택 보관 |
| `AWorldDriveVehiclePawn` | `WorldDriveVehicle/` | Chaos 차량, 카메라, 리셋, D/R 기어 전환. 물리 값은 `UWorldDriveVehicleTuning` 에서 읽는다 |
| `FDriveLogRecorder` | `WorldDrive/` | 주행 기록(매 프레임 상태 + 사건)을 CSV 로. 컨트롤러가 사람이 띄운 실행에서만 시작한다. 리플레이 아님 |
| `UWorldDriveVehicleTuning` / `FWorldDriveVehicleTuningValues` | `WorldDriveVehicle/` | 차량 물리·변속 값: 코드 기본값 + `DefaultGame.ini` 덮어쓰기, 검증(틀리면 전체 기본값). Pawn·휠 생성자가 읽는다 |
| `AWorldDrivePlayerController` | `WorldDrive/` | 매 프레임 장치 Poll → 활성 소스 선택 → 차량 적용 → HUD |
| `AWorldDriveGameMode` | `WorldDrive/` | 월드 소스 결정, Cesium·도로 스폰, 실패 시 오프라인 재시작 |
| `ACityDistrictActor` | `WorldDrive/` | `?CityDistrict=1` 일 때만(WD-078). 땅·주행면·건물 자료를 읽어 200 m 구역마다 StaticMesh 를 실행 중에 만든다. 땅·도로(`CityGround` 높이·부두, `CityLand` 종류별 면, `CityStreets` 노면·도색·연석)와 건물 껍데기(`CityMeshes`)를 따로 만들어 껍데기만 끌 수 있다. 충돌 없음 |
| `ATestTrackActor` | `WorldDrive/` | 테스트 트랙 절차 생성. 실제 지도 모드에서는 안전 바닥으로 재사용 |
| `FMapServiceCredentials`, `WorldSourceSelection` | `WorldDriveWorld/` | 토큰 로드·가림, 어느 월드로 뜰지 결정(순수 함수) |
| `AWorldDriveCesiumWorld` | `WorldDriveWorld/` | 지오레퍼런스·Google 타일셋 스폰, 로드 실패 감지, 좌표 변환 |
| `FRoadNetwork`, `RoadLane`, `RoadMesh` | `WorldDriveRoad/` | 도로 JSON, 차로 오프셋, 띠 메시 생성 |
| `ARoadSurfaceActor` | `WorldDriveRoad/` | 보이지 않는 충돌면, 가장 가까운 도로·오른쪽 차로 찾기 |
| `FRoadSurfaceData`, `FRoadGraphInfo`, `FRoadSurfaceBundle` | `WorldDriveRoad/` | 새 주행면 파일(`worlddrive-road-surface-v1`)과 그래프의 로더·검증 (WD-046). v1 과 별개 경로 |
| `FRoadSurfaceIndex` | `WorldDriveRoad/` | 새 주행면의 위치 검색(삼각형 → 영역 → 엣지·진행거리 / 군집)과 복귀 지점 선택. 순수 기하 |
| `FRoadOuterGround` | `WorldDriveRoad/` | 도로 밖의 보이지 않는 땅 (WD-075). 주행면 경계의 정점을 이음으로 쓰는 제약 들로네(엔진 `GeometryCore`) + 가장자리 높이를 고정한 라플라스 보간, 가장자리에서 12% 보다 가파르게 벗어나는 정점은 눕힌다. 점 간격은 도로에서 멀수록 8 → 16 → 32 m. 순수 기하. `ARoadNetworkSurfaceActor` 가 도로면과 **다른 컴포넌트**로 등록하고, 시작할 때 `AWorldDriveGameMode::StartNetworkRoadSurface` 가 만든다 (폭 `[WorldDrive.World] OuterGroundWidthM`). 이탈 판정(`FOffRoadRecovery`)은 땅 위를 "받쳐짐" 으로 보고, 네 바퀴가 도로 밖인 거리는 `FDriveRoute` 가 센다 |
| `RoadLaneModel` | `WorldDriveRoad/` | 차로 모델 (WD-054, D-20): 새 주행면에서 차를 놓는 차로의 자리 — 방향별 차로 수(`lanes:forward/backward`)·회전 전용 차로(`turn:lanes`)·차로 폭(설정 `[WorldDrive.Guidance] LaneWidthM`). **충돌면의 폭과 별개**다. 시작·복귀 자리(`FRoadSurfaceIndex::FindRecoveryPoint`)와 시험 운전자·자리 캡처가 쓴다. v1 은 `RoadLane::ResetLaneOffsetCm` 그대로. 순수 함수 (docs/ROAD_NETWORK_PLAN.md 15장) |
| `ARoadNetworkSurfaceActor` | `WorldDriveRoad/` | 새 주행면의 보이지 않는 충돌 (메시 섹션 1개, 받은 삼각망 그대로) |
| `UWorldDriveHUDWidget` | `WorldDriveUI/` | 속도·기어·입력 표시 |
| `FDriveMapSource` | `WorldDrive/` (Private) | 미니맵·전체 지도의 자료를 만드는 유일한 곳 (WD-077). `AWorldDriveGameMode::UsesGoogleTiles()` 가 참이면 만들지 않는다. 주행면·과제가 바뀔 때만 다시 만든다 |
| `UDriveMapWidget`, `DriveMap.h` | `WorldDriveUI/` | 지도 한 장 그리기, 시점·글자 배치의 순수 계산. 도로 모듈을 모른다 |

### 입력 → 물리 연산

```mermaid
sequenceDiagram
    participant K as 키보드 (Enhanced Input)
    participant W as ISteeringWheelDevice (현재 없음/가짜)
    participant PC as AWorldDrivePlayerController
    participant V as AWorldDriveVehiclePawn
    participant C as Chaos 차량 (물리 스레드)
    Note over PC: PlayerTick (매 프레임)
    K->>PC: Started/Completed → 키보드 소스에 눌림 상태
    PC->>W: WheelSource.Poll → 원시 값 → 보정 → 0~1 / -1~1
    PC->>PC: KeyboardSource.Poll (램프·복귀)
    PC->>PC: SelectActiveSource {휠, 키보드} — 휠이 쓸 수 있으면 휠
    PC->>V: ApplyControlInput(FVehicleControlInput)
    V->>V: Normalized(), 주행 방향 처리 (Arcade ↔ D/R, 전환 대기 시 스로틀 차단)
    V->>C: SetSteering/Throttle/Brake/Handbrake, 필요 시 SetTargetGear
    C-->>V: 속도·기어·rpm·휠 접촉
    V-->>PC: 상태 조회
    PC->>PC: HUD 갱신
```

### 게임 시작 → 운전

```mermaid
flowchart TD
    A[맵 TestTrack 열림] --> B[GameMode::InitGame<br/>토큰 로드 · 월드 소스 결정]
    B -->|옵션 WorldSource=Offline<br/>또는 토큰·플러그인 없음| T[테스트 트랙 시작점에 차량]
    B -->|ion 토큰 + Cesium 있음| C[BeginPlay: StartCesiumWorld]
    C --> C1[테스트 트랙 숨김 → 60 m 아래 안전 바닥]
    C1 --> C2[지오레퍼런스: 1550 Ocean Ave]
    C2 --> C3[Google 3D 타일셋 요청<br/>충돌 메시 생성 끔]
    C3 --> C4[도로 JSON 로드 → 보이지 않는 충돌면]
    C4 --> C5[차량을 가장 가까운 도로의 오른쪽 차로로]
    C3 -.로드 실패 HTTP 401 등.-> F[같은 맵을 WorldSource=Offline 으로 다시 열기]
    F --> T
    T --> D[PlayerController: 입력 장치 준비 · HUD]
    C5 --> D
    D --> E[운전]
```

### 지도 데이터: 만들 때와 실행할 때

```mermaid
flowchart LR
    subgraph prep [데이터 준비 - 사람이 실행]
        OSM[Overpass API<br/>OSM 도로] --> BR[Scripts/Data/build_roads.py]
        USGS[USGS 3DEP<br/>고도] --> BR
        BR --> RAW[Data/Roads/*.json<br/>원본·캐시]
        BR --> JSON[Content/WorldData/Roads/<br/>ocean_ave_roads.json]
    end
    subgraph run [런타임]
        ION[Cesium ion<br/>자산 2275207] -->|스트리밍| TILES[Google 3D 타일<br/>화면 표시만]
        JSON --> RS[ARoadSurfaceActor<br/>충돌만, 안 보임]
        GEO[지오레퍼런스] --> TILES
        GEO -->|GeoToUnreal| RS
        RS --> CAR[차량이 달리는 면]
        TILES --> SCREEN[화면]
    end
```

**핵심 구조**: 화면에 보이는 것(Google 타일)과 차가 밟는 것(OSM 도로면)은 지오레퍼런스 좌표로만 연결된다. 서로의 형상을 참조하지 않는다 — 라이선스 때문에 의도한 분리이고, 동시에 "화면과 주행면이 어긋날 수 있다" 는 가장 큰 약점이다.

### 외부 서비스와 내부 시스템

| 외부 | 언제 | 내부 접점 | 없으면 |
|---|---|---|---|
| Cesium ion → Google 3D Tiles | 런타임 | `AWorldDriveCesiumWorld::SpawnGoogleTiles` | 테스트 트랙으로 대체 |
| Overpass(OSM), USGS 3DEP | 데이터 만들 때만 | `build_roads.py` | 저장소의 JSON 을 그대로 씀 |
| Logitech SDK / GameInput | (미구현) | `SteeringWheel::CreatePlatformDevice` | "없음" 백엔드 → 키보드 |

## 확장성 평가 (2026-12-22)

| 확장 방향 | 지금 구조로 가능한가 | 이유 | 필요한 것 |
|---|---|---|---|
| G29 입력 | 🟢 거의 그대로 | 장치 추상화·보정·폴백·주행 방향이 이미 있고 가짜 장치로 검증됨 | Windows 백엔드 구현 |
| 포스 피드백 | 🟡 인터페이스 확장 필요 | `ISteeringWheelDevice` 에 출력 함수가 없다. 차량 → 휠 방향 경로 없음 | 장치 출력 API, FFB 계산 모듈 |
| 수동변속·클러치·패들 | 🟡 | 입력 규약에 Clutch 는 있으나 차량이 무시. 기어 단수 입력 필드 없음. Chaos 자동변속 한계 | 입력 규약에 기어 요청 추가, 변속 직접 제어 |
| 차량 여러 종 | 🔴 | 물리 값이 Pawn 생성자에 하드코딩, 차량 클래스 1개 | 데이터 에셋화 |
| 대규모 오픈월드 | 🔴 | 맵 1개, 원점 1개 고정, 도로 전부 한 번에 로드, 한 길 전용 파이프라인, 선형 탐색 | 도로 타일 분할·스트리밍, 지역 설정, 교차로 면 |
| AI 교통 차량 | 🔴 | 차로 수준 그래프가 없다(중심선 + 차로 수뿐). `IVehicleControllable` 은 AI 가 그대로 쓸 수 있어 차량 쪽은 준비됨 | 차로 그래프, 교차로 연결, 신호 |
| 내비게이션 | 🔴 | 도로가 서로 연결된 그래프가 아니라 독립된 선 58개 | 위와 같음 |
| 멀티플레이 | 🔴 | 고려한 적 없음. 입력이 PlayerController 틱에서 로컬로 적용, 복제·권한 코드 0. 월드 구성이 GameMode(서버 전용)에 있음 | 처음부터 설계. Chaos 차량 네트워크 예측 조사 |
| 다른 도시 | 🔴 | 원점·파일명·주 도로 이름이 코드와 스크립트에 고정 | 지역 설정 파일 |

**요약**: 입력 → 차량 쪽은 경계가 분명해 G29·FFB·AI 운전자를 붙이기 좋다. 월드·도로 쪽은 "Ocean Ave 를 띄우는 데 필요한 만큼" 만 만들어져 있어, 범위를 넓힐 때 리팩토링이 아니라 새 설계가 필요하다.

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

### 새 주행면 런타임 (WD-046 — 선택 옵션, 기본은 v1)

도로망 전체를 달리기 위한 두 번째 주행면 경로다. 설계는 `docs/ROAD_NETWORK_PLAN.md` 8장(형식)·10장(런타임), 결정 D-16·D-17.
**기본 동작은 바뀌지 않았다** — 옵션이나 설정으로 명시하지 않으면 지금까지의 v1(`FRoadNetwork` → `ARoadSurfaceActor`)이다.

```
?RoadSurface=<이름> 또는 [WorldDrive.World] RoadSurface=      (없으면 v1)
        │  RoadSurfaceSelection::Resolve → FRoadSurfaceSelection        시작 로그 "주행면=" 한 줄
        ▼
FRoadSurfaceBundle::Load   주행면 JSON 검증(형식·개수·번호·퇴화·뒤집힘·경계·좌표 범위) + 그래프 SHA-256 대조 + 엣지 연결
        │  실패 → v1 으로 떨어지지 않고 EWorldDriveMapFallback::RoadSurfaceFailed 로 연습 코스
        ▼
ARoadNetworkSurfaceActor::Build   정점(X=동/10, Y=−북/10, Z=상/10 cm) + 삼각형을 CreateMeshSection 한 번으로 등록,
        │                         FRoadSurfaceIndex(균일 격자) 생성, 실제 트레이스로 준비 확인
        ▼
AWorldDriveGameMode   StartNetworkRoadSurface: 검증된 시작 자세(충돌 지지·앞으로 20 m)가 없으면 실패 — 지도 요청보다 먼저 끝낸다
                      SampleVehicle → FOffRoadSample(bSurfaceQuery) → FOffRoadRecovery (판정 로직은 v1 과 공유)
                      RecoverVehicleOnNetworkSurface → FRoadSurfaceIndex::FindRecoveryPoint (띠·전이 위, 교차로 밖, 이어진 몸통 순서)
                                                     → 없으면 검증된 시작 자세 → 그것도 안 되면 실패 (제자리 세우기로 대신하지 않는다)
                      루트·과제·최고 기록 없음 (자유 주행) — v1 의 기록 키와 섞이지 않는다
```

- 두 주행면은 함께 켜지지 않는다 (`SetRoadSurface` 와 `StartNetworkRoadSurface` 가 서로를 거부한다).
- 일방통행·차로 수·폭은 주행면 파일이 아니라 그래프(`santa_monica_network.json`)에서 읽는다. 그래서 그래프 파일이 바뀌면(해시 불일치) 주행면을 거부한다.
- 한 층짜리 면만 다룬다 (형식이 같은 (x, y) 에 정점 하나). 구역(chunk) 분할·비동기 쿠킹·StaticMesh 사전 생성은 하지 않았다 — 전체 파일의 삼각형 수와 쿠킹 시간을 잰 뒤 정한다.

## 15개 시스템과 모듈 매핑 (초기 계획 — 대부분 미착수)

> 2026-12-22: 아래 표는 프로젝트 시작 때 세운 계획이다. **"있음" 표시가 없는 인터페이스(`IForceFeedbackOutput`, `IWorldStreamingProvider`, `IRoadNetworkSource`)와 모듈(`WorldDriveForceFeedback`, `WorldDriveTelemetry`)은 코드에 존재하지 않는다.** 월드 구성은 지금 `AWorldDriveGameMode` 가 직접 한다.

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
- **수직 기준 (WD-066, D-22)**: 우리 높이는 NAD83 타원체고, Cesium 이 받는 것은 WGS84 타원체고다. `SpawnGeoreference` 가 원점 높이에서 0.68 m 를 빼서 넘기고(타일이 올라온다), `GeoToUnreal`(우리 자료 → Unreal, v1 도로가 쓴다)은 입력에서 같은 값을 빼므로 우리 점은 제자리다. 타일의 점이 놓이는 자리는 `Wgs84ToUnreal`. 새 주행면은 어느 변환도 쓰지 않는다. 설정 `[WorldDrive.World] VerticalDatumCorrection`.
- **지도 세밀도 (WD-069)**: `WorldDriveTileDetail.h` 가 화면 오차와 타일 캐시 크기를 읽어(명령줄 → `[WorldDrive.World]` → 플러그인과 같은 기본값) 타일셋을 만들 때 건다. 두 값은 실행 중에 바꿔도 플러그인이 타일셋을 다시 만들지 않는다 — 한 세션에서 견줄 수 있는 까닭이고, `WorldDrive.World.Cesium.TileDetailKeepsTileset` 이 지킨다. 세밀도는 출력 해상도(DPI 배율로 나눈 뷰포트)로 계산되고 화면 비율(TSR)은 반영되지 않는다. 타일에서는 개수·크기 같은 통계만 읽는다.
- 런타임 흐름:
  ```
  AWorldDriveGameMode::InitGame  ─ WorldSourceSelection::Choose (옵션 ?WorldSource=Offline 이면 강제 오프라인)
   ├─ OfflineTestTrack: ATestTrackActor 시작점에 차량
   └─ CesiumIonGoogleTiles:
        ├─ PrepareRealMapGround (지도 요청 없음 — 오프라인 시험 WorldDrive.*.RealMap* 이 그대로 부른다): ATestTrackActor::UseAsSafetyFloor (숨기고 60 m 아래 안전 바닥으로) → 새 주행면을 월드 원점에 → 기본 과제
        ├─ AWorldDriveCesiumWorld: ACesiumGeoreference + ACesium3DTileset(ion 2275207, 물리 메시 끔)
        ├─ ARoadSurfaceActor: OSM + USGS 3DEP 도로 → 보이지 않는 충돌 (GeoToUnreal 로 배치)
        ├─ 차량: 원점에서 가장 가까운 도로 위, 도로 방향 / R 리셋도 가장 가까운 도로 위
        ├─ 테스트 트랙: 숨김, 바닥만 60 m 아래 안전 바닥
        └─ OnCesium3DTilesetLoadFailure → OpenLevel(같은 맵, ?WorldSource=Offline&WorldSourceFallbackHttp=코드)
  ```
- 출처 표시는 Cesium 기본 크레딧 시스템(`ACesiumCreditSystem`)이 화면에 띄운다. 숨기지 않는다. 화면 확인됨 (2026-12-21, 2026-12-22 `mac-capture.sh cesium`: 왼쪽 아래 Cesium ion·Google Maps, 오른쪽 위 OSM·USGS).
- 차량은 Google 타일 메시와 충돌하지 않는다. 주행 표면은 RoadSystem 이 만든 별도 메시/콜리전이다.
- API 키가 없을 때는 WorldStreaming 이 "오프라인 테스트 트랙" 제공자로 대체된다(Phase 1 맵).
