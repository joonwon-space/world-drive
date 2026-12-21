# DEVELOPMENT — 개발 환경, 호환성, 라이선스, 비용

조사일: 2026-12-21. 공식 문서로 확인하지 못한 항목은 **미확인**으로 표시합니다.

## 현재 개발 Mac (2026-12-21 실측)

| 항목 | 값 |
|---|---|
| 기종 | Apple M3 Pro (CPU 11코어, GPU 14코어, Metal 4) |
| 메모리 | 18 GB |
| macOS | 27.2.1 |
| 디스크 | 460 GB 중 **여유 약 21 GB** ⚠️ |
| Xcode | 27.3 (Apple clang 21.0.0) |
| Git / Git LFS | 2.54.0 / 3.7.1 |
| Unreal Engine | 5.8.4 (`/Users/Shared/Epic Games/UE_5.8`, 약 43 GB) |

### 주의
- **디스크 여유 21 GB 는 부족합니다.** UE 프로젝트 DDC, 셰이더 캐시, Cesium 타일 캐시, Xcode DerivedData 가 빠르게 늘어납니다. 최소 60 GB 이상 확보하거나 외장 SSD 에 프로젝트/DDC 를 두는 것을 권장합니다.
- 18 GB 메모리는 Phase 0~1 에는 충분하지만, 3D Tiles 스트리밍 + 에디터 동시 실행 시 부족할 수 있습니다. 무거운 작업은 Windows PC 에서 합니다.
- Xcode 버전: Epic 의 macOS 요구사항 페이지는 UE 5.8 에 Xcode 26.0 이상(권장 26.1.1)을 적고 "Xcode 26.4 is not compatible" 이라고 명시합니다. 그러나 **설치된 UE 5.8.4 의 `Engine/Config/Apple/Apple_SDK.json` 은 MaxVersion 27.9.0** 이고, 실제로 Xcode 27.3 으로 컴파일·테스트가 성공했습니다. 문서가 핫픽스보다 늦게 갱신된 것으로 보이며, 문제가 생기면 이 항목을 먼저 의심합니다.
  - https://dev.epicgames.com/documentation/unreal-engine/macos-development-requirements-for-unreal-engine

## 기술 스택 호환성 (UE 5.8)

| 구성요소 | 버전/상태 | UE 5.8 호환 | 비고 / 출처 |
|---|---|---|---|
| Unreal Engine | 5.8.4 설치됨 | — | `Engine/Build/Build.version` |
| Cesium for Unreal | 최신 v2.32.0 (2026-12-01) | ✅ 5.6/5.7/5.8 지원, 5.8 지원은 v2.28.0 부터 | https://github.com/CesiumGS/cesium-unreal/releases/tag/v2.32.0 · macOS arm64 바이너리 포함 여부 **미확인** (설치 시 확인). **아직 설치 안 함** |
| Google Photorealistic 3D Tiles | Map Tiles API | Cesium for Unreal 1.12+ 에서 출처 표시 지원 | https://developers.google.com/maps/documentation/tile/3d-tiles |
| Chaos Vehicles | 엔진 내장 `Plugins/Experimental/ChaosVehiclesPlugin` | ✅ (Experimental) | 5.8 공식 문서에 Chaos Vehicles 와 Chaos Modular Vehicles 두 시스템 소개. 단순 4륜엔 ChaosVehicles 채택(판단). https://dev.epicgames.com/documentation/en-us/unreal-engine/vehicles-in-unreal-engine?application_version=5.8 |
| Enhanced Input | 엔진 내장 | ✅ (정식) | https://dev.epicgames.com/documentation/unreal-engine/API/PluginIndex/EnhancedInput?application_version=5.8 |
| RawInput | 엔진 내장 `Plugins/Experimental/RawInput` | ⚠️ 5.8 문서에 **Deprecated** 표시 | Windows 전용. Phase 3 에서 GameInputWindows 와 비교. https://dev.epicgames.com/documentation/unreal-engine/API/PluginIndex/RawInput?application_version=5.8 |
| GameInputWindows | 엔진 내장, **Beta** | ✅ | RawInput 대안 후보. RawInput 과 함께 쓰면 입력 중복 주의 |
| Logitech Steering Wheel SDK | 8.75.30 | Windows 전용 | https://www.logitechg.com/en-us/innovation/developer-lab.html · G HUB 필요. 재배포 라이선스 **미확인**(ZIP 내 라이선스 문서 확인 필요) |
| UMG | 엔진 내장 | ✅ | — |
| Unreal Automation Tool | 엔진 내장 (RunUAT) | ✅ | `Scripts/win-package.bat` |

