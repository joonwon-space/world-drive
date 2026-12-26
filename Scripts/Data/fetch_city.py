#!/usr/bin/env python3
"""나머지 도로·해안선·공원·가로수의 원본을 OSM(Overpass)에서 받는다 (WD-078, CEO 승인 2026-12-26: 질의 1~2회).

기본은 예정만 출력한다. 실제 요청은 --send 를 줄 때 한 번뿐이고, 결과 파일이 이미 있으면 거부한다. 자동 재시도는 없다.
범위는 건물 원본(fetch_buildings.py)과 같다.
"""
import datetime
import json
import os
import sys
import urllib.parse
import urllib.request

from fetch_buildings import BBOX, ENDPOINT, USER_AGENT

_B = "(%.4f,%.4f,%.4f,%.4f)" % BBOX
_PARTS = [
    'way["highway"]', 'node["highway"]', 'relation["type"="restriction"]',            # 길, 신호·정지·횡단, 회전 제한
    'way["natural"]', 'relation["natural"]', 'node["natural"="tree"]',                # 해안선·해변·나무
    'way["leisure"]', 'relation["leisure"]', 'way["landuse"="grass"]',                # 공원·잔디
    'way["man_made"="pier"]', 'relation["man_made"="pier"]',                          # 부두
]
QUERY = "[out:json][timeout:90];(" + "".join(p + _B + ";" for p in _PARTS) + ");out body geom;"
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "Data", "City", "santa_monica_city_osm.json")


def main():
    print("질의 1회:", ENDPOINT, QUERY)
    if os.path.exists(OUT):
        sys.exit("이미 받은 파일이 있다 — 다시 받지 않는다: " + os.path.normpath(OUT))
    if "--send" not in sys.argv[1:]:
        print("요청하지 않았다 (--send 없음)")
        return
    req = urllib.request.Request(ENDPOINT, urllib.parse.urlencode({"data": QUERY}).encode(), {"User-Agent": USER_AGENT})
    with urllib.request.urlopen(req, timeout=150) as r:
        raw = r.read()
    data = json.loads(raw)
    if data.get("remark"):
        print("서버 알림:", data["remark"])
    data["worlddrive_source"] = {
        "endpoint": ENDPOINT, "query": QUERY, "bbox_swne": list(BBOX), "requests": 1, "bytes": len(raw),
        "fetched_utc": datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
    }
    with open(OUT, "w", encoding="utf-8") as f:
        json.dump(data, f, ensure_ascii=False, separators=(",", ":"))
    print("저장:", os.path.normpath(OUT), len(raw), "바이트, 요소", len(data.get("elements", [])))


if __name__ == "__main__":
    main()
