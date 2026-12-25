# DEVELOPMENT — 개발 환경, 호환성, 라이선스, 비용

조사일: 2026-12-21. 공식 문서로 확인하지 못한 항목은 **미확인**으로 표시합니다.

## 현재 개발 Mac (2026-12-21 실측)

| 항목 | 값 |
|---|---|
| 기종 | Apple M3 Pro (CPU 11코어, GPU 14코어, Metal 4) |
| 메모리 | 18 GB |
| macOS | 27.2.1 |
| 디스크 | 460 GB 중 여유 약 21 GB (2026-12-21 초) → 정리 후 약 82 GB, Cesium 설치(5.6 GB) 후 약 76 GB |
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
| Cesium for Unreal | **v2.32.0 설치됨** (2026-12-01 릴리스) | ✅ 5.6/5.7/5.8 지원 | https://github.com/CesiumGS/cesium-unreal/releases/tag/v2.32.0 · `CesiumForUnreal-58-v2.32.0.zip` 1,265,747,835 B, SHA-256 `9d87774452fa…7d58885` (GitHub 공지값과 일치). macOS 바이너리는 x86_64+arm64 유니버설, BuildId 55116800 = 엔진과 동일. Apache-2.0. macOS 로드·빌드·테스트 확인 |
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
- **실제로 빌드에 성공한 조합 (2026-12-22, WD-020)**: Visual Studio 2022 Community 17.14.38010, MSVC 14.44.35230(도구 폴더 14.44.35207), Windows SDK 10.0.22621.0, UE 5.8.4, Windows 10 22H2. 엔진의 `Engine/Config/Windows/Windows_SDK.json` 이 14.44.35211 미만과 14.39~14.43 을 금지 목록에 둔다(설치본에서 확인).
- https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-visual-studio-development-environment-for-cplusplus-projects-in-unreal-engine?application_version=5.8

## Cesium for Unreal 설치 방식

- 설치: `./Scripts/install-cesium.sh` (Windows: `Scripts\install-cesium.bat` — 2026-12-22 실제 PC 에서 통과, WD-021) — 공식 릴리스 다운로드 → SHA-256 확인 → 압축 해제.
- 저장소에는 넣지 않는다(5.6 GB). **필수 플러그인이다 (WD-023, 2026-12-23)** — 엔진 폴더에 없으면 빌드가 실패하고, 에디터가 "플러그인을 끌까요" 라고 물으면 끄지 않는다. 이전에는 `"Optional": true` 였는데, 런처로 설치한 엔진에서 만든 Development 패키지는 선택적 플러그인 참조를 무시한다(엔진에 미리 컴파일된 허용 목록에 없어서 — `PluginManager.cpp` "plugin was not built by target"). 그래서 Cesium 코드는 링크됐는데 플러그인은 꺼진 채였고 패키지에서 실제 지도가 시작되지 않았다. 에디터 실행에서는 드러나지 않는다.
- Cesium 플러그인은 **빌드에 필수**, Cesium ion 토큰은 **실제 지도를 쓸 때만** 필요하다(없으면 테스트 트랙).
- `WorldDriveWorld.Build.cs` 는 `CesiumRuntime` 에 무조건 의존하고 `WITH_CESIUM=1` 로 고정한다. `WITH_CESIUM=0` 분기는 코드에 남아 있지만 더는 빌드되지 않는다(TD-27).
- **macOS 에서는 엔진 쪽(`Engine/Plugins/Marketplace/CesiumForUnreal`)에 설치해야 한다.** 프로젝트 `Plugins/` 에 두면 UBT 가 플러그인 소스를 다시 컴파일하는데, Xcode 27.3 의 clang 이 `CesiumEditor/Private/IonQuickAddPanel.cpp:194` 를 `-Wuninitialized` 오류로 처리해 빌드가 실패한다(2026-12-21 확인). 엔진 쪽에 두면 미리 빌드된 바이너리를 그대로 쓴다. Fab/런처 설치도 같은 위치다. 스크립트 기본값은 엔진 쪽이다.

## 원점 좌표 (Ocean Avenue)