### Windows 툴체인 (UE 5.8 공식 문서)
- Visual Studio 2022 17.14 이상 또는 Visual Studio 2026 18.0 이상(권장 VS 2026)
- MSVC 최소 14.38, 권장 14.50
- Windows SDK 최소 10.0.22621.0, 권장 10.0.26100 이상
- VS 2026 사용 시 .NET 10.0
- https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-visual-studio-development-environment-for-cplusplus-projects-in-unreal-engine?application_version=5.8

## 외부 서비스와 비용

**Phase 0~1 은 비용 0, API 키 불필요.** 아래는 Phase 2 이후 선택지이며, 활성화 전에 다시 확인하고 승인받습니다.

| 서비스 | 무료 범위 | 유료 조건·가격 | 출처 |
|---|---|---|---|
| Cesium for Unreal 플러그인 | 무료 | — | Fab / GitHub |
| Cesium ion Community | 저장 10 GB, 스트리밍 월 15 GB, Google 3D Tiles 루트 타일 월 1,000 | **개인·비상업 용도.** 연매출/투자 $50K 초과, 정부 프로젝트, 한도 초과 시 Commercial $149/월, Premium $499/월(개인) | https://cesium.com/platform/cesium-ion/pricing/ |
| Google Map Tiles API — Photorealistic 3D Tiles (직접 키) | 월 1,000 루트 요청 | 초과 1,000건당 $6.00 (월 10만 건까지 구간). **결제 계정 연결 필수** | https://developers.google.com/maps/billing-and-pricing/pricing |
| OpenStreetMap | 무료 | ODbL 출처 표시·Share-Alike 의무 | https://www.openstreetmap.org/copyright |
| GitHub LFS | 계정 플랜 무료 포함량 내 | 초과 시 과금 — 포함량은 GitHub 요금 문서에서 재확인 필요(**미확인**) | — |

과금 방식 요점: Google 은 **루트 타일셋 요청 1회**에 과금되고, 그 세션으로 약 3시간 동안 타일을 받을 수 있습니다. 에디터 재시작·PIE 반복마다 루트 요청이 발생할 수 있어 개발 중 요청 수가 예상보다 많을 수 있습니다(정확한 단위 **미확인**). 직접 키를 쓸 경우 Google Cloud 에서 **예산 알림과 일일 쿼터 상한**을 먼저 설정합니다.

권장 순서(판단): Phase 2 초기에는 **Cesium ion Community(무료, 결제 정보 불필요)** 로 시작하고, 상업화 판단 시점에 플랜을 재검토합니다.

## 지도와 도로 데이터 라이선스

### Google (표시 전용)
Map Tiles API 정책과 Google Maps Platform 약관 요점:
- 시각화 외 사용 금지: 이미지 분석, 객체 탐지, 지오데이터 추출, **오프라인 사용** 금지
- 사전 다운로드·저장·캐싱 금지 (Cache-Control 준수)
- 3D Tiles 에서 3D 객체 추출·트레이싱 금지 → **충돌·도로 메시를 Google 타일에서 만들지 않는다**
- Google 로고·출처 표시를 가리지 않는다. 혼합 장면에서는 Google 데이터 부분을 구분 표시
- 약관 §3.2.3(e) "No Use With Non-Google Maps", (f) 차량 내장 시스템 사용 금지
- 출처: https://developers.google.com/maps/documentation/tile/policies , https://cloud.google.com/maps-platform/terms

### 주행용 도로 데이터 후보
| 데이터 | 라이선스 | 메모 |
|---|---|---|
| OpenStreetMap | ODbL 1.0 — 출처 표시, 수정 DB 는 Share-Alike | 게임 크레딧/화면 출처 표시 가능 |
| US Census TIGER/Line (LA County All Roads) | 미국 정부 저작물(퍼블릭 도메인으로 알려짐) — data.gov 페이지 404, **재확인 필요** | 기하 정밀도 낮음 |
| City of Santa Monica Open Data | **미확인** | https://data.santamonica.gov |
| LA County CAMS 도로 중심선 | **미확인**, "routing 용도 금지" 경고 | 사용 보류 |

