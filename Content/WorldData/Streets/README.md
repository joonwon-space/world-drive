# 길·물가·공원의 면과 자리 (다운타운 산타모니카)

`santa_monica_streets.json` (형식 `worlddrive-streets-v1`, WD-078 1b). 땅(`Content/WorldData/Ground`)을 차도·보도·공원·모래 같은 종류로 나눈 면, 차선에 쓸 중심선, 신호·정지·횡단, 나무의 자리. **아직 게임이 읽지 않는다. 보이는 것일 뿐 달리는 길이 아니다** — 달리는 길은 주행면(`Roads/santa_monica_surface.json`)이다.

- **출처·라이선스**: © OpenStreetMap contributors, **ODbL 1.0**. 높이는 땅 파일에서 왔고 그 일부는 U.S. Geological Survey 3DEP(퍼블릭 도메인)이다. OSM 파생 데이터베이스라 **ODbL 1.0** 으로 제공하고, 화면에 "© OpenStreetMap contributors (ODbL)" 를 표시한다. Google 자료는 쓰지 않았고, **Google 타일을 쓰는 화면에 그리지 않는다**(CLAUDE.md 데이터 규칙).
- **만들기** (네트워크 없음, 표준 라이브러리만. 땅을 먼저 만든다):

```bash
python3 -I Scripts/Data/build_ground.py
python3 -I Scripts/Data/build_streets.py                    # 만든다
python3 -I Scripts/Data/build_streets.py --check            # 다시 만들어 바이트까지 같은지
python3 -I Scripts/Data/build_streets.py --report           # 파일에서 통과 기준의 숫자를 다시 잰다 (어기면 종료 코드 1)
python3 -I Scripts/Data/build_streets.py --figures <폴더>    # 그림
python3 -I Scripts/Data/build_streets.py --survey           # 달릴 수 있는 도로망을 넓힐 때의 숫자 (요청하지 않는다)
python3 -I Scripts/Data/test_streets.py                     # 시험
```

## 방법

땅의 삼각형을 그대로 두고 그 위에 종류의 경계선을 더 그어 잘게 나눈 뒤, 조각마다 종류를 하나 매긴다. 조각을 모두 합치면 땅과 같다. 그래서 교차로에서 면이 겹치거나, 길이 땅에서 뜨거나, 주행면을 덮을 수가 없다. 주행면 가장자리의 변은 나누지 않아 정점까지 맞는다. 여러 종류가 겹치는 자리는 `kinds` 의 뒤에 있는 것이 이긴다.

## 무엇이 실제이고 무엇이 어림인가

| 부분 | 근거 |
|---|---|
| 길·보도·산책로·자전거길의 **자리** | OSM 의 중심선 |
| 차도의 **폭** | **어림.** 차로 수 × 3.2 m + 길가 주차 2.2 m × 2. 보도의 자리와 건물 벽을 넘지 않게 줄인다. 차로 수가 원본에 없는 길은 종류별 기본값(`lanes` 가 null, 쓴 값은 `lanes_used`) |
| 보도 1.8 m, 골목 5.4 m, 산책로 2 m, 자전거길 4 m 등 | **어림** (`assumed_widths_m`) |
| `verge`(차도와 보도 사이의 잔디), `paved`(상가 앞의 넓은 포장) | 차도와 보도의 **사이**는 실제, 그것이 잔디·포장이라는 것은 **지어냄** |
| `parking` | 원본에 주차장의 면이 없다. 주차장 통로의 선을 좌우 8.2 m 로 넓힌 **어림**이다. 통로가 없는 주차장은 빠져 있다 |
| 공원·잔디·운동장·모래·연못·덤불 | OSM 의 면. 해변 길 옆 5 m 의 틈은 모래로, Palisades Park 와 Ocean Ave 사이의 틈은 공원으로 채웠다(어림) |
| `bluff` | 땅의 기울기가 0.5 를 넘는 곳 |
| 신호·정지·횡단의 자리 | OSM. 정지 표지의 방향은 원본에 있는 것만 |
| 나무 | `osm`: 그 자리의 나무(332). `osm_row`: 줄은 실제, 간격 8 m 는 어림. **`invented`: 지어낸 자리.** 차도와 보도 사이에 10 m(포장은 14 m) 간격 |

## 뺀 것 (`omitted_ways` 에 way 마다의 까닭)

