# 주행용 도로 데이터 (Ocean Avenue · 다운타운 산타모니카)

이 폴더와 `Content/WorldData/Roads/` 의 데이터는 **차량이 달리는 보이지 않는 주행면(충돌)** 을 만드는 데만 쓴다.
화면에 지도로 그리지 않는다. 화면의 도시는 Google Photorealistic 3D Tiles(Cesium ion 경유)이고, 이 데이터는 그것과 독립이다.

| 파일 | 내용 | 출처·라이선스 |
|---|---|---|
| `ocean_ave_osm.json` | Overpass API 원본 (Ocean Avenue `highway` way 35개 + 그 노드를 공유하는 교차 도로 32개 = 67개) | © OpenStreetMap contributors, **ODbL 1.0** |
| `usgs_3dep_elevation_cache.json` | 도로 중심선 10 m 간격 지반고(NAVD88, m) | U.S. Geological Survey 3DEP (EPQS), 미국 퍼블릭 도메인 |
| `santa_monica_downtown_osm.json` | Overpass API 원본 (WD-042). **받은 날짜 2026-12-23** (OSM 기준 시각 2026-12-23T07:46:47Z), bbox 남 34.0100, 서 -118.5030, 북 34.0220, 동 -118.4890 (다운타운 산타모니카: 해안 PCH ~ 6th St 부근, 부두·I-10 끝 ~ California Ave 북쪽. 도로망에는 이 중 Ocean Ave·Colorado·4th St·Wilshire 사각형만 쓴다). 차량용 `highway` way 268개(motorway~living_street, service·pedestrian 제외) + 그 위의 신호·정지·양보 노드 110개. 질의문·요청 수는 파일 안 `worlddrive_source` | © OpenStreetMap contributors, **ODbL 1.0** |
| `usgs_3dep_elevation_cache_downtown.json` | 위 원본으로 넓힌 도로망의 새 고도 점만 (기존 캐시에 있는 점은 다시 묻지 않음. 형식은 기존 캐시와 같음). 기존 캐시 파일은 바이트 단위로 그대로 둔다 | U.S. Geological Survey 3DEP (EPQS), 미국 퍼블릭 도메인 |
| `Content/WorldData/Roads/ocean_ave_roads.json` | 가공 결과 (중심선, 차로 수, 폭, 타원체고) | OSM 파생 데이터베이스 → **ODbL 1.0** |
| `Content/WorldData/Roads/santa_monica_network.json` | 도로망 그래프 (노드=교차점, 엣지=도로 구간, 차로 수·폭·이름·제한속도·신호·고도). 위 네 원본 캐시와, 넓힌 범위(WD-080: 4th St · Wilshire Blvd · Lincoln Blvd · Santa Monica Blvd 의 사각형)는 `Data/City/santa_monica_city_osm.json`(© OpenStreetMap contributors, ODbL 1.0)과 USGS 3DEP 격자 `Data/Elevation/santa_monica_3dep_cm.bin`(퍼블릭 도메인)으로 생성(Ocean Ave 범위 + 다운타운 블록 + 넓힌 범위). **높이를 고르는 규칙이 둘이다**: 넓히기 전의 엣지는 이웃 세 점의 평균, `height_smoothing` 이 적힌 새 엣지는 거리 ±10 m 의 평균(`height_rules`), 게임은 아직 읽지 않음 (WD-031·WD-042, `docs/ROAD_NETWORK_PLAN.md`) | OSM 파생 데이터베이스 → **ODbL 1.0** |
| `Data/Roads/SurfaceCases/*.json` | 도로망 주행면(충돌 삼각망)의 국소 시험 형태 7개 — 난제 교차로의 기하 검증용 고정 표본 (WD-044, 형식 `worlddrive-road-surface-v1`, `docs/ROAD_NETWORK_PLAN.md` 8장. WD-045 에서 높이 모델이 바뀌어 다시 생성). `santa_monica_network.json` 에서만 생성, 게임은 아직 읽지 않음 | OSM 파생 데이터베이스 → **ODbL 1.0** |
| `Content/WorldData/Roads/santa_monica_surface.json` | 도로망 **전체** 주행면 — 한 장의 공유 정점 삼각망 (WD-045, 형식 `worlddrive-road-surface-v1`, `docs/ROAD_NETWORK_PLAN.md` 9장). 정점은 지오레퍼런스 원점의 ENU 정수 mm, 삼각형마다 엣지·교차로 대응, 가장자리·끝 경계, 만들지 않은 엣지와 사유(`excluded_edges`). `santa_monica_network.json` 에서만 생성(파일 안 `network.sha256` 으로 묶임), 게임은 아직 읽지 않음. 파일 안 `attribution` 에 아래 고지가 들어 있다 | OSM 파생 데이터베이스 → **ODbL 1.0** (고도는 USGS 3DEP) |
| `Content/WorldData/Roads/santa_monica_drills.json` | 도로망 위의 과제 정의 (WD-048, 형식 `worlddrive-road-drills-v1`, `docs/ROAD_NETWORK_PLAN.md` 12장): 한 바퀴 과제의 시작 노드·엣지 열·출발선 진행거리. 손으로 쓴 파일이다(생성 도구 없음) — 엣지 열은 A(`downtown.loop.a`)가 `test_road_network.py` 의 고리 후보 1번, B(`downtown.loop.b`, WD-059)가 같은 그래프에서 Ocean Ave → Broadway → 4th St → Wilshire Blvd 를 손으로 이은 것이다(고른 까닭: `docs/ROAD_NETWORK_PLAN.md` 12.7). 열린 과제(`ocean.northbound`, `kind` 가 `point_to_point`, WD-062 — 도착 지점 `end_station_m` 이 더 있다)는 Ocean Ave 의 엣지를 남쪽에서 북쪽으로 손으로 이은 것이다(12.8). 링컨 한 바퀴(`downtown.loop.lincoln`, WD-080)는 Ocean Ave → Wilshire Blvd → Lincoln Blvd → Santa Monica Blvd 를 도는 가장 짧은 길이다. `test_road_network.py` 가 넷 모두의 이어짐·일방통행·OSM 의 회전 제한과 기록 열쇠를 본다(B 의 Broadway → 4th St 좌회전은 OSM 에서 금지다 — KI-52). 넷 다 그래프에서 이어짐·방향을 확인했다. 그래프 파일의 SHA-256(`network.sha256`)으로 묶여 있어 그래프를 다시 만들면 이 파일의 해시와 엣지 열을 다시 확인해야 한다(다르면 게임이 과제를 걸지 않고 자유 주행). 게임은 읽을 때 방향·닫힘(한 바퀴)·주행면 위 연결을 검증한다 | OSM 파생 데이터베이스(노드·엣지 id) → **ODbL 1.0** |

