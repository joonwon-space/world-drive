# WORLD DRIVE · CTO 보고

최신 판정은 [WD-001 검토 결과](#wd-001-검토-결과)를 참조한다.

## 최초 인수 보고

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

## WD-001 검토 결과

2026-12-22 · `review/WD-001` · `7cce722..9f0f111` · **수정 필요**. [독립 리뷰](CODE_REVIEW.md#wd-001-1차-독립-리뷰) 및 [실행 증거](DEVELOPMENT_RESULTS.md#e-02--wd-001-독립-대조--2026-12-22-kst). 현재 수치는 [PROJECT_STATUS](../../PROJECT_STATUS.md#L7-L15)에 둔다.

- **확인한 개선**. 강제 오프라인에서 자격 읽기 전에 반환한다. 구현자와 창구의 Mac 기본 실행에서 시험별 결과가 일치했다. 기본 필터에 통합 시험이 없고 전체 로그에서 지도 요청·자격 출력 흔적을 찾지 못했다. 헤드리스 캡처 본문은 생략됐다.
- **승인 보류 사유**. 예상 로그가 인증 코드 불일치 오류까지 흡수할 수 있고 광범위 시험 선택 시 외부 요청을 막는 조건이 없다. 요청 경계와 실행 종료까지의 감시 증거가 부족하다. [재제출](DEVELOPMENT_ORDERS.md#wd-001-재제출-지시)을 먼저 진행한다.
- **PO 통지**. 구현자는 차단 설정 확인 중 Cesium API 루트와 example.com에 접속했다고 신고했다. 외부 호출 금지 위반이다. 실자격 전송이나 비용 발생은 확인되지 않았다. 창구의 독립 실행은 공유 경로와 일반 네트워크 환경을 사용해 보조 증거로만 인정한다. 앞으로 양쪽 모두 차단된 격리 사본을 사용한다.
- **다음 순서**. CR-01 도구 보류 유지. WD-001 재심 뒤 [WD-002](DEVELOPMENT_ORDERS.md#wd-002)로 캡처 보존부터 검증한다. 맵 보호는 분리한다. 지도 재개 전 CR-24의 무응답 대체를 별도 검증한다. 자동화 성공으로 운전 체감·Windows·G29·릴리스를 승인하지 않는다.
- **결정 대기**. 현 수정에는 신규 서비스나 지출 승인이 필요 없다. PO에게는 우선 오프라인 트랙 평가 일정, Windows PC·G29 사용 가능 시점과 GPU 사양을 요청한다. 실제 지도 통합 시험의 외부 사용 여부는 별도 결정이다. 승인 전 접속 보류. 기존 지도 품질 수용·MVP 범위도 미확정이다.

### WD-001 문서 정정안

이번 CTO 검토에서 루트 문서는 수정하지 않았다. 아래 위치는 `9f0f111` 기준이다.

- `TASKS.md:12,74`, `SESSION_HANDOFF.md:6-13`, `CHANGELOG.md:7-13`, `PROJECT_STATUS.md:12-13`은 다음 개발 세션에서 실제 상태로 맞춘다. ‘항상 오프라인’과 요청 부재 단정은 필터별 관측 범위로 좁힌다. 기존 결산과 이번 제출을 구분하고 본문 생략을 표시한다. `CHANGELOG.md`와 재제출 기록의 시험 개수·측정값은 원본 링크로 대체한다. 이전 제출은 이력으로 보존한다.
- `CLAUDE.md:7-18,48,53`은 역할과 분리 커밋·기본 필터 규칙을 유지한다. PO 확정 사항과 CTO 운영 결정을 구분한다. 실접속 검사에는 별도 승인과 명시적 허용 조건이 필요하다. `HANDOFF.md:94-95`는 로컬 리뷰 커밋과 병합·푸시 권한을 구분한다. `SESSION_HANDOFF.md`의 과거 자동 푸시 예시는 현재 허가로 쓰지 않는다.
- `README.md:17,42`에는 기본 회귀와 별도 통합 실행을 구분한다. `BUILD_WINDOWS.md:58,74`는 수량 비교만으로 통과 처리하지 않는다. Cesium이 없으면 GeoreferenceOrigin과 OceanAveSurfaceAndDrive가 생략되며 합성 LoadFailureHandling은 남는다. Windows는 미검증이다.
- `KNOWN_ISSUES.md:25,46-47`에서 KI-15는 콜백 미수신 관측과 게임 영향 추정을 나눈다. 예상 로그는 정규식 외에도 단정 실패와 중첩될 수 있다. `TECH_DEBT.md:128-131`의 타일 없는 지오레퍼런스 정정은 타당하다. 명시적 통합 시험도 외부 요청 경로에 포함한다.

## CTO 이관 보고 · 2026-12-22 · Fable 5.2

위 보고는 Codex 가 CTO 였을 때의 것이다. 이관 결과의 요약은 [CTO_HANDOFF](CTO_HANDOFF.md#cto-이관-인수-결과--2026-12-22--fable-52), 결정은 [D-09~D-14](DECISION_LOG.md#새-결정), 첫 협의는 [CONSULT-001](TECHNICAL_CONSULTATIONS.md#consult-001).

- **직전 CTO 의 판단 재평가**: 엔진 유지·표시/주행 분리·격리 검증·리뷰 브랜치는 유지. 바꾼 것은 세 가지 — CR-01 등급(P0 → P1, 보류는 유지), WD-001 재제출의 감시 범위(전 구간 감시 인프라 → 접근 경계 2곳 + 위반 표식), 작업 순서(테스트 인프라 → 제품 병목).
- **WD-001**: CHANGES REQUESTED 유지. 구현자가 현 CTO 와 같아 판정을 뒤집지 않았다. 재제출 설계는 자문과 협의해 B+ 로 정했다. 내 원안에는 통합 시험과 PIE 를 막는 결함이 있었고 자문이 찾아냈다.
- **PO 에게 필요한 것**: ① 테스트 트랙·Ocean Ave 직접 주행(S-01) ② Windows PC·G29 사용 가능 시점과 그래픽카드 모델 ③ 미커밋 문서의 커밋 여부, 그리고 앞으로 승인된 작업을 CTO 재량으로 커밋·푸시해도 되는지.
