# BUILD_WINDOWS — Windows 빌드와 동기화 전략

> ⚠️ 이 문서의 Windows 절차는 **아직 Windows PC 에서 실행 검증되지 않았습니다.** 첫 실행 결과로 갱신합니다.

## 역할 분담

| 작업 | Mac | Windows 11 PC |
|---|---|---|
| C++ 코드 작성·리뷰 (Claude Code) | ✅ 주 | 가능 |
| macOS 컴파일·자동화 테스트 | ✅ | — |
| Win64 컴파일·테스트 | — | ✅ |
| 패키징(BuildCookRun) | — | ✅ |
| G29 / 포스 피드백 테스트 | — | ✅ (Windows 전용) |
| Cesium 3D Tiles 대규모 테스트 | 제한적 | ✅ 권장 |

## 동기화 전략: GitHub 를 단일 원본으로

```
Mac (코드)  ──push──►  GitHub joonwon-space/world-drive (main + LFS)  ◄──pull──  Windows (빌드/테스트)
```

1. Mac 에서 코드 변경 → `mac-build.sh`, `mac-test.sh` 통과 → 커밋 → push
2. Windows 에서 `git pull` → `win-build.bat` → `win-test.bat` → (필요 시) `win-package.bat`
3. Windows 에서만 확인 가능한 결과(G29 등)는 TASKS.md 에 기록해 커밋
4. 바이너리 에셋(.uasset/.umap)은 LFS 로 관리하고, **편집 전 `git lfs lock <파일>`** 으로 Mac·Windows 동시 편집 충돌을 막습니다.
5. 빌드 산출물(Binaries, Intermediate, Saved, Build)은 각 PC 에서 생성하고 커밋하지 않습니다.

향후 선택지: Windows PC 에 GitHub Actions self-hosted runner 를 두면 push 마다 Win64 빌드·테스트 자동화 가능 (GitHub 호스티드 러너에는 UE 가 없어 사용 불가). Phase 1 이후 검토.

## Windows PC 준비

1. Epic Games Launcher 로 **Unreal Engine 5.8** 설치 (현재 Mac 은 5.8.4 — 같은 핫픽스 권장)
2. Visual Studio 2026 (또는 2022 17.14+) 설치, 워크로드:
   - "C++를 사용한 게임 개발" + Unreal Engine 설치 관리자 구성 요소
   - MSVC: 14.50.35723 이상의 14.50 계열(VS 2026) 또는 14.44.35211 이상의 14.44 계열(VS 2022 17.14). 엔진이 금지한 버전: 14.50.35722 이하, 14.44.35210 이하, 14.40~14.43 전부, 14.39 전부 (엔진 `Engine/Config/Windows/Windows_SDK.json` 에서 확인. 최소 14.38.33130)
   - Windows SDK 10.0.26100 이상
   - VS 2026 이면 .NET 10.0
3. Git for Windows + Git LFS: `git lfs install`
4. 저장소 clone:
   ```bat
   git clone https://github.com/joonwon-space/world-drive.git
   cd world-drive
   git lfs pull
   ```
5. 엔진 경로가 기본(`C:\Program Files\Epic Games\UE_5.8`)과 다르면 `set UE_ROOT=...`

## 빌드와 테스트

**처음이면 이것 하나만 실행한다** (오프라인 단계만 순서대로 돌리고 첫 실패에서 멈춘다. 지도 서비스·토큰을 쓰지 않는다):

```bat
Scripts\win-first-run.bat
```

**먼저 `Scripts\install-cesium.bat`** (없으면 첫 단계에서 안내하고 멈춘다). 환경 기록 → LFS 맵 확인 → 차량 에셋 → 에디터 빌드 → 자동화 테스트 → 게임 타깃 빌드 순서다. 끝나면 `Saved\Logs\win-first-run-<시각>.txt` **한 파일**에 전부 남는다. 성공이든 실패든 그 파일을 그대로 돌려준다 (테스트가 실패하면 로그의 오류 줄과 마지막 부분이 그 파일에 들어간다. 다른 로그는 보내지 않아도 된다). 배치 파일의 메시지는 일부러 영어(ASCII)다 — 한글이 든 배치 파일은 CP949 콘솔에서 깨지거나 잘못 해석될 수 있다.

단계를 따로 돌릴 때 (한 줄에 명령 하나. `REM` 을 명령 뒤에 붙이면 인자로 넘어가므로 설명은 표에 적는다):

```bat
Scripts\import-engine-vehicle.bat
Scripts\install-cesium.bat
Scripts\win-build.bat
Scripts\win-build.bat game
Scripts\win-test.bat
Scripts\win-test.bat WorldDrive.Functional
Scripts\win-package.bat
```