- **I-10**: 터널과 파인 길, 그 위를 넘는 연결로. 높이 자료가 없어 땅에 얹으면 Main St·4th St 와 같은 높이에서 엇갈린다. 그 자리는 메워진 땅(`ground`)이다. PCH 는 터널 입구에서 끝나며 `tunnel_mouths` 가 그 자리·방향·폭이다. 입구를 가리는 벽과 어두운 구멍은 화면 쪽에서 세워야 한다.
- PCH·California Incline 을 넘는 보행자 다리, 부두 위의 길, 부두로 내려가는 다리(땅 파일의 `pier`), 땅 아래의 길, 절반 넘게 건물 안인 길.
- 다리지만 땅에 붙인 것(`flush_bridges`): 아래의 길(I-10)을 뺐으므로 Main St·4th St 다리는 둘레와 같은 높이다. California Incline 은 땅을 깎은 턱이다. 공원 안 작은 다리도 땅 높이다.

## 형식

UTF-8 JSON 하나. 길이는 정수 mm, 좌표계는 땅과 같다. 점은 [x, y, z, x, y, z, …].

| 필드 | 뜻 |
|---|---|
| `kinds` | 종류의 이름. 뒤가 이긴다 |
| `ground_vertex_count`, `extra_vertices_mm` | 점 번호가 `ground_vertex_count` 보다 작으면 **땅 파일의 점**, 아니면 `extra_vertices_mm` 의 (번호 - `ground_vertex_count`)번째 점 |
| `tiles[]` | `tile` = 땅과 같은 200 m 칸, `faces` = {종류: 점 번호 셋씩}. 위에서 볼 때 반시계(ENU) |
| `roads[]` | 차가 다니는 길: `class`(OSM highway), `service`, `kind`, `oneway`(1 = 점 차례대로, -1 = 거꾸로), `lanes`(원본, 없으면 null), `lanes_used`(폭에 쓴 값, 차도만), `lanes_forward/backward/both_ways`, `turn_lanes*`(OSM 의 글 그대로, 왼쪽 차로부터), `left_mm`·`right_mm`(중심선에서 차도 끝까지), `joints` = [[점 차례, OSM node]](다른 길과 만나는 자리), `on_surface` = 주행면 위에 있는 구간 [처음 점, 끝 점], `points_mm` |
| `crossings[]` | 횡단의 선: `markings`(zebra, lines, … 원본 그대로), `signals`, `island`, `points_mm` |
| `controls[]` | [종류, node, x, y, z, 방향, 횡단 표시, [놓인 길의 id]]. 종류는 traffic_signals, stop, give_way, crossing |
| `turn_restrictions[]` | [relation, 종류, [[node/way, id, 역할]]] |
| `objects[]` | [종류, x, y, z, 근거, 이름·수종]. 종류는 tree, street_lamp, bus_stop |
| `omitted_ways[]` | [way, highway, 이름, 길이 m, 까닭] |

## 게임에서 읽을 때

1. **땅의 삼각망 대신 이 면을 그린다.** 함께 그리면 같은 높이라 깜빡인다. 밟는 땅은 땅 파일을 쓴다.
2. `sources` 의 SHA-256 이 지금의 땅 파일과 다르면 읽지 않는다. 앞의 점 번호가 땅 파일을 가리키기 때문이다.
3. **법선은 땅의 삼각망에서** 가져온다(점이 놓인 땅 삼각형의 부드러운 법선). 이 면에는 폭 1 cm 도 안 되는 조각이 있어 조각에서 셈한 법선은 어지럽다.
4. 구역 사이는 같은 번호의 점이라 틈이 없다. 구역은 땅 삼각형의 것을 물려받는다.
5. 무늬는 월드 좌표로 입힌다. 조각에 UV 가 없다.
6. 연석이 없다. 차도와 보도는 같은 높이다. 연석을 세우려면 `road` 와 `sidewalk`·`verge`·`paved` 가 만나는 변을 쓴다.
7. 주행면 옆에도 보도(`sidewalk`)가 있다. 2단계의 코드가 따로 만든 길가 보도와 겹치지 않게 하나만 그린다.
8. 건물 아래에도 면이 있다. 길 중심선과 건물 외곽선이 원본에서 겹치는 곳이 있어 보도·진입로가 벽 속으로 조금 들어간다(넓이는 `--report`).
9. 패키지에 넣으려면 스테이징 목록과 패키지 점검의 필수 목록에 이 폴더를 더해야 한다.