| 항목 | 값 | 출처 (2026-12-21 조회) |
|---|---|---|
| 지점 | 1550 Ocean Ave, Santa Monica, CA 90401 (Ocean Ave 도로선 위 주소 보간점, Colorado Ave 부근) | — |
| 위도·경도 | 34.012023653627, -118.495715430707 | 미국 인구조사국 Geocoder (TIGER, Public_AR_Current) — 퍼블릭 도메인 |
| 지반고 | 19.34 m (NAVD88) | USGS 3DEP Elevation Point Query Service (1 m 해상도) |
| 지오이드고 | -35.756 m | NOAA NGS GEOID18 API |
| 타원체고 (NAD83) | **-16.4 m** (= 19.34 - 35.76) | 계산. GEOID18 이 주는 것은 **NAD83(2011)** 타원체고다. 주행면 파일의 원점과 같은 값 — 바꾸지 않는다 |
| Cesium 에 넘기는 타원체고 (WGS84) | **-17.08 m** (= -16.4 - 0.68) | 수직 기준 보정 (WD-066, D-22). 이 자리에서 NAD83 높이가 ITRF/WGS84 보다 0.68 m 크다 — EPSG:8970(ITRF2014) · EPSG:7807(ITRF2008) 의 공개 계수로 계산(두 식이 같고, 시점 2010 ~ 2026 에서 0.676 ~ 0.696 m) |
| 차량 방향 | 방위각 315.3° (북서) | TIGER 결과 1700 → 1500 Ocean Ave 방향 |

- Google 데이터에서 얻은 값은 없다. OSM(Nominatim/Overpass)도 시도했으나 해당 교차점 형상을 얻지 못해 쓰지 않았다.
- Cesium Unreal 좌표 규약: 원점 기준 +X 동, +Y 남, +Z 위 (`WorldDrive.World.Cesium.GeoreferenceOrigin` 테스트로 확인).
- **수직 기준 보정 (WD-066)**: Cesium 에 넘기는 원점 높이에서만 0.68 m 를 뺀다(`WorldDriveGeo::Nad83HeightAboveWgs84M`, `AWorldDriveCesiumWorld::SpawnGeoreference`). 화면의 타일이 보이지 않는 주행면에 대해 0.68 m 올라오고, 주행면·v1 도로·물리·시작·복귀 자리의 Unreal 좌표는 그대로다. 수평은 다루지 않는다. 끄기: `Config/DefaultGame.ini` `[WorldDrive.World] VerticalDatumCorrection=False` (재컴파일 없음, 패키지는 다시 만든다). 한 번만: 실행 인자 `-ini:Game:[WorldDrive.World]:VerticalDatumCorrection=False`. 시작 로그의 "수직 기준 보정:" 줄이 켬/끔과 값을 말한다.
  - 가정: Google 타일의 높이가 WGS84/ITRF 타원체고라는 것 — 원문 **미확인**. 값은 타일이나 사진에서 잰 것이 아니고 화면을 보고 바꾸지 않는다. 맞지 않으면 끈다.
  - 비교 캡처(실제 지도, PO 승인 뒤): Mac `WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-datum`. Windows 는 [화면 검수 7.1](docs/management/SCREEN_REVIEW.md) 의 에디터 명령에서 필터를 `WorldDrive.Capture.MapDatum`, `-WDCaptureSpots` 를 `-WDCaptureDatum` 으로 바꾼다:
    ```bat
    "%UE_ROOT%\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" "<저장소>\WorldDrive.uproject" "/Game/Maps/TestTrack" -game -RenderOffscreen -ResX=1280 -ResY=720 -ExecCmds="Automation RunTests WorldDrive.Capture.MapDatum; Quit" -unattended -nosplash -nosound -NoP4 "-abslog=<폴더>\capture.log" "-WDCaptureDir=<폴더>" -WDCaptureExpect=Map -WDCaptureDatum -WDMapConnectTimeout=120
    python -I Scripts\Dev\check_spot_capture.py "<폴더>" --datum
    ```
    여섯 자리 × 시점 셋(추적 · 위 · 바퀴 높이의 옆) × 판 넷(a 보정 끔 + 데칼 0.9/120 · b 보정 + 데칼 끔 · c 보정 + 데칼 0.9/120 · d 보정 + 데칼 0.5/120) + a2(자리마다 d 뒤에 a 를 한 번 더, 추적만 — a 와 a2 가 다르면 찍는 순서가 사진에 영향을 준 것이다) = 78장, `cesium_datum_<자리>_<판>_<시점>.png`. 추적 카메라가 정착한 뒤에만 찍고, 판끼리 카메라가 다르면(0.1° · 2 cm) 실패다. 실제 지도로는 1회 돌렸다(2026-12-24, Windows: 78장, 170초). 지도 없는 연습은 `./Scripts/mac-capture.sh datum-rehearsal`, 시험은 `WorldDrive.Functional.MapSpots.DatumDryRun`.
  - 접지 확인 캡처(실제 지도, PO 승인 뒤): 게임의 기본 설정(보정 켬, 접지 데칼 끔) 그대로 자리 캡처의 25곳 × 추적 · 왼쪽 옆 · 오른쪽 옆 · 오른쪽 앞 위(`rhigh`: 앞 1.8 m · 오른쪽 2.75 m · 노면 위 1.35 m 에서 오른쪽 두 바퀴를 내려다본다) = 100장, `cesium_contact_<자리>_<chase|left|right|rhigh>.png`. Mac `WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium-contact`, Windows 는 위 명령에서 필터 `WorldDrive.Capture.MapContact`, `-WDCaptureContact`, 판정 `--contact` 로 바꾼다. 판정은 차가 제대로 서지 않은 자리(물리 미안정 · 닿은 바퀴 4개 미만 · 원점 높이 12 ~ 20 cm 밖. 붙들어 둔 24번은 빼고)도 실패로 끝낸다. 어림 7 ~ 13분. 옆 카메라 앞을 타일이 가리는지는 검사하지 않는다(타일을 재지 않는다). 이 캡처는 아직 실제 지도로 돌리지 않았다 — 지도 없는 연습은 `./Scripts/mac-capture.sh contact-rehearsal`.
  - 옆 시점은 바퀴가 화면의 노면에 묻히는지를 보는 용도다. **13·15 자리의 간격 크기는 옆 시점으로 읽지 않는다.**
  - 판 이름을 가린 검수: `python3 -I Scripts/Dev/blind_datum_capture.py <캡처 폴더> <새 사본 폴더> --key <사본 밖의 새 대응표.json>`. 자리마다 a·b·c·d 를 p·q·r·s 로 무작위로 바꾸고 PNG 의 부가 정보와 파일 시각을 지운다. a2 는 넣지 않는다(추적에만 있어 a 가 드러난다). 검수자에게는 사본 폴더만 준다.
