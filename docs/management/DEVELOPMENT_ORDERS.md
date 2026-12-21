# Claude Code 개발 지시

[ROADMAP](../../ROADMAP.md)과 [TASKS](../../TASKS.md)의 작업을 실제로 맡길 때만 아래 형식으로 추가한다. 상태는 이 문서에서 관리한다. READY는 지시 준비를 뜻하며 별도 세션을 실행하거나 외부 사용을 승인했다는 뜻이 아니다.

BACKLOG → READY → IN_PROGRESS → REVIEW_REQUIRED → APPROVED → DONE. 구현자가 [결과](DEVELOPMENT_RESULTS.md)를 제출하면 Codex가 [리뷰](CODE_REVIEW.md)한다. 반려 시 CHANGES_REQUESTED → IN_PROGRESS로 돌아간다. 필요한 선행 조건이 충족되지 않으면 BLOCKED로 사유를 남기고 해소 후 이전 단계로 복귀한다. 조건부 승인은 조건 해소 전까지 REVIEW_REQUIRED에 둔다. 독립 승인 및 기준 문서 반영 후 DONE 처리한다.

## WD-001

| 항목 | 지시 |
|---|---|
| 작업명 | 기본 자동화에서 지도 서비스 요청 및 실제 자격 접근 분리 |
| 우선순위 | P1 · CR-02. CR-01 도구 사용 보류 상태에서 먼저 진행 |
| 작업 상태 | REVIEW_REQUIRED · 2026-12-22 Claude Code 가 [결과](DEVELOPMENT_RESULTS.md#wd-001--1차-제출--2026-12-22-kst) 제출, Codex 독립 리뷰 대기 (READY → IN_PROGRESS → REVIEW_REQUIRED). 리뷰 대상: 로컬 브랜치 `review/WD-001`, 구현 커밋 `bf6676d` |
| 기준 Git 커밋 | `4cc6899ffa827ae274f2a5ae849a4774c5756f07`. 착수 시 현재 HEAD와 차이를 확인하고 관련 변경은 재검토 |
| 작업 목적 | 외부 계정이나 네트워크에 의존하지 않는 주행 회귀 검사 확보 |
| 현재 문제점 | 트랙을 강제해도 GameMode가 자격을 읽고 무효 자격 테스트가 별도 타일 요청을 시작한다. 인증 거부와 네트워크 오류도 구분되지 않는다 |
| 작업 범위 | 강제 오프라인 분기와 기본 시험 격리, 별도 통합 시험 선택, 오프라인 회귀 증거 제출 |
| 수정 대상 파일 | `Source/WorldDrive/Private/WorldDriveGameMode.cpp`, `Source/WorldDriveWorld/Private/Tests/CesiumWorldTests.cpp`, `Source/WorldDriveWorld/Private/Tests/WorldSourceSelectionTests.cpp`. 필요 시 `Source/WorldDriveWorld/Private/WorldSourceSelection.cpp`, `Source/WorldDriveWorld/Private/WorldDriveCesiumWorld.cpp`와 대응 헤더. 결과 기록과 허용된 관련 문서 |
| 기술적 요구사항 | 강제 오프라인이면 Load 호출 전 분기하고 자격 일부도 출력하지 않는다. 무효 자격 통합 시험은 기본 WorldDrive 필터에서 제외하고 별도 명시적 선택으로만 요청한다. 통합 시험에서는 기대 인증 오류를 명시적으로 검증한다. 기본 검사에는 합성 실패 이벤트로 오류 전달·가림·중복 방지 회귀를 유지한다 |
| 변경 금지 범위 | 정상 자동 월드 선택, 도로·차량·입력·물리, 강제 오프라인 옵션 의미, 엔진·플러그인, 비밀 파일, 맵·캡처 원본. 네트워크·실자격 사용 및 유료 호출 금지 |
| 구현 시 주의사항 | 테스트를 삭제하거나 경고 성공으로 대체하지 않는다. 가짜 응답은 테스트에만 둔다. 별도 시험 이름도 기본 필터와 겹치지 않는지 확인한다. 기존 월드 실접속 검사는 외부 사용 승인 전까지 미검증으로 남긴다 |
| 완료 기준 | 기본 실행에서 프로젝트의 지도 요청과 자격 접근이 없음을 호출 감시 또는 테스트 대역으로 입증하고, 필터별 발견 목록·실행 결과를 대조한다. 정상 선택 순서와 실패 대체 옵션 유지. 독립 리뷰를 요청한다 |
| 필수 테스트 | 합성 입력으로 강제 오프라인·자격 부재·우선순위·플러그인 부재·인증 실패와 연결 실패 구분. 정적 경로 확인 후 격리 사본에서 외부 통신 차단 상태로 Mac 에디터 빌드와 기본 전체 자동화. 기존 도로·트랙·가짜 휠 회귀, 생략·경고 기록. Windows와 실제 서비스는 별도 판정 |
| 성능 기준 | 정상 주행 Tick에 분기·할당·폴링을 추가하지 않는다. 오프라인 기동이 서비스 응답을 기다리지 않아야 한다 |
| 선행 작업 | 다음 구현 세션에 허용된 경로와 병행 작업을 확인한다. 이전 실행 결과 보존, 외부 통신 차단 및 실제 자격 없는 검증 환경 확보. CR-01의 생성 도구는 사용하지 않는다 |
| 예상 작업량 | 구현과 오프라인 검증에 반나절~하루 예상. 개발 Mac과 기존 차량·플러그인 사용 가능 가정. 승인 대기와 실서비스 검증은 제외 |

제출할 때 WD-001 기준·결과 diff, 변경 파일, 실행 명령, 건너뛴 시험과 미검증을 기록한다. 별도 후속 지시 전에는 캡처·맵 도구 수정이나 Windows 작업을 함께 진행하지 않는다.
