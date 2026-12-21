# WORLD DRIVE

실제 지구의 도시를 기반으로 자유롭게 자동차를 운전하는 3D 오픈월드 드라이빙 시뮬레이터.
장기 목표는 Logitech G29 심레이싱 장비로 실제 운전석에서 도시를 여행하는 경험입니다.

- 엔진: Unreal Engine 5.8 (C++ 중심, Blueprint 보조)
- 최초 지역: 미국 캘리포니아 LA 산타모니카, Ocean Avenue
- 개발: macOS / 실행·최종 빌드: Windows 11 x64

## 현재 상태 (Phase 0 진행 중)

| 항목 | 상태 |
|---|---|
| macOS 에디터 타깃 컴파일 (UE 5.8.4, Xcode 27.3) | ✅ 확인됨 |
| 자동화 테스트 5개 (입력 정규화, 휠 미연결 폴백) | ✅ macOS 에서 통과 |
| Windows 빌드 | ⏳ 미검증 — Windows PC 필요 |
| 맵 / 차량 주행 | ❌ 없음 (Phase 1) |
| Cesium / 실제 지도 | ❌ 없음 (Phase 2) |
| G29 입력 | ❌ 인터페이스만 있음 (Phase 3) |

지금 실행하면 에디터는 열리지만 **주행할 수 있는 것은 아직 없습니다.**

## 빠른 시작 (macOS)

```bash
./Scripts/mac-build.sh   # 에디터 타깃 컴파일
./Scripts/mac-test.sh    # 자동화 테스트 (헤드리스)
```

Windows 는 [BUILD_WINDOWS.md](BUILD_WINDOWS.md) 참고.

API 키 없이 Phase 0~1 전체를 진행할 수 있습니다. 실제 지도(Phase 2)부터 Cesium ion 또는 Google 키가 필요하며,
비용 구조는 [DEVELOPMENT.md](DEVELOPMENT.md#외부-서비스와-비용) 에 정리했습니다.

## 문서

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
