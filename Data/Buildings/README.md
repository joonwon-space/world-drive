# 건물 외곽선 (산타모니카)

| 파일 | 내용 | 출처·라이선스 |
|---|---|---|
| `santa_monica_buildings_osm.json` | Overpass API 원본. 받은 날짜 2026-12-26(OSM 기준 시각 2026-12-26T06:06:05Z), 요청 1회(CEO 승인 2026-12-26). bbox 남 34.0034, 서 -118.5152, 북 34.0284, 동 -118.4871. `building` 2,798개(그중 `height` 가 있는 것 2,683개)와 `building:part` 10개. 층수·재질·색은 거의 없다 | © OpenStreetMap contributors, **ODbL 1.0** |

- 실제인 것: 외곽선의 자리와 모양, 태그가 있는 건물의 높이·용도. **지어내야 하는 것: 외벽의 모습·창문·색·간판·지붕 대부분.**
- 이 데이터에서 만든 파생 데이터베이스도 ODbL 1.0 으로 제공한다. 화면에는 "© OpenStreetMap contributors (ODbL)" 를 표시한다.
- Google 화면이나 타일을 보고 외벽을 맞추지 않는다.
- 다시 받는 것은 새 외부 요청이므로 CEO 승인이 필요하다(`python3 Scripts/Data/fetch_buildings.py` 는 `--send` 없이는 요청하지 않는다).