| 명령 | 하는 일 |
|---|---|
| `import-engine-vehicle.bat` | 최초 1회. 엔진 템플릿 차량 에셋을 `Content\Vehicles` 로 복사하고 필수 파일을 엔진 폴더와 크기로 대조. 연습 코스의 나무(ArchVis `HillTree_02`, 약 29 MB)도 `Content\ArchVis\SampleScene\Tree` 로 복사한다 (WD-036, Windows 미검증 — 없으면 나무 없이 실행된다) |
| `install-cesium.bat` | 최초 1회(**필수** — WD-023 부터 Cesium 없이는 빌드되지 않는다). Cesium for Unreal v2.32.0 → 엔진 Marketplace 폴더 (관리자 권한이 필요할 수 있음, Fab 설치로 대체 가능) |
| `win-build.bat` | `WorldDriveEditor` Win64 Development 컴파일 |
| `win-build.bat game` | `WorldDrive`(게임 타깃) 컴파일 — 패키징이 컴파일하는 것 |
| `win-test.bat [필터]` | 자동화 테스트 (TestTrack 맵, 게임 모드). `WD_ALLOW_SKIPS` 는 Cesium 없이 빌드하던 때의 것으로 이제 쓰지 않는다 |
| `win-capture.bat` | 테스트 트랙 스크린샷 6장 → `Saved\Screenshots\WorldDrive\<시각>-<난수>-offline` (새 폴더). 창을 띄우지 않고 GPU 로 그리므로 SSH 세션에서도 된다. 오프라인만 — 실제 지도는 찍지 않는다 |
| `win-capture-detail.bat [rehearsal\|map] [fine\|coarse]` | 지도 세밀도 비교. 묶음 `fine` = 16 · 8 · 11 (WD-069, 기본), `coarse` = 16 · 24 · 32 (WD-071, 2026-12-25 에 실제 지도 1회. 결정은 24 만으로 하고 32 는 참고다. 도착만 재는 자리 13곳이 더 있고, `map` 이면 시작 직전에 Cesium 요청 캐시를 비운다. 어림 20분, 나쁘면 80분). `map` 은 묶음과 상관없이 끝난 뒤에도 같은 캐시를 지운다 — "WARNING" 이 나오면 게임과 에디터를 닫고 직접 지운다. 인자 없이 = `fine` 의 네트워크 없는 연습(2560x1440). `map` 과 `WD_ALLOW_MAP_CAPTURE=1` 이 둘 다 있을 때만 실제 지도 — 승인 뒤, 연습이 통과한 PC 에서 한 번만 |
| `win-package.bat` | 패키징 → `Build\Win64-<시각>` (새 폴더). 실행 파일·도로 데이터가 있고 비밀 파일이 없는지 확인하고 끝난다 |
| `win-package-test.bat` | 방금 만든 패키지의 게임으로 자동화 테스트 전체 (렌더링 없음). 마지막 줄 `RESULT: PASS`. 패키지에서 Cesium 플러그인이 실제로 켜졌는지도 여기서 본다(`WorldDrive.World.Cesium.PluginRegistration`) |

모든 스크립트는 실패하면 0 이 아닌 코드로 끝난다(WD-004). 테스트의 성공·실패는 Mac 과 같은 도구(`Scripts\Dev\check_automation_log.py`, 엔진에 들어 있는 Python 으로 실행)가 정한다: 완료 표식, 엔진 종료 코드, 발견 수 = 완료 수, 실패 0, 지도 접근 위반 0, 그리고 **테스트 이름이 `Scripts\Dev\expected-tests.txt` 와 정확히 같을 것**. 출력의 마지막 줄이 `RESULT: PASS` 또는 `RESULT: FAIL` 이다. "건너뜀" 으로 나오는 시험(렌더링 없음, Cesium 미설치)은 이름만 Success 이고 그 기능을 확인한 것이 아니다 — Cesium 이 없으면 도로 주행·도로 복귀·실제 도로 루트 시험이 여기에 들어간다.

**비밀 값**: `Config\Secrets.ini` 는 패키지에 넣지 않는다. UE 는 프로젝트 `Config` 의 `.ini` 를 금지 목록에 없으면 패키지에 넣기 때문에 `Config/DefaultGame.ini` 의 `[Staging] DisallowedConfigFiles` 로 막아 두었고, `win-package.bat` 이 패키징 전후로 다시 확인한다. 이 차단은 **Mac 패키지로는 확인됐다**(WD-013: 가짜 값이 든 파일이 규칙이 있으면 패키지 어디에도 없고, 규칙을 지우면 들어간다). **Windows 패키지로는 확인된 적이 없다** — 첫 패키지는 `Package OK` 가 나와도 남에게 주기 전에 폴더 안에서 `Secrets` 를 직접 찾아본다.

