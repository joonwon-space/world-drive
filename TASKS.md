# TASKS

표기: [x] 완료(검증 방법) · [ ] 미완료 · 🔒 사용자 결정/승인 필요

## Phase 0 — 진행 중

- [x] Mac 하드웨어·도구 확인 — 실측, DEVELOPMENT.md 기록
- [x] UE 5.8.4 / Xcode 27.3 설치 확인 — `Build.version`, `xcodebuild -version`
- [x] Cesium for Unreal 5.8 호환 확인 — GitHub 릴리스 v2.32.0 (설치는 Phase 2)
- [x] 아키텍처 설계 — ARCHITECTURE.md
- [x] Git + LFS 구성 — `.gitattributes`, `.gitignore`, `git lfs install --local`
- [x] 최소 C++ 프로젝트 (WorldDrive, WorldDriveCore, WorldDriveSteeringWheel)
- [x] macOS 컴파일 — `Scripts/mac-build.sh` 성공 (2026-12-21)
- [x] 자동화 테스트 5개 — `Scripts/mac-test.sh` 5/5 Success (2026-12-21)
- [x] GitHub 원격 push — origin/main (2026-12-21)
- [ ] Windows PC: clone → `win-build.bat` (Windows 미검증)
- [ ] Windows PC: `win-test.bat` 5/5 (Windows 미검증)
- [ ] Windows PC: 툴체인 버전 기록 (VS, MSVC, Windows SDK)
- [ ] 🔒 Mac 디스크 여유 공간 확보 (현재 약 21 GB)

## Phase 0 에서 확인하지 못한 것
- `AWorldDriveGameMode::BeginPlay` 로그 — 맵이 없어 실행 경로 미검증 (Phase 1 맵 생성 후 PIE 로 확인)
- Cesium macOS arm64 바이너리 포함 여부 — 설치 시 확인
- Logitech SDK 재배포 라이선스, ZIP 내부 폴더 구조
- Google 약관 §3.2.3(e) 와 OSM 주행 도로 결합 가능 여부

## Phase 1 — 다음 작업 (준비)
- [ ] 테스트 트랙 맵 생성 (평지/곡선/경사)
- [ ] `WorldDriveVehicle` 모듈: Chaos 차량 Pawn, `IVehicleControllable` 구현
- [ ] `WorldDriveInput` 모듈: 키보드 Enhanced Input 소스
- [ ] 카메라 2종, 속도 HUD
- [ ] Functional Test: 가속·제동