- 높이가 3D 타일 지면과 얼마나 맞는지는 **유효 토큰으로 렌더링해 봐야 확인 가능(미검증)**.

## Cesium 요청 캐시 (결정: Cesium 기본 캐시 허용, 2026-12-21)

- Cesium for Unreal 은 모든 HTTP 요청을 `<프로젝트>/cesium-request-cache.sqlite` 에 캐시한다(`CesiumRuntime.cpp` `getCacheDatabaseName`, 위치 = `FPaths::ProjectUserDir()`). 끄는 설정은 없고, 프로젝트 설정 `[/Script/CesiumRuntime.CesiumRuntimeSettings]` 의 `MaxCacheItems`(기본 4096), `RequestsPerCachePrune`(기본 10000)만 있다.
- 캐시 여부는 서버 응답의 `Cache-Control` 헤더를 따른다(cesium-native `CachingAssetAccessor`). Google 정책은 헤더가 허용하는 범위의 캐시만 허용하는 것으로 읽히지만, 우리 규칙(CLAUDE.md)은 더 엄격하게 "캐싱 금지"로 적혀 있다.
- 정상 토큰 첫 실행(2026-12-21)에서 Google 타일 1,007개, 약 63 MB 가 캐시됐다. 응답 헤더는 `Cache-Control: private`, 만료는 저장 후 약 3시간. 우리 규칙(캐싱 금지)에 맞추기 위해 **확인 직후 캐시 파일을 삭제했다.** 파일은 `.gitignore` 처리돼 있다.
- **결정 (사용자, 2026-12-21): Cesium 기본 동작을 허용한다.** 응답 헤더가 허용하는 범위(현재 `private`, 약 3시간 만료)에서만 캐시되고, 설정은 기본값(`MaxCacheItems` 4096)을 유지한다. 우리 코드가 따로 타일을 저장하거나 미리 받지 않는다.
- 캐시 파일은 계속 `.gitignore` 대상이며, 공유·배포물에 넣지 않는다. Google 약관이나 헤더가 바뀌면 다시 검토한다.