기대 결과 (macOS 2026-12-22 결과 기준, 커밋 `ce88832`):
- 컴파일 성공
- 자동화 테스트 전부 Success (개수는 [PROJECT_STATUS.md](PROJECT_STATUS.md) 0장과 같아야 함) (`WorldDrive.Capture.*` 는 렌더링 없는 실행이라 경고 후 통과, Cesium 미설치면 `WorldDrive.World.Cesium.*` 는 경고 후 건너뜀)
- `WorldDrive.Functional.TestTrack.PhysicsBaseline`: 0→100 km/h 약 9.15 s(월드 시간), 페달 뗌 감속 약 0.06 g (Windows 수치는 다를 수 있음 — 다르면 기록)
- 패키지 실행 시 테스트 트랙에서 키보드로 주행 가능

> ~~4초 후 약 110 km/h~~ 는 실제 시간으로 잰 측정 오류였다 (KNOWN_ISSUES.md).

## Windows 첫 실행 체크리스트 (ROADMAP S-02 ~ S-05)

1~5 단계와 게임 타깃 빌드는 `Scripts\win-first-run.bat` 이 한 번에 한다. 6 단계부터는 사람이 한다.
**1~5 단계와 게임 타깃 빌드, 7 단계(Cesium 설치 후 건너뜀 없는 테스트), 9 단계의 패키징·패키지 테스트는 2026-12-22 에 실제 Windows PC 에서 통과했다 (WD-020·WD-021, 화면 없이).** 6, 8, 10 단계와 9 단계의 "실행 파일을 띄워 주행" 은 아직 아무도 하지 않았다. 단계마다 결과를 이 문서 끝 "문제 해결 메모" 에 적는다.

