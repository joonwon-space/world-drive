# TASKS

표기: [x] 완료(검증 방법) · [ ] 미완료 · 🔒 사용자 결정/승인 필요

## Phase 0 — Mac 쪽 완료, Windows 확인 남음

- [x] Mac 환경·UE 5.8.4·Xcode 27.3 확인, 호환성 조사 — DEVELOPMENT.md
- [x] 최소 C++ 프로젝트, Git LFS, 문서 8종, GitHub push
- [ ] Windows PC: clone → `import-engine-vehicle.bat` → `win-build.bat` → `win-test.bat` (Windows 미검증)
- [ ] Windows PC: 툴체인 버전 기록 (VS, MSVC, Windows SDK)

## Phase 1 — 진행 중

- [x] `WorldDriveVehicle`: Chaos 차량 Pawn, `IVehicleControllable` 구현 — 주행 테스트 통과
- [x] `WorldDriveInput`: 키보드 소스(램프·복귀), Enhanced Input 액션 C++ 생성 — 단위 테스트 3개
- [x] 활성 입력 소스 선택(`SelectActiveSource`) — 단위 테스트
- [x] `ATestTrackActor` (평지·타원 코스·경사로) + `/Game/Maps/TestTrack` (Python 생성) — 스크린샷
- [x] 추적/운전석 카메라, C 키 전환 — 캡처 테스트 스크린샷
- [x] `WorldDriveUI`: UMG HUD (속도·기어·rpm·페달·조향·입력 장치) — 스크린샷
- [x] 실제 맵 주행 자동 테스트 (액셀·브레이크) — macOS 통과
- [ ] 🔒 사람이 키보드로 직접 주행해 조작감 확인 (Mac 에디터 Play)
- [ ] Windows 빌드·테스트·패키지 (Windows 미검증)
- [x] 곡선·경사로 자동 주행 테스트 (키보드식 on/off 조향) — macOS 통과
- [x] 차량 리셋(R), 핸드브레이크 자동 테스트 — macOS 통과

## Phase 2 — 준비 중

- [x] `WorldDriveWorld`: 자격 증명 로드·마스킹, 월드 소스 선택 — 테스트 2개
- [x] `Config/Secrets.ini.example`
- [ ] 🔒 Cesium for Unreal v2.32.0 설치 (약 1.2 GB 다운로드)
- [ ] 🔒 Cesium ion 무료 계정·토큰 (사용자 본인 가입)
- [ ] Cesium 제공자, 지오레퍼런스, 출처 표시
- [ ] Ocean Avenue 원점 좌표 (출처 기록)
- [ ] 🔒 도로 데이터 라이선스 결정 (Google §3.2.3(e) vs OSM)

## 확인하지 못한 것 / 알려진 한계
- 가속이 일반 승용차보다 빠름 (0→100 약 3.5초). 원인 미확인 → Phase 4
- 타력 주행 감속이 과함 (50→17 km/h / 2초) → Phase 4
- 차량 실내 모델 없음 → 운전석 시점 제한. 라이선스 명확한 차량 에셋 필요
- 엔진 템플릿 차량 에셋의 공개 재배포 가능 여부 미확인 → 저장소 미포함, 스크립트 복사
- `t.MaxFPS` + `-nullrhi` 멈춤 원인 미확인
- Cesium macOS arm64 바이너리, Logitech SDK 재배포 라이선스, Google §3.2.3(e) 해석 — Phase 2~3 전 확인