## Cesium ion 계정 (2026-12-21)

- 계정: `joonwon-space` (Google 로그인, Community 무료 플랜 — 개인·비상업 용도). 데이터센터 미국 동부.
- 앱용 토큰 `WorldDrive dev - Google 3D Tiles`: 범위 `assets:read` 만, 자산 2275207(Google Photorealistic 3D Tiles) 만, 만료 없음. `Config/Secrets.ini` 에만 저장(권한 600, ignore). 계정 기본 토큰(Default Token)은 쓰지 않는다.
- 토큰이 새면 https://ion.cesium.com/tokens 에서 Regenerate 후 `Secrets.ini` 를 갱신한다.
- 사용량: 실제 지도로 실행할 때마다 Google 루트 요청이 발생(무료 월 1,000). 자동화 테스트는 `?WorldSource=Offline` 으로 실행해 소모하지 않는다. 실제 지도 확인은 `./Scripts/mac-capture.sh cesium` 처럼 명시할 때만.

## 외부 서비스와 비용

**Phase 0~1 은 비용 0, API 키 불필요.** 아래는 Phase 2 이후 선택지이며, 활성화 전에 다시 확인하고 승인받습니다.

| 서비스 | 무료 범위 | 유료 조건·가격 | 출처 |
|---|---|---|---|
| Cesium for Unreal 플러그인 | 무료 | — | Fab / GitHub |
| Cesium ion Community | 저장 10 GB, 스트리밍 월 15 GB, Google 3D Tiles 루트 타일 월 1,000 | **개인·비상업 용도.** 연매출/투자 $50K 초과, 정부 프로젝트, 한도 초과 시 Commercial $149/월, Premium $499/월(개인) | https://cesium.com/platform/cesium-ion/pricing/ |
| Google Map Tiles API — Photorealistic 3D Tiles (직접 키) | 월 1,000 루트 요청 | 초과 1,000건당 $6.00 (월 10만 건까지 구간). **결제 계정 연결 필수** | https://developers.google.com/maps/billing-and-pricing/pricing |
| OpenStreetMap | 무료 | ODbL 출처 표시·Share-Alike 의무 | https://www.openstreetmap.org/copyright |
| GitHub LFS | 계정 플랜 무료 포함량 내 | 초과 시 과금 — 포함량은 GitHub 요금 문서에서 재확인 필요(**미확인**) | — |

- **Cesium ion 사용량 확인 (2026-12-25, 사용량 화면)**: 12월 18~25일 Google Photorealistic 3D Tiles **35세션**(월 한도 문서 기준 1,000), Data Streaming 4.69 MiB(12월 21일뿐). 실제 지도를 연 23~25일에 0 이므로 Google 타일은 스트리밍 15 GB 한도에 잡히지 않고 세션으로만 세는 것으로 보인다.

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

## 도로 데이터 결정 (2026-12-21)

사용자가 결정을 위임 → Claude 가 라이선스 원문을 확인하고 GPT Astra 6.3(Codex CLI `gpt-6.3-astra`)과 논의. 두 쪽 결론이 같았다.

**채택: OSM 도로 중심선·차로 수(ODbL 1.0) + USGS 3DEP 1 m DEM 고도(퍼블릭 도메인) → 보이지 않는 충돌 전용 주행면.**