| # | 단계 | 확인할 것 | 알려진 위험 |
|---|---|---|---|
| 1 | 툴체인 설치 | VS 버전, MSVC 버전, Windows SDK 버전을 DEVELOPMENT.md 에 기록 | — |
| 2 | clone + `git lfs pull` | `Content/Maps/TestTrack.umap` 이 포인터 파일이 아닌 실제 파일(약 90 KB) | LFS 미설치 시 맵이 안 열림 |
| 3 | `Scripts\import-engine-vehicle.bat` | `Content\Vehicles\SportsCar` 생성 | 엔진 경로가 다르면 `UE_ROOT` |
| 4 | `Scripts\install-cesium.bat` 뒤 `Scripts\win-build.bat` | 컴파일 성공 (WD-020 때는 Cesium 없이 먼저 빌드했다 — 그 구성은 WD-023 부터 지원하지 않는다) | **MSVC 는 clang 과 오류 기준이 다르다** — 오류 전문을 기록하고 고친다 |
| 5 | `Scripts\win-test.bat` | 마지막 줄 `RESULT: PASS`, 테스트 이름이 Mac 과 같음. 건너뜀은 `WorldDrive.Capture.*` 둘뿐 | Mac 과 같은 고정 시간 간격(`-UseFixedTimeStep -FPS=60`)으로 돈다 |
| 6 | 에디터에서 `WorldDrive.uproject` 열고 Play | 테스트 트랙에서 키보드 주행, 로그에 `휠 백엔드: None` | 첫 셰이더 컴파일에 시간이 걸림 |
| 7 | `Scripts\install-cesium.bat` (또는 Fab) 후 재빌드, `WD_ALLOW_SKIPS` 없이 `win-test.bat` | `WITH_CESIUM=1`, 건너뜀이 `WorldDrive.Capture.*` 둘뿐이고 `RESULT: PASS` | 엔진 폴더 쓰기에 관리자 권한 |
| 8 | `Config\Secrets.ini` 에 ion 토큰 → Play | Ocean Ave 타일 표시, 양쪽 출처 표시 | Google 루트 요청 1회 사용 |
| 9 | `Scripts\win-package.bat` → `Scripts\win-package-test.bat` | `Package OK` 로 끝남, 이어서 패키지 게임 테스트 `RESULT: PASS`, `Build\Win64-<시각>\WorldDrive.exe` 를 실행하면 테스트 트랙. 폴더 안에 `Secrets` 가 없음을 직접 확인 | 도로 JSON·비밀 파일은 스크립트가 확인한다. 보관 폴더 구조와 매니페스트 이름은 엔진 소스로만 확인했다 — 다르면 스크립트가 실패로 끝난다(기록할 것). 패키지는 `Secrets.ini` 가 없어 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN` 필요 |
| 10 | 성능 기록 | 1080p 에서 `stat unit`, `stat gpu`, VRAM — 테스트 트랙 / Ocean Ave 정지 / Ocean Ave 주행 | 렌더링 설정이 엔진 기본값(Lumen 등) 그대로다 |
| 11 | 그래픽카드 확인 | 장치 관리자에서 정확한 모델·VRAM 을 PROJECT_STATUS.md 에 기록 | "RX 590 추정" 을 확정 |

## Logitech Steering Wheel SDK 설치 (Phase 3, 선택)

SDK 는 라이선스 확인 전까지 **저장소에 커밋하지 않습니다** (`.gitignore` 처리).

1. https://www.logitechg.com/en-us/innovation/developer-lab.html 에서 Steering Wheel SDK 다운로드 (8.75.30 확인)
2. Logitech G HUB 설치 (SDK 동작에 필요)
3. 아래 구조로 배치:
   ```
   Source/ThirdParty/LogitechSteeringWheelSDK/
     Include/LogitechSteeringWheelLib.h
     Lib/x64/LogitechSteeringWheelLib.lib
   ```
4. 재빌드하면 `WITH_LOGITECH_WHEEL_SDK=1` 로 컴파일됩니다. SDK 가 없으면 0 으로 컴파일되고 휠 없이 동작합니다.

실제 SDK 압축 안의 폴더 구조가 위와 다르면 `WorldDriveSteeringWheel.Build.cs` 경로를 맞추고 이 문서를 갱신합니다(미확인).

> 2026-12-22 현재 **SDK 를 넣어도 휠은 동작하지 않습니다.** Logitech 백엔드 코드가 아직 없고, SDK 가 감지되면 경고 로그만 남깁니다 (`WorldDriveSteeringWheel.cpp`). 백엔드는 ROADMAP M-02.

## Mac 에서 미리 확인한 것 (WD-004, 2026-12-22) — Windows 결과를 대신하지 않는다

| 확인 | 결과 | Windows 에서 남는 위험 |
|---|---|---|
| 게임 타깃(`WorldDrive`, 에디터 아님) 컴파일 | Mac 에서 성공 | MSVC 고유 오류 |
| 유니티 빌드·PCH 없이 컴파일 (`-DisableUnity -NoPCH`) | 빠진 `#include` 6곳을 찾아 고친 뒤 성공 | Windows 전용 헤더 차이 |
| 소스의 한글 문자열 | UBT 가 MSVC 에 `/utf-8` 을 넘긴다 (엔진의 `VCToolChain.cs` 에서 확인) | 실제 컴파일로 확인 필요 |
| 테스트 판정 도구 | 정상·실패·중단·누락·빈 선택·접근 위반·복수 실행·예상 밖 건너뜀·UTF-16 로그로 시험 | 엔진 Python 의 Windows 경로는 엔진 소스의 참조로만 확인 |
| 차량 에셋 복사 실패 판정 | `.sh` 로 엔진 없음·쓰기 불가·원본 누락(예전 사본이 남은 경우 포함) 시험 | `.bat` 의 `robocopy` 종료 코드 처리와 크기 대조는 미실행 |
| 비밀 파일이 패키지에 들어가지 않게 | 금지 목록을 넣고 **Mac 패키지로 실증** (`./Scripts/mac-package-check.sh`, 음성 대조 포함) | Windows 패키지에서의 결과 |
| 패키지된 게임이 실제로 도는가 | Mac 패키지 게임으로 자동화 전체 통과 (쿡된 내용, 게임 타깃, 도로 JSON 읽기) | Windows 쿡·DLL 의존성·실행. Windows 에서도 Cesium 쿡이 되는지 (Mac 은 `UnrealEditor-Cmd` 로 안 됨, KI-43) |

