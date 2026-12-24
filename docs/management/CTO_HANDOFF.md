# 다음 Codex CTO 세션 인계

## 지금 상태 (세션 시작 때 이것만 먼저 읽는다) — 2026-12-23 갱신

**새 세션에게**: 너는 이 프로젝트의 CTO(이 Claude Code 세션)이고 자율 개발 중이다. 이 절과 `CLAUDE.md` 의 "역할과 운영 체계" 만 읽고 바로 아래 "다음 실행" 을 시작한다. 다른 관리 문서는 필요할 때만 연다. PO 에게 "계속할까요" 를 묻지 않는다.

### 0. 진행 중인 작업 (끊긴 지점 — 여기부터 이어서) — 2026-12-23 저녁 갱신
**2026-12-23 저녁 갱신 (3차) — 아래 "오후 갱신 (2차)" 문단보다 이것이 최신이다.** main = origin/main (WD-042 까지 병합 + 문서 `29f5663` 이후). 진행 중 두 건:
- **WD-043 은 끝났다**(main `df6fc84` 병합: 출처 표시를 가리지 않는 HUD 배치 + 정지선. Mac·Windows 120개, CONSULT-040 3차 승인, 화면 검수 통과. 남긴 것 TD-39). 실제 지도 화면에서의 확인은 다음 실제 지도 실행 때 함께.
- **WD-045 는 끝났다**(main `addf88a` 병합: 전체 주행면 파일 `santa_monica_surface.json` — 정점 6,212·삼각형 7,228·고리 8개 연결, 파이썬 시험 30개, CONSULT-042 2차 승인. **D-18 횡단 기울기 상한 1%** — UE 실측에서 3% 는 주행 시험 한계를 넘었다, 자문과 불일치 결정).
- **WD-046 은 끝났다**(main `1b879bd` 병합: 게임이 새 주행면을 읽는다 — `?RoadSurface=santa_monica_surface`, 기본은 v1. Mac 격리·Mac 패키지·Windows 에디터·패키지 136개, CONSULT-041 4차 승인. 남긴 것 TD-40).
- **CEO 지시 (2026-12-24 0시): GPT(Codex)를 부르지 않는다 — 토큰을 다 썼다. 협의·독립 리뷰는 Fable 5.2 서브에이전트(읽기 전용, 새 컨텍스트)로.** `CLAUDE.md` 에 규칙으로 넣었다. 아래 문단들의 "Codex 재심" 은 모두 "Fable 5.2 독립 검토" 로 읽는다. 걸어 두었던 Codex 예약은 취소했다.
- **07시 10분 무렵의 지점 (아래 줄들보다 최신)**: **WD-054 병합**(차를 놓는 차로 모델을 충돌 폭과 분리 — D-20 과 그 보충. Mac 격리·Mac 패키지·Windows 에디터·패키지 **172개 PASS**, CONSULT-050 Fable 5.2 검토 2회 → 수정 후 승인 반영). 실제 지도 1세션(68장, 207초)으로 같은 25곳 전후 비교 — 독립 검수 `Saved/Evidence/WD-054/screen-review-spots2.md`, 사진 `Saved/Screenshots/WorldDrive/windows-map-20261224-spots2/`. **오늘 새벽 Google 요청 합계 6세션.** 결과: 13·19·25·갈림 6곳 개선, 21 그대로, **Pico 의 1차로 방향 2곳(17·24)은 차가 중앙선 위로 악화, 15 는 차선 걸침** — KI-51 은 부분 완화로 열린 채. 차로 폭 3.5 유지, 그림자 데칼 b 는 넣었다가 되돌림(KI-50 열린 채). 충돌면 좌표는 WD-054 전과 같다. 진행 중인 구현 **없음**.
  - **17시 10분 갱신 (가장 최신)**: **WD-064 병합**(실제 지도 조건의 오프라인 시험, 네 곳 198개 PASS, CONSULT-057). 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-164451-1991`(앞의 161547 은 지웠다). **지금 도는 것: WD-065**(막혔을 때의 안내 + 주행 기록 보강 — 서브에이전트 worktree). 오면 독립 검토(CONSULT-058) + Mac·Windows 검증 → 병합.
  - **16시 40분 갱신**: **WD-062(Ocean Ave 끝까지)·WD-063(보이지 않는 판) 병합**, 네 곳 194개 PASS, 실제 지도 완주. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-161547-30537` — **그 앞의 패키지는 실제 지도에서 차가 끼는 결함(KI-53)이 있다.** 오늘 Google 요청 **14세션**. **지금 도는 것: WD-064**(실제 지도 조건의 오프라인 시험, 서브에이전트 worktree). 오면: 시험 위주라도 `DriveRoute.cpp`(기록 규칙 한 줄)와 `StartCesiumWorld` 분리가 들어가므로 독립 검토(CONSULT-057) + Mac·Windows 검증 → 병합. CEO 의 "알아서 판단하고 진행" 이 유효하다.
  - **14시 30분 갱신**: CEO 가 "알아서 판단하고 진행" 이라고 맡김 → 답을 기다리지 않는다. **지금 도는 것: WD-062**(열린 과제 — Ocean Ave 끝까지, D-21 보충. 서브에이전트 worktree, Opus 5.6). 오면: 독립 검토(CONSULT-056) + Mac 격리·공유 빌드·패키지 + Windows 체인 → 실제 지도 1세션 + 화면 검수 → 판정 줄 확인 뒤 병합.
  - **14시 10분 갱신**: (그때는) 진행 중인 작업 없음. CONSULT-055 → **D-21**: 길 찾기는 CEO 의 첫 주행 답까지 만들지 않는다(답별 순서는 결정 기록). KI-52(회전 규제 데이터 0건). WD-060 의 요약을 실제 차량 기록으로 확인함. PRODUCT-004 의 "CEO 전에 할 일" 은 모두 끝났거나 보류다. **다음 실행**: CEO 가 달린 기록(`share` 폴더)이나 답이 오면 `python3 Scripts/Dev/summarize_drive_log.py <폴더>` → CPO 검토(사람이 새로 운전함) → D-21 의 답별 순서대로 지시서. 답이 없으면 새 기능을 늘리지 않는다 — 할 수 있는 것은 TD-37(로그 끊김이 다시 나오면)·42·45·46 의 작은 정리뿐이고 급하지 않다. 아래 14시 00분 줄의 "지금 도는 것" 은 끝났다.
  - **14시 00분 갱신**: **WD-060 병합**(첫 주행 10분 안내 + 길별 요약, 도구·문서뿐). CEO 의 첫 주행 준비는 끝났다 — `docs/FIRST_DRIVE.md` 첫 쪽. **지금 도는 것: CONSULT-055**(루트 그래프 데이터 층의 설계 협의 — Opus 5.6 서브에이전트, 요청서 `Saved/Evidence/CONSULT-055/request.md`). 답이 오면 기록 → 결정 → WD-061 구현 여부.
  - **13시 40분 갱신**: **WD-059 병합**(과제 B, 네 곳 187개 PASS, CONSULT-054). 실제 지도 1세션(오늘 합계 **11세션**) — B 완주, 단 **4th St 도 나무 터널**이라 회피는 실패(까닭을 문서에서 거둠). WD-057 의 HUD 도 실제 지도 위에서 확인됨. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-131625-26890`(앞의 114808 패키지는 지웠다). **지금 도는 것: WD-060**(주행 요약·안내서 10분 순서 — 도구·문서만, 서브에이전트 worktree). 오면 CTO 가 diff 를 보고 승인(제품 코드 없음). **그 뒤**: PRODUCT-004 의 "CEO 전에 할 일" 은 루트 그래프 데이터 층(Opus 5.6 협의부터)만 남는다. 화면·과제를 더 늘리는 일은 CEO 의 첫 주행 답을 듣고.
  - **12시 10분 갱신**: **WD-058 병합**(복귀 뒤 안내·연습 바퀴 기록 제외·`RECOVERY` 누락 수정, 네 곳 183개 PASS, CONSULT-053). 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-114808-9570`(앞의 103401 패키지는 지웠다). **지금 도는 것: WD-059**(고리 B + 연습 바퀴 윗줄 표시 — 서브에이전트 worktree, Opus 5.6). 오면: 독립 검토(CONSULT-054) + Mac·Windows 검증 → **실제 지도 주행 1세션**(고리 B, WD-057·058 문구 확인을 겸함 — 오늘 11번째) → 병합 → 아티팩트 갱신.
  - **11시 30분 갱신**: **WD-057 병합**(HUD 어긋남 셋, 네 곳 179개 PASS, CONSULT-052 Opus 5.6). 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-103401-27763`(앞의 090720 패키지는 지웠다). **지금 도는 것: WD-058**(한 바퀴 도중 복귀한 뒤의 안내 — 서브에이전트 worktree, Opus 5.6). 오면: 독립 검토(CONSULT-053) + Mac 격리·공유 빌드·패키지 + Windows 체인 → 병합 → **WD-059**(고리 B). 실제 지도 세션은 WD-057~059 확인을 한 번에 묶는다.
  - **10시 20분 갱신 — 모델 변경(CEO 지시)**: Fable 사용량이 거의 다 찼다. 세션 모델은 Opus 5.6(`claude-opus-5-6`)으로 바꿨고, 다음 작업부터 서브에이전트도 `model` 지정 없이(세션 모델) 띄운다. 이미 돌고 있던 WD-057 구현자만 fable 로 끝까지 간다 — 한도로 멈추면 그 worktree 의 커밋에서 새 서브에이전트(세션 모델)로 이어받는다. WD-057 의 독립 검토·화면 검수부터는 Opus 5.6. 아래 문단들의 "Fable 5.2 독립 검토"·"Fable 협의" 는 이 규칙으로 읽는다.
  - **10시 00분 갱신**: 제품 검토 **PRODUCT-004**(CPO 단독, `docs/management/PRODUCT_REVIEWS.md`) — 다음 순서: **WD-057**(HUD 의 작은 어긋남 TD-43 — **지금 도는 것**, fable 서브에이전트 worktree. 게임 UI 코드라 오면 Fable 5.2 독립 검토 + Mac 격리·공유 빌드·오프라인 캡처·화면 검수 + Windows 체인) → WD-058(고리 B: 2nd St 를 피하고 좌회전이 있는 길, 새 Google 요청 없이 고른다) → 주행 요약·안내서 10분 순서 → 루트 그래프 데이터 층(Fable 협의부터). 하지 않기로 한 것: 차로 위치 추가 보정, 그림자 재시도, 시작 화면·목적지 UI, 실제 지도 세션 추가(다음 세션은 WD-057·058 확인을 한 번에). `win-play-map.bat offline` 은 SSH 로는 창 직전까지만 간다(종료 코드 3) — 창 모드는 CEO 확인.
  - **09시 40분 갱신**: **WD-055**(실제 지도 자동 주행 측정 — 시험 코드)와 **WD-056**(놓는 차로 규칙: 반대 차로에 놓지 않기, D-20 보충 2 — CONSULT-051 Fable 5.2 수정 후 승인 반영) **병합**. Mac 격리·Mac 패키지·Windows 에디터·패키지 **177개 PASS**. 실제 지도 주행 2세션(전·후) — 자동 운전자 첫 완주, 프레임 중앙값 7.4 ms(1280×720 오프스크린), Wilshire 복귀 자리 두 곳이 반대 차로 → 자기 방향 차로. **오늘 Google 요청 합계 10세션**(09시 50분 — 2560×1440 주행 프레임 측정에 2세션: 중앙값 16.4 ms. 해상도는 `-ForceRes` 를 붙여야 바뀐다, 스크래치패드 `mapcap-drive-1440.ps1`). 사진 `Saved/Screenshots/WorldDrive/windows-map-20261224-drive/`·`-drive2/`, 검수 `Saved/Evidence/WD-055/`·`WD-056/`. 진행 중인 구현 **없음**. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-090720-10978`(아래 줄의 064318 패키지는 지웠다). 실행 스크립트(스크래치패드): `mapcap-drive.ps1`(주행), `drive-rehearsal.ps1`(지도 없는 연습), `mapcap-spots.ps1`(25곳) — 없으면 `SCREEN_REVIEW.md` 7.1·8절의 명령으로 다시 만든다. TD-44 는 원인 확인(시험 운전자의 차로 선택, 제품 영향 없음 — `TECH_DEBT.md`). **다음 후보**: TD-37, 3단계 루트 그래프(Fable 협의부터), TD-42·43.
  - 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-064318-15470`(코드 = main 의 게임 코드). CEO 첫 주행 기록 `Win64-20261222-230950-6124` 보존.
  - **다음(순서대로)**: ① TD-37(Windows 패키지 시험 간헐 로그 잘림) 원인 ② 3단계 루트 그래프(일방통행 경로 탐색·목적지 — `docs/ROAD_NETWORK_PLAN.md` 5절, B 범주라 Fable 5.2 협의부터) ③ 실제 지도·주행 중 GPU 프레임 측정(RX 590) ④ TD-42(차로 모델의 사소한 빈틈) ⑤ KI-51 의 다음 수: 차로·중심선 위치가 있는 다른 공개 데이터 조사(외부 요청은 CEO 승인) — 타일에서 재서 길마다 맞추지 않는다. 다음 실제 지도 세션에는 한 바퀴 A 의 Wilshire f1/b3 조각·2nd St 역방향 자리를 더한다.
  - **CEO 에게 물을 것(달려 본 뒤)**: 차가 중앙선 쪽·차선 위에 놓이는 길이 있다는 것의 수용 여부, 한 바퀴 기록 도전 대 "어디까지 가기", 뭉개진 건물·나무, 안내 거리·문구, 조명 값.
- **05시 10분 무렵의 지점 (아래 줄들보다 최신)**: CONSULT-049(Fable 5.2 자문)가 끝났고 **D-20** 으로 결정했다 — 차도 밖으로 보인 원인은 폭이 아니라 차로 모델(회전 전용 차로를 교차로 너머까지 유지 / 태그 없는 짧은 조각의 2차로 기본값이 만든 가짜 병목 / 방향별 차로 수 비대칭을 대칭으로 계산). **충돌면 폭은 유지, 차로 모델을 분리·정밀화.** CTO 의 초기안(한쪽만 넓히기, 폭을 줄여 면 재생성)은 보류. **지금 도는 것: WD-054**(fable 서브에이전트 worktree — 생성기: 차로 수 물려받기·직진 차로만 유지 / 런타임: 방향별 차로 수·회전 차로를 반영한 차로 모델(시작·복귀·루트 선·차로 유지·캡처) / 프리셋의 그림자 데칼을 진단 b / 자리 캡처에 "운전자가 설 자리"·차로 폭 3.5·3.2·3.0 비교 모드). 오면: Fable 5.2 독립 검토(게임 코드 + 생성기 + 시험 고정값) + Mac 격리·공유 빌드·`mac-package-check.sh` + Windows 체인(패키지 다시 — 표식) + 30·120 fps·`WDExtended` + **실제 지도 자리 캡처 1세션**(스크래치패드 `mapcap-spots.ps1`)으로 같은 25곳 전후 비교와 차로 폭 비교 → 독립 화면 검수 → 병합. 차로 폭의 차로 모델용 값은 그 화면을 보고 정한다(D-20).
- **04시 40분 무렵의 지점 (아래 줄들보다 최신)**: **WD-053 병합**(main `46e6ee8` — 실제 지도 전용 자리 지정 캡처 `WorldDrive.Capture.MapSpots`(`-WDCaptureSpots`), 그림자 진단. Mac·Windows 에디터 168개). 실제 지도 1세션으로 25곳 50장을 찍어 독립 검수 — **넓힌 이음 3곳·보통 자리 1곳에서 바깥 차로의 차가 차도 밖(자전거 도로·콘크리트 띠)으로 보이고, 모든 자리에서 살짝 떠 보인다**(`Saved/Evidence/WD-053/screen-review-spots.md`, KI-51·KI-50). 기본 전환(D-19)은 유지 — 떨어지거나 막히는 결함이 아니고 안쪽 차로·갈림은 맞는다. 오늘 새벽 Google 요청 합계 **5세션**. 실행법: 스크래치패드 `mapcap-spots.ps1`(= `mapcap.ps1` 에서 맵 URL 을 `/Game/Maps/TestTrack`, 시험을 `WorldDrive.Capture.MapSpots`, 인자에 `-WDCaptureSpots`, 대기 900초로 바꾼 것. 약 3분).
  - **지금 도는 것: CONSULT-049**(정합 보정의 설계 협의 — Fable 5.2 서브에이전트, 요청서 `Saved/Evidence/CONSULT-049/request.md`: 한쪽만 넓히기 / 차로 폭 3.5 m 재검토 / OSM 태그로 주행 차로 수 덜 부풀리기 / 높이 틈 / 그림자 데칼을 진단 b 로). 답이 오면 `Saved/Evidence/CONSULT-049/fable-answer.md` 로 보존 → `TECHNICAL_CONSULTATIONS.md`·결정 기록 → **WD-054** 지시서(이미 `DEVELOPMENT_ORDERS.md` 에 IN_PROGRESS 로 올려 둠 — 구현 서브에이전트는 아직 띄우지 않았다) → 구현 → Fable 검토 + Mac·Windows + 실제 지도 자리 캡처 1세션으로 전후 비교(같은 25곳) → 병합.
  - Windows 패키지는 그대로 `Win64-20261224-030057-4672`(WD-052 최종 = 게임 코드는 main 과 같다 — WD-053 은 시험 코드뿐).
- **03시 30분 무렵의 지점 (아래 줄들보다 최신)**: **WD-052 병합**(main `3e6d5f3` — **실제 지도의 기본 주행면이 다운타운 블록 도로망으로 바뀌었다, D-19**. 예전 한 길은 `?RoadSurface=v1`. Mac 격리·Mac 패키지·Windows 에디터·패키지 **165개 PASS**, CONSULT-048 Fable 5.2 승인, 실제 지도 2세션으로 기본·v1 확인 — 오늘 새벽 Google 요청 합계 4세션). 진행 중인 구현 **없음**. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-030057-4672`(코드 = main 의 게임 코드, 표식 `network_surface_level=2`, 실행 흔적 지움). CEO 가 실제 지도로 켜는 법: `C:\dev\world-drive` 에서 `Scripts\win-play-map.bat`(인자 없음 = 새 도로망, `v1` = 한 길, `offline` = 연습 코스. 창 모드 실행은 원격에서 확인 불가라 미검증).
  - **다음(순서대로)**: ① **WD-053** 실제 지도 전용 자리 지정 캡처 — 넓힌 30 m 구간·갈림 입구·4th/Colorado 의 정합(CONSULT-047 의 채우지 못한 조건, D-19 에 기록)과 차 밑 그림자(KI-50) 원인. 실제 지도 1세션. ② TD-37(Windows 패키지 시험의 간헐 로그 잘림) 원인 ③ 3단계 루트 그래프(일방통행을 지키는 경로 탐색·목적지 — `docs/ROAD_NETWORK_PLAN.md` 5절, B 범주라 Fable 5.2 협의부터) ④ 실제 지도·주행 중 GPU 프레임 측정(RX 590) ⑤ CEO 답 대기: 달려 본 느낌(한 바퀴 기록 도전 대 "어디까지 가기", 뭉개진 건물·나무를 받아들일 수 있는지, 안내 거리·문구, 조명 값).
