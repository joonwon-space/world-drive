# WORLD DRIVE

실제 지구의 도시를 기반으로 자유롭게 자동차를 운전하는 3D 오픈월드 드라이빙 시뮬레이터.
장기 목표는 Logitech G29 심레이싱 장비로 실제 운전석에서 도시를 여행하는 경험입니다.

- 엔진: Unreal Engine 5.8 (C++ 중심, Blueprint 보조)
- 최초 지역: 미국 캘리포니아 LA 산타모니카, Ocean Avenue
- 개발: macOS / 실행·최종 빌드: Windows 11 x64

## 현재 상태 (2026-12-22 중간 결산, 커밋 `ce88832`)

**Mac 에서 자동 테스트로 검증된 기술 시연 단계.** 자세한 수치·진행률은 [PROJECT_STATUS.md](PROJECT_STATUS.md).

| 항목 | 상태 |
|---|---|
| macOS 컴파일 (UE 5.8.4, Xcode 27.3) | ✅ |
| 자동화 테스트 (단위 + 실제 맵 주행, 개수는 [PROJECT_STATUS.md](PROJECT_STATUS.md)) | ✅ macOS 통과 |
| 테스트 트랙 + Chaos 차량 + 키보드 주행 + HUD + 카메라 2종 | ✅ 자동 테스트·스크린샷 / ⏳ 사람이 직접 주행해 본 적 없음 |
| 실제 지도: 산타모니카 Ocean Ave Google 3D Tiles + 보이지 않는 주행면 (3.4 km + 교차 도로 23조각) | ✅ 자동 테스트·정지 스크린샷 / ⏳ 사람 주행 미확인. 도로 밖은 충돌 없음 |
| G29 | ⏳ 보정·키보드 폴백·주행 방향(D/R) 로직만 (가짜 장치로 테스트). **실제 휠은 아직 인식하지 않음** |
| 포스 피드백, 사운드, 설정 화면, 운전석 실내 | ❌ 없음 |
| Windows 빌드·패키지·실행 | 🟡 빌드·자동화 테스트·패키징은 실제 PC 에서 통과 (2026-12-22, Cesium 없이·화면 없이). 화면을 띄운 실행·사람 주행·성능은 미확인 |
| 목표 사양(RX 590, 1080p 60 FPS) 성능 | ❌ 측정한 적 없음 |

최초 기획은 Unity 6 + Cesium for Unity 였으나 저장소는 첫 커밋부터 Unreal Engine 5.8 C++ 이다. Unreal 은 Mac 에서 Windows 빌드를 만들 수 없어 Windows PC 가 따로 필요하다.

## 빠른 시작 (macOS)

```bash
./Scripts/import-engine-vehicle.sh   # 최초 1회: 엔진 템플릿 차량 에셋 복사 (저장소에 없음)
./Scripts/install-cesium.sh          # 최초 1회(필수 — 없으면 빌드 실패): Cesium for Unreal v2.32.0 (약 1.2 GB 다운로드, 엔진 폴더에 설치)
./Scripts/mac-build.sh               # 에디터 타깃 컴파일
./Scripts/mac-test.sh                # 자동화 테스트 (헤드리스, 실제 맵 주행 포함)
./Scripts/mac-capture.sh             # 렌더링 스크린샷 (Saved/Screenshots/WorldDrive)
./Scripts/mac-play.sh                # 직접 운전해 보기: 테스트 트랙을 창으로 띄운다 (실제 지도는 `mac-play.sh map`)
```

처음 운전해 볼 때는 [docs/FIRST_DRIVE.md](docs/FIRST_DRIVE.md) — 무엇을 보면 되는지, 느낀 점을 적는 양식, 재컴파일 없이 차량 값을 바꿔 보는 법.
에디터에서 `WorldDrive.uproject` 를 열고 Play 해도 됩니다. `Config/Secrets.ini` 에 Cesium ion 토큰이 있으면 산타모니카 Ocean Avenue, 없으면 테스트 트랙에서 시작합니다.
조작: W/S 액셀·브레이크(정지 상태에서 S = 후진), A/D 조향, Space 핸드브레이크, C 카메라, R 차량 리셋, Backspace 드라이브 루트 다시 시작, Esc 또는 P 일시정지(조작 안내 표시), Tab 전체 지도(Google 타일을 쓰지 않는 도로망 실행에서만), M "여기 이상함" 표시(주행 기록에 남김). 휠 사용 시에는 브레이크로 후진하지 않고 F 로 주행 방향 D↔R 전환(멈춘 뒤 반영).

Windows 는 [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 참고.

API 키 없이도 테스트 트랙 주행과 자동화 테스트 전체가 동작합니다. 실제 지도에는 Cesium ion 토큰이 필요하며(무료 Community 플랜, 개인·비상업),
비용 구조는 [DEVELOPMENT.md](DEVELOPMENT.md#외부-서비스와-비용) 에 정리했습니다.

## 문서

| 문서 | 내용 |
|---|---|
| [SESSION_HANDOFF.md](SESSION_HANDOFF.md) | **새 세션은 여기부터.** 마지막 상태, 다음 시작 지점, 결정할 것, 바로 쓸 프롬프트 |
| [PROJECT_STATUS.md](PROJECT_STATUS.md) | 중간 결산: 진행률, 기능별 구현 상태, 성능, 주요 문제, 방향 의견 (수치의 단일 원본) |
| [ROADMAP.md](ROADMAP.md) | 재수립한 단기·중기·장기 계획(작업 ID), Phase 별 완료 조건 |
| [TASKS.md](TASKS.md) | 지금 할 일 체크리스트와 완료 이력 |
| [ARCHITECTURE.md](ARCHITECTURE.md) | 구조·다이어그램·확장성 평가, 입력 규약 |
| [TECH_DEBT.md](TECH_DEBT.md) | 기술 부채 25개 (P0~P3) |
| [KNOWN_ISSUES.md](KNOWN_ISSUES.md) | 증상별 원인과 대응 |
| [DEVELOPMENT.md](DEVELOPMENT.md) | 개발 환경, 버전 호환성, 라이선스·비용, 결정 근거 |
| [BUILD_WINDOWS.md](BUILD_WINDOWS.md) | Windows 빌드 절차와 첫 실행 체크리스트 (빌드·테스트·패키징까지 확인됨) |
| [HANDOFF.md](HANDOFF.md) | 오래 유지되는 함정 목록, 작업 방식 |
| [CHANGELOG.md](CHANGELOG.md) | 변경 이력 |
| [CLAUDE.md](CLAUDE.md) | Claude Code 작업 규칙 |

## 데이터 출처 원칙

Google 지도 데이터를 추출·저장·트레이싱하지 않습니다. 주행용 도로와 충돌은 별도 데이터로 관리합니다.
자세한 내용은 [DEVELOPMENT.md](DEVELOPMENT.md#지도와-도로-데이터-라이선스).

## 스크린샷 (macOS)

`./Scripts/mac-capture.sh` (테스트 트랙), `WD_ALLOW_MAP_CAPTURE=1 ./Scripts/mac-capture.sh cesium` (실제 지도, Google 루트 요청 1회 사용) 로 생성합니다. 저장소에는 포함하지 않습니다 (`Saved/Screenshots/WorldDrive/`).
