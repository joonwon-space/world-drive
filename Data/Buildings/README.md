# 건물 외곽선 (산타모니카)

| 파일 | 내용 | 출처·라이선스 |
|---|---|---|
| `santa_monica_buildings_osm.json` | Overpass API 원본. 받은 날짜 2026-12-26(OSM 기준 시각 2026-12-26T06:06:05Z), 요청 1회(CEO 승인 2026-12-26). bbox 남 34.0034, 서 -118.5152, 북 34.0284, 동 -118.4871. `building` 2,798개(그중 `height` 가 있는 것 2,683개)와 `building:part` 10개. 층수·재질·색은 거의 없다 | © OpenStreetMap contributors, **ODbL 1.0** |

- 실제인 것: 외곽선의 자리와 모양, 태그가 있는 건물의 높이·용도. **지어내야 하는 것: 외벽의 모습·창문·색·간판·지붕 대부분.**
- 이 데이터에서 만든 파생 데이터베이스도 ODbL 1.0 으로 제공한다. 화면에는 "© OpenStreetMap contributors (ODbL)" 를 표시한다.
- Google 화면이나 타일을 보고 외벽을 맞추지 않는다.
- 다시 받는 것은 새 외부 요청이므로 CEO 승인이 필요하다(`python3 Scripts/Data/fetch_buildings.py` 는 `--send` 없이는 요청하지 않는다).

## 게임이 읽는 파일 (WD-076)

`Content/WorldData/Buildings/<이름>.json` (형식 `worlddrive-buildings-v1`, OSM 파생 데이터베이스 → **ODbL 1.0**). 네트워크 없이 위 원본에서 만든다. 범위는 인자다.

```bash
python3 -I Scripts/Data/build_buildings.py --name ocean_ave_sample --center-nodes 122738692 122923740 --radius 430   # 거리 견본 (커밋된 파일)
python3 -I Scripts/Data/build_buildings.py --name <이름> --bbox <남> <서> <북> <동>                                  # 다른 범위
python3 -I Scripts/Data/test_buildings.py                                                                            # 검증 (원본 대조·재생성·겹침)
```

- 데이터 그대로: 외곽선(직선 위의 군더더기 점만 0.1 m 안에서 뺀다), 높이, 용도, 지은 해, 층수 태그.
- 셈한 것: 주행면과 같은 원점의 ENU, 땅 높이(`ele` - `height`. 원본의 `ele` 는 대개 지붕의 표고다 — 길가 건물에서 뺀 값이 노면 높이와 맞는다. **예외가 있다**: `r20416817`(시청, ele 19 / height 29.1)과 `w336889636`(ele 5 / height 18.2)은 지붕의 표고가 아니다. 이웃과 3 m 넘게 어긋나는 것이 23채 — CONSULT-071), 지붕 삼각형, 길가 변·이웃과 맞닿은 변.
- 높이 태그에 값이 여럿인 건물(예: `4.6;7.6;6.8`)은 가장 큰 값을 쓰고 원문을 `height_values` 에 남긴다. 조각과 값의 짝은 알 수 없다.
- 어림한 것: 높이 태그가 없는 건물의 높이(`height_source` 가 `levels`·`assumed`). 개수는 파일의 `stats` 에 있다.
- 도로 위로 나온 건물은 빼거나 옮기지 않고 `road_overlap_m2`·`road_depth_m` 에 적고 실행할 때 목록을 출력한다.
- **외벽의 모습은 데이터가 아니다.** 게임이 용도·높이·지은 해로 고르는 규칙(`Source/WorldDrive/Private/StreetBuildings.cpp`)으로 지어낸다.
