# 나머지 도로·물가·공원·가로수 (산타모니카)

| 파일 | 내용 | 출처·라이선스 |
|---|---|---|
| `santa_monica_city_osm.json` | Overpass API 원본. 받은 날짜 2026-12-26(OSM 기준 시각 2026-12-26T08:20:51Z), 요청 1회(CEO 승인 2026-12-26). 범위는 건물 원본과 같다(남 34.0034, 서 -118.5152, 북 34.0284, 동 -118.4871). 길(`highway` way 와 신호·정지·횡단 node), 회전 제한, `natural`(해안선·해변·나무), `leisure`(공원·운동장), 잔디, 부두 | © OpenStreetMap contributors, **ODbL 1.0** |

- 길의 폭 태그(`width`)는 거의 없고 차로 수(`lanes`)는 일부에만 있다. 나머지 폭은 어림이다. **고도는 없다.**
- 나무 node 는 332개뿐이다. 없는 자리의 가로수는 지어낸 것이라고 적는다.
- 파생 데이터베이스도 ODbL 1.0 으로 제공하고, 화면에 "© OpenStreetMap contributors (ODbL)" 를 표시한다.
- 다시 받는 것은 새 외부 요청이므로 CEO 승인이 필요하다(`python3 Scripts/Data/fetch_city.py` 는 `--send` 없이는 요청하지 않는다).