- **02시 40분 무렵의 지점 (아래 줄들보다 최신)**: **WD-051**(실제 지도 화면 2차 — 출처 글자 바탕 판, 타일 그림자 끔, 프리셋 v2. main `5591c55`)과 **WD-050**(주행면 "차로 이음" — 차로를 지키면 면 밖으로 안 나감 23/23. main `db719b2`)을 병합했다. main 은 Mac 격리·Mac 패키지·Windows 에디터·패키지 **162개 PASS**. 실제 지도는 오늘 새벽 **2세션** 열었다(새 면 첫 실행, 조명 끔·v1·v2 비교 — `Saved/Screenshots/WorldDrive/windows-map-20261224-network/`·`-look/`). 독립 검토는 전부 Fable 5.2(CONSULT-045·046·047, 044 의 2차). 남은 알려진 문제: KI-50(실제 지도에서 차 밑 그림자가 안 보임), TD-37(Windows 패키지 시험 간헐 로그 잘림), TD-39~41.
  - **지금 도는 것: WD-052**(새 주행면을 실제 지도의 기본으로 — fable 서브에이전트 worktree). 1부: CONSULT-047 이 붙인 조건(갈림 4곳을 실제 차량이 바깥 차로를 지키며 통과, 187 차로 유지 경로를 런타임으로 트레이스, 증거 정리). **1부에서 떨어지면 2부를 하지 않고 보고한다.** 2부: 기본값 전환(`[WorldDrive.World]` 설정, v1 로 돌아가는 `?RoadSurface=v1`, 조용한 대체 금지), 패키지 검사 항목, `win-play-map.bat` 인자(없음 = 새 도로망, `v1` = 한 길), 안내문. 오면: Fable 5.2 독립 검토(게임 코드·시작 흐름) + Mac 격리·공유 빌드·`mac-package-check.sh` + Windows 체인(패키지를 **월드 소스 지정 없이** 한 번 띄워 "월드 소스="·"주행면=" 줄 확인 — CLAUDE.md 규칙) + 실제 지도 1세션(기본으로 새 면이 잡히는지, 넓힌 30 m 구간·갈림 입구가 보도·건물로 들어가 보이는지 — 다른 눈의 검수) → 병합 → 아티팩트 갱신.
  - Windows 패키지: 최신 `C:\dev\world-drive\Build\Win64-20261224-020821-27241`(코드 = WD-050 최종 = main 의 게임 코드에서 WD-051 이 빠진 것이 **아니다** — review/WD-050 은 main(WD-051 포함) 위에 병합한 것이라 둘 다 들어 있다). CEO 첫 주행 기록 `Win64-20261222-230950-6124` 보존. 나머지 중간 패키지는 지웠다.
