# 기술 협의 기록 (CTO ↔ GPT Astra 6.3)

CTO(Fable 5.2)가 Codex(GPT Astra 6.3)에 독립 검토를 요청한 기록이다. 절차와 호출 방법은 [CLAUDE.md](../../CLAUDE.md) "GPT Astra 6.3 협의". 결정은 [DECISION_LOG](DECISION_LOG.md)에 연결한다.

상태: `CONSULTATION_REQUESTED` · `CONSULTATION_COMPLETED` · `CONSULTATION_UNAVAILABLE` · `VALIDATION_REQUIRED` · `DECIDED`
실제로 호출하지 못한 협의는 완료로 적지 않는다. 다른 모델을 GPT Astra 6.3 으로 취급하지 않는다.

| ID | 일자 | 주제 | 상태 | 결정 |
|---|---|---|---|---|
| [CONSULT-001](#consult-001) | 2026-12-22 | WD-001 재제출 범위(지도 서비스 접근 격리 설계), CR-01 등급, 우선순위 재조정, 이해 충돌 정책 | DECIDED · 구현·검증 완료(WD-001) | D-09 ~ D-13 |
| CONSULT-002 | 2026-12-22 | 스로틀 연동 변속 설계, 시작 차로 단면 모델 | 변속: DECIDED(구현 중, WD-006) · 차로: VALIDATION_REQUIRED | 아래 요약 |
| CONSULT-003 | 2026-12-22 | WD-001 2차 제출 독립 리뷰 | CONSULTATION_COMPLETED → CHANGES REQUESTED, 반영함 | CODE_REVIEW |
| CONSULT-004 | 2026-12-22 | WD-001 3차 제출 재심 | CONSULTATION_COMPLETED → APPROVE | CODE_REVIEW |

| CONSULT-005 | 2026-12-22 | WD-006 변속 독립 리뷰 | CHANGES REQUESTED(P1: 정지 판정이 공중·뒤로 밀림에서 1단 강제), 반영함 | CODE_REVIEW |
| CONSULT-006 | 2026-12-22 | WD-006 재심 | APPROVE WITH CONDITIONS, 조건 반영 | CODE_REVIEW |

| CONSULT-007 | 2026-12-22 | WD-007 차량 소리 독립 리뷰 | APPROVE WITH CONDITIONS, 조건 반영 | CODE_REVIEW |
| CONSULT-008 | 2026-12-22 | WD-009 도로 이탈 복귀 설계 (GPT Astra 6.3) | A안 수정 채택: 면 기준 판정, 실제 충돌면 트레이스로 지지 확인, 일방통행 역전 반대 → 수용 | DEVELOPMENT_RESULTS |
| CONSULT-009 | 2026-12-22 | WD-009 독립 리뷰 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토** | APPROVE WITH CONDITIONS, 필수 4건 반영 | CODE_REVIEW |
| CONSULT-010 | 2026-12-22 | WD-008 드라이브 루트 독립 리뷰 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토** | APPROVE WITH CONDITIONS, 필수 수정 반영 | CODE_REVIEW |
| CONSULT-011 | 2026-12-22 | WD-002 캡처·맵 도구 독립 리뷰 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토** | APPROVE WITH CONDITIONS(P1: 실제 지도 캡처가 로드 실패를 성공으로 보고), 반영 | CODE_REVIEW |
| CONSULT-012 | 2026-12-22 | WD-010 루트 화면 캡처 독립 리뷰 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토** | APPROVE WITH CONDITIONS(P2: 시험 순서 의존, 기본 폴더 재사용), 반영·1건 위험 수용 | CODE_REVIEW |
| CONSULT-013 | 2026-12-22 | WD-011 일시정지 독립 리뷰 + 재심 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: 누른 채 풀면 단발 명령 실행 / 화면 불일치) → 반영 → 재심 APPROVE WITH CONDITIONS(P2 3건) → 모두 반영. CTO 의 "같은 프레임" 판단이 틀렸음을 자문이 엔진 코드로 지적, 음성 확인으로 재현 | CODE_REVIEW |
| CONSULT-014 | 2026-12-22 | WD-004 Windows 첫 실행 준비 독립 리뷰 + 재심 3회 — GPT Astra 6.3 (Codex) | **P0: 패키징 시 `Config/Secrets.ini` 가 패키지에 포함됨**(엔진 스테이징 코드로 확인) → 금지 목록 + 패키징 전후 검사. P1 다수(음수 종료 코드, 예전 산출물로 통과, 기대 목록 축소, 값 가림 누락, CTO 수정이 만든 경로 비교 오류) → 반영. 마지막 1건은 권고대로 반영 후 승인 | CODE_REVIEW |
| CONSULT-015 | 2026-12-22 | WD-013 Mac 패키징 점검 독립 리뷰 + 재심 — GPT Astra 6.3 (Codex) | P0: 사본 경로가 임의 폴더면 `rsync --delete`·`rm -rf` 로 데이터 손실 / 복사 뒤 심볼릭 링크. P1: 검사 오류를 통과로 봄, 예전 산출물, 실행 잠금 없음. → 반영. 패키지 게임을 샌드박스 밖에서 돌리는 것에 대한 지적 → 네트워크 권한 없는 앱 샌드박스로 재서명해 해결. "실행마다 새 사본" 권고는 비용 때문에 받지 않음(재심에서 자문 동의) | CODE_REVIEW |
| CONSULT-016 | 2026-12-22 | WD-005 설계 협의 (연결 실패 시 대체, B 범주) — GPT Astra 6.3 (Codex) | 안 A(CesiumWorld 안 시작 감시) 수정 채택. 자문: 루트 도착만으로 끝내지 말고 첫 타일 표시까지 감시하라 → **CTO 기각**(오프라인 검증 불가, 오대체 위험), 잔여 위험으로 CR-24 유지. 실제 시간·일시정지 제외·별도 실패 종류는 채택. **DECIDED + VALIDATION_REQUIRED** | DEVELOPMENT_RESULTS WD-005 |
| CONSULT-017 | 2026-12-22 | WD-005 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: 일시정지 시간 합산 / 감시가 Cesium 보다 먼저 틱) → 반영 → 재심 APPROVE(WD-005 한정). 기본 꺼짐·CR-24 유지에 동의 | CODE_REVIEW |
| CONSULT-018 | 2026-12-22 | WD-015 설계 협의 (차량 값 데이터화, B 범주) — GPT Astra 6.3 (Codex) | 안 B(Config UObject) 조건부 권고. CTO 초안에서 바꾼 것: 개별 항목 복구 → **전체 기본값 복구**, "PhysicsBaseline 통과" → **변경 전후 CSV 직접 비교**, 휠 값은 CDO 생성자에서. 전부 채택 | DEVELOPMENT_RESULTS WD-015 |
| CONSULT-019 | 2026-12-22 | WD-015 독립 코드 리뷰 + 재심 2회 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: Chaos 정수 변환 범위 / 계산을 멈추는 극단값 / 잘못된 글자가 전체 복구 우회) → 재심 CHANGES_REQUESTED(P1: 검증 표본이 Chaos 표본과 달라 토크 0 커브 통과) → 2차 재심 APPROVE. 패키지·Windows 검증은 부채로 합의 | CODE_REVIEW |
| CONSULT-020 | 2026-12-22 | WD-016 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: URL 옵션 글자가 안내 문구로 노출) → 세 자리 상태 코드만 다시 써서 넣도록 수정 → 재심 APPROVE | CODE_REVIEW |
| CONSULT-021 | 2026-12-22 | WD-017 독립 리뷰 + 재심 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: 패키징 점검 5단계가 시험 미완료를 통과로 봄) → 공용 판정 도구로 교체 → 재심 APPROVE | CODE_REVIEW |
| CONSULT-022 | 2026-12-22 | WD-019 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex) | 1차 CHANGES_REQUESTED(P1: 쓰기 실패 뒤 널 참조 / 월드 재진입 시 기록 유실 / 바퀴 상태 배열 범위) → 반영 → 재심 APPROVE. 기록이 Google 타일 추출에 해당하지 않는다는 판단 | CODE_REVIEW |
| CONSULT-023 | 2026-12-22 | WD-020 독립 코드 리뷰 + 재심 3회 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-023/` | 1차 CHANGES_REQUESTED(P1: 단계 출력 병합 실패를 무시해도 PASS 가능) → 재심 CHANGES_REQUESTED(P1: 표식이 있어도 하위 배치 실행·병합을 보장 못 함) → 2차 재심 CHANGES_REQUESTED(P1: 사라진 보고서가 다시 만들어져 PASS 가능) → 3차 재심 **APPROVE**. 모두 반영. CTO 가 받아들인 것: 리디렉션 종료 코드를 믿지 않는 설계(실제 Windows 에서 확인됨), fast-math 게임 타깃에서의 무한대 시험 보강. 남긴 것 P2-06·P3-04 | DECIDED · CODE_REVIEW |
| CONSULT-024 | 2026-12-23 | 패키지된 게임에서 Cesium 플러그인이 꺼지는 원인과 해법 + WD-023 코드 리뷰 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-024/` | 협의: 원인 확인(installed 엔진의 미리 컴파일된 Projects 모듈 허용 목록 — Mac 링크 산출물로도 뒷받침), **A 필수화 권고**(CTO 초기 판단과 같음), D(Target.cs)는 UBT 가 거부하므로 기각, 패키지 등록 시험을 필수 조건으로. PoC 로 A 가 동작함을 먼저 확인. 리뷰: **APPROVE**, P2 3·P3 2 | DECIDED — Cesium 은 필수 플러그인 · CODE_REVIEW |
| CONSULT-025 | 2026-12-23 | WD-024 독립 코드 리뷰 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-025/` | **APPROVE**, P2 3·P3 2. CTO 의 원인 설명을 정정: 벽에 붙잡힌 것이 분명한 구간은 약 50 → 29 km/h 이고 그 앞은 급조향이 섞였다, 남은 속도 차이의 원인은 미규명. BeginPlay 적용 + 물리 상태 재생성은 엔진 소스로 타당 확인 | DECIDED · CODE_REVIEW |
| CONSULT-026 | 2026-12-23 | PO 첫 주행 기록의 변속 왕복(2분에 18회 변속, 3초 안 왕복 7회) — 원인과 해법. GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-026/` (`shift-trace.txt`) | CTO 초기 판단(액셀을 뗀 직후의 올림 지연을 넣자)을 **보류로 바꿨다**. 자문의 지적: ① 변속용 스로틀은 이미 평활화돼 있다 — 없는 것은 "가속 중 잠깐 뗀 것" 과 "정속으로 바꾼 것" 을 가르는 상태다 ② 왕복 7회 중 lift-off 로 설명되는 것은 일부이고 2회는 풀 액셀 유지 중 차속 급감(방호벽 수정 전 기록), 1회는 급감속이다 — "왕복 0회" 를 목표로 삼으면 안 된다 ③ PO 는 이 구간에 표시를 남기지 않았고 느낌을 말한 적도 없다(운전한 증거 ≠ 불편하다는 증거) ④ 기본 켜짐은 `PhysicsBaseline` 의 타력 감속 수치를 바꾼다. | **VALIDATION_REQUIRED** — 기본 변속 동작은 바꾸지 않는다. WD-024 적용본으로 PO 가 다시 달린 뒤 변속 느낌을 듣는다. 그 뒤 필요하면 "올린 단에서 다시 밟으면 곧바로 내려올 조건일 때만 올림을 미루는" 방식(B2)을 기본 꺼짐으로 준비해 비교 주행. 다단 킥다운·조향 연동·필터 강화는 하지 않는다 |
| CONSULT-027 | 2026-12-23 | WD-025 독립 코드 리뷰 + 재심 2회 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-027/` | 1차·재심 CHANGES_REQUESTED → 2차 재심 **APPROVE**. 자문이 잡은 것: 원본 체크아웃에 남은 표시 파일을 에디터가 읽어 옛 빌드 번호를 보여 줌, Mac 패키징 사본의 새 쓰기 경로가 링크 검사에서 빠짐, Windows 의 한 줄 대조(`findstr /X`)는 파일 전체 대조가 아님, 기존 파일을 묻지 않고 지움, 상태 조회 실패를 깨끗함으로 읽음, `FString ==` 는 대소문자를 가리지 않음. CTO 결정: 생성·확인·삭제를 공용 Python 도구로 옮김 | DECIDED · CODE_REVIEW |
| CONSULT-028 | 2026-12-23 | WD-026 독립 코드 리뷰 + 재심 2회 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-028/` | 1차·재심 CHANGES_REQUESTED → 2차 재심 **APPROVE**. 자문이 잡은 것: 엔진의 `IFileManager::Move` 는 목적지를 먼저 지우고 최대 5초 재시도한다(엔진 소스로 확인), 저속으로 굴러간 뒤 가속하면 일부 구간만 잰 시간이 전체 기록이 된다, 교체 실패 경로의 시험이 없다, 출발 구역 20 m 는 너무 넓다, 근소한 새 기록의 판정과 표시가 어긋난다. CTO 가 정정받은 것: "0.3 m 도 실측" 이라고 적었으나 그 값은 시험이 넣은 입력이었다(실측은 0.1 m) | DECIDED · CODE_REVIEW |
| CONSULT-029 | 2026-12-23 | WD-028 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-029/` | 1차 CHANGES_REQUESTED → 재심 **APPROVE**. 자문이 잡은 것: 바퀴는 섰지만 네 바퀴 모두 림이 안쪽을 봤다(엔진 원본 템플릿 BP 의 상대 회전을 에셋에서 읽어 대조). CTO 가 캡처를 보고 "정상" 이라 한 판단이 틀렸다. 반영: 좌우 장착 방향, 부호 검사. 남김(WD-029): 캡처 뷰 타깃 검사, 동적 시험, 휠 메시·본 누락 진단 | DECIDED |
| CONSULT-030 | 2026-12-23 | WD-030 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-030/` | 1차 CHANGES_REQUESTED(P1 1건) → 재심 **APPROVE**. 자문이 잡은 것: 이 PC 의 도로 데이터·주행면 준비 실패(HTTP 0)도 "지도 서버에서 불러오지 못함" 으로 표시됐다 → 원인을 단정하지 않는 문구와 회귀 시험. 비밀 값이 HUD 로 가는 경로는 없음을 확인. 남김(P2, TD-32): 휠 연결과 활성 입력 구분, 긴 기어 문구의 폭 | DECIDED |
| CONSULT-031 | 2026-12-23 | WD-032 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-031/` | 1차 CHANGES_REQUESTED(P1 2건) → 재심 **APPROVE**. 자문이 잡은 것: ① Windows D3D12 의 Lumen 은 SM6 쿠킹이 필요한데 프로젝트는 SM5 만 쿡한다 → High 의 Lumen 보류 ② 엔진이 구름 샘플 상한을 Min(96×맵 배율, 변수)로 계산해 세 단계가 실제로는 같았다 → 맵 배율 1.0, 변수 34·58·96. 남김(TD-33): 사용자 설정과 품질 단계의 소유권, 성공 로그의 의미, 스카이라이트 아래 반구 색, 맵 프로퍼티 검증, 실제 지도에서의 노출·이중 그림자 | DECIDED |
| CONSULT-032 | 2026-12-23 | WD-035 독립 코드 리뷰 + 재심 3회 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-032/` | CHANGES_REQUESTED ×4 → 제품 코드의 P1 은 3차에서 모두 해소, 4차의 남은 P1(가드 시험이 준비 실패 뒤에도 진행)은 시험 코드 6줄이라 CTO 가 권고대로 고치고 승인(재심 생략 — 근거: 자문이 "시험 코드만으로 끝난다" 고 명시). 자문이 잡은 것: 한 바퀴를 돌지 않고 완주되는 경로 셋(복귀·지름길·역주행), 정지선에서 리셋으로 제동 대체, 시간 0 이 최고 기록이 되는 회귀, `.bak` 단독 이전 누락, 파일 잠금의 플랫폼별 허점(→ `UE::FPlatformSystemWideMutex`), 시험이 사람의 주행 기록기를 끌 수 있음. 구현자 보고의 "차를 움직이기 전에 중단" 이 사실과 달랐던 것도 자문이 코드 순서로 반증. 남김(TD-35) | DECIDED |
| CONSULT-033 | 2026-12-23 | WD-033 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-033/` | 1차 CHANGES_REQUESTED(P1 2건) → 재심 **APPROVE**. 자문이 잡은 것: ① 새 방호벽 겉모습이 충돌과 달랐고(틈 없는 연속 벽, 면이 9 cm 어긋남) 정합 시험이 항상 0 을 내는 무효 시험이었다 → 겉모습을 충돌 큐브에서 만들고 메시 삼각형과 물리 충돌을 선 23,030개로 독립 비교(불일치 0, 최대 1.5 cm) ② 노면 머티리얼 교체 뒤 마찰 불변의 증거가 없었다 → 물리 재질 조회 시험, 기준선 CSV 1,163행 동일. "도착 109.5초" 는 시험끼리 루트 시계를 공유한 탓임을 확인. 남김(TD-34) | DECIDED |
| CONSULT-034 | 2026-12-23 | WD-036 독립 코드 리뷰 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-034/` | **APPROVE**(P0·P1 없음). 차량 물리·충돌·입력 불변을 코드로 확인. 병합 전 증거로 요구한 것 중 확보: 전체 106개 회귀(Mac·Windows 에디터·패키지), Windows 패키지 로그의 "나무 106그루", RX 590 Medium 17.0 ms. 미확보: 나무 에셋이 없는 깨끗한 환경에서의 빌드·쿠킹, 운전석·후진·제동 장면의 독립 검수, Epic 템플릿 나무의 외부 배포 라이선스(미확인) → TD-36 | DECIDED |
| CONSULT-036 | 2026-12-23 | WD-037 독립 코드 리뷰 + 재심 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토**. 증거 `Saved/Evidence/CONSULT-036/` (`fable-review.md`, `fable-review2.md`) | 1차 CHANGES_REQUESTED(P1: Space 로 메뉴를 결정해 풀면 핸드브레이크가 걸림) → 결정 키를 Enter 하나로, 재심 **APPROVE**. 남김: 실제 종료 경로 미실행, 계속하기에서 위로 한 번이면 끝내기(확인 화면 있음) | DECIDED |
| CONSULT-037 | 2026-12-23 | WD-041 독립 코드 리뷰 — **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토**. 증거 `Saved/Evidence/CONSULT-037/fable-review.md` | **APPROVE**(P0·P1 없음). 표식이 물리 바디를 만들지 않음을 엔진 소스로 확인, 표식 잔류·중복 경로 없음. 남김(P2): 표식 재사용 시 위치 비교, 결과 판과 위 안내 묶음의 겹침을 시험으로 받칠 것, 가까이 선 결과 캡처 | DECIDED |
| CONSULT-038 | 2026-12-23 | WD-040 독립 코드 리뷰 + 재심 — GPT Astra 6.3 (Codex, 한도 복구 뒤). 증거 `Saved/Evidence/CONSULT-038/` | 1차 CHANGES_REQUESTED(P1 2건) → 재심 **APPROVE**. 자문이 잡은 것: ① 새 에셋 12개를 생성자에서 동기 로드(꺼진 장식·실제 지도에서도 로드되고 루트에 고정) → `Build()` 이후 필요한 것만 로드, 쿠킹 대상 명시 ② Low(타이어 0)에서 정상 동작이 시험 실패 → 만든 순간의 설정을 기록해 시험이 따르게. pak 목록에 에셋 경로가 안 보인 것은 IoStore(.utoc/.ucas)라서임을 확인. 남김(TD-38) | DECIDED |
| CONSULT-039 | 2026-12-23 | 도로망 2단계(런타임 주행면·교차로) 설계 협의 — GPT Astra 6.3 (Codex). 증거 `Saved/Evidence/CONSULT-039/` | 조건부 찬성. 권고: 일반 도로 띠 + 국소 교차로 삼각망을 오프라인에서 공유 정점 삼각망으로(겹침 0), 경사 평면 + 좌우 경계 Hermite 전이, 기하 기반 군집, 복귀 로직 동시 수정, v1 기본 유지. 반론 셋: 최적 평면만으로는 턱이 남는다 / 교차로 36곳만의 문제가 아니다(급한 차수 2 이음점) / 충돌면만 바꾸면 복귀 판정이 다른 도로를 본다. CTO 가 받아들임 → D-16. 알고리즘의 전체 데이터 성공 여부는 미검증(설계 자문) | DECIDED |
| CONSULT-040 | 2026-12-23 | WD-043 출처 표시 배치·정지선 코드 리뷰 — GPT Astra 6.3 (3회). 증거 `Saved/Evidence/CONSULT-040/` | 1차 CHANGES_REQUESTED(CR-043-01) → 2차 CHANGES_REQUESTED(CR-043-02) → 3차 APPROVE. 크레딧 실제 사각형은 플러그인 위젯에서 읽을 수 있다는 지적(구현자의 "잴 수 없다" 반박) → TD-39 로 추적 | DECIDED |
| CONSULT-041 | 2026-12-23 | WD-046 새 주행면 런타임 코드 리뷰 — GPT Astra 6.3 (4회). 증거 `Saved/Evidence/CONSULT-041/` | CHANGES_REQUESTED ×3(P1 5 → 3 → 2) → APPROVE. 잡은 것: 격자 색인 넘침, 로더 검증, 최초 배치·재스폰이 검증된 자세를 우회, 수동 리셋이 복귀 안전 조건 우회, 복귀 후보의 방향·진행 가능 거리, JSON 파싱 전 자원 제한, 흡수 엣지 무결성, 도달성 예산 | DECIDED |
| CONSULT-042 | 2026-12-23 | WD-045 전체 주행면 생성기 리뷰와 높이 모델 선택 — GPT Astra 6.3 (2회). 증거 `Saved/Evidence/CONSULT-042/` | 1차 CHANGES_REQUESTED(P1 셋) → 2차 APPROVE. 자문은 횡단 기울기 상한 3% 유지 + WD-047 에서 비교를 권고. **CTO 는 불일치 결정**: UE 실측에서 3% 는 주행 시험 한계를 넘고(25.5 > 22.5 cm/s) 흔들림이 상한에 비례해 1% 로 정함(D-18). 3% 의 DEM 충실도를 되찾는 길(전이 뒤틀림 줄이기)은 WD-047 로 | DECIDED |
| CONSULT-043 | 2026-12-23 | WD-049 실제 지도 화면 프리셋·실행 스크립트 리뷰 — GPT Astra 6.3 (3회). 증거 `Saved/Evidence/CONSULT-043/` | CHANGES_REQUESTED ×2 → APPROVE. 조명 프리셋의 적용·복원 구조는 타당. 스크립트 쪽 P1: 구형 패키지에 토큰 전달, 로그 공유 안내, 실패 종료 코드, 검사 fail-open | DECIDED |
| CONSULT-044 | 2026-12-23~24 | WD-048 도로망 위 안내·한 바퀴 과제 리뷰 — 1차 GPT Astra 6.3, 2차 **Fable 5.2 독립 검토**(CEO 지시로 GPT 호출 중단). 증거 `Saved/Evidence/CONSULT-044/` | CHANGES_REQUESTED(P1 넷 + Windows 시험 실패) → APPROVE | DECIDED |
| CONSULT-045 | 2026-12-24 | WD-047 통합 검증 리뷰 — **Fable 5.2 독립 검토**(1차: Codex 한도로 대체, 2차: CEO 지시로 GPT 호출 중단). 증거 `Saved/Evidence/CONSULT-045/` | CHANGES_REQUESTED → APPROVE. 물리 우회 없음, 수치는 증거와 일치. 폭 계단·갈림의 바깥 차로 낙하는 기본 전환을 막는 결함(WD-050). D-18 유지·전이 30 m 보류에 동의 | DECIDED |
| CONSULT-046 | 2026-12-24 | WD-051 실제 지도 화면 2차 리뷰 — **Fable 5.2 독립 검토**. 증거 `Saved/Evidence/CONSULT-046/` | APPROVE(P0·P1 없음). 연습 코스 불변·복원 구조 확인, P2 다섯(Sweep 비용, unlit 타일 가정, 데칼 깊이 대칭 등). 화면 효과는 실제 지도 세션으로 확인하라는 조건 → 수행 | DECIDED |
| CONSULT-047 | 2026-12-24 | WD-050 주행면 "차로 이음"·UE 시험 고정값 변경 리뷰 — **Fable 5.2 독립 검토**. 증거 `Saved/Evidence/CONSULT-047/` | APPROVE. 기준 완화 없음. 기본 전환 전 조건 셋(갈림의 UE 차로 유지 주행·187 경로 런타임 트레이스, 넓힌 구간의 실제 지도 확인, 30 m 뒤 자리의 차로 확인) | DECIDED |
| CONSULT-048 | 2026-12-24 | WD-052 새 주행면 기본 전환 리뷰 — **Fable 5.2 독립 검토**. 증거 `Saved/Evidence/CONSULT-048/` | APPROVE. 오프라인·격리에서 주행면·지도 요청이 생기지 않음, 조용한 v1 대체 없음, 주행면 준비가 지도 요청보다 앞, 판정은 닫힌 쪽. 조건(패키지·MSVC 실행) 충족 | DECIDED |
| CONSULT-049 | 2026-12-24 | 실제 지도 정합 보정 설계 협의 — **Fable 5.2 독립 자문**. 증거 `Saved/Evidence/CONSULT-049/` | CTO 초기 판단(한쪽만 넓히기, 폭을 줄여 면 재생성)에 반대 — 원인은 폭이 아니라 차로 모델(회전 전용 차로를 교차로 너머까지 유지, 태그 없는 조각의 2차로 기본값, 방향별 차로 수 비대칭을 대칭으로 계산). 충돌면 폭은 유지하고 차로 모델을 분리·정밀화. CTO 가 받아들임 → D-20 | DECIDED |
| CONSULT-050 | 2026-12-24 | WD-054 독립 코드 검토(2회) — **Fable 5.2 독립 검토**. 증거 `Saved/Evidence/CONSULT-050/` | 1차: 차수 2 노드에서 회전 전용 차로를 빼 충돌면이 좁아짐 + 검사·시험이 같은 정의로 바뀌어 못 잡음(수정), 방향 경계 가정의 위험은 바깥 7개보다 1차로 방향 쪽, 두 구현의 결속이 표본뿐(차로 표 전체 대조로). 재심: 해소 확인, 주행면 좌표가 WD-054 전과 같음을 확인, 문서 정정·KI 갱신 요구. 구현자가 물은 두 가지 — (a) 놓는 차로는 실제 지도 검수 뒤 CTO 가 "두 가정의 안쪽 값" 으로, (b) 충돌면 유지 폭은 바깥쪽 유지 | DECIDED |
| CONSULT-051 | 2026-12-24 | WD-056 독립 코드 검토 — **Fable 5.2 독립 검토**. 증거 `Saved/Evidence/CONSULT-051/` | 식 `max(min(b,c), lo, inner+0.5)` 가 원칙(어느 가정에서도 반대 방향 차로가 아님)을 구현함을 손 검산으로 확인, 반례 없음. 구현자가 더한 받침에 동의. 결정문("공통 자리가 없으면 한가운데 가정의 자리")과 구현(M ≥ 2 에서 `lo`)의 차이 지적 → CTO 가 `lo` 채택. 시험 정리 권고는 TD-42 | DECIDED |
| CONSULT-052 | 2026-12-24 | WD-057 독립 코드 검토 — **Opus 5.6 독립 검토**(이 건부터 모델 변경). 증거 `Saved/Evidence/CONSULT-052/` | 세 수정 모두 원인에 맞고 표시에만 닿음을 확인. 남은 모순 하나(체크포인트를 놓친 채 결승 자리에 닿으면 "0 m" 와 "결승선 · 10 m")와 낡은 문서 지적 → TD-41 기록·문서 정정. 120 fps 시험 실패는 변경과 무관하다는 근거 제시 | DECIDED |
| CONSULT-053 | 2026-12-24 | WD-058 독립 코드 검토(2회) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-053/` | 무효 바퀴가 기록·도착으로 새는 경로 없음을 확인. 달리며 시작한 바퀴는 기록 제외를 권고(반대 근거도 제시: 이득 1~2%, 혼자 하는 게임) → 채택. 자동 복귀가 주행 기록에 남지 않는 기존 결함을 발견 | DECIDED |
| CONSULT-054 | 2026-12-24 | WD-059 독립 코드 검토(2회) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-054/` | 과제 전환에서 다른 과제의 키로 기록이 들어갈 경로 없음을 확인. 캡처 판정이 로그의 계획 수로 스스로 맞추던 것, 지도 요청을 쓴 뒤 걸러지는 과제 id, 옛 안내문 지적 → 반영 | DECIDED |
| CONSULT-055 | 2026-12-24 | 루트 그래프 데이터 층 설계 협의 — **Opus 5.6 독립 자문**. 증거 `Saved/Evidence/CONSULT-055/` | CTO 초안(런타임 C++ 탐색을 미리)에 반대: 쓰는 곳이 없고 회전 제한 데이터가 0건(받은 적 없음). 지금은 보류 권고. 탐색에서 걸릴 함정 일곱(유턴을 막으면 오갈 수 있는 범위가 106 → 68 노드 등)을 데이터로 제시. CTO 가 받아들임 → D-21 | DECIDED |
| CONSULT-056 | 2026-12-24 | WD-062(열린 과제)·WD-063(보이지 않는 판) 독립 코드 검토 — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-056/` | 부당한 기록 경로 없음. 도착 뒤 추락 위험 지적 → 반영. WD-063 의 원인·고침을 엔진 소스로 확인, 영향 범위와 "판에 얹혀 복귀가 안 되던" 두 번째 증상을 밝힘 | DECIDED |
| CONSULT-057 | 2026-12-24 | WD-064(실제 지도 조건의 오프라인 시험) 독립 코드 검토 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-057/` | 떼어 낸 함수의 동작 불변, 지도 요청에 닿지 않음, 시험이 공허하게 통과하지 않음을 확인. 중간에 조용히 끝날 수 있는 시험 하나 지적 → 반영 | DECIDED |
| CONSULT-058 | 2026-12-24 | WD-065(막힘 안내) 독립 코드 검토 2회 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-058/` | 오작동 경로 없음. 막힌 사람이 흔히 하는 번갈아 밟기에서 안내가 뜨지 않던 것 지적 → 반영. `touch=` 가 공유 폴더로 나가는 것의 이중 방어 권고 → 반영 | DECIDED |
| CONSULT-059 | 2026-12-24 | 실제 지도에서 차가 떠 보이는 문제(KI-50)의 설계 협의 — **Opus 5.6 독립 자문**. 증거 `Saved/Evidence/CONSULT-059/` | CTO 의 후보 셋(바퀴별 그림자·메시 내리기·접촉 그림자)에 모두 반대: 그림자가 약한 것이 아니라 차가 실제로 1 m 넘게 떠 있고, 그중 약 0.7 m 는 NAD83 높이를 WGS84 로 넘긴 우리 결함이다. CTO 가 공개 계수로 확인(0.68 m) → D-22 | DECIDED (실제 지도 2세션으로 확인) |
| CONSULT-060 | 2026-12-24 | WD-066(수직 기준 보정) 독립 코드 검토 3회 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-060/` | 보정의 부호·크기를 따로 계산해 확인. 비교 캡처의 카메라 결함과 안 보이는 바퀴를 지적 → 둘 다 실제 지도 세션 전에 반영 | DECIDED |
| CONSULT-061 | 2026-12-24 | WD-066 뒤에 남은 높이 틈의 원인 분석 — **Opus 5.6 독립 자문**. 증거 `Saved/Evidence/CONSULT-061/` | 공통 약 0.45 m 는 우리 쪽에서 설명되지 않음 → 받아들이기를 권고. Pico 갈래의 교차로 높이 모델이 표고보다 0.14~0.26 m 높음(우리 결함). CONSULT-059 의 "Colorado 2.5 m" 어림은 틀렸다. CTO 가 덧붙여 확인: Google·Cesium 공개 문서 3쪽에는 타일의 높이 기준·정확도가 없고 FAQ 는 404 — D-22 의 가정은 계속 미확인 | DECIDED (D-23) |
| CONSULT-062 | 2026-12-24 | WD-067(첫 주행의 안내·기록) 독립 코드 검토 2회 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-062/` | 1차 CHANGES_REQUESTED: 놓침이 선 10 m 앞에서 풀려 반대되는 말이 나옴, 교차로 안 끝 경고가 꺼진 채 고정됨 → 둘 다 재현 후 수정(`4a36242`). 재심 APPROVED. 통과·도착·기록 판정은 불변으로 확인. 남은 P3 은 TD-48 | DECIDED |
| CONSULT-063 | 2026-12-25 | WD-068(안내 문구) 독립 코드 검토 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-063/` | 조건부 승인: 끝 경고의 "N m 뒤" 가 놓침 안내의 "뒤로 N m" 와 반대 뜻으로 읽힘 → "N m 앞에서" 로 수정(`751793f`). 판정·기록·끝 경고 조건은 불변으로 확인. 일방통행 끝의 "돌아가세요" 는 유지에 동의. 남은 P3 은 TD-49 | DECIDED |
| CONSULT-064 | 2026-12-25 | WD-070(매끄러운 시작) 독립 코드 검토 — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-064/` | 조건부 승인: 서버가 거절한 실패(429 등)에 "인터넷을 확인하고 다시 켜라" 고 말함, PowerShell 에서도 창이 기다림(문서) → 반영. 토큰 유출·확인 질문 우회·요청 증가·차단기 약화 없음. 재심 승인(`d212bad`). 남은 P3 은 TD-50 | DECIDED |
| CONSULT-065 | 2026-12-25 | WD-069(지도 세밀도 비교 도구)의 독립 검토 — **Opus 5.6 독립 검토** 4회. 증거 `Saved/Evidence/CONSULT-065/` | 1차: 실제 지도를 열지 말 것(해상도 관문 없음, 1초 프레임 하나로 전부 보류, 기준이 새 값에 유리). 2차: "첫 통과" 가 이미 지난 길, 망 장애가 "16 이 낫다" 로 읽힘. 3차: 실제 지도 1회 승인. 4차: 패키지 크래시 수정 승인. 모두 반영 → D-24 | DECIDED |
| CONSULT-066 | 2026-12-25 | WD-071(더 거친 타일로 더 빨리 채우기)의 기준과 도구 — **Opus 5.6 독립 검토** 5회. 증거 `Saved/Evidence/CONSULT-066/` | 1차: 달리기 문턱이 거친 값을 저절로 지게 함, 새 자리 두 곳으로는 우연과 구별 안 됨. 2차: 가까운 자리 조는 앞 차례의 타일 덕을 봄, `cache-before.txt` 가 관문에 걸림. 3차: 조건부 승인(막힘 중단이 너무 예민함). 4차: 승인. 5차: 세션 유효, 기준 1 실패로 16 유지, 병합 가능. 모두 반영 → D-25 | DECIDED |
| CONSULT-067 | 2026-12-26 | WD-072(작은 설정 화면) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-067/` | 1차: 수정 후 승인(P2: 사람이 켠 실행에서 시험을 돌리면 실제 설정 파일에 소리 0 을 쓸 수 있음, 새 패키지마다 설정이 사라짐). 2차: 승인 | **DECIDED** — 저장소가 시험 중 실제 파일 쓰기를 거부. 저장 위치는 WD-073 으로. 반대 의견("패키지에서 다시 읽힌 증거가 없다")은 받아들여, 그 확인 전에는 완료로 적지 않는다 |
| CONSULT-068 | 2026-12-26 | WD-073(설정·최고 기록을 사용자 폴더로) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-068/` | 1차: 수정 후 승인(기록을 덮어써 잃는 길은 없음. P2: 옛 패키지의 기록은 저절로 오지 않음, 안내서가 틀림, 본 파일이 깨지면 이후 계속 저장 안 됨). 2차: 승인 | **DECIDED**(D-26) — 옛 패키지 기록은 첫 새 패키지 때 CTO 가 복사. 디스크에 내린 뒤 이름 바꾸기는 TD-52 |
| CONSULT-069 | 2026-12-26 | WD-074(시험 도구: 받지 못한 타일 세기, 시험 잠금 파일 치우기) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-069/` | 1차: 수정 후 승인(P2: 상한 5 의 근거가 사실과 다름, 어느 사진·주행이 비었는지 안 나옴). 2차: 수정 후 승인(P2: 세밀도 주행 가운데 어느 것인지 안 나옴 — KI-56 의 실제 한 건이 바로 그 경우). 조건: CTO 가 실제 줄을 끼워 확인하면 승인 | **DECIDED** — 수정 2차 뒤 CTO 가 WD-071 로그 사본으로 확인(여섯 주행 모두 맞음, `WD-074/cto-verify-fix2.txt`). 반대 의견(통과시키려면 유실을 드러내야 한다)을 받아들임 |
| CONSULT-070 | 2026-12-26 | WD-075(도로 밖의 땅) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-070/` | 1차: 조건부 승인(P2: 가장 가파른 이음을 달려 보지 않음, 돌아오는 방법 안내 없음, 화면 미확인) → 반영 후 승인 | 남긴 것: 눕히기 반복의 경고, 비스듬한·고속 이음 통과, 새 도시 화면에서 땅의 어긋남 |
| CONSULT-071 | 2026-12-26 | WD-076(거리 견본) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-071/` | 조건부 병합. 범위만 넓히는 것은 반대: 땅 모델·구역·건물 충돌이 먼저 | WD-078 을 땅 → 껍데기·구역 → 길가 부품 → 충돌 → 화면 전환 순서로 나눔. 수정 1차 진행 | DECIDED |
| CONSULT-072 | 2026-12-26 | WD-077(미니맵·전체 지도) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-072/` | 1차: 조건부(P2: 빠진 길 이름, 실제 Google 실행에서 없음을 보는 장치) → 반영 후 승인 | 남긴 것: 자유 주행의 F 안내, 이름이 경로선 위를 지남, 닫자마자 원래 속도 | DECIDED |
| CONSULT-073 | 2026-12-26 | WD-078 1단계(다운타운 전체의 땅) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-073/` | 조건부 승인. 병합 전 기록 보완 3건, 게임 연결 전 조건 5건(절벽 아래로 떨어진 차의 복귀가 막는 조건) | 기록 보완 반영(`8b542f4`), 연결 조건은 `WD-078/order-4-drivable-ground.md` | DECIDED |
| CONSULT-074 | 2026-12-26 | WD-076 2차·3차(지도 시험, PLAY_STREET, 패키지 오류, 배치 결정성) — **Opus 5.6 독립 검토** 3회. 증거 `Saved/Evidence/CONSULT-074/` | 2차 승인(P2: Windows 패키지만 배치가 다름, PC 상태가 다른 측정끼리 비교함) → 3차 승인. 성능 조건 충족 | 비기는 판정에 여유를 넣어 고침. RX 590 은 같은 PC 상태에서 `ed9038c` 와 같음(느려지지 않았다는 뜻이지 60 fps 를 만족한다는 뜻이 아님). 남긴 것 P3: 도로 단면 끝의 횡단보도 둘이 짧음, 실패 문구의 실제 실행, `FFrameSampler` 의 첫 프레임 | DECIDED |
| CONSULT-075 | 2026-12-26 | WD-078 2단계(건물 껍데기 2,739채와 구역) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-075/` | 조건부 승인(P1: 패키지에서 컴파일되지 않음, 화면 없는 패키지 시험이 죽음). 비용의 켬/끔 차이는 기준으로 쓸 수 없음 → 재심 승인 | 모두 받아들임. 수정 1차 `Saved/Evidence/WD-078/order-2-fix1.md`. 순서 변경: 밟는 땅·건물 충돌을 길가 부품보다 먼저. RX 590 절대값을 재기 전에는 부품 단계를 시작하지 않는다 | DECIDED |
| CONSULT-076 | 2026-12-26 | WD-078 1b(나머지 길·물가 자료) — **Opus 5.6 독립 검토** 2회. 증거 `Saved/Evidence/CONSULT-076/` | 조건부 승인(차도 가로 기울기 20% 초과 약 570 m, PCH 쐐기, 읽는 쪽에서 부두 건물이 뜸·15 cm 턱). USGS 점 조회 4,870번에 반대, 격자 1~4회를 권함 → 재심(실제 높이 1c) 조건부 승인: Olympic Blvd 높이, 기단의 까닭, 일방통행 | 수정 1차 `Saved/Evidence/WD-078/order-1b-fix1.md`. USGS 격자는 CEO 승인으로 요청 1회에 받음. 수정 `order-1c-fix1.md`. 다음 순서: 화면에 읽히기 → 절벽 복귀·밟는 땅·건물 충돌 → 주행면 확장(첫 묶음 Ocean·Wilshire·Lincoln·Santa Monica Blvd) | DECIDED |
| CONSULT-077 | 2026-12-26 | WD-079 1단계(화면 비용을 재는 도구, `PLAY_CITY.bat`) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-077/` | 1차 조건부 승인(잡음의 크기가 안 나옴, 표본이 하늘빛 캡처 주기 16프레임에 짧음, 비동기 컴퓨트, 끈 차는 더할 수 없음) | 모두 받아들임. 수정 1차 `Saved/Evidence/WD-079/order-1-fix1.md`. RX 590 첫 측정으로 후보를 그림자에서 TSR 로 바꿈. **재심 조건부 승인**(P0·P1 없음, 첫 지적 모두 해결. `opus-review-2.md`): 병합 전 조건 셋 확인 뒤 병합. D-28. **3차**(병합 뒤 결함 KI-64, `opus-review-3.md`): 원인은 맞음, 고치면 이득이 0.6 ms 뿐이라 중간은 되돌리기를 권고 → 받아들임, D-29. **4차**(되돌린 `b0d80dc`, `opus-review-4.md`): 승인, P3 5건(글은 반영, 시험·도구 주석은 5단계에서) | DECIDED |
| CONSULT-078 | 2026-12-26 | WD-080(달릴 수 있는 길의 첫 확장, 링컨 한 바퀴) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-078/` | 조건부 승인(P0·P1 없음. 게임 시험의 고정값, Windows 시작 시간, KI-61 의 설명) | 받아들임. 새 엣지에만 거리 평균, 우회전 전용 차로의 면은 넓히지 않음, 한 바퀴 B 는 기록 보존을 위해 그대로. 수정 1차 `Saved/Evidence/WD-080/order-3-fix1.md`. 재심 조건부 승인(`opus-review-2.md`), 3차 조건부 승인(`opus-review-3.md`, P3 5건) → 조건 확인 뒤 병합 | DECIDED |
| CONSULT-079 | 2026-12-26 | WD-081(나머지 길·공원·부두·바다를 화면에) — **Opus 5.6 독립 검토**. 증거 `Saved/Evidence/CONSULT-079/` | 1차 조건부 승인(P1 둘: 보이는 차도를 막는 연석 약 326 m 와 그것을 못 잡는 시험, 낮춘 시험의 틀린 근거. 부두를 뚫는 땅. 패키지의 크래시는 엔진 시작의 경합) → 수정 1차 확인에서 승인(P0~P2 없음) | 모두 받아들임. Windows 시험과 WD-079 를 합친 판의 RX 590 측정(거리 8곳 95% 16.7 ms 이하) 뒤 병합. 확인 끝, 병합 | DECIDED |
| CONSULT-035 | 2026-12-23 | WD-038 실제 지도 요청 폭주 차단기 — 설계 협의 겸 리뷰. **CONSULTATION_UNAVAILABLE (Codex 사용 한도) → Fable 5.2 대체 검토**. 증거 `Saved/Evidence/CONSULT-035/` | 1차 CHANGES_REQUESTED(P1 2건: 타일셋 생성 전 출처 표시 시스템 사전 점검 누락, 신호를 잃으면 그대로 진행) → 재심 **APPROVE**(P2-1 한 줄 수정 권고: `CheckRequestStormSignalsOnce` 가 프로세스 이전 합계로 판정). 재심의 P2-1(신호 판정이 프로세스 이전 합계에 기댐)은 CTO 가 반영(`62239df`, 회귀 시험 포함). 병합됨. 실제 네트워크 검증은 VALIDATION_REQUIRED 로 남는다 | DECIDED |

원문은 `Saved/Evidence/CONSULT-00N/` (로컬). 모두 `gpt-6.3-astra`, 읽기 전용, 추론 강도 high.

**CONSULT-002 요약.** (변속) CTO 초안 "수동 모드 + 게임 스레드 스케줄러" 를 수정 채택. 자문이 찾은 것: 변속 중 현재 단이 0 이고 목표를 다시 보내면 변속 시간이 다시 시작됨 → 변속 완료를 관측한 뒤에만 판단. 급제동 뒤 높은 단 출발 → 정지 시 1단 복귀. 직접 단 지정은 Chaos 의 공중·슬립 변속 억제를 건너뜀 → 바퀴 접지·슬립 확인. 리셋 시 변속 상태 초기화. 초안의 제곱 보간은 스로틀 0.2 에서 50 km/h 가 2단에 머무는 반례 → 가벼운 구간을 평평하게. 기준선 테스트가 자동 모드를 강제로 되돌리던 것 수정. 모두 반영. (차로) 단면에 자전거 차로를 넣는 방향은 채택하되 **충돌 폭 변경과 분리**하라는 권고, "placement 없음 = 차도 중앙" 은 보증이 아니며 가정에 따라 오프셋이 +7.0 / +6.6 / +5.85 / +4.95 m 로 갈림, 3.3 m·1.5 m 는 출처 없는 추정값, "무조건 한 칸 안쪽" 은 좌회전 전용 차로에 놓일 수 있어 기각. → CTO 결정: 차로 보정은 PO 주행(S-01) 전까지 VALIDATION_REQUIRED 로 두고, 변속·소리·이탈 복귀를 먼저 한다.

## CONSULT-001

| 항목 | 내용 |
|---|---|
| 일시 | 2026-12-22 KST |
| 관련 Task ID | WD-001(재제출), WD-002, CR-01, CR-17~CR-24, S-01, S-06 |
| 관련 Git | 브랜치 `review/WD-001`, HEAD `9f0f111`(구현 `bf6676d`), `main` = `7cce722`. 관리 문서 미커밋 수정 상태 |
| 실제 호출한 모델 | `gpt-6.3-astra` (Codex CLI 0.178.0, `codex exec -s read-only`, 추론 강도 high). 로그에서 `model: gpt-6.3-astra`, `sandbox: read-only`, `reasoning effort: high` 확인 |
| 요청·답변 원문 | `Saved/Evidence/CONSULT-001/consult-001.md`, `consult-001-answer.md` (로컬, Git 에 없음) |
| 상태 | **DECIDED** — 결정은 내렸고 구현·검증은 미착수 |

**기술적 문제.** 직전 CTO(Codex)가 WD-001 1차 제출을 CHANGES REQUESTED 로 반려했다(CR-17~24). 새 CTO 는 이 반려와 재제출 지시가 위험 크기에 맞는지, 그리고 다음 우선순위가 맞는지 다시 판단해야 한다.

**협의 요청 사유.** ① 기존 결정과 충돌(D 범주): CTO 가 직전 CTO 의 판정을 일부 뒤집으려 한다. ② 이해 충돌: WD-001 구현자가 현 CTO 와 같은 주체다. ③ 유효한 대안이 셋(A 그대로 수행 / B 단일 접근 게이트 / C 조건부 승인).

**CTO 의 초기 판단 (호출 전 작성).**
1. CR-17(예상 메시지 `401` 이 403 의 비교 실패를 흡수), CR-18(이름 분리만으로는 광범위 선택에서 외부 요청 가능) 수용.
2. CR-19(전 구간 감시)는 과하다 → "단일 접근 게이트" 로 CR-18·19 를 함께 처리: 강제 오프라인이면 프로세스 전역 Denied, `Load()` 와 `SpawnGoogleTiles()` 두 경계에서 거부 + Error 로그, 통합 시험은 명령행 옵트인.
3. CR-20(외부 접속 2건) 기록 유지, CR-21·22 수용, CR-23 수용(문서 중복 축소), CR-24 별도 작업.
4. CR-01 은 P0 가 과하다 → P2 로 강등, WD-002 를 작은 스크립트 수정으로.
5. WD-001 은 1세션으로 닫고 제품 병목(사람 주행, 시작 차로, 이탈 복구, Windows 준비)으로 전환.
6. CTO 가 구현한 변경은 자문의 독립 리뷰 뒤 CTO 가 판정.

**GPT Astra 6.3 의 검토 의견 (요약, 원문은 증거 폴더).**
- 권고: **B 수정안(B+)**. WD-001 은 CHANGES REQUESTED 유지, 수정 후 독립 재심.
- 근본 원인: `?WorldSource=Offline` 은 GameMode 의 월드 선택 옵션일 뿐 다른 코드의 지도 접근을 통제하지 않는다. 기존 시험이 GameMode 를 우회해 직접 타일셋을 만들었다.
- **B 원안의 결함**: (가) `mac-test.sh` 가 모든 필터에 강제 오프라인을 붙이므로 프로세스 전역 Denied 는 승인된 통합 시험도 막는다. (나) 프로세스 전역 상태는 같은 에디터의 다음 PIE 를 오염시킨다. (다) 실패 대체로 다시 열린 뒤의 정상 재시도까지 막을 이유가 없다. (라) Error 로그는 활성 시험이 있을 때만 시험 실패가 된다 — 기동·시험 사이·종료 시점은 빠진다. (마) 정상적인 오프라인 실행에서 Error 를 내면 진단을 오염시킨다.
- 추가 위험: Cesium 플러그인 자체 테스트(`SampleHeightMostDetailed.*` 등)는 프로젝트 게이트 밖이라 `RunAll` 에서 네트워크를 쓸 수 있다. 빈 토큰이면 Cesium 이 서버 기본 토큰을 쓰므로 기존 빈 토큰 선검사를 유지해야 한다. 통합 시험이 요청 시작 **뒤에** 예상 로그·카운터를 등록한다(빠른 실패 누락 가능). 제한 시간 뒤 늦게 온 401 이 성공 처리될 수 있다. 자격 검사 시험이 38개 중 36번째라 남은 2개는 감시 밖이다.
- 권장 구현: 접근 정책이 정상 실행 / 격리 자동화 / 승인된 통합 시험을 구분. 격리 자동화는 **명시적 실행 인자**로 프로세스 시작부터 식별. `Load()` 는 `FileExists` 전, `SpawnGoogleTiles()` 는 유효성 검사 뒤 `SpawnActor` 전에 적용. 거부 횟수와 고정 위반 표식을 남기고, 실행 종료 뒤 검증 절차에서도 표식을 검사. `mac-test.sh` 의 `|| true` 때문에 종료 코드만으로는 신뢰할 수 없다.
- 반대: **CR-01 일괄 P2 강등 반대** — 캡처 삭제 사고가 실제 있었고 LFS 는 미커밋 맵 변경을 복구하지 못한다. 맵 선삭제는 P0 보류 유지, 캡처는 조건부 P1 로 분리 제안. WD-002 축소에는 동의하되 `VisualCaptureTests.cpp` 가 고정 경로를 쓰므로 셸 수정만으로는 부족.
- 동의: 우선순위 전환(S-01 은 WD-001 을 기다릴 필요 없음), CR-24 별도, CR-20 기록 유지, 이해 충돌 정책(반대 의견과 기각 근거를 보존, 미해결 중대 위험은 PO 공개).

**의견 일치 여부.** 방향(대안 B 계열, 우선순위 전환, 이해 충돌 정책)은 일치. **게이트 설계 세부와 CR-01 등급은 불일치.**

**주요 쟁점과 추가 검증 (CTO 가 실제 파일로 확인).**

| 쟁점 | 확인 방법 | 결과 |
|---|---|---|
| 통합 필터에도 강제 오프라인이 붙는가 | `Scripts/mac-test.sh:15` | 맞다. 모든 필터에 `?WorldSource=Offline`. 내 원안은 통합 시험을 스스로 막는다 → **자문이 옳다** |
| Cesium 자체 테스트가 있는가 | 엔진 플러그인 `CesiumRuntime/Private/Tests/SampleHeightMostDetailed.spec.cpp`, `.perf.cpp` | 있다. 프로젝트 게이트로는 막을 수 없다 → 범위를 "프로젝트 코드의 지도 접근 경계" 로 한정하고 `RunAll` 금지를 규칙으로 |
| 빈 토큰이면 기본 토큰을 쓰는가 | `Cesium3DTileset.cpp:1171-1172` | 맞다 (`IonAccessToken.IsEmpty() ? DefaultIonAccessToken`). 빈 토큰 선검사 유지 필수 |
| 맵 생성 스크립트가 먼저 지우는가 | `Scripts/mac-create-map.sh` (`rm -f …TestTrack.umap` 뒤 생성, 엔진 실패는 `\|\| true`) | 맞다. 단 이 맵은 Git LFS 에 커밋돼 있어 `git checkout` 으로 복구된다. 복구되지 않는 것은 "커밋하지 않은 맵 수정" 인데, 맵의 원본은 스크립트이고 에디터에서 맵을 직접 고치지 않는 것이 규칙이다 |
| Error 로그가 시험 밖에서는 실패가 되지 않는가 | 자문이 든 UE `AutomationTest.cpp` 근거 | 직접 재현하지는 않았다. 반박할 근거가 없어 수용 — 실행 뒤 위반 표식을 따로 검사하는 것으로 보완 |

**최종 기술 결정 (CTO).**
1. **WD-001 은 B+ 로 재제출한다** (D-10). 접근 정책 3상태(정상 / 격리 자동화 / 승인된 통합), 격리 자동화는 실행 인자로 프로세스 시작부터 식별, 두 경계에 게이트, 위반 표식, 통합 시험은 전용 옵트인. 자문이 찾은 통합 시험 결함(등록 순서, 늦은 401) 포함. 스크립트 금지 범위는 **최소한으로 해제**한다 — 실행 인자를 넘기려면 `mac-test.sh`/`win-test.bat` 수정이 필요하다.
2. **CR-01 은 캡처·맵 모두 P1 로 둔다** (D-11). 자문은 맵을 P0 로 유지하자고 했다. **기각 근거**: 맵은 추적 파일이라 복구되고 원본은 스크립트다. P0("즉시 중지") 조치인 실행 보류는 등급과 무관하게 이미 적용 중이며 그대로 유지한다. 등급 차이가 바꾸는 것은 수정 순서뿐이고, 그 순서는 제품 병목보다 뒤가 맞다. 자문의 지적대로 캡처는 `VisualCaptureTests.cpp` 까지 고쳐야 한다는 점은 수용.
3. **우선순위를 제품 병목으로 되돌린다** (D-12).
4. **이해 충돌 정책 채택** (D-09).

**결정 근거.** 자문이 든 결함은 실제 파일로 확인됐다(위 표). 등급 불일치는 실제 영향(복구 가능성, 이미 적용된 보류)으로 판단했다. 두 의견이 같은 부분도 코드로 확인된 것만 채택했다.

**후속 개발 작업.** [DEVELOPMENT_ORDERS](DEVELOPMENT_ORDERS.md) 의 "WD-001 재제출 지시 (CTO 개정)", WD-002(축소), WD-003, WD-004.

**검증 상태.** 결정만 내렸다. B+ 구현, 음성 대조, 통합 시험의 실제 네트워크 실행은 모두 **미착수·미검증**. WD-001 재제출 뒤 GPT Astra 6.3 독립 리뷰를 다시 받는다.
