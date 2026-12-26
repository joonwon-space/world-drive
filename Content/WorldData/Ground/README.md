# 땅 (다운타운 산타모니카)

`santa_monica_ground.json` (형식 `worlddrive-ground-v1`, WD-078 1단계). 보이는 땅과 밟는 땅이 함께 쓸 하나의 지형이다. **아직 게임이 읽지 않는다.**

- **출처·라이선스**: 도로의 모양·건물의 외곽선과 높이는 © OpenStreetMap contributors, **ODbL 1.0**. 도로와 일부 땅의 고도는 U.S. Geological Survey 3DEP(USGS, 미국 퍼블릭 도메인). 이 파일은 OSM 파생 데이터베이스라 **ODbL 1.0** 으로 제공한다. 화면에 "© OpenStreetMap contributors (ODbL)" 를 표시한다. Google 자료는 쓰지 않았다.
- **만들기** (네트워크 없음, 표준 라이브러리만):

```bash
python3 -I Scripts/Data/build_ground.py                    # 만든다
python3 -I Scripts/Data/build_ground.py --check            # 다시 만들어 바이트까지 같은지
python3 -I Scripts/Data/build_ground.py --report           # 파일에서 통과 기준의 숫자를 다시 잰다 (어기면 종료 코드 1)
python3 -I Scripts/Data/build_ground.py --cross-validate   # 건물을 빼고 예측한 오차
python3 -I Scripts/Data/build_ground.py --figures <폴더>    # 높이 그림과 단면
python3 -I Scripts/Data/test_ground.py                     # 시험
```

주행면(`santa_monica_surface.json`)이나 건물 원본이 바뀌면 다시 만든다. `sources` 에 입력 파일의 SHA-256 이 있다.

## 무엇이 실제이고 무엇이 어림인가

| 부분 | 근거 |
|---|---|
| 길 가장자리 | 주행면의 정점 그대로 (mm 까지 같다) |
| 건물이 있는 땅 | 건물마다의 `ele - height` (LA 카운티 자료가 OSM 에 옮겨진 것). 건물 하나에 값 하나라 그 안의 기울기는 이웃에서 온다 |
| Seaside Terrace 의 비탈 등 길 밖의 몇 점 | USGS 3DEP |
| 그 사이의 땅 | 어림. `support_m` 이 가장 가까운 높이 자료까지의 거리(m)다. 클수록 믿을 것이 없다 |
| **Ocean Ave 서쪽 절벽** | **면의 기울기 45° 와 위쪽 공원이 평평한 것은 지어냈다.** 절벽 아래의 자리는 OSM 의 PCH 선, 아래 높이는 바닷가 집들, 위 높이는 Ocean Ave 다. x < -713 m 의 북서쪽은 PCH 원본이 없어 바닷가 집의 줄에서 어림했다. 지어 넣은 점의 번호가 `bluff_assumed_vertices` 다 |
| **해변·바다** | **물가의 자료가 없다.** 마지막 집의 높이가 그대로 평평하게 이어진다(실제 해변처럼 낮아지지 않는다). 정표고 0 m 는 up = -19.36 m |
| 빠진 것 | 고속도로(I-10)의 파인 길과 터널, PCH·California Incline 의 비탈, 부두의 기둥과 다리(부두 건물은 땅 위에 선 것으로 나온다), 연석·계단·옹벽 |

## 형식

UTF-8 JSON 하나. 길이는 정수 mm, 좌표계는 주행면과 같다(원점 접평면의 동·북·위). 언리얼 cm 로는 X = 동/10, Y = -북/10, Z = 위/10.

| 필드 | 뜻 |
|---|---|
| `vertices_mm` | [x, y, z, x, y, z, …]. 모든 구역이 함께 쓰는 점 |
| `seam_vertex_count`, `seam_surface_vertex` | 앞의 이만큼의 점은 길 가장자리다. i 번째 점 = 주행면의 `seam_surface_vertex[i]` 번 정점 |
| `support_m` | 점마다 가장 가까운 높이 자료까지의 거리 (m, 버림) |
| `tiles[]` | `tile` = [ix, iy] (200 m 칸. 동쪽 ix×200 ~ (ix+1)×200 m), `triangles` = 점 번호 셋씩. 위에서 볼 때 반시계(ENU) |
| `buildings[]` | [id, base_mm, 외곽선 아래 땅의 최저, 최고, 근거]. id 와 순서는 `build_buildings.py --bbox 34.0034 -118.5152 34.0284 -118.4871` 과 같다. 근거: `data` = 건물 자료의 땅 높이, `terrain` = 자료가 없어 땅의 가운데 높이, `rejected` = 자료를 믿지 않고 땅의 가운데 높이 |
| `exceptions` | `over_limit`: base 기준으로 기단이 3 m 넘게 드러나거나 묻히는 건물과 까닭. `rejected_ground`: 땅의 자료로 쓰지 않은 건물과 까닭 |

## 게임에서 읽을 때

1. **구역마다 메시를 만들 때 점을 새로 셈하지 않는다.** 같은 번호의 점을 옮겨 적기만 하면 구역 사이에 틈이 없다. 법선은 구역별이 아니라 **전체 삼각형으로 먼저** 셈해야 경계에 줄이 생기지 않는다.
2. 구역은 삼각형의 무게중심으로 나눴다. 길 가까이에서는 삼각형이 칸의 선을 조금 넘을 수 있으므로 그리기·충돌의 상자는 칸이 아니라 실제 점에서 셈한다.
3. 길 가장자리의 점은 주행면의 정점과 정수까지 같다. 같은 변환(액터 위치, 배율)을 쓰면 이음이 맞는다. 주행면 파일의 SHA-256 이 `sources` 와 다르면 읽지 말아야 한다.
4. ENU → 언리얼은 Y 를 뒤집으므로 감는 방향이 바뀐다. 주행면과 같은 방향으로 맞춘다.
5. 건물의 바닥은 `ground_mm`(건물 파일)이 아니라 여기의 `base_mm` 을 쓴다. 건물 파일의 값에는 지구의 휨이 빠져 있어 북서쪽 끝에서 0.5 m 높고, 틀린 자료 다섯 채가 그대로 있다.
6. 기단은 `base - 최저` 만큼 아래로 내려야 뜨지 않는다. 예외 건물은 벽을 더 내리거나 옹벽을 세워야 한다.
7. 땅은 200 m 칸의 직선에서 끝난다. 길에서 250 m 안에는 끝이 없다. 바다는 따로 그려야 한다.
8. 연석이 없다. 길과 땅은 같은 높이로 만난다. 보이는 연석을 얹으면 그 뒤의 보이는 땅과 이 땅의 높이가 달라진다.
9. 패키지에 넣으려면 스테이징 목록(`Config/DefaultGame.ini`)과 패키지 점검의 필수 목록에 이 폴더를 더해야 한다.
