# WORLD DRIVE

실제 지구의 도시를 기반으로 자유롭게 자동차를 운전하는 3D 오픈월드 드라이빙 시뮬레이터.
장기 목표는 Logitech G29 심레이싱 장비로 실제 운전석에서 도시를 여행하는 경험입니다.

- 엔진: Unreal Engine 5.8 (C++ 중심, Blueprint 보조)
- 최초 지역: 미국 캘리포니아 LA 산타모니카, Ocean Avenue
- 개발: macOS / 실행·최종 빌드: Windows 11 x64

## 현재 상태 (Phase 1 진행 중, 2026-12-21)

| 항목 | 상태 |
|---|---|
| macOS 컴파일 (UE 5.8.4, Xcode 27.3) | ✅ |
| 자동화 테스트 31개 (단위 + 실제 맵 주행: 직선·곡선·경사로·리셋·핸드브레이크 + 월드 소스·Cesium 지오레퍼런스·잘못된 토큰) | ✅ macOS 통과 |
| 테스트 트랙 맵 + Chaos 차량 + 키보드 주행 + HUD + 카메라 2종 | ✅ macOS 자동 테스트·스크린샷 확인 / ⏳ 사람이 키보드로 직접 주행 확인 필요 |
| Windows 빌드·패키지 | ⏳ 미검증 — Windows PC 필요 |
| Cesium / 실제 지도 | ✅ Ocean Ave Google 3D Tiles 표시 + OSM·USGS 기반 보이지 않는 주행면 (자동 주행 테스트·스크린샷 확인) / ⏳ 사람이 직접 주행 확인 필요 |
| G29 입력 | ⏳ 보정·입력 소스·키보드 폴백까지 (가짜 장치로 테스트). Windows 백엔드·실기기 미검증 |

## 빠른 시작 (macOS)

```bash
./Scripts/import-engine-vehicle.sh   # 최초 1회: 엔진 템플릿 차량 에셋 복사 (저장소에 없음)
./Scripts/install-cesium.sh          # 최초 1회(선택): Cesium for Unreal v2.32.0 (약 1.2 GB 다운로드, 엔진 폴더에 설치)
./Scripts/mac-build.sh               # 에디터 타깃 컴파일
./Scripts/mac-test.sh                # 자동화 테스트 (헤드리스, 실제 맵 주행 포함)
./Scripts/mac-capture.sh             # 렌더링 스크린샷 (Saved/Screenshots/WorldDrive)
```

에디터에서 `WorldDrive.uproject` 를 열고 Play 하면 테스트 트랙에서 바로 주행합니다.
조작: W/S 액셀·브레이크(정지 상태에서 S = 후진), A/D 조향, Space 핸드브레이크, C 카메라, R 차량 리셋. 휠 사용 시에는 브레이크로 후진하지 않고 F 로 주행 방향 D↔R 전환(멈춘 뒤 반영).

Windows 는 [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 참고.

API 키 없이 Phase 0~1 전체를 진행할 수 있습니다. 실제 지도(Phase 2)부터 Cesium ion 또는 Google 키가 필요하며,
비용 구조는 [DEVELOPMENT.md](DEVELOPMENT.md#외부-서비스와-비용) 에 정리했습니다.

## 문서

- [HANDOFF.md](HANDOFF.md) — 다음 작업 세션 인계 (현재 상태, 다음 할 일, 함정)
- [ROADMAP.md](ROADMAP.md) — Phase 별 목표, 완료 조건, 테스트 항목
- [ARCHITECTURE.md](ARCHITECTURE.md) — 시스템·모듈 구조, 입력 규약
- [DEVELOPMENT.md](DEVELOPMENT.md) — 개발 환경, 버전 호환성, 라이선스·비용
- [BUILD_WINDOWS.md](BUILD_WINDOWS.md) — Windows 빌드와 Mac↔Windows 동기화
- [TASKS.md](TASKS.md) — 현재 작업 목록
- [CHANGELOG.md](CHANGELOG.md) — 변경 이력
- [CLAUDE.md](CLAUDE.md) — Claude Code 작업 규칙

## 데이터 출처 원칙

Google 지도 데이터를 추출·저장·트레이싱하지 않습니다. 주행용 도로와 충돌은 별도 데이터로 관리합니다.
자세한 내용은 [DEVELOPMENT.md](DEVELOPMENT.md#지도와-도로-데이터-라이선스).

## 스크린샷 (Phase 1, macOS)

`./Scripts/mac-capture.sh` 로 생성 (저장소에는 포함하지 않음). 추적 카메라에서 차량·트랙·HUD 렌더링을 확인했습니다.