## 라이선스 고지

- 도로 기하·차로 수: © OpenStreetMap contributors. Open Database License(ODbL) 1.0 — https://www.openstreetmap.org/copyright , https://opendatacommons.org/licenses/odbl/1-0/
- `ocean_ave_osm.json`, `santa_monica_downtown_osm.json`, `ocean_ave_roads.json`, `santa_monica_network.json`, `santa_monica_surface.json`, `santa_monica_drills.json`, `SurfaceCases/*.json` 은 OSM 데이터 및 그 파생 데이터베이스이므로 **ODbL 1.0 으로 제공**한다 (저장소의 코드 라이선스와 별개).
- 고도: U.S. Geological Survey, 3D Elevation Program. USGS 데이터는 미국 퍼블릭 도메인 (https://www.usgs.gov/information-policies-and-instructions/copyrights-and-credits).
- 게임 화면에는 실제 지도 모드에서 "도로: © OpenStreetMap contributors (ODbL) · 고도: USGS 3DEP" 를 오른쪽 위에 표시한다 (Google 로고·크레딧과 겹치지 않게).

## 재생성

```bash
python3 -I Scripts/Data/build_roads.py fetch   # OSM 원본 다시 받기 (Overpass)
python3 -I Scripts/Data/build_roads.py build   # 고도 샘플링(캐시 사용) + 가공
python3 -I Scripts/Data/build_road_network.py  # 도로망 그래프 (캐시된 원본만, 네트워크 요청 없음 — 소켓 차단)
# 원본을 새로 받을 때만 (외부 요청 — 승인 필요. 예정 요청 수를 먼저 출력하고 상한을 코드로 강제):
#   python3 -I Scripts/Data/build_road_network.py --fetch-osm [--dry-run]                       # Overpass 1회
#   python3 -I Scripts/Data/build_road_network.py --fetch-elevation --max-requests N [--dry-run] # 빠진 고도 점만 EPQS
python3 -I Scripts/Data/test_road_network.py   # 도로망 검증 (연결성·높이 차·중복·범위·기존 출력 불변)
python3 -I Scripts/Data/build_road_surface.py           # 도로망 전체 주행면 santa_monica_surface.json (캐시된 그래프만, 네트워크 요청 없음)
python3 -I Scripts/Data/build_road_surface.py --cases   # 주행면 국소 형태 (같은 생성 규칙의 부분집합)
python3 -I Scripts/Data/build_road_surface.py --check   # 쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은 바이트인지
python3 -I Scripts/Data/test_road_surface.py   # 주행면 검증 (구멍·겹침·정점 공유·경사·바퀴 궤적·연결·고리, v1 대비). 약 1분 반
```

## 가공 규칙과 추정값
- 중심선을 10 m 간격으로 다시 샘플링하고, 각 점의 USGS 지반고를 3점 이동 평균한다.
- 타원체고 = 정표고 + NOAA NGS GEOID18 지오이드고(-35.756 m, 1550 Ocean Ave 한 점 값을 구간 전체에 적용 — 근사).
- 폭: OSM `width` 가 없으면 `lanes × 3.5 m` (추정, `width_source` 에 표시). `lanes` 가 없으면 도로 등급별 기본값(추정, `lanes_source`).
- 방향별 차로: `lanes_forward`/`lanes_backward` (OSM `lanes:forward/backward`, 없으면 null), `turn_lanes_forward/backward` (OSM `turn:lanes*`, 그 방향 진행 기준 왼쪽→오른쪽). `oneway=-1` 은 점 순서를 뒤집어 진행 방향에 맞춘다.
- 교량·입체교차는 따로 처리하지 않는다(이 구간에는 `bridge` 태그 없음). 교차 도로 중 교량·터널·다른 층은 제외한다.
- 교차 도로(`role: cross`): 교차점에서 150 m 까지. Ocean Ave 주행면과 겹치는 부분은 잘라 내고(`edge_start`/`edge_end`), 잘린 끝 높이를 Ocean Ave 높이에 맞춘 뒤 20 m 에 걸쳐 USGS 높이로 완화한다. 45° 미만으로 비스듬히 갈라지는 길, 경사 15% 초과(DEM), 5 m 미만 조각은 제외한다(`build_roads.py` 가 이유를 출력).
- 주행면(`santa_monica_surface.json`): 그래프의 중심선·폭·고도만으로 만든다. 최대 종단 경사(그래프 `max_grade`)가 20% 를 넘는 엣지는 만들지 않고 `excluded_edges` 에 사유를 적는다(지금 1개: Seaside Terrace 27%). 폭이 다른 엣지가 거의 직선으로 이어지는 곳은 좁은 쪽을 넓혀 맞춘다(추정 폭 기준, `width_tapers`). 교차로 높이는 통과 도로의 중심선 고도를 따른다(D-17).
- 차로 (WD-054): `lanes` 태그가 없는 짧은 조각(30 m 미만)이 양 끝에서 같은 이름의 태그 있는 엣지로 곧게 이어지면 주행면을 만들 때 그 이웃의 차로 수를 쓴다(지금 1개: `e168953783_0_0` 2 → 5차로). 그래프 파일은 그대로 두고 주행면 파일의 `lane_model.overrides` 에 적는다 — 게임이 읽어 그 엣지의 차로 수·폭으로 쓴다. 차를 놓는 차로의 자리는 방향별 차로 수(`lanes:forward/backward`)와 회전 전용 차로(`turn:lanes*`)로 낸다(차로 폭 3.5 m — 추정값). OSM 선이 포장의 한가운데인지 두 방향의 경계인지는 데이터에 없고 길마다 다르다 — 차를 놓는 자리는 **어느 가정에서도 반대 방향 차로가 아닌 가장 안쪽 자리**다(WD-056, D-20 보충 2: 두 가정의 안쪽 값을, 한가운데 가정의 그 방향 차로 `차로 수/2 − 그 방향 차로 수 + 0.5` 와 경계 가정의 그 방향 차로 `inner + 0.5` 까지 바깥으로 올린다. 방향별 차로가 적은 쪽 20개 방향이 WD-054 전의 자리로 돌아갔다 — `docs/ROAD_NETWORK_PLAN.md` 15.12). 틀릴 때는 길 가장자리 쪽으로 틀린다. 이 규칙은 차를 놓는 자리만 정한다 — 주행면(충돌면)의 정점·삼각형은 그대로다. 경로 목록(`SurfaceCases/Routes/santa_monica_routes.json`)의 `lane_table` 이 (엣지, 방향)마다의 값이다.
- **Google 3D Tiles 에서 어떤 값도 추출하지 않는다** (높이·중심선·충돌 모두).
