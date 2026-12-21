# 다음 Codex CTO 세션 인계

프로젝트 종료까지 [AGENTS.md](../../AGENTS.md)의 CTO 역할을 매번 문서에서 다시 인수한다. `codex exec` 호출 사이에 대화 기억이나 상주 실행은 없다. 이 문서가 다음 검토의 출발점이며 Claude Code의 마지막 개발 기록은 [SESSION_HANDOFF](../../SESSION_HANDOFF.md)에 둔다.

## 2026-12-22 · 첫 감사

- 검토한 게임 기준은 `main`의 `4cc6899ffa827ae274f2a5ae849a4774c5756f07`이다. 시작 시 로컬 `origin/main` 동일, 원격 서버 최신 상태 미확인. 문서만 추가했다. Git 커밋·푸시와 게임 수정은 하지 않았다.
- [판정](CODE_REVIEW.md)은 CHANGES REQUESTED. [증거 E-01](DEVELOPMENT_RESULTS.md)은 창구 세션의 Mac 결과다. Windows·G29·사람 주행·성능은 미검증이다.
- 공유 사본의 캡처·맵 생성 도구는 CR-01 해결까지 보류한다. 기존 전체 테스트도 지도 요청 경로가 있다. 다음 지시 [WD-001](DEVELOPMENT_ORDERS.md)은 READY이며 구현·전달·결과 제출은 확인되지 않았다.
- [PO 보고](CTO_REPORT.md)의 순서와 [결정 대기](DECISION_LOG.md)를 확인한다. PO 트랙 피드백, Windows PC와 G29 사용 가능 시점, 지도 화면 수용 여부, MVP 범위가 중요하다.

## 재개와 종료

기준 문서를 읽고 Git 상태와 HEAD 차이를 먼저 확인한다. 미커밋·미추적 파일과 다른 세션 작업을 구분한다. 결과가 있으면 기준 대비 실제 변경과 증거를 대조해 [품질 기준](QUALITY_GATE.md)으로 재심한다. 결과가 없으면 지시 상태와 선행 조건을 보고하고 현재 요청 범위만 수행한다. 이번 감사의 한시적 제한이나 과거 세션의 자동 실행·푸시 문구를 새 허가로 해석하지 않는다.

종료 시 검토 기준, 지시·결과·판정 링크, 미검증, PO 결정과 다음 작업을 갱신한다. 지시서 작성, 다른 세션의 수신, 실제 실행을 구분한다.

**시작 프롬프트**

> AGENTS.md와 docs/management/CTO_HANDOFF.md를 읽고 WORLD DRIVE CTO 역할을 이어가 줘. 현재 Git 상태와 최신 지시·결과를 대조해 변경분을 독립 리뷰하고 다음 우선순위를 보고해 줘.
