# CHANGELOG

형식: [Keep a Changelog](https://keepachangelog.com/ko/1.1.0/) 을 따릅니다.

## [Unreleased]

### 추가 — Phase 0 (2026-12-21)
- UE 5.8 C++ 프로젝트 `WorldDrive.uproject` (모듈: WorldDrive, WorldDriveCore, WorldDriveSteeringWheel)
- 차량 제어 입력 규약 `FVehicleControlInput` (Steering -1~1, 페달 0~1) 과 정규화 함수 `VehicleInputMath`
- 입력 장치 인터페이스 `IVehicleInputSource`, 차량 인터페이스 `IVehicleControllable`
- 스티어링 휠 장치 인터페이스 `ISteeringWheelDevice` 와 휠 미지원 빌드용 Null 백엔드
  - Logitech SDK 는 Win64 + SDK 파일 존재 시에만 `WITH_LOGITECH_WHEEL_SDK=1`
- 자동화 테스트 5개 (`WorldDrive.Core.Input.*`, `WorldDrive.SteeringWheel.NoDeviceFallback`) — macOS 통과
- 빌드·테스트 스크립트: `Scripts/mac-build.sh`, `mac-test.sh`, `win-build.bat`, `win-test.bat`, `win-package.bat` (Windows 스크립트는 미검증)
- Git LFS 규칙, 문서 8종 (README, CLAUDE, ROADMAP, ARCHITECTURE, DEVELOPMENT, BUILD_WINDOWS, CHANGELOG, TASKS)