| 후보 | 확인한 근거 | 판단 |
|---|---|---|
| OSM | ODbL 1.0, 출처 표시 "© OpenStreetMap contributors" / ODbL 명시 (openstreetmap.org/copyright, OSMF FAQ) | 채택. 차로 수 태그가 대부분 있음(35개 중 31개), Phase 5 내비·교통으로 확장 가능 |
| TIGER/Line | 기술문서 1.2절 "Copyright protection is not available for any work of the United States Government (Title 17 U.S.C., Section 105)", 출처로 Census Bureau 표기 요청 (TGRSHP2026 Ch.1) | 라이선스 부담은 더 작지만 형상 정밀도 낮고 차로 정보 없음. Google 쟁점은 동일하게 남음 → 대안으로 보류 |
| Santa Monica / LA County | 라이선스 미확인, CAMS 메타데이터에 "routing·network analysis 용도 아님" 문구 | 사용 안 함 |
| USGS 3DEP | "USGS-authored or produced data … U.S. Public Domain" (usgs.gov copyrights-and-credits) | 고도에 채택. 1 m 는 격자 간격이며 수직 정확도 아님 |

**Google 약관과의 관계 (리스크 중간, 미해결)**
- Google Maps Platform 약관 §3.2.3(e) 는 "non-Google Map 과 함께 또는 근처에서" 핵심 서비스를 쓰지 못하게 한다. "near" 정의는 없다.
- Map Tiles API 정책은 제3자(비 Google) 지리 데이터 오버레이의 출처 표시 방법과, Google 에서 추출·트레이싱하지 않은 자체 3D 객체 오버레이를 허용하는 문구가 있다. 하이브리드 장면은 어느 부분이 Google 인지 UI 출처로 밝혀야 한다.
- 화면에 그리지 않는 충돌용 OSM 기하가 "non-Google Map" 인지에 대한 공식 해석은 **미확인**. TIGER 로 바꿔도 같은 쟁점.
- 리스크를 줄이는 설계(적용함): 도로를 화면에 그리지 않음 / Google 타일 물리 메시 끔 / Google 표면에 레이캐스트로 높이 맞추지 않음 / Google 화면을 보고 도로를 손으로 보정하지 않음 / 우리 데이터 출처를 별도로 표시하고 Google 크레딧을 가리지 않음.
- **외부 플레이테스트·배포 전에 Cesium(및 필요 시 Google)에 서면 확인을 받는다.** 상업화 전 법률 검토 권장.

**ODbL 의무**
- 공개 저장소에 OSM 원본·가공 데이터를 넣었으므로 그 데이터는 ODbL 로 제공한다 (`Data/Roads/README.md` 고지). 게임 코드 라이선스와 별개.
- 게임 배포 시: 화면/크레딧에 OSM 출처, 요청 시 파생 데이터베이스(`ocean_ave_roads.json` 와 생성 스크립트)를 ODbL 로 제공. 쿠킹된 메시가 Produced Work 인지 Derivative Database 인지 확정 해석은 미확인 → 보수적으로 데이터 공개 유지.

## 차량 에셋 (Phase 1)

- 사용: 엔진 설치본의 `Templates/TemplateResources/Standard/Vehicles/Content/SportsCar` (Epic Vehicle 템플릿 리소스).
- 엔진에 포함된 Epic 콘텐츠이므로 UE 프로젝트 안에서 사용하는 것은 일반적인 방식이지만, **공개 저장소에 원본 에셋을 재배포해도 되는지는 확인하지 않았습니다(미확인)**. 그래서 저장소에는 넣지 않고 `Scripts/import-engine-vehicle.sh` / `.bat` 로 각 PC 의 엔진 설치본에서 복사합니다(`Content/Vehicles/` 는 `.gitignore`).
- 장기적으로는 라이선스가 명확한 자체/구매 차량 모델(실내 포함)로 교체가 필요합니다.

## 그래픽 공개 에셋 (CC0, WD-040)

CEO 승인(2026-12-23)으로 Poly Haven 과 ambientCG 두 곳의 CC0 1.0 에셋만 받아 저장소에 넣었다(원본 `Art/ThirdParty/`, 임포트 결과 `Content/ThirdParty/`, 둘 다 Git LFS — 원본의 `.gltf` 만 일반 Git 객체, 줄바꿈 변환 없음).
CC0 는 출처 표시 의무가 없지만 무엇을 어디서 받았는지 적어 둔다. 파일별 크기·해상도·받은 방법은 [Art/ThirdParty/MANIFEST.md](Art/ThirdParty/MANIFEST.md).