- **01시 30분 무렵의 지점 (아래 줄들보다 최신)**: **WD-048 은 끝났다**(main `9f402fe` 병합 — 도로망 위 안내·한 바퀴 과제, 자동 운전자의 실제 완주 시험 포함. Mac·Windows 158개. Windows 패키지 게임 시험은 3회 중 1회 완료 표식 없이 끝나는 간헐 현상(TD-37) — 실패가 나오면 `Scripts\win-package-test.bat` 만 다시 돌려 본다). **실제 지도에서 새 주행면 첫 실행 성공**(Google 요청 1세션, `Saved/Screenshots/WorldDrive/windows-map-20261224-network/`, 독립 검수: 정합 OK·빛은 개선이나 푸른 기·출처 글자 가독성 지적 → WD-051, KI-49). 실행 방법: 스크래치패드 `mapcap.ps1`(Windows 에디터 `-game -RenderOffscreen "/Game/Maps/TestTrack?RoadSurface=santa_monica_surface" -ExecCmds="Automation RunTests WorldDrive.Capture; Quit" -WDCaptureDir=… -WDCaptureExpect=Map -WDMapConnectTimeout=120`, 끝나면 토큰이 들어갈 수 있는 원본 로그를 지우고 `LogWorldDrive` 줄만 남긴다) — 세션이 바뀌어 없으면 `DEVELOPMENT_RESULTS.md` 의 "실제 지도에서 새 주행면 첫 실행" 절을 보고 다시 만든다. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261224-003413-7821`(표식 있음, 코드 = main 의 게임 코드, 실행 흔적 지움).
  - **지금 도는 것: WD-050**(브랜치 `worktree-agent-a8cb3a375077f3623` — 생성기 "차로 이음" 규칙으로 바깥 차로 이탈 직진 40 → 0(파이썬 검사), 주행면 재생성(정점 5,877·삼각형 6,878). 구현자가 main 에 맞추고 UE 통합 시험의 고정값을 실측으로 갱신 중). 오면: Fable 5.2 독립 검토(생성기 변경 + 고정값 변경이 기준을 느슨하게 했는지) + Mac 격리·공유 빌드·패키지 + Windows 체인 + 30·120 fps·`WDExtended` → 병합 → **WD-052 기본 전환**(PRODUCT-003 조건 ①②③ 은 찼다 — `DEVELOPMENT_RESULTS.md`) → 새 패키지 + 실제 지도 1세션으로 확인. 병렬 가능: **WD-051**(실제 지도 화면 2차 — HUD·조명 파일이라 WD-050 과 겹치지 않는다).
- **0시 40분 무렵의 지점 (아래 "0시 10분" 줄보다 최신)**: **WD-047 은 끝났다**(main `4f2c63f` 병합 — 고리 8개 자동 주행·교차로·끝과 복귀 통합 시험, 가장자리 걸림 복귀. Mac·Windows 145개, CONSULT-045 Fable 5.2 승인. 도로망 2단계 완료). **WD-048 은 재심 승인**(`Saved/Evidence/CONSULT-044/fable-review-2.md`) — 구현자(브랜치 `worktree-agent-a787d7efb1a42f63d`)가 main(WD-047)에 맞추면서 047 의 운전자로 **한 바퀴 과제의 실제 완주 주행 시험**(`Functional.Guide.LoopFullDrive`)을 연결하는 중. 오면: `git checkout -B review/WD-048 main; git merge <브랜치>` → `./Scripts/mac-isolated-test.sh` → `./Scripts/mac-build.sh` → `./Scripts/mac-package-check.sh` → `zsh <스크래치패드>/winsync.sh review/WD-048` → Windows `win-build && win-test && win-package && win-package-test && win-capture && win-capture` → 새로 더해진 것(완주 시험·병합 해결)이 작으면 CTO 가 diff 를 보고 승인(이미 승인된 본체 + 시험 추가), 게임 코드가 더 바뀌었으면 Fable 재검토 → 문서(DEVELOPMENT_RESULTS·CODE_REVIEW·TECHNICAL_CONSULTATIONS(CONSULT-044)·ORDERS·TASKS·PROJECT_STATUS·CHANGELOG) → 병합. **WD-050**(폭 전환)은 구현 중.
- **0시 10분 무렵의 지점**: WD-047(최종 `2e3709c` + main)과 WD-048(최종 `46283df` = `review/WD-048`) 모두 **CTO 검증은 끝났다** — WD-047: Mac 격리 145·공유 빌드·Windows 에디터·패키지 145 PASS(Mac 패키지는 직전판에서 PASS, 그 뒤 변경은 시험·도구뿐). WD-048: Mac 격리 151·공유 빌드·Mac 패키지·Windows 에디터·패키지 151·캡처 두 번 PASS, 독립 화면 검수 합격(`Saved/Screenshots/WorldDrive/windows-wd048/`). **남은 것은 두 건의 Fable 5.2 재심**(요청서 `Saved/Evidence/CONSULT-045/request.md`·`CONSULT-044/request.md` 의 맨 아래 "재심 요청 (2차)") — 승인되면 문서 기록 → 병합. **병합 순서: WD-048 먼저, 이어서 WD-047 을 그 위에 맞춰**(`expected-tests.txt`·GameMode·`OffRoadRecovery` 충돌 가능 — 구현자에게 `git merge main` 시키고 Mac 격리·Windows 를 한 번 더). 병합 뒤 047 의 운전자로 한 바퀴 과제의 실제 완주 주행 시험을 연결한다. **WD-050**(생성기: 폭 계단 8곳·갈림 2곳에서 바깥 차로가 면 밖으로 떨어지는 결함 — fable 서브에이전트 worktree, 파이썬만)이 병렬로 돌고 있다. 주행면이 바뀌면 WD-047 의 고정값(폭 계단 낙하 8 등)과 WD-048 의 고리 길이 허용이 달라질 수 있다 — 병합 때 맞춘다.
- **23시 30분 무렵의 지점 (아래 "지금 도는 것" 두 줄보다 최신)**: **WD-049 는 끝났다**(main `4184920` 병합 — 실제 지도 조명 프리셋(제안값), `Scripts\win-play-map.bat` + 패키지 안전 표식 `worlddrive-map-safe.txt`, 안내문. Mac·Windows 139개, CONSULT-043 3차 승인. 미검증: 실제 지도에서의 효과, 창 모드 실행(SSH 에는 화면이 없어 D3D12 뷰포트 생성 실패 — 사람이 모니터 앞에서)). 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261223-225213-22674`(표식 있음, 코드 = WD-049 최종본). **Codex 는 사용 한도로 0시 12분까지 불가** — WD-047 은 Fable 5.2 대체 검토로 진행했다(`Saved/Evidence/CONSULT-045/fable-fallback-answer.md`).
  - **WD-047**(브랜치 `worktree-agent-a2cdf249ddac4f08c`, 병합 시험용 `review/WD-047` = `2f551d5` + main): 결과 — 고리 8개 30·60·120 fps 완주·복귀 0회, 교차로 방향 324 관통, 끝 36/36 복귀, 폭 계단 8곳·갈림 2곳에서 바깥 차로가 면 밖으로 떨어짐(기본 전환을 막는 결함 → WD-050 생성기 폭 전환). 대체 검토 반려(P1: 승차감 목표 미달이 실패가 아님 → 개수 고정) — 구현자가 수정 중. CTO 의 Mac(격리·공유 빌드·패키지)·Windows 검증이 `2f551d5` 기준으로 돌고 있다(결과 로그: 스크래치패드 `wd047-full.log`·`wd047-pkg.log`·`wd047-win.log`). 수정본이 오면 재검증 + 재심(Codex 가 풀렸으면 Codex, 요청서 `Saved/Evidence/CONSULT-045/request.md`) → 문서 → 병합. 결정: D-18(1%) 유지, 전이 30 m 는 채택하지 않음.
  - **WD-048**(브랜치 `worktree-agent-a787d7efb1a42f63d`): CONSULT-044 1차 반려(P1 넷: 설정 구역 밀림으로 지도 요청 차단기 키 네 개가 엉뚱한 구역에 / 출발선 왕복 완주 / 과제 id 소유 범위 / 끝 경고 우선순위) + Windows 에서 `NetworkDrill` 1건 실패. 수정본 `67f5d47`·`7ffa7b9`(Mac 148 보고) 뒤 구현자가 main(WD-049)에 맞추는 중. 오면: `review/WD-048` 다시 만들어 Mac 격리·공유 빌드·패키지 + Windows 체인(캡처 두 번) + Codex 재심(요청서 `Saved/Evidence/CONSULT-044/request.md` 에 덧붙임) + 화면 검수(26~28) → 병합. **병합 순서는 준비되는 대로**(047 과 048 은 `expected-tests.txt`·GameMode·`OffRoadRecovery` 에서 겹칠 수 있다 — 뒤에 오는 쪽을 `git merge main` 으로 맞추게 한다). 048 병합 뒤 047 의 운전자로 한 바퀴 과제의 실제 완주 주행 시험을 연결한다(`GetNetworkLoopPlan()->Path`).
  - **그 다음**: ① 실제 지도 한 번 열기(새 패키지 + `network`): 새 면과 Google 화면의 정합, 조명 프리셋 전후(`WorldDrive.MapLook off/on`), 출처 표시 배치, 길 이름·과제 — 만든 쪽이 아닌 눈의 검수. 원격에서는 `win-map-check.bat`(오프스크린) 계열로만 가능하다 — 그 스크립트에는 `?RoadSurface=` 를 주는 방법이 없으니 설정 `-ini:Game:[WorldDrive.World]:RoadSurface=santa_monica_surface` 또는 스크립트 인자 추가가 필요 ② WD-050 생성기 폭 전환 ③ 기본 전환 판단(PRODUCT-003 조건) ④ 아티팩트 갱신.
