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
   - MSVC v14.50 권장(최소 14.38), Windows SDK 10.0.26100 이상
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
Scripts\win-first-run.bat          REM 환경 기록 → LFS 맵 확인 → 차량 에셋 → 에디터 빌드 → 자동화 테스트 → 게임 타깃 빌드
```

끝나면 `Saved\Logs\win-first-run-<시각>.txt` 한 파일에 전부 남는다. **성공이든 실패든 그 파일을 그대로 돌려준다** (테스트에서 실패했으면 `Saved\Logs\automation.log` 도). 배치 파일의 메시지는 일부러 영어(ASCII)다 — 한글이 든 배치 파일은 CP949 콘솔에서 깨지거나 잘못 해석될 수 있다.

단계를 따로 돌릴 때:

```bat
Scripts\import-engine-vehicle.bat  REM 최초 1회: 엔진 템플릿 차량 에셋을 Content\Vehicles 로 복사
Scripts\install-cesium.bat         REM 최초 1회(선택): Cesium for Unreal v2.32.0 → 엔진 Marketplace 폴더 (관리자 권한 필요할 수 있음, Fab 설치로 대체 가능)
Scripts\win-build.bat              REM WorldDriveEditor Win64 Development 컴파일
Scripts\win-build.bat game         REM WorldDrive(게임 타깃) 컴파일 — 패키징이 컴파일하는 것
Scripts\win-test.bat               REM 자동화 테스트 (TestTrack 맵, 게임 모드). 인자로 필터: win-test.bat WorldDrive.Functional
Scripts\win-package.bat            REM 패키징 → Build\Win64 (실행 파일과 도로 데이터가 들어갔는지 확인하고 끝난다)
```

모든 스크립트는 실패하면 0 이 아닌 코드로 끝난다(WD-004). 테스트의 성공·실패는 Mac 과 같은 도구(`Scripts\Dev\check_automation_log.py`, 엔진에 들어 있는 Python 으로 실행)가 정한다: 완료 표식, 엔진 종료 코드, 발견 수 = 완료 수, 실패 0, 지도 접근 위반 0, 그리고 **테스트 이름이 `Scripts\Dev\expected-tests.txt` 와 정확히 같을 것**. 마지막 줄이 `RESULT: PASS` 다. "본문 건너뜀" 으로 나오는 시험(렌더링 없음, Cesium 미설치)은 이름만 Success 이고 그 기능을 확인한 것이 아니다.

기대 결과 (macOS 2026-12-22 결과 기준, 커밋 `ce88832`):
- 컴파일 성공
- 자동화 테스트 전부 Success (개수는 [PROJECT_STATUS.md](PROJECT_STATUS.md) 0장과 같아야 함) (`WorldDrive.Capture.*` 는 렌더링 없는 실행이라 경고 후 통과, Cesium 미설치면 `WorldDrive.World.Cesium.*` 는 경고 후 건너뜀)
- `WorldDrive.Functional.TestTrack.PhysicsBaseline`: 0→100 km/h 약 9.15 s(월드 시간), 페달 뗌 감속 약 0.06 g (Windows 수치는 다를 수 있음 — 다르면 기록)
- 패키지 실행 시 테스트 트랙에서 키보드로 주행 가능

> ~~4초 후 약 110 km/h~~ 는 실제 시간으로 잰 측정 오류였다 (KNOWN_ISSUES.md).

## Windows 첫 실행 체크리스트 (ROADMAP S-02 ~ S-05)

1~5 단계와 게임 타깃 빌드는 `Scripts\win-first-run.bat` 이 한 번에 한다. 6 단계부터는 사람이 한다.
한 번도 실행한 적 없는 절차다 (배치 파일 자체도 Windows 에서 돌려 본 적이 없다 — 스크립트가 틀렸으면 그 오류도 기록한다). 단계마다 결과를 이 문서 끝 "문제 해결 메모" 에 적는다.

| # | 단계 | 확인할 것 | 알려진 위험 |
|---|---|---|---|
| 1 | 툴체인 설치 | VS 버전, MSVC 버전, Windows SDK 버전을 DEVELOPMENT.md 에 기록 | — |
| 2 | clone + `git lfs pull` | `Content/Maps/TestTrack.umap` 이 포인터 파일이 아닌 실제 파일(약 90 KB) | LFS 미설치 시 맵이 안 열림 |
| 3 | `Scripts\import-engine-vehicle.bat` | `Content\Vehicles\SportsCar` 생성 | 엔진 경로가 다르면 `UE_ROOT` |
| 4 | `Scripts\win-build.bat` (Cesium 없이 먼저) | `WITH_CESIUM=0` 으로 컴파일 성공 | **MSVC 는 clang 과 오류 기준이 다르다** — 첫 빌드에서 컴파일 오류가 나올 수 있음. 오류 전문을 기록하고 고친다 |
| 5 | `Scripts\win-test.bat` | 마지막 줄 `RESULT: PASS`, 테스트 이름이 Mac 과 같음 (Cesium 없이는 일부 본문 건너뜀으로 표시) | Mac 과 같은 고정 시간 간격(`-UseFixedTimeStep -FPS=60`)으로 돈다. 물리 수치(0→100 km/h 등)는 플랫폼에 따라 다를 수 있다 — 다르면 기록 |
| 6 | 에디터에서 `WorldDrive.uproject` 열고 Play | 테스트 트랙에서 키보드 주행, 로그에 `휠 백엔드: None` | 첫 셰이더 컴파일에 시간이 걸림 |
| 7 | `Scripts\install-cesium.bat` (또는 Fab) 후 재빌드 | `WITH_CESIUM=1`, Cesium 테스트 포함 통과 | 엔진 폴더 쓰기에 관리자 권한 |
| 8 | `Config\Secrets.ini` 에 ion 토큰 → Play | Ocean Ave 타일 표시, 양쪽 출처 표시 | Google 루트 요청 1회 사용 |
| 9 | `Scripts\win-package.bat` | `Package OK` 로 끝남, `Build\Win64` 의 실행 파일을 실행하면 테스트 트랙 | 도로 JSON 포함은 스크립트가 확인한다(없으면 실패). 패키지는 `Secrets.ini` 가 없어 환경변수 `WORLDDRIVE_CESIUM_ION_TOKEN` 필요 |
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
| 테스트 판정 도구 | 정상·실패·중단·누락·빈 선택·접근 위반·UTF-16 로그로 시험 | 엔진 Python 경로(`Engine\Binaries\ThirdParty\Python3\Win64\python.exe`)는 미확인 |
| 차량 에셋 복사 실패 판정 | `.sh` 로 엔진 없음·쓰기 불가·일부 누락 시험 | `.bat` 의 `robocopy` 종료 코드 처리는 미실행 |

## 문제 해결 메모
- (Windows 첫 빌드 후 기록)