- Asphalt Track — Poly Haven, https://polyhaven.com/a/asphalt_track (CC0 1.0)
- Gravel Floor 02 — Poly Haven, https://polyhaven.com/a/gravel_floor_02 (CC0 1.0)
- Concrete Wall 007 — Poly Haven, https://polyhaven.com/a/concrete_wall_007 (CC0 1.0)
- Painted Metal Shutter — Poly Haven, https://polyhaven.com/a/painted_metal_shutter (CC0 1.0)
- Corrugated Iron 03 — Poly Haven, https://polyhaven.com/a/corrugated_iron_03 (CC0 1.0)
- Searsia Lucida (모델) — Poly Haven, https://polyhaven.com/a/searsia_lucida (CC0 1.0)
- Boulder 01 (모델) — Poly Haven, https://polyhaven.com/a/boulder_01 (CC0 1.0)
- Old Tyre (모델) — Poly Haven, https://polyhaven.com/a/old_tyre (CC0 1.0)
- Grass 005 — ambientCG, https://ambientcg.com/a/Grass005 (CC0 1.0)

다른 곳(Fab·Quixel·Sketchfab 등)의 에셋은 쓰지 않는다. 에셋을 더하거나 바꾸면 MANIFEST 와 이 목록을 함께 고친다. 패키지에 넣는 별도 고지 파일(NOTICES)은 아직 없다.

## 알려진 문제와 우회

> 2026-12-22: 증상별 목록과 해결 상태는 [KNOWN_ISSUES.md](KNOWN_ISSUES.md) 로 모았다. 아래 표는 원인 조사 기록으로 남긴다.

| 문제 | 상황 | 대응 |
|---|---|---|
| `-nullrhi -game` 에서 `t.MaxFPS 60` 을 ExecCmds 로 주면 프레임 0 에서 멈춤 | macOS, UE 5.8.4 | 테스트 스크립트에서 사용하지 않음. 원인 미확인 |
| 헤드리스(-nullrhi) 기본 실행은 월드 dt 가 0.0005 s 로 고정되고 실제 프레임은 약 0.18 ms → **월드 시간이 실제의 약 2.7배** | dt 출처(엔진 최소 dt 클램프 여부) 미확인 | 이 dt 에서는 오래 쉰 차량이 액셀에 반응하지 않는 수치 문제가 결정적으로 재현된다(아래). **`mac-test.sh` 는 `-UseFixedTimeStep -FPS=60` 으로 실행**(`WD_PHYSICS_ARGS=""` 로 끄면 옛 증상 재현). 테스트 대기는 월드 시간(`FWaitWorldSeconds`) |
| 첫 실행 시 `LogAutomationTest: Error: Condition failed` 다수 | 엔진 시작 프레임 0, 우리 테스트 실행 전 | 엔진 자체 검사 로그로 판단, 테스트 결과와 무관 |
| 시작 시 `LogClass: Error: EnumProperty FCesiumMetadataPropertyStatisticValue::Semantic is not initialized properly` | Cesium v2.32.0 플러그인 자체 | 테스트 결과와 무관. 플러그인 쪽 문제 |
| 잘못된 토큰일 때 Cesium 자체 로그(`LogCesium`)에 요청 URL 이 `access_token=` 원문과 함께 남음 | Cesium 플러그인 동작 | 우리 로그·화면 메시지는 `RedactSecrets` 로 가림. `Saved/Logs` 는 커밋 안 됨. 로그 파일을 공유할 때 주의 |
| 프로젝트 `Plugins/` 에 둔 Cesium 이 Xcode 27.3 에서 컴파일 실패 | 위 "Cesium 설치 방식" | 엔진 Marketplace 폴더에 설치 |
| 실제 지도 모드에서 Ocean Ave 도로 밖으로 나가면 주행면이 없음 | 도로 35개만 충돌 있음 | 원점 60 m 아래 안전 바닥(숨긴 테스트 트랙)이 받음. R 키로 가장 가까운 도로 위 복귀 |
| `Functional.Road.OceanAveSurfaceAndDrive` 주행 구간이 한 번 매우 느림(실제 시간 56.7초, 평소 11초) | 2026-12-22, 0.0005 s dt 시절 | 아래 dt 문제와 같은 계열로 추정. 고정 스텝(1/60) 이후 월드 26.5초로 일정(반복 동일) |
| ~~`AccelerateAndBrake` 간헐 실패: 액셀에도 rpm 900·속도 0~~ → **원인: 헤드리스의 극소 월드 dt(0.0005 s)** | 2026-12-22 `PhysicsBaseline` 으로 결정적 재현. 고정 1/60·1/120 s 와 렌더링(약 82 fps)에서는 정상. `p.Vehicle.DisableConstraintSuspension=1` 무효. `p.Vehicle.DisableVehicleSleep=1` 은 오히려 오래 쉰 차량에서 같은 정지를 결정적으로 만듦(채택 안 함) | 테스트는 고정 1/60 s. 극소 dt 자체의 Chaos 내부 원인은 미확인 — 실제 게임이 아주 높은 FPS(수백~수천)로 돌 때도 생길 수 있어 프레임 상한 검토 필요(TASKS) |
| 키보드 S 를 계속 누르면 멈춘 뒤 뒤로 감 (3초 뒤 −15~−20 km/h) | Chaos 자동 후진 (`bReverseAsBrake`, 엔진이 매 틱 읽음) | 키보드는 의도된 동작으로 유지(`Direction=Arcade`). 휠은 `bReverseAsBrake` 를 끄고 D/R 선택으로만 후진 (2026-12-22). 테스트는 "3초 중 최저 \|속도\|" 로 정지 판정 |
| Chaos 차량 `IsMovingOnGround()` 가 항상 false | UE 5.8 Chaos 차량 | 휠 접촉 상태(`GetWheelState().bInContact`)로 판단 |
| 템플릿 `SKM_SportsCar` 만 붙이면 차량이 안 보임 | 스켈레탈 메시가 물리 골격 | 차체·유리·바퀴 스태틱 메시를 C++ 에서 부착 |
| Chaos 차량을 `ETeleportType::ResetPhysics` 로 옮기면 액터만 움직이고 물리 바디는 제자리 → 영구 불일치 | UE 5.8.4 에서 진단 테스트로 확인 | 항상 `TeleportPhysics` 사용 (`PlaceVehicle`, `ResetVehicle`) |
| Chaos 토크 커브가 비면 엔진이 꺼짐 | "no torque curve defined, disabling mechanical simulation" | C++ 에서 커브 키 입력 |