### ⚠️ 미해결 법적 질문
OSM 도로 기하를 **화면에 지도로 표시하지 않고** 충돌·주행용으로만 Google 3D Tiles 와 같은 앱에서 쓰는 것이 Google 약관 §3.2.3(e) "non-Google Map" 에 해당하는지는 **미확인**입니다. Map Tiles 정책은 제3자 데이터 오버레이를 허용하는 문구가 있어 해석이 갈립니다. Phase 2 착수 전 약관 원문 재검토가 필요하며, 상업 출시 전에는 법률 검토를 권장합니다.

## 차량 에셋 (Phase 1)

- 사용: 엔진 설치본의 `Templates/TemplateResources/Standard/Vehicles/Content/SportsCar` (Epic Vehicle 템플릿 리소스).
- 엔진에 포함된 Epic 콘텐츠이므로 UE 프로젝트 안에서 사용하는 것은 일반적인 방식이지만, **공개 저장소에 원본 에셋을 재배포해도 되는지는 확인하지 않았습니다(미확인)**. 그래서 저장소에는 넣지 않고 `Scripts/import-engine-vehicle.sh` / `.bat` 로 각 PC 의 엔진 설치본에서 복사합니다(`Content/Vehicles/` 는 `.gitignore`).
- 장기적으로는 라이선스가 명확한 자체/구매 차량 모델(실내 포함)로 교체가 필요합니다.

## 알려진 문제와 우회

| 문제 | 상황 | 대응 |
|---|---|---|
| `-nullrhi -game` 에서 `t.MaxFPS 60` 을 ExecCmds 로 주면 프레임 0 에서 멈춤 | macOS, UE 5.8.4 | 테스트 스크립트에서 사용하지 않음. 원인 미확인 |
| 헤드리스 테스트가 수천 FPS 로 돌아감 | 위와 같은 이유로 FPS 제한 없음 | 주행 테스트 기준을 넉넉하게 설정. 물리 결과가 FPS 에 따라 다를 수 있음 |
| 첫 실행 시 `LogAutomationTest: Error: Condition failed` 다수 | 엔진 시작 프레임 0, 우리 테스트 실행 전 | 엔진 자체 검사 로그로 판단, 테스트 결과와 무관 |
| Chaos 차량 `IsMovingOnGround()` 가 항상 false | UE 5.8 Chaos 차량 | 휠 접촉 상태(`GetWheelState().bInContact`)로 판단 |
| 템플릿 `SKM_SportsCar` 만 붙이면 차량이 안 보임 | 스켈레탈 메시가 물리 골격 | 차체·유리·바퀴 스태틱 메시를 C++ 에서 부착 |
| Chaos 차량을 `ETeleportType::ResetPhysics` 로 옮기면 액터만 움직이고 물리 바디는 제자리 → 영구 불일치 | UE 5.8.4 에서 진단 테스트로 확인 | 항상 `TeleportPhysics` 사용 (`PlaceVehicle`, `ResetVehicle`) |
| Chaos 토크 커브가 비면 엔진이 꺼짐 | "no torque curve defined, disabling mechanical simulation" | C++ 에서 커브 키 입력 |

## 비밀 값 관리
- API 키는 커밋하지 않습니다. 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN`, `WORLDDRIVE_GOOGLE_MAPS_KEY` 가 우선이고, 없으면 `Config/Secrets.ini`(ignore 됨, 형식은 `Config/Secrets.ini.example`)를 읽습니다. — 구현·테스트됨 (`FMapServiceCredentials`)
- 로그에는 앞 4자·뒤 4자·길이만 표시합니다(`Mask`).
- 키나 Cesium 플러그인이 없으면 테스트 트랙으로 실행하고 이유를 로그로 남깁니다. 예: `월드 소스=OfflineTestTrack (Cesium for Unreal 플러그인이 없어 …) / ion 토큰 (없음) / Google 키 (없음)`
