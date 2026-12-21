# WORLD DRIVE · 최초 인수 보고

2026-12-22 · 검토 기준 `4cc6899` · **CHANGES REQUESTED — 수정 필요**. [독립 리뷰](CODE_REVIEW.md)와 [실행 증거](DEVELOPMENT_RESULTS.md)를 함께 본다. 최신 측정과 진행 현황의 기준은 [PROJECT_STATUS](../../PROJECT_STATUS.md)다. 결산의 단순 평균과 일정 추정을 출시 판단에 사용하지 않는다.

## 현황과 감사 결론

- 직접 확인한 Git 상태는 시작 시 `main`과 로컬 `origin/main` 동일, 작업 트리 깨끗함이다. origin은 GitHub의 joonwon-space/world-drive로 설정돼 있다. 원격 서버 상태는 미확인이다. `4cc6899`는 문서 결산이며 직전 `ce88832`는 타력, `6b37f48`는 휠 방향, `8dcf141`은 시험 시간축, `f1b5a6e`는 교차 도로 변경이다.
- 첫 커밋부터 UE다. `WorldDrive.uproject:3-81`, `Source/WorldDriveWorld/WorldDriveWorld.Build.cs:15-40`과 엔진 설치본을 대조했다. [유지 권고와 재검토 조건](DECISION_LOG.md)은 사후 판단이다. 전환 당시 이유는 미확인이다. 저장소에서 Mac은 에디터, Win64는 Windows 전용 절차다. 교차 빌드 제약은 [기존 기록](../../TECH_DEBT.md#L46-L50)에 근거한다.
- 트랙과 제한 구간을 자동으로 달리는 Mac 기술 시연이다. [E-01](DEVELOPMENT_RESULTS.md)에서 기존 에디터 타깃과 헤드리스 회귀 결과를 확인했다. 사람 주행·Windows·실기기·성능은 미검증이다. [로드맵의 환경·키보드 완료 조건](../../ROADMAP.md#L129-L158)이 남아 있다.
- 입력 정규화와 차량 경계는 유지한다(`Source/WorldDriveCore/Public/VehicleInputSource.h:13-52`, `Source/WorldDrive/Private/WorldDrivePlayerController.cpp:118-139`). `Source/WorldDriveInput/Private/KeyboardVehicleInputSource.cpp:13-35`는 시간에 따라 조향과 페달을 보간한다. 헤드리스 고정 시간은 런타임 물리 서브스텝 보장의 근거가 아니다. `Source/WorldDriveVehicle/Private/WorldDriveVehiclePawn.cpp:93-139`과 `Source/WorldDriveVehicle/Private/WorldDriveWheels.cpp:3-27`의 물리값은 고정되어 있다. 실제 운전 평가 뒤 조정한다.
- 월드 전환·스폰·실패 처리 책임이 `Source/WorldDrive/Private/WorldDriveGameMode.cpp:87-166`에 모인다. 좌표 변환을 주입하는 경계는 유용하다. `Source/WorldDriveWorld/Public/GeoOrigin.h:9-21`의 double과 `Source/WorldDriveWorld/Private/WorldDriveCesiumWorld.cpp:149-156`의 Cesium 변환을 사용한다. `Scripts/Data/build_roads.py:42-54,364-420,460-472`의 단일 지오이드 근사·반올림·제외 규칙과 `Source/WorldDriveRoad/Private/RoadSurfaceActor.cpp:17-60,102-148`의 일괄 메시·선형 탐색은 지역 확장의 제약이다. 장거리 오차·실제 지면 정확도는 미검증이다.
- `Source/WorldDriveWorld/Private/WorldDriveCesiumWorld.cpp:102-128,161-183`에서 타일 물리 비활성, 약한 참조와 콜백 해제를 확인했다. `Source/WorldDrive/Public/WorldDrivePlayerController.h:54-63`은 UI·입력에 UObject 참조, 장치에 단독 소유권을 둔다. 잔류·누수와 렌더링 비용은 계측 전이다.
- [기존 미구현 목록](../../PROJECT_STATUS.md#L196-L232)은 대체로 맞는다. `Source/WorldDriveSteeringWheel/Private/SteeringWheelCalibrationTests.cpp:99-135`는 임시 파일만 검증한다. 실제 보정 저장 UI·물리 클러치·G29 백엔드·힘 출력·실내·사운드·메뉴는 미구현이다. 운전석 카메라와 HUD는 실제 코드가 있다.

## 다음 개발 순서 제안

[기존 단계·완료 기준](../../ROADMAP.md#L38-L69)을 유지하고 선행 순서만 조정한다. 아래는 우선순위 제안이다. 실제 발행 단위는 [개발 지시서](DEVELOPMENT_ORDERS.md)에서 관리한다.

1. CR-01 위험 경로 즉시 보류. 첫 구현 WD-001로 오프라인 검증부터 확보한다.
2. 캡처 보존과 맵 재생성 보호를 별도 변경으로 검증한다.
3. S-01 트랙을 실제 키로 평가한다. PO 일정이 되면 위 도구 작업과 병행한다.
4. Windows 차량 복사 오류 처리와 S-03을 각각 정리하고 S-02에 적용한다.
5. S-02에서 Win64 에디터·게임·패키지와 실제 사양을 확인한다. PC가 준비되면 트랙 평가와 병행한다.
6. CR-03 이탈 복구와 S-06 시작 후보 검사를 타일 없이 검증한다. 지도 실행 전 자격·출처·외부 사용 조건을 확인한다.
7. S-01 Ocean Ave에서 느린 출발·양방향 리셋·교차로·운전석 시야·스트리밍을 평가한다. S-06은 허용된 근거로만 수정한다.
8. S-04로 패키지 기준선을 측정한다. 재현 결과로 S-05와 S-07을 선택한다. M-09 중 패키지 자격 전달 검사는 실지도 측정 전에 앞당긴다.
9. CR-10과 M-01의 입력·버튼·안전 정지를 분리 검증하고 M-02/03에서 Windows G29 입력·보정을 실측한다. M-04는 출력 차단 검증 뒤에 진행한다.
10. PO가 확정한 구간과 기능에 맞춰 M-06/08/09를 통합하고 M-10 패키지를 재심한다. M-07은 현재 구간과 화면을 수용한 뒤 별도 결정한다.

## 기간별 검토 목표

[기존 작업량 단위](../../ROADMAP.md#L31-L36)를 사용한다. 구현 담당 한 명과 별도 리뷰, 주당 반나절 세션 다섯 번을 가정한 누적 가용량이다. 수치 실적이나 납기 약속이 아니다. 기기 설치, PO 대기, 외부 확인과 재작업은 별도다.

| 기간 | 우선 투입할 작업과 판단 |
|---|---|
| 1주 · 약 5세션 | 자동화 격리, 원본 보존, 트랙 피드백, Windows 사전 점검. PC 사용 가능 시 첫 빌드부터 오류 기록 |
| 1개월 · 약 20세션 | Windows 패키지, 도로 복구·차로 검증, 실제 지도 평가와 벤치마크를 거쳐 키보드 내부판 판단. 가능하면 휠 장치 계약과 입력 실험 착수 |
| 3개월 · 약 60세션 | 장비 확보 시 G29 보정과 안전한 기본 힘 출력, 권리 확인된 실내·최소 오디오와 설정, 반복 패키지 주행으로 MVP 재심. 부족한 증거는 차단 상태 유지 |

Windows가 늦으면 오프라인 복구·보정 오류·시험 격리를 진행한다. 장기적으로 교차로 면과 좌표 오차 검사를 소구역에서 검증한 뒤 구역 로드·해제, 공간 인덱스, 차로 그래프, 인접 도시로 확대한다. 교통·내비·날씨·미션·VR·멀티플레이·Google 직접 키·전면 재작성은 보류한다. 미사용 RawInput은 백엔드 선정 뒤 제거 여부를 검토한다.

## PO 결정과 수정 제안

PO는 트랙 체감, 실제 지도 시야 수용, Windows·G29 접근 가능 시점, [MVP 범위](DECISION_LOG.md), 실내 에셋 예산과 외부 공개 의사를 정한다. 기기 교체와 서비스 지출은 제안하지 않는다. [위험 관리](RISK_REGISTER.md)를 참조한다.

**기존 파일 수정 제안만 기록했다.**

- `SESSION_HANDOFF.md:12-17,30-33,127-128`의 결산 커밋·미커밋 문구를 정렬하고 도로 스크립트는 `Scripts/Data/build_roads.py:483-490`의 하위 명령과 외부 호출 조건을 명시한다.
- `TECH_DEBT.md:127-130`의 평면 변환 설명과 신규 시험 제안을 정정한다. `Source/WorldDrive/Private/Tests/RoadDrivingTests.cpp:38-53`에 타일 없는 Cesium 지오레퍼런스 시험이 이미 있다. 빠진 것은 실제 시작·이탈·이동 중 스트리밍 경로다.
- `TASKS.md:70,77,114`, `CLAUDE.md:40`은 오프라인 월드와 전체 시험의 외부 호출을 구분하고 차로의 과거 화면 관찰과 사람 주행 미검증을 구별한다. `KNOWN_ISSUES.md:13`의 장치 백엔드는 M-02다.
- `README.md:17-19`, `ROADMAP.md:19-29,43-48,136-146`, `BUILD_WINDOWS.md:56-59,74`, `SESSION_HANDOFF.md:33-42`의 반복 수치를 원본 링크로 교체한다. Cesium 미설치 시 도로 기능 시험도 생략됨을 명시한다.
- `PROJECT_STATUS.md:135-156,359-360`의 주관적 완료율과 MVP 정의 차이를 정리한다. `ROADMAP.md:11,59,122`의 새 기능 금지와 Mac 선행 구현 허용 범위를 일치시킨다. `ARCHITECTURE.md:176-195`의 출력 흐름에 미착수 표시를 붙인다.