- **지금 도는 것: WD-047**(도로망 2단계 ④ UE 통합 검증 — fable 서브에이전트 worktree): 시험 전용 경로 추종 운전자로 고리 셋 완주(30·60·120 fps), 교차로 198 경로 트레이스 + 대표 집합 차량 관통(회전·바깥 차로 포함), 끝·복귀, 성능(Mac), 전이 길이 실험(`transition_m` 20/30/40 × 횡단 기울기 1/2/3% — 측정만). 결과가 오면: 게임 코드가 바뀌었으면 독립 리뷰(CONSULT-043) + Mac 격리·공유 빌드·`mac-package-check.sh` + Windows 체인, 시험·문서뿐이면 CTO 가 재실행해 승인. 그 뒤 CTO 가 할 일: ① Windows 패키지에서 전체 면 프레임 측정(구현자가 적어 줄 명령) ② **실제 지도에서 `?RoadSurface=santa_monica_surface` 로 한 번 열기**(CEO 가 Windows 실제 지도 실행을 승인함 — `win-map-check.bat` 방식, 요청 1세션, 출처 표시 배치(WD-043)도 이때 화면으로 확인) ③ 전이 길이 실험 결과로 D-18 을 다시 볼지 결정 ④ 3단계(루트 그래프: 방향 그래프 경로 탐색·회전 안내 — `docs/ROAD_NETWORK_PLAN.md` 5절) 지시서.
- **함께 도는 것 (22시 무렵, 제품 검토 PRODUCT-003 의 결정 — `docs/management/PRODUCT_REVIEWS.md`)**: **WD-048**(도로망 위 안내 — 새 면의 맵 표시줄, 주행면 끝 경고·복귀 안내, 현재 길 이름·방위, 한 바퀴 과제 A(Ocean → Wilshire → 2nd → Broadway → Ocean, 회전 안내 한 줄·최고 기록), 캡처 장면 26~28. fable 서브에이전트)와 **WD-049**(실제 지도 조명 프리셋 — 제안값, 캡처 29 / `Scripts/win-play-map.bat`: 저장소 `Config\Secrets.ini` 의 토큰을 그 실행에만 넘겨 패키지를 창 모드로 띄움, `network` 인자로 새 주행면 / 안내문. opus 서브에이전트). 세 작업(047·048·049)이 같은 파일을 건드릴 수 있다(`Source/WorldDriveRoad`·GameMode·캡처 스크립트·`expected-tests.txt`) — **병합 순서: 047 → 049 → 048**, 뒤의 것은 `git merge main` 으로 맞추게 한 뒤 재검증. 048 의 고리 완주 주행 시험은 047 의 경로 추종 운전자가 병합된 뒤 연결한다. 모두 게임 코드라 독립 리뷰(CONSULT-043~) + Mac 격리·공유 빌드·`mac-package-check.sh` + Windows 체인 + 캡처 두 번·화면 검수.
- **새 주행면을 기본으로 바꾸는 조건(CTO 판정, PRODUCT-003)**: ① WD-047 고리 자동 주행 통과 ② 실제 지도 위에 새 면을 올린 캡처를 만든 쪽이 아닌 눈이 본다 ③ v1 로 돌아가는 길이 남고 화면이 어느 면인지 말한다(WD-048). 셋이 차기 전에는 기본 v1.
- **Windows 패키지**: 최신은 `C:\dev\world-drive\Build\Win64-20261223-202642-26535`(코드 = WD-046 최종본 `430adbd` = main 의 게임 코드, 실행 흔적 지움). CEO 첫 주행 기록 `Win64-20261222-230950-6124` 는 보존. 그 밖의 중간 패키지(143658 포함)와 `C:\dev\wd-glitch` 는 지웠다 — 아래 문단들이 가리키는 `Win64-20261223-143658-23562` 는 이제 없다.
- **winsync.sh 를 고쳤다**(스크래치패드): 강제 fetch(`+브랜치`), 새 브랜치에 없는 파일은 Windows 에서 지운다, 끝에 `SYNC_OK`. 고치기 전에는 조상 관계가 아닌 브랜치로 바꿀 때 조용히 실패해 옛 코드가 돌았다(WD-046 의 첫 Windows 결과가 무효였던 이유). 동기화 뒤 `git log --oneline -1` 이 Mac 과 같은지 본다.
- **WD-044 는 끝났다**(main `fb88308` 병합: 주행면 형식 `worlddrive-road-surface-v1`, 난제 교차로 여섯 형태 기하 기준 통과, v1 보존 기준 미달 → **D-17** 로 교차로 높이를 "통과 도로의 종단 형상을 따르는 면" 으로 바꾼다). **지금 병렬로 도는 것**: **WD-045**(전체 오프라인 생성기 — D-17, 전체 훑기 실패 5건, `Content/WorldData/Roads/santa_monica_surface.json`, 세 고리 연결 확인. 파이썬만)와 **WD-046**(C++ 로더·`?RoadSurface=` 옵션(v1 기본 유지)·일괄 충돌 생성·위치 검색·도로 이탈 복귀, 고정 표본 `Data/Roads/SurfaceCases/` 로 시험). 둘 다 fable 서브에이전트 worktree. 결과가 오면: WD-045 는 CTO 가 네트워크 차단 아래 시험 재실행 + **GPT Astra 6.3 독립 리뷰**(E 범주, 큰 변경) → 병합. WD-046 은 게임 코드라 독립 리뷰 필수 + Mac 격리·공유 빌드 + Windows 체인 + `mac-package-check.sh`(스테이징을 바꾸면) → 병합. 그 뒤 WD-047(전체 면을 UE 에서: 접지·교차로 전부·세 고리 자동 주행·성능·패키지). 세션이 끊겨 결과가 없으면 `git worktree list` 로 찾아 커밋 여부를 보고, 없으면 `DEVELOPMENT_ORDERS.md` 와 CONSULT-039 로 다시 시킨다.
- **CHANGELOG.md 사고**: `96f51e3`(오전 WD-030 문서 커밋)에서 CTO 의 스크립트가 파일을 비웠고 저녁에야 발견해 복구했다(`7c7577a` 판 + WD-029~044 요약). 문서를 스크립트로 고친 뒤에는 `git diff --stat` 로 줄 수를 본다.
- **오늘 추가로 끝난 것 (2차 문단 이후)**: WD-042 다운타운 블록 도로 데이터 + 도로망 v2(노드 124·엣지 132·9.46 km·고리 9. 외부 요청: Overpass 2회 — 승인은 1회였고 첫 요청이 HTTP 406 이라 재요청, CEO 에게 보고함 — USGS 526회). Cesium ion 사용량 확인(12월 16세션, 한도 미소진 — 429 는 일시 제한이었다), **패키지 게임에서 실제 지도 첫 성공**(`win-map-check.bat` PASS). CEO 승인 받은 것: Windows 실제 지도, CC0 에셋, OSM·USGS 요청. 아래 2차 문단의 "CEO 에게 물어 둔 것" 중 ①②③ 은 해결됐고 ④(새 패키지로 달려 본 느낌)만 남았다.
- **Windows PC 주의**: `-ExecCmds="<콘솔 변수>; Automation RunTests …; Quit"` 조합은 끝나지 않고 멈춘다(두 번 겪음). 멈춘 `UnrealEditor-Cmd.exe` 가 DLL 을 잡아 다음 `win-build.bat` 이 LNK1104 로 실패한다 — 빌드 전에 `tasklist | findstr UnrealEditor` 로 확인하고 내가 띄운 것이면 PID 로 끝낸다.
- **아티팩트**(CEO 용 "WORLD DRIVE 개발 현황", 원본 `Saved/Reports/dev-status/`)에 아직 없는 것: 실제 지도 재확인(ion 16세션·패키지 성공·새 캡처), WD-042, 도로망 2단계 설계(D-16), WD-043.

