#!/usr/bin/env python3
"""건물 외곽선 원본을 OSM(Overpass)에서 받는다 (WD-078, CEO 승인 2026-12-26: 질의 1회).

기본은 예정만 출력한다. 실제 요청은 --send 를 줄 때 한 번뿐이고, 결과 파일이 이미 있으면 거부한다. 자동 재시도는 없다.
범위는 주행면(santa_monica_surface.json)의 바깥 사각형 + 약 200 m.
"""
import datetime
import json
import os
import sys
import urllib.parse
import urllib.request

ENDPOINT = "https://overpass-api.de/api/interpreter"
USER_AGENT = "road-data-fetch/1.0"  # 개인·프로젝트 정보를 넣지 않는다
BBOX = (34.0034, -118.5152, 34.0284, -118.4871)  # 남, 서, 북, 동
_B = "%.4f,%.4f,%.4f,%.4f" % BBOX
QUERY = ('[out:json][timeout:90];(way["building"](%s);relation["building"](%s);way["building:part"](%s););out body geom;' % (_B, _B, _B))
OUT = os.path.join(os.path.dirname(__file__), "..", "..", "Data", "Buildings", "santa_monica_buildings_osm.json")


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