## G29 원시 값 (추정, 실기기 미확인)

- `FSteeringWheelCalibration::LogitechG29Default()` 는 Logitech Steering Wheel SDK 의 DIJOYSTATE2 기준으로 알려진 값을 쓴다: 조향 lX -32768~32767(900°), 페달 뗌 32767 / 밟음 -32768. **공식 문서·실기기로 확인하지 않았다.** Windows 에서 G29 를 연결해 각 축 끝값을 기록하고 수정한다.
- 사용자 보정 값은 `GameUserSettings.ini` 의 `[WorldDrive.SteeringWheel]` 에 저장되며, 없거나 잘못되면 위 기본값을 쓴다.

## 비밀 값 관리
- API 키는 커밋하지 않습니다. 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN`, `WORLDDRIVE_GOOGLE_MAPS_KEY` 가 우선이고, 없으면 `Config/Secrets.ini`(ignore 됨, 형식은 `Config/Secrets.ini.example`)를 읽습니다. — 구현·테스트됨 (`FMapServiceCredentials`)
- 로그에는 앞 4자·뒤 4자·길이만 표시합니다(`Mask`).
- 키나 Cesium 플러그인이 없으면 테스트 트랙으로 실행하고 이유를 로그로 남깁니다. 예: `월드 소스=OfflineTestTrack (Cesium ion 토큰과 Google API 키가 모두 없어 …) / ion 토큰 (없음) / Google 키 (없음)`
- 토큰이 틀리면 ion 이 401 을 주고, 게임은 같은 맵을 `?WorldSource=Offline` 으로 다시 열어 테스트 트랙으로 대체합니다. `./Scripts/mac-world-source-check.sh invalid` 로 확인 (2026-12-21 macOS 확인).
- Cesium 오류 메시지 URL 의 `access_token=`, `key=` 값은 `AWorldDriveCesiumWorld::RedactSecrets` 로 가린 뒤에만 로그에 남깁니다.