**2026-12-23 오후 갱신 (2차). 진행 중인 구현 없음. main = origin/main = `09589b7` 이후(문서 커밋), 작업 트리 깨끗.** 오늘 병합: WD-028~041 열네 건(바퀴 / 캡처 24장·화면 검수 / 계기판 HUD / 도로망 데이터 / 그래픽 1~4차 / 패키지 지도 수정 / 운전 과제 / 일시정지 메뉴 / 지도 요청 차단기 / 정지선 표식). Mac 에디터·Windows 에디터·Windows 패키지 119개 통과, RX 590 기본 품질 18.3 ms. CEO 가 CC0 에셋 내려받기를 승인했고(Poly Haven·ambientCG 만) 그래픽 4차에 썼다 — 목록 `Art/ThirdParty/MANIFEST.md`. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261223-143658-23562`(실행 흔적 지움, 코드는 main 과 같고 빌드 표시는 병합 전 해시). CEO 용 아티팩트는 오후 작업까지 반영했다(원본 `Saved/Reports/dev-status/`). **돌고 있던 것**: 최종 Windows 캡처 24장의 독립 화면 검수(`Saved/Evidence/WD-040/screen-review.md` — 없으면 `SCREEN_REVIEW.md` 대로 다시 맡긴다. 결과를 아티팩트의 검수 인용 블록에 반영). **다음 후보(승인 없이 가능)**: ① 검수가 남길 지적 ② Windows 패키지 게임 시험의 간헐 실패(완료 표식 없이 로그 종료, TD-37) 원인 ③ 실제 종료(QuitGame)의 자동 확인 방법(WD-037 미검증) ④ 시작 화면("실제 지도 / 연습 코스" 선택) ⑤ 도로망 2단계(런타임 주행면·교차로 — B 범주라 GPT Astra 6.3 협의, `docs/ROAD_NETWORK_PLAN.md`) ⑥ 주행 중 프레임 측정(자동 주행 + CSV 프로파일러) ⑦ 부채 TD-32~38. **실제 지도(2026-12-23 오후 해소)**: CTO 가 ion 사용량을 확인 — 12월 16세션뿐, 429 는 일시 제한이었다. 패키지 게임으로 실제 지도가 처음 끝까지 열렸고(`win-map-check.bat` PASS) 차단기 신호도 정상. 실제 지도 요청은 다시 해도 되지만 필요한 만큼만(오늘 누계 11세션). 남은 것: 루트 안내 판이 OSM 출처 표시에 닿는 문제(KNOWN_ISSUES 마지막 항목 — 고칠 것), 실제 지도의 뭉개진 타일·낮은 태양 그늘에 대한 화면 대책(art-direction.md 의 실제 지도 프리셋), 주행 중 프레임. **CEO 가 OSM·USGS 도로 데이터 요청을 승인**(OSM 질의 1회 + USGS 약 1,200회) → **WD-042 구현 중**(서브에이전트 worktree: 다운타운 블록 도로 데이터 받기와 도로망 재생성. 돌아오면 요청 수·불변 확인 → 병합 → 도로망 2단계(런타임 주행면·교차로)는 B 범주라 GPT Astra 6.3 협의부터). **CEO 답 대기**: 새 패키지로 달려 본 느낌(과제 판정 수치·모션 블러·신호등·기어 R 표시).
- **오늘 병합 (모두 독립 리뷰를 거침)**: WD-028 바퀴 세우기 / WD-029 캡처 13장 + 화면 검수 절차 `SCREEN_REVIEW.md` / WD-030 계기판 HUD + 맵 표시 / WD-031 도로망 1단계 데이터(`docs/ROAD_NETWORK_PLAN.md`) / WD-032 그래픽 1차(빛·하늘·품질 단계) / WD-033 그래픽 2차(노면·방호벽·주변) / WD-034 패키지에 Cesium 콘텐츠 쿡 / WD-035 운전 과제(직선·한 바퀴·정지선, Enter) / WD-036 그래픽 3차(톤·나무·건물·차량 마감).
- **통합 상태**: main 은 Mac 에디터·Mac 패키지·Windows 에디터·Windows 패키지 네 곳에서 106개 통과. 최종 Windows 캡처의 독립 화면 검수 NG 0. RX 590(2560x1440, 정지 장면): 개편 전 14.1 ms → 기본(Medium) 17.0 ms. 최신 Windows 패키지 `C:\dev\world-drive\Build\Win64-20261223-113318-20419`(실행 흔적 지움). CEO 의 첫 주행 기록이 든 `Win64-20261222-230950-6124` 는 그대로 둔다.
- **다음에 할 것 (CTO 가 고른다 — 사람·승인 없이 가능한 순서)**:
  1. **TD-31 실제 지도 요청 폭주 방지**: 타일셋 로드 반복 감지(N초 안에 M회면 끊고 연습 코스로), 지도 연결 감시 기본값. 실제 네트워크 검증은 한도가 풀린 뒤. `WorldDriveCesiumWorld.cpp`·`WorldDriveGameMode.cpp` — B 범주(Cesium 연동)라 GPT Astra 6.3 협의 대상.
  2. **화면 검수가 남긴 것**(`Saved/Evidence/WD-036/screen-review.md`): 유리가 순검정, 관중석 건물이 상자 같음, 햇볕 든 노면의 알갱이, HUD 판이 붉은 보닛 위에서 탁함(WD-030 범위 — 판 불투명도), 캡처 장면 추가(반대쪽에서 본 조향, 오른쪽 조향, 주행 중 옆모습, 한 바퀴 도착·정지선 결과 화면). 코드로 만든 형태의 한계 — 더 올리려면 실제 에셋(아래 CC0 승인).
  3. **일시정지 메뉴(계속·다시 시작·조작 방법·종료)와 시작 화면**(PRODUCT-002 에서 뒤로 민 것). 시작 화면은 "실제 지도 / 연습 코스" 선택과 함께.
  4. **도로망 2단계(런타임 주행면·교차로 패드)** — `docs/ROAD_NETWORK_PLAN.md`. B 범주라 협의 필수. 고리가 있는 도로망은 새 데이터가 필요(아래 승인).
  5. 부채 TD-32~36, 주행 중 프레임 측정(자동 주행으로 CSV 프로파일러 — 지금은 정지 장면만 쟀다).
- **실제 지도 — 요청 중단 중 (WD-034 사고)**: Windows 에디터 실행으로는 처음 열렸다(`Saved/Screenshots/WorldDrive/windows-map-20261223/`, 그래픽 개편 전). 패키지에서는 Cesium 콘텐츠가 빠져 열리지 않았고(수정·병합함), 수정 전 실행 한 번이 타일셋 로드를 7,362회 되풀이한 뒤 Google 이 HTTP 429 를 준다 — 월 무료 한도 소진 가능성. **CEO 가 Cesium ion 사용량을 확인해 주기 전에는 실제 지도 요청을 하지 않는다.** 패키지에서 지도가 끝까지 열리는지, 새 톤·차량 손질이 실제 지도에서 어떻게 보이는지는 미확인. 토큰은 Windows 체크아웃의 `Config/Secrets.ini` 에만 있다.
- **CEO 에게 물어 둔 것 (답 대기)**: ① Cesium ion 사용량 확인 ② 다운타운 블록 도로 데이터용 OSM 질의 1회 + USGS 고도 조회 약 1,200회 ③ 그래픽용 CC0 에셋(Poly Haven·ambientCG) 내려받기 ④ 새 패키지로 다시 달려 본 느낌(과제의 판정 수치·모션 블러·신호등은 사람 확인이 필요한 제안값).
- **CEO 피드백으로 확정된 것**: 키보드 조향은 그대로 둔다. 변속 왕복(CONSULT-026)은 CEO 가 언급하지 않았다 — 손대지 않는다.
- **오늘 배운 것**: ① 화면을 본 사람(CTO 포함)의 "정상" 은 근거가 아니다 — 림 방향을 두 번 틀렸고 원본 에셋 대조가 잡았다. 화면은 만든 쪽이 아닌 눈이 체크리스트로 본다. ② 격리 사본 빌드 통과가 공유·Windows 빌드 통과를 뜻하지 않는다(유니티 묶음이 다르다 — WD-036). ③ 외부 요청을 내는 첫 실행에는 반복 감시를 걸고 들어간다(WD-034). ④ 구현자의 보고는 코드의 실제 순서와 대조한다(WD-035 에서 자문이 반증). ⑤ 병렬 worktree 는 각자 `WD_ISO_DIR` 를 쓰고, 끝난 사본·worktree 는 바로 지운다(디스크 98%까지 찼었다). `mac-package-check.sh` 의 사본은 한 곳이라 동시에 돌리지 않는다.
- **Windows 동기화**: 스크래치패드의 `winsync.sh <브랜치>` 는 추적 텍스트만 옮긴다. LFS 파일은 따로 `scp`: `Content/Maps/TestTrack.umap`(먼저 `attrib -R`), `Content/Track/Textures`·`Materials`. 엔진에서 복사하는 에셋(차량·나무)은 그 PC 에서 `Scripts\import-engine-vehicle.bat`. 세션이 바뀌어 스크립트가 없으면 2절 WD-020 의 번들 절차로 다시 만든다(checkout 경로에 `Content/WorldData Data Art` 포함). RX 590 프레임 측정 방법은 `DEVELOPMENT_RESULTS.md` WD-032.
- 이 절은 작업을 끊을 때마다 갱신한다(PO 지시 2026-12-22, `CLAUDE.md` "핸드오프").

### 1. 상태
- **Git**: `main` = `origin/main` (WD-027 까지 병합). 진행 중인 브랜치·미커밋 변경 없음 (시작할 때 `git status -sb`, `git log --oneline -5` 로 확인하고 다르면 실제 상태를 따른다).
- **끝난 지시서** (모두 GPT Astra 6.3 독립 리뷰 통과, main 병합·푸시): WD-001 지도 서비스 접근 격리 / WD-006 스로틀 연동 변속 / WD-007 차량 소리(절차 합성) / WD-009 도로 이탈 자동 복귀 / WD-008 드라이브 루트 / WD-002 캡처·맵 도구 / WD-010 루트 화면 캡처 / WD-011 Esc·P 일시정지와 조작 안내 / WD-004 Windows 첫 실행 준비(Mac 에서 가능한 부분) / WD-012 일시정지 중 소리 정지 탐침(CTO 승인, 탐침뿐) / WD-013 Mac 패키징 점검 / WD-014 F 키 일시정지 시험(CTO 승인, 시험뿐) / WD-005 실제 지도 시작 감시(기본 꺼짐) / WD-015 차량 값을 설정으로(TD-09, Codex 리뷰) / WD-016 화면 안내(Codex 리뷰) / WD-017 패키지 게임의 차량 설정 확인(Codex 리뷰) / WD-018 첫 주행 준비(실행 스크립트·안내서, CTO 승인) / WD-019 주행 기록기·표시 키(Codex 리뷰) (WD-009·008·002·010 의 리뷰는 Codex 한도 초과로 Fable 5.2 대체 검토, WD-011·WD-004·WD-013·WD-005 는 Codex).
- **자동화 테스트**: 개수는 `PROJECT_STATUS.md` 0장 (마지막 확인: 격리 실행 72개 Success. 패키지된 Mac 게임으로도 72개 — WD-019 뒤 재확인).
- **Windows (WD-020, 2026-12-22)**: 실제 PC 에서 에디터·게임 타깃 빌드, 자동화 72개, 패키징, 패키지 게임 72개 통과. WD-021 로 Cesium v2.32.0 을 설치해 **건너뜀 허용 없이** 에디터·패키지 게임 모두 PASS. **화면 없이(`-nullrhi`)·오프라인** 으로 돌린 것이다.
- **한 번도 안 된 것**: 사람의 직접 주행·소리 청취, Windows 에서의 화면 렌더링·Cesium·성능 측정, G29 실기기, 실제 네트워크 통합 시험.

### 2. 다음 실행 — CTO 가 고른다
- **직전 작업 (2026-12-22)**: WD-002 를 앞당겨 끝냈다(WD-008 화면을 볼 방법이 없어서). 이제 `./Scripts/mac-capture.sh` 는 공유 체크아웃에서도 안전하다(실행마다 새 폴더, 지도 접근 차단). 이어서 WD-010 으로 캡처가 4장(추적·운전석·체크포인트 통과·도착)이 됐다. **드라이브 루트의 대기·주행 중·통과 알림·도착 패널을 테스트 트랙·추적 카메라에서 PNG 로 확인**했다: 모두 읽히고 다른 HUD 와 겹치지 않는다. 도착 패널은 차 위쪽에 놓여 진행 방향 지평선을 덮고, 글자에 배경이 없어 밝은 하늘에서는 대비가 낮다(PO 판단 대상). PO 가 볼 사본: `Saved/Screenshots/WorldDrive/20261222-WD-010-evidence-copy/`.
- **WD-011 (2026-12-22)**: Esc/P 일시정지와 조작 안내 상자. 한 번 누르면 한 번 실행되는 명령 다섯(C·R·F·Backspace·일시정지)은 이제 Pressed 트리거다 — 새 단발 명령을 추가하면 `MakePressAction` 을 쓴다. 멈춘 동안에는 `PlayerTick` 이 돌지 않고 `PostProcessInput` 만 돈다. 캡처는 5장(`05_pause.png`). 남은 것: 실제 키보드·PIE·포커스 전환, 귀로 듣는 확인(합성이 멎는 것은 WD-012 로 확인. F 키 풀림 시험은 WD-014 로 추가), 종료·설정 메뉴.
- **WD-004 (2026-12-22)**: 테스트의 성공·실패는 이제 `Scripts/Dev/check_automation_log.py` 가 정한다(Mac·Windows 공통). **테스트를 추가·삭제·개명하면 `Scripts/Dev/expected-tests.txt` 를 함께 고친다** — 안 고치면 기본 전체 실행이 실패한다(전체 성공 로그로 `--write-expected`). Windows 배치 파일은 전부 다시 썼고 `win-first-run.bat` 이 첫 실행을 한 번에 돈다 — **실행된 적 없음**. 패키징하면 `Config/Secrets.ini` 가 패키지에 들어가던 설정을 막았다(`DefaultGame.ini [Staging]`) — **실제 패키지로 미확인**. Mac 패키징(`RunUAT BuildCookRun -platform=Mac`, 격리 사본)은 쿡에서 `CesiumRuntime` 로드 실패로 끝났다.
- **WD-013 (2026-12-22)**: `./Scripts/mac-package-check.sh` 가 전용 사본(`$TMPDIR/worlddrive-package`, 약 7~10 GB — 쌓이면 통째로 지워도 된다)에서 Mac 패키지를 만들어 확인한다. 실증된 것: `Secrets.ini` 금지 규칙이 동작(음성 대조 포함), 도로 JSON 스테이징, **패키지된 게임으로 자동화 전체 통과**. Mac 쿡은 `-unrealexe=` 로 앱 안 실행 파일을 써야 한다(KI-43). 패키징·스테이징 설정을 바꾸면 이 스크립트를 돌린다.
- **WD-005 (2026-12-22)**: 실제 지도 시작 감시가 들어갔다 — **기본 꺼짐**(`Config/DefaultGame.ini [WorldDrive.World] MapConnectTimeoutSeconds=0`). 켜면 제한 시간 안에 루트 타일셋이 없을 때 테스트 트랙으로 대체한다. 실제 네트워크로 검증한 적이 없어 켜지 않았다 — PO 가 실제 네트워크 시험을 승인하면 `DEVELOPMENT_RESULTS.md` WD-005 의 최소 절차(`-WDMapConnectTimeout=30`)로 확인하고 켠다. CR-24·KI-15 는 열림(루트 이후 하위 타일 전멸은 미복구).
- **WD-015 (2026-12-22)**: 차량 물리·변속 값이 설정으로 나왔다 — `Config/DefaultGame.ini [/Script/WorldDriveVehicle.WorldDriveVehicleTuning]`(지금은 값 없음 = 코드 기본값, 동작 불변을 프레임별 CSV 로 확인). **PO 주행 뒤 값 조정은 이 섹션을 고치고 다시 실행**하면 된다(재컴파일 없음). 한 번만 바꿔 보기: `WD_PHYSICS_ARGS='-UseFixedTimeStep -FPS=60 -ini:Game:[/Script/WorldDriveVehicle.WorldDriveVehicleTuning]:MaxTorque=400' ./Scripts/mac-isolated-test.sh WorldDrive.Functional.TestTrack.PhysicsBaseline`. 값이 하나라도 틀리면 전체가 기본값으로 돌아가고 Error 로그 — 시작 로그의 "차량 설정:" 줄로 확인한다. 값을 바꾸면 `PhysicsBaseline` 판정(0→100 ≤ 9.45 s, 타력 0.02~0.08 g)도 같이 봐야 한다. 미검증: 패키지·`Saved/Config`·Windows 에서의 덮어쓰기.
- **WD-016 (2026-12-22)**: 대체 사유와 차량 설정 거부가 화면 위 가운데 상자에 15초 뜬다(`AWorldDriveGameMode::ShowScreenNotice` — 다른 안내도 이 함수로 띄우면 된다). 캡처는 6장(`06_notice.png`). **공유 체크아웃에서 캡처하기 전에 `./Scripts/mac-build.sh` 를 먼저 돌린다**(격리 사본에서만 빌드하면 공유 쪽 실행 파일이 옛것이다). 미검증: 실제 지도 화면·다른 해상도.
- **WD-017 (2026-12-22)**: 패키지된 Mac 게임에서도 차량 설정이 읽힌다. PO 가 패키지 앱에서 값을 바꿔 보려면 저장 폴더의 `Saved/Config/<플랫폼>/Game.ini` 에 `[/Script/WorldDriveVehicle.WorldDriveVehicleTuning]` 섹션을 적는다 — **배열은 `+` 없이 키를 반복**한다(붙이면 전체가 거부되고 화면 안내가 뜬다). Mac 패키지 앱의 저장 폴더는 `~/Library/Containers/com.YourCompany.WorldDrive/Data/Library/Application Support/Epic/WorldDrive/Saved/`. Windows 경로는 미확인(첫 실행 로그에서 확인). `mac-package-check.sh` 는 이제 5단계(차량 설정 양성 대조)까지 돈다.
- **WD-018 (2026-12-22)**: PO 첫 주행은 `./Scripts/mac-play.sh` 와 `docs/FIRST_DRIVE.md` 로 한다(S-01 을 안내할 때 이 둘을 가리킨다). PO 가 느낌을 말하면 안내서 4장의 대응표에서 값을 찾아 `--tune` 으로 바로 바꿔 보게 한다. 검증 실행은 `WD_PLAY_QUIT_AFTER=40 ./Scripts/mac-play.sh --no-build`(소리 끔, 자동 종료).
- **WD-019 (2026-12-22)**: 사람이 띄운 실행은 주행 기록(`drive.csv`)을 남기고 `M` 으로 "여기 이상함" 을 표시할 수 있다. **PO 가 주행 뒤 `Saved/PlayLogs/<폴더>` 이름을 알려 주면** `python3 Scripts/Dev/summarize_drive_log.py Saved/PlayLogs/<폴더>` 로 표시 앞뒤 구간·변속·왕복 변속(KI-16)·아주 짧은 프레임(KI-11)을 본다. 새 단발 키를 넣을 때는 `SetupInputComponent` 에서 일시정지 바인딩 **위에** 넣는다(일시정지가 먼저 실행돼야 한다). 창 실행에서 시작 직후 1 ms 대 프레임이 한 번 관찰됐다(정지 상태, 영향 미확인 — KI-11 과 함께 볼 것).
- **WD-020 (2026-12-22)**: Windows 첫 실행. **Windows PC**: `ssh -o BatchMode=yes jwon3@192.168.0.2` (PO 의 집 네트워크, 키 로그인, 관리자. Windows 10 22H2, Ryzen 5 3600XT, RAM 16 GB, RX 590 8 GB, C: 여유 약 100 GB). 체크아웃 `C:\dev\world-drive`(GitHub 접근 없음 — Mac 에서 `git bundle create <파일> main <브랜치>` → `scp` → 그 PC 에서 `git fetch <번들> <브랜치>:refs/remotes/bundle/<이름>` → `git checkout refs/remotes/bundle/<이름> -- Scripts Source ...` + `git reset --soft`. 맵 파일은 LFS 스머지를 건너뛰어 `git status` 에 M 으로 보이는 것이 정상). 실행: `ssh ... "cd /d C:\dev\world-drive && Scripts\win-first-run.bat"`(약 2분, 처음은 15분), 보고서는 `Saved\Logs\win-first-run-*.txt` 를 `scp` 로 회수. 한글 출력은 `iconv -f cp949 -t utf-8`. zsh 에서 ssh 옵션은 배열로(`O=(-o BatchMode=yes ...)`). PC 가 꺼져 있거나 주소가 바뀌었으면 PO 에게 묻는다.
- **WD-026 (2026-12-23)**: 도착하면 최고 기록 대비 ±초. 기록 파일은 사람 실행만 쓴다(`Saved/Records/route-best.tsv` + `.bak`). 엔진의 `IFileManager::Move(…, bReplace)` 는 목적지를 먼저 지우고 실패하면 수 초 재시도한다 — 안전한 교체에는 `IPlatformFile::MoveFile` 과 `.bak` 을 쓴다. 파일 실패 경로는 동작 주입(`FDriveRouteRecordFileOps`)으로 시험한다. 리뷰에 근거를 적을 때 **시험이 넣은 입력과 실제 측정을 섞지 않는다**(0.3 m 를 실측이라 적었다가 정정받음).
- **WD-025 (2026-12-23)**: 화면 가독성과 빌드 표시. 주행 기록의 START 줄에 `build=` 가 있어 어느 패키지의 기록인지 안다(에디터 실행은 "개발 실행"). **배치 파일을 파이썬 문자열 치환으로 고칠 때 `:label` 을 그냥 찾으면 `goto :label` 줄에 먼저 걸린다 — 세 번 본문을 망가뜨렸다. 줄 머리(`\r\n:label\r\n`)로 찾고, 고친 뒤 라벨·goto 대응과 중복을 기계로 검사한다.** Windows 출력은 UTF-8 과 cp949 가 섞여 `iconv` 가 죽을 수 있다 — `LC_ALL=C tr -cd '\11\12\40-\176'` 로 ASCII 만 남겨 본다.
- **WD-024 (2026-12-23)**: PO 의 표시(M) 구간에서 나온 첫 수정 — 방호벽 마찰. **컴포넌트의 물리 재질을 생성자에서 적용하면 에디터 자동화는 통과하고 쿠킹만 실패한다**(CDO 생성 중 GEngine 없음) → 게임 코드를 바꾼 지시서는 Windows·Mac 패키징까지 돌린다. 주행 기록 분석법: `python3 Scripts/Dev/summarize_drive_log.py <폴더>` 로 표시 구간을 보고, 그 앞뒤를 csv 에서 0.5초 간격으로 뽑아 위치·방향·기어·rpm 을 본다. Windows 패키지의 주행 기록은 `<패키지>\WorldDrive\Saved\DriveLogs\<시각>\drive.csv`.
- **WD-023 (2026-12-23)**: Cesium for Unreal 은 **필수 플러그인**이 됐다(없으면 빌드 실패 — 새 PC 는 `install-cesium` 먼저). 패키지에서만 플러그인이 꺼지던 결함 때문이다. **교훈: 에디터 `-game` 자동화가 통과해도 패키지된 게임은 다를 수 있고, 오프라인을 강제하는 시험은 시작 흐름의 결함을 못 본다.** Windows 동기화는 스크래치패드의 `winsync.sh <브랜치>`(없으면 2절 WD-020 의 번들 절차대로 다시 만든다. zsh 에서 `$B:refs` 는 `${B}:refs` 로 써야 한다). 실제 지도를 패키지에서 띄우는 확인은 PO 승인(토큰·Google 요청) 뒤.
- **WD-022 (2026-12-22)**: SSH 에서도 화면을 그릴 수 있다 — `-RenderOffscreen`(창 없이 GPU). `ssh ... "cd /d C:\dev\world-drive && Scripts\win-capture.bat"` → PNG 6장을 `scp` 로 가져와 본다(화면을 바꾼 지시서는 Mac 캡처와 함께 이것도). 창을 띄우는 실행은 SSH 에서 죽는다. 이 모드의 프레임 수치는 상한·해상도 문제로 성능 수치가 아니다 — 진짜 성능(S-04)은 그 PC 의 로그인된 화면에서, 상한을 풀고(`t.MaxFPS 0` 등 원인 확인부터) 재야 한다.
- **Windows 에서 다음에 할 것 (PO 승인·참여 필요)**: ① (끝남, WD-021: 그 PC 에 Cesium 설치됨 — 이제 Windows 테스트는 `WD_ALLOW_SKIPS` 없이 돌린다. `win-first-run.bat` 은 스스로 허용을 켜므로 엄격한 판정은 `win-test.bat`·`win-package-test.bat` 을 직접 실행. 최신 패키지 `Build\Win64-20261222-230950-6124`) ② 화면 렌더링·RX 590 프레임 측정(S-04) — SSH 세션은 화면이 없다. PO 가 그 PC 앞에서 패키지 `Build\Win64-*\WorldDrive.exe` 를 띄우거나, 로그인된 세션에서 예약 작업으로 띄우는 방법을 PO 와 정한다 ③ 사람 주행.
- **다음 후보**: Game Director 의 결론은 "네 가지만 만들고 멈춘다" 였고 네 가지(WD-018·019)가 끝났다. 남은 것: ① 주행 카메라 최소 개선·KI-11 보호는 **PO 주행 뒤** ② 그 밖에 새로 만들기 전에 PO 주행 결과를 기다린다(패키지 게임 테스트는 WD-019 뒤 다시 확인했다). **PO 만 할 수 있는 것**: S-01 직접 주행(`./Scripts/mac-play.sh`, 안내서 `docs/FIRST_DRIVE.md`), S-02 Windows(`Scripts\\win-first-run.bat`), 실제 네트워크 시험 승인.
- **WD-002 에서 남은 것**: 실제 지도 캡처의 실패 경로(로드 실패·시간 초과·도중 월드 교체)는 실행해 본 적 없음, 공백·괄호 경로, `win-create-map.bat` Windows 실행. 실제 지도 캡처는 `WD_ALLOW_MAP_CAPTURE=1` + PO 승인.
- **WD-008·009 에서 남은 것**: 도착 패널이 Backspace 전까지 화면 가운데에 남음(자동 축소 여부는 PO 주행 뒤), 실제 지도·운전석 카메라에서의 루트 화면 미확인, 실제 지도 모드 실경로 미실행, Pawn 소실 시 재스폰(CR-03 잔여), 실제 주행으로 막다른 끝을 넘는 시험. 상세는 `DEVELOPMENT_RESULTS.md` WD-008·WD-009.
- **Codex**: 2026-12-22 오전에는 사용 한도 초과(CONSULT-009~012 는 Fable 5.2 대체 검토), 13시대에는 응답했다(CONSULT-013 은 Codex 리뷰 + 재심). 새 세션은 먼저 Codex 를 시도하고, 안 되면 대체 검토. CONSULT-014(WD-004)도 Codex 가 네 번 응답했다. CONSULT-015(WD-013)도 Codex. CONSULT-016~022(WD-005, WD-015~019)도 Codex. 다음 번호 **CONSULT-023**.

### 3. 그 다음 (Game Director 기획 검토 2026-12-22 순서)
주행 카메라 최소 개선(속도 연동 시야각, 기본값 보수적) → WD-004 Windows 첫 실행 준비(Mac 에서 가능한 부분). (WD-002 캡처·맵 도구, 일시정지·조작 안내는 끝남.)
만들지 않기로 한 것: 교통 AI, 지도 확장·미니맵·내비, 에셋 없는 운전석 실내, 장치 없는 G29·FFB 세부 구현.

### 4. 차단 (PO 필요 — 이 항목들만 멈춰 두고 나머지는 계속)
- **S-01 직접 주행·청취**: 드라이브 루트 화면(위 가운데 줄, 기둥 표식, 도착 패널이 읽히고 가리지 않는지), 도로 이탈 자동 복귀의 위치·방향, 조작감, 감속(엔진 브레이크 0.03), 변속, 소리(출력 0.25배로 낮춰 둠 — 귀로 맞추지 않은 값), 실제 지도 화면 수용 여부.
- **시작 차로 보정**: 원인은 차량이 놓이는 쪽의 `cycleway=lane` 이 폭·오프셋 계산에 없다는 것. 중심선 가정에 따라 오프셋이 +7.0 / +6.6 / +5.85 / +4.95 m 로 갈리고 OSM 만으로는 확정 불가(CONSULT-002). Google 화면을 보고 숫자를 맞추지 않는다. PO 주행에서 화면을 본 뒤 확정.
- **Windows PC·G29**: S-02 첫 빌드(PO 가 `Scripts\win-first-run.bat` 하나를 실행하고 `Saved\Logs\win-first-run-<시각>.txt` 를 돌려주면 된다), S-04 성능 측정, M-02 G29 백엔드.
- **실제 네트워크 통합 시험**: `WD_ALLOW_MAP_SERVICE_TESTS=1 ./Scripts/mac-test.sh WDIntegration` (외부 사용 승인 필요). 승인되면 WD-005 시작 감시도 함께 검증해 켠다(절차: `DEVELOPMENT_RESULTS.md` WD-005 "미검증").

### 5. 일하는 방법 (이번 세션에서 검증된 것)
- **검증**: `./Scripts/mac-isolated-test.sh [필터]` — 작업 트리를 임시 사본에 복사하고 외부 통신을 막은 채 빌드 + 테스트(3~4분). 공유 체크아웃에서는 `./Scripts/mac-build.sh` 와 오프라인 `./Scripts/mac-capture.sh`(새 폴더에 저장)만 돌리고 `mac-test.sh`(로그 덮어씀)·맵 생성(추적 중인 맵을 바꿈)은 직접 돌리지 않는다. 프레임률 점검: `WD_PHYSICS_ARGS="-UseFixedTimeStep -FPS=30" ./Scripts/mac-isolated-test.sh WorldDrive.Functional.TestTrack` (120 도).
- **필수 테스트**: 기본 전체, 차량·주행 변경 시 30·120 fps 주행 테스트, `PhysicsBaseline`(0→100 km/h ≤ 9.45 s, 타력 0.02~0.08 g).
- **자문 호출**: `codex exec -m gpt-6.3-astra -c model_reasoning_effort='"high"' -s read-only -o <답변 파일> "$(cat <요청 파일>)" < /dev/null`. 요청은 Context / Problem / Evidence / CTO 초기 판단 / Alternatives / Questions 로 압축. 원문은 `Saved/Evidence/CONSULT-00N/` 에 두고 `TECHNICAL_CONSULTATIONS.md` 표에 한 줄. 다음 번호는 **CONSULT-023**. Codex 가 토큰·한도 부족으로 안 되면 Fable 5.2 서브에이전트(`model: fable`)로 대체 검토하고 대체임을 기록한다(CLAUDE.md).
- **독립 리뷰**: CTO 세션이나 서브에이전트가 구현한 게임 코드 변경은 승인 전에 GPT Astra 6.3 리뷰. 이번 세션에서 리뷰가 실제 결함을 매번 찾았다(격리 우회, 공중 1단 강제 등) — 생략하지 않는다. 지적 중 싸고 실질적인 것은 고치고, 실제 네트워크·하드웨어가 있어야 하는 것은 부채로 적는다.
- **서브에이전트**: Agent 도구. 기획은 `model: fable`(Game Director), 구현·조사는 기본 모델. 지시에는 작업 ID·목표·관련 파일·변경 범위·완료 기준·반환 형식(300 토큰 안팎)만 넣는다. 보고는 저장소와 대조한 뒤 쓴다. 독립된 구현은 맡기고 CTO 는 검증·리뷰·통합을 한다(WD-007 이 이 방식).
- **Git**: `review/<작업 ID>` 브랜치 → 구현 커밋 / 문서 커밋 분리 → 승인 뒤 `git merge --no-ff` 로 main → `git push origin main`. 강제 푸시 금지. 커밋 메시지 끝: `Co-Authored-By: Claude Fable 5.2 <noreply@anthropic.com>` (세션이 안내하는 이름을 따른다).
- **문서**: 작업마다 `DEVELOPMENT_ORDERS.md` 표의 상태, `DEVELOPMENT_RESULTS.md` 에 짧은 결과, `CODE_REVIEW.md` 에 판정, `TASKS.md`, `CHANGELOG.md`, 수치는 `PROJECT_STATUS.md` 0장, 그리고 이 절. 그 밖의 문서는 내용이 바뀔 때만.

### 6. 함정 (이번 세션에서 겪은 것)
- UE 자동화 필터는 부분 문자열 일치 — 기본 실행에서 뺄 시험은 이름에 `WorldDrive` 를 넣지 않는다 (`WDIntegration.*` 외부 요청, `WDNegative.*` 일부러 실패, `WDAudioProbe.*` 오디오 장치 필요).
- `AddExpectedMessage` 의 패턴은 정규식 — 괄호를 넣으면 일치하지 않는다.
- 접지·기어·rpm 은 물리 스레드 출력이라 한두 프레임 늦다. 순간이동 직후의 접지 값을 믿지 않는다.
- Chaos 는 스로틀을 제곱해서 쓴다(페달 0.6 = 토크 36%). 수동 변속 모드에서 변속 중 현재 단은 0 이고, 목표 단을 다시 보내면 변속 시간이 처음부터 다시 간다.
- 키 입력 주입은 다음 프레임에 반영된다(30 fps 에서 눈에 띈다).
- 임시 폴더 경로가 심볼릭 링크(`/var/…`)면 UE 빌드가 PCH 를 찾지 못한다 — 실제 경로(`pwd -P`)를 쓴다.
- `sandbox-exec` 의 외부 차단은 이 Mac 의 LAN 주소까지 막지는 않는다. 차단 근거는 "Operation not permitted" 로그.
- `.umap` 은 Git LFS 잠금 대상이라 읽기 전용이다. 에디터는 그 위에 저장하지 못하고 이유 없이 false 만 돌려준다 (`mac-create-map.sh` 가 사본을 만든 뒤 쓰기를 연다).
- 백그라운드(`&`)로 띄운 셸 스크립트는 SIGINT 를 무시한다 — 중단 시험은 TERM 으로. UE 에디터는 TERM 에 바로 끝나지 않을 수 있다.
- 트리거 없는 Enhanced Input 액션은 일시정지 중 상태가 None 으로 덮여, 누른 채 일시정지를 풀면 `Started` 가 다시 난다. 단발 명령은 Pressed 트리거로 만든다. 같은 프레임의 `Started` 는 나중에 바인딩한 것부터 실행된다.
- `ADD_LATENT_AUTOMATION_COMMAND(X)` 는 `new X` 로 펼쳐진다 — 함수 호출 결과를 직접 넣을 수 없다(`FFunctionLatentCommand(...)` 로 감싼다). 일시정지 중 대기는 `FWaitFrames`(월드 시간이 멈춘다).
- 음성 확인(수정을 빼고 실패하는지 보기)은 `test_exit` 와 실패한 단언까지 본다. `if (false) return;` 같은 임시 코드는 `-Werror` 로 빌드가 깨져 "실패" 로 보인다.
- UE 는 프로젝트 `Config` 의 `.ini` 를 `[Staging]` 허용·금지 목록에 없으면 패키지에 넣는다(경고만). 비밀 파일은 금지 목록에 정확한 경로로 넣어야 한다(와일드카드 없음).
- 유니티 빌드·PCH 가 빠진 include 를 가린다. 새 파일을 넣었으면 가끔 `Build.sh … -DisableUnity -NoPCH` 로 본다(격리 사본에서).
- 배치 파일: `if errorlevel 1` 은 음수 종료 코드를 놓친다(문자열로 `"0"` 과 비교). `%~dp0..` 는 정규화되지 않는다(`for %%I in ("%~dp0..") do set "ROOT=%%~fI"`). 명령 뒤의 `REM` 은 주석이 아니라 인자다. 한글은 넣지 않는다.
- 파이썬 수정 스크립트와 `git commit` 은 `&&` 로 잇는다. `;` 나 줄바꿈으로 이으면 스크립트가 실패해도 커밋된다(이 세션에서 두 번 겪음).
- 셸 스크립트에서 `set -u` 일 때 `$VAR` 바로 뒤에 한글이 오면 한글까지 변수 이름으로 읽혀 죽는다 — `${VAR}` 로 쓴다.
- 삭제(`rm -rf`, `rsync --delete`)가 들어가는 스크립트는 대상 폴더가 자기 것인지 표식 파일로 확인하고, 환경변수로 대상 경로를 바꿀 수 없게 한다(CONSULT-015 P0).
- 백그라운드 작업 완료를 기다리는 반복문이 시간 초과로 끝났는지, 정말 끝났는지 구분한다(완료 표식 파일을 보고 나서 다음 단계를 돈다 — 이 세션에서 패키징이 덜 끝난 폴더로 게임을 실행했다).
- 시간을 직접 넣는 시험만으로는 틱 순서·일시정지 결함을 못 본다(WD-005 에서 리뷰가 P1 두 건을 찾았다). 실제 틱으로 도는 시험을 하나는 둔다. 일시정지 중 시간을 세지 않으려면 `bTickEvenWhenPaused=true` 로 틱하면서 시각 기준만 갱신한다(틱을 멈추면 풀린 첫 틱에 멈춘 시간이 들어온다). Cesium 은 `TG_PostUpdateWork` 에서 응답을 반영한다 — 그 결과를 보는 코드는 같은 그룹 + 선행 조건으로 뒤에 둔다.
- UE 의 설정 읽기는 `abc` 를 0 으로, `12x` 를 12 로 받아들이고 모르는 키는 말없이 버린다 — 프로퍼티로 바뀐 뒤에는 알 수 없으므로 `GConfig->GetSection` 으로 글자를 직접 본다(WD-015). Chaos 는 float 설정을 내부에서 정수(rpm 은 uint16)로 바꾸고, 토크 커브는 0~MaxRPM 20등분 표본만 읽는다(그보다 좁은 봉우리는 사라진다).
- `WD_PHYSICS_ARGS` 를 주면 기본 `-UseFixedTimeStep -FPS=60` 이 빠진다 — 다른 인자만 넣으려 해도 고정 스텝을 같이 적는다.
- 맵 URL 옵션(`?Key=값`)은 누구든 바꿀 수 있는 입력이다 — 화면·로그 문구에 `%s` 로 넣지 않는다(WD-016 리뷰 P1).
- 로그에서 "시험이 돌았다" 를 `Path={…}` 로 찾으면 시작 줄에도 걸린다 — 판정은 `check_automation_log.py` 로 하고 완료 줄(`Test Completed. Result={Success}`)을 본다(WD-017 리뷰 P1).
- Chaos 의 바퀴 상태는 `GetNumWheels()`(상태 배열 크기)로 순회한다. `WheelSetups.Num()`(설정 개수)은 물리 차량이 만들어지기 전에도 4 다.
- 주행 시험의 단언은 앞선 시험이 차를 어디에 두었는지에 좌우되지 않게 쓴다(단독 실행과 전체 실행을 둘 다 돌려 본다 — WD-019 에서 체크포인트 수 단언이 전체 실행에서만 깨졌다).
- UE 의 `FILEWRITE_NoReplaceExisting` 은 Mac 에서 기존 파일을 막아 주지 않는다. 덮어쓰지 않으려면 이름이 비어 있는지 직접 보고 고른다.
- 오디오는 `-nosound` 에서 아예 돌지 않는다. 소리를 내지 않고 재생 경로를 보려면 `-muteaudio`.

### 7. 알려진 한계 (고치지 않고 둔 것)
키보드 정속 시 2↔3단 왕복(KI-16) · 0→100 km/h 가 변속 변경으로 9.15 → 9.32 s · 연결 실패 시 테스트 트랙 대체 없음(KI-15/CR-24) · 소리 음색·음량 미확정.

> **2026-12-22 CTO 이관.** CTO 는 Fable 5.2(Claude Code 세션)다. Codex(GPT Astra 6.3)는 독립 기술 자문이다. 아래 "CTO 이관 인수 결과" 가 최신이며, 그 뒤의 절은 Codex 가 CTO 였을 때의 기록이다(보존).

## CTO 이관 인수 결과 · 2026-12-22 · Fable 5.2

**Git**: 브랜치 `review/WD-001`, HEAD `9f0f111` (구현 `bf6676d` + 문서). `main` = `origin/main` = `7cce722`. 작업 트리에 **관리 문서와 루트 문서의 미커밋 변경**이 있다 (Codex 의 WD-001 리뷰 기록 8개 + 이관 문서 개편). 게임 소스는 `bf6676d` 이후 변경 없음. 이관 세션은 커밋·푸시하지 않았다 (PO 지시).

**인수한 것**
- 문서: 루트 12개, `docs/management/` 8개 → 9개(`TECHNICAL_CONSULTATIONS.md` 추가). 소스 6천여 줄, 커밋 22개, 자동화 테스트(개수는 [PROJECT_STATUS](../../PROJECT_STATUS.md)).
- 직전 CTO 의 결정 D-01~D-08 → [재평가](DECISION_LOG.md#기존-결정-재평가). 리뷰 지적 CR-01~CR-24 → [등급 재평가](CODE_REVIEW.md#cto-이관-뒤-재평가--2026-12-22).
- 진행 중인 작업: **WD-001** (CHANGES_REQUESTED). 재제출 지시를 [CTO 개정판](DEVELOPMENT_ORDERS.md#wd-001-재제출-지시-cto-개정--2026-12-22)으로 바꿨다.

**현재 상태 한 줄**: Mac 에서 자동 테스트로 검증된 기술 시연. Windows 0회, 사람 주행 0회, G29 실기기 0회, 성능 측정 0회.

**미해결 기술 결정**
| 결정 | 상태 | 막고 있는 것 |
|---|---|---|
| 도로 높이에서 본 Google 사진측량 타일 화면을 받아들일지 | PO 주행(S-01) 대기 | 도로 확장(M-07), 표시 방식 |
| 시작 차로가 자전거 칸으로 보이는 원인과 보정 방식 | WD-003 조사 미착수 | 실제 지도 주행 품질 |
| 연결 실패 시 테스트 트랙 대체(CR-24, KI-15) | 미착수, 게임에서 재현 안 해 봄 | 실제 지도 안정성 승인 |
| G29 백엔드 선택(Logitech SDK / GameInput / RawInput) | Windows·실기기 대기. 협의 필수(B 범주) | M-02 이후 전부 |
| 변속 제어 방식(스로틀 연동 직접 제어 vs Modular Vehicles) | PO 주행 뒤. 협의 필수(B 범주) | M-05 |
| RX 590 렌더링 프리셋 | Windows 측정(S-04) 대기 | 성능 목표 판정 |
| 승인된 작업의 커밋·병합·푸시를 CTO 재량으로 할지 | PO 확인 대기 (D-13) | 작업 흐름 |

**우선순위** (D-12): ① S-01 PO 직접 주행 ② WD-001 재제출(1세션 한도) ③ WD-003 시작 차로·이탈 복구 ④ WD-004 Windows 첫 실행 준비 ⑤ WD-002 캡처·맵 도구 ⑥ S-02·S-04 (Windows PC).

**다음 세션 실행 계획**
1. `git status` 확인. 미커밋 문서를 커밋할지 PO 에게 확인(또는 PO 가 이미 지시했으면 수행).
2. WD-001 재제출 구현(B+) → 격리 검증 → `DEVELOPMENT_RESULTS.md` → REVIEW_REQUIRED.
3. GPT Astra 6.3 독립 리뷰 요청(CONSULT-002, E 범주) → CTO 판정.
4. PO 주행 결과가 있으면 그 "고칠 것" 을 지시서로.

**Codex 연동** (2026-12-22 확인): Codex CLI 0.178.0(`/opt/homebrew/bin/codex`), ChatGPT 로그인, `codex debug models` 에 `gpt-6.3-astra` 있음(기본 추론 강도 low). `codex exec -m gpt-6.3-astra -c model_reasoning_effort='"high"' -s read-only -o <파일> "<요청>" < /dev/null` 로 CONSULT-001 실제 수행. Codex 쪽 MCP 로 이 프로젝트에 연결된 것은 없다(앱 내장 도구만). 별도 "Codex 창구" Claude 세션은 더 이상 필요하지 않다 — CTO 가 직접 호출한다.

---

프로젝트 종료까지 [AGENTS.md](../../AGENTS.md)의 CTO 역할을 매번 문서에서 다시 인수한다. `codex exec` 호출 사이에 대화 기억이나 상주 실행은 없다. 이 문서가 다음 검토의 출발점이며 Claude Code의 마지막 개발 기록은 [SESSION_HANDOFF](../../SESSION_HANDOFF.md)에 둔다.

**최신 인계는 [WD-001 재개 지점](#wd-001-재개-지점)이다.**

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

## WD-001 재개 지점

2026-12-22 KST · `review/WD-001` · 검토 HEAD `9f0f11166b70a169f321a21cf05e2a45b871a04a`. 로컬 main과 origin/main은 `7cce722`. 원격 조회 없음. 착수 시 작업 트리는 깨끗했다. 이번 CTO 변경은 관리 문서만 미커밋으로 남긴다.

- [독립 판정](CODE_REVIEW.md#wd-001-1차-독립-리뷰) **CHANGES REQUESTED**. [1차 제출과 E-02](DEVELOPMENT_RESULTS.md) 대조 완료. 실행자: Claude Code 창구 세션, Codex 직접 실행 아님. 창구는 공유 경로·일반 실행이다. 다음 실행은 신규 격리 사본에서만 한다. 기존 증거는 보존한다.
- 다음은 [WD-001 재제출](DEVELOPMENT_ORDERS.md#wd-001-재제출-지시)이다. CR-17~23을 확인하고 최초 기준과 직전 제출 양쪽의 diff를 검토한다. 기대 로그가 단정 오류를 삼키는 반례, 명시적 허용 없는 요청 차단, 실행 전 구간 감시의 음성 대조가 핵심이다. 외부 접속 신고는 [위험 기록](RISK_REGISTER.md)에 남겼다. 재제출·후속 구현은 미착수다.
- CR-01 도구 보류 유지. WD-002는 BACKLOG다. KI-15 게임 영향과 실제 재진입, 실서비스 인증, 플러그인 없는 구성, Windows·패키지·G29·사람 주행·성능은 미검증이다. [PO 보고](CTO_REPORT.md#wd-001-검토-결과)에서 트랙 평가·장비 일정·외부 사용·지도 수용·MVP 결정을 확인한다. 루트 문서의 리뷰 대기 표기보다 최신 관리 판정이 우선한다.