## 문제 해결 메모
첫 실행 기록 (2026-12-22, WD-020 — Windows 10 22H2, VS 2022 17.14.38010, MSVC 14.44.35230, Windows SDK 10.0.22621, UE 5.8.4):
- **MSVC 버전**: UE 5.8 은 14.44.35211 미만을 금지한다. 도구 폴더 이름은 `14.44.35207` 이어도 실제 컴파일러가 더 새 것이면 통과한다(UBT 가 `Using Visual Studio 14.44.35230 toolchain` 으로 표시). VS 17.7 처럼 오래된 설치는 최신 17.14 로 올리고 "C++를 사용한 게임 개발"·"C++를 사용한 데스크톱 개발" 워크로드를 넣는다.
- **MSVC 에서만 나는 오류**: 상수끼리 곱해 넘치게 하는 식(C4056), 부모 클래스 멤버와 같은 이름의 람다 인자(C4458). clang 은 통과한다 — 새 코드를 쓸 때 주의.
- **메모리 16 GB**: UBT 가 여유 메모리를 보고 동시 작업 수를 스스로 줄인다(6코어에서 4개). 따로 줄일 필요가 없었다. 첫 에디터 빌드 약 7분.
- **GitHub 접근이 없는 PC**: Mac 에서 `git bundle create wd.bundle main` 으로 묶어 보내 `git clone` 하고, `Content/Maps/TestTrack.umap` 은 실제 파일을 따로 복사한다(LFS 포인터가 아닌지 `win-first-run.bat` 2단계가 확인).
- **보고서**: `Saved\Logs\win-first-run-<시각>-<난수>.txt`. 보고서를 쓰지 못하거나 단계 출력을 붙이지 못하면 콘솔에 `FAILED at step ...` 이 나오고 0 이 아닌 코드로 끝난다 — 이때는 콘솔 메시지를 보존한다. 단계별 `...txt.step<N>.log` 는 그대로 남으며 이 PC 의 경로가 들어 있으니 원본을 그대로 공유하지 않는다.
- **배치 스크립트를 고칠 때**: Windows 에서 리디렉션(`> 파일`)이 실패하면 그 명령은 실행되지 않는데 종료 코드가 남지 않을 수 있다. 엔진이 띄운 보조 프로세스가 리디렉션 핸들을 한동안 잡고 있다. 성공 판정을 종료 코드 하나에 걸지 않는다.
- 경고: `RawInput` 플러그인은 5.8 에서 deprecated (빌드 로그).
- **SSH 에서 화면 (WD-022)**: 원격 세션에서 게임을 그냥 띄우면 `DXGI_ERROR_NOT_CURRENTLY_AVAILABLE` 로 죽는다(데스크톱이 없어 스왑체인을 못 만든다). `-RenderOffscreen` 을 주면 창 없이 GPU 로 그린다. 이 모드에서는 `-ResX/-ResY` 가 적용되지 않은 것으로 보인다(1280×720 고정) — 성능 측정은 그 PC 의 로그인된 화면에서 한다.
- **패키지에서만 Cesium 이 꺼지던 문제 (WD-023)**: PO 의 첫 패키지 실행 로그가 "Cesium for Unreal 플러그인이 없어" 였다. 진단법: 패키지 실행 파일에 `-LogCmds="LogPluginManager VeryVerbose"` → `Ignored optional reference to 'CesiumForUnreal' plugin; plugin was not built by target`. 해결은 `.uproject` 의 `"Optional": true` 제거(필수화). 확인은 패키지를 월드 소스 지정 없이 띄워 `Mounting Engine plugin CesiumForUnreal` 과 "월드 소스=" 줄의 사유가 토큰 없음인지 보는 것.
- **건넬 때 (WD-027)**: 패키지 폴더 안의 `README_PLAY.txt` 가 받는 사람용 안내다. 플레이 뒤 `collect-feedback.bat` 을 실행하면 같은 폴더에 `feedback-<시각>.zip` 이 생긴다(주행 기록 최근 5회, 게임 로그, 최고 기록, 빌드 표시). 실제 지도 모드는 남에게 건네지 않는다(토큰과 약관 범위 미확인).
- **빌드 표시 (WD-025)**: `win-package.bat` 이 패키징하는 동안에만 `Content\WorldData\BuildInfo\build.txt` 를 만들고 끝나면 지운다. 그 파일이 이미 있으면(다른 패키징이 돌고 있거나 지난 실행이 남긴 것) 패키징을 거부한다 — 다른 패키징이 없는 것을 확인하고 손으로 지운다. 패키지의 빌드 표시는 `Package OK` 위의 `Build label:` 줄과 게임 시작 로그의 `빌드:` 줄에 나온다. `+local` 은 소스·설정·도로 데이터에 커밋되지 않은 변경이 있었다는 뜻(맵은 보지 않는다).
- **Cesium (WD-021)**: `install-cesium.bat` 은 관리자 명령 프롬프트(또는 관리자 SSH 세션)에서 수정 없이 통과했다. 설치 뒤 재빌드 약 80초, 패키징 약 6분, 패키지 크기 약 1.15 GB(Cesium 없이 약 0.9 GB).
