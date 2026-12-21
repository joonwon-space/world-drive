#!/usr/bin/env python3
"""
주행용 도로 데이터 생성 (RoadSystem 입력).

  python3 -I Scripts/Data/build_roads.py fetch   # OSM 원본 받기 → Data/Roads/ocean_ave_osm.json
  python3 -I Scripts/Data/build_roads.py build   # 고도 샘플링·가공 → Data/Roads/ocean_ave_roads.json

데이터 출처 (Data/Roads/README.md 참고)
  - 도로 중심선·차로 수: © OpenStreetMap contributors, ODbL 1.0 (Overpass API)
  - 노면 고도: USGS 3DEP (Elevation Point Query Service), 미국 퍼블릭 도메인
  - Google 3D Tiles 는 사용하지 않는다 (추출·트레이싱 금지).
"""
import json
import math
import os
import sys
import time
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT_DIR = os.path.join(ROOT, "Data", "Roads")
RAW = os.path.join(OUT_DIR, "ocean_ave_osm.json")
ELEV_CACHE = os.path.join(OUT_DIR, "usgs_3dep_elevation_cache.json")
# 게임이 읽는 가공 결과는 Content 아래 (패키지 포함: DefaultGame.ini DirectoriesToAlwaysStageAsNonUFS)
OUT = os.path.join(ROOT, "Content", "WorldData", "Roads", "ocean_ave_roads.json")

UA = "world-drive-dev/0.1"
BBOX = (34.0040, -118.5090, 34.0235, -118.4860)  # S, W, N, E
QUERY = '[out:json][timeout:60];way["highway"]["name"="Ocean Avenue"](%f,%f,%f,%f);out body geom;' % BBOX
OVERPASS = [
    "https://overpass-api.de/api/interpreter",
    "https://overpass.private.coffee/api/interpreter",
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
]
# NOAA NGS GEOID18 at origin (1550 Ocean Ave). 구간 내 변화는 측정하지 않음 (근사).
GEOID_HEIGHT_M = -35.756
SAMPLE_SPACING_M = 10.0
LANE_WIDTH_M = 3.5
DEFAULT_LANES = {"primary": 4, "secondary": 2, "tertiary": 2, "residential": 2}


def http_get(url, data=None, timeout=90):
    req = urllib.request.Request(url, data=data, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        return r.read()


def fetch():
    body = urllib.parse.urlencode({"data": QUERY}).encode()
    for ep in OVERPASS:
        try:
            raw = http_get(ep, body)
            d = json.loads(raw)
            if d.get("elements"):
                d["worlddrive_source"] = {"endpoint": ep, "query": QUERY, "fetched_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime())}
                os.makedirs(OUT_DIR, exist_ok=True)
                with open(RAW, "w") as f:
                    json.dump(d, f, ensure_ascii=False, indent=1)
                print(f"OSM way {len(d['elements'])}개 저장: {RAW} ({ep})")
                return
        except Exception as e:  # 다음 미러
            print(f"실패 {ep}: {e}", file=sys.stderr)
    sys.exit("모든 Overpass 미러 실패")


def dist_m(a, b):
    dy = (b[1] - a[1]) * 111320.0
    dx = (b[0] - a[0]) * 111320.0 * math.cos(math.radians((a[1] + b[1]) * 0.5))
    return math.hypot(dx, dy)


def resample(pts):
    out = [pts[0]]
    for a, b in zip(pts, pts[1:]):
        n = max(1, int(math.ceil(dist_m(a, b) / SAMPLE_SPACING_M)))
        for i in range(1, n + 1):
            t = i / n
            out.append((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t))
    return out


def elevation(lon, lat):
    q = urllib.parse.urlencode({"x": f"{lon:.7f}", "y": f"{lat:.7f}", "units": "Meters", "wkid": 4326, "includeDate": "false"})
    for attempt in range(4):
        try:
            d = json.loads(http_get("https://epqs.nationalmap.gov/v1/json?" + q, timeout=60))
            v = float(d["value"])
            if v > -1000:
                return v
        except Exception:
            time.sleep(1.5 * (attempt + 1))
    raise RuntimeError(f"USGS 고도 조회 실패 {lon},{lat}")


def build():
    d = json.load(open(RAW))
    cache = json.load(open(ELEV_CACHE)) if os.path.exists(ELEV_CACHE) else {}
    roads = []
    for e in sorted(d["elements"], key=lambda e: e["id"]):
        t = e.get("tags", {})
        pts = resample([(g["lon"], g["lat"]) for g in e["geometry"]])
        roads.append((e, t, pts))

    keys = sorted({f"{lon:.7f},{lat:.7f}" for _, _, pts in roads for lon, lat in pts} - set(cache))
    print(f"고도 조회 {len(keys)}점 (캐시 {len(cache)}점)")

    def work(k):
        lon, lat = map(float, k.split(","))
        return k, elevation(lon, lat)

    with ThreadPoolExecutor(max_workers=6) as ex:
        for i, (k, v) in enumerate(ex.map(work, keys), 1):
            cache[k] = round(v, 3)
            if i % 50 == 0:
                print(f"  {i}/{len(keys)}")
                json.dump(cache, open(ELEV_CACHE, "w"), indent=0, sort_keys=True)
    json.dump(cache, open(ELEV_CACHE, "w"), indent=0, sort_keys=True)

    out_roads = []
    for e, t, pts in roads:
        ortho = [cache[f"{lon:.7f},{lat:.7f}"] for lon, lat in pts]
        # 3점 이동 평균 (DEM 격자 잡음 완화). 양 끝점은 그대로.
        smooth = [ortho[0]] + [(ortho[i - 1] + ortho[i] + ortho[i + 1]) / 3.0 for i in range(1, len(ortho) - 1)] + ([ortho[-1]] if len(ortho) > 1 else [])
        hw = t.get("highway", "")
        oneway = t.get("oneway") in ("yes", "1", "true", "-1")
        if t.get("oneway") == "-1":
            # 역방향 일방통행: 점 순서를 뒤집어 진행 방향 = 점 순서로 맞춘다 (turn:lanes 는 진행 방향 기준이라 그대로).
            pts = list(reversed(pts))
            smooth = list(reversed(smooth))
        if t.get("lanes", "").isdigit():
            lanes, lanes_src = int(t["lanes"]), "osm:lanes"
        else:
            lanes = DEFAULT_LANES.get(hw, 2)
            lanes = max(1, lanes // 2) if oneway else lanes
            lanes_src = "estimate:highway"
        try:
            width, width_src = float(t["width"].split()[0]), "osm:width"
        except Exception:
            width, width_src = lanes * LANE_WIDTH_M, f"estimate:lanes*{LANE_WIDTH_M}"
        # 방향별 차로 수와 회전 차로. OSM 규칙: turn:lanes 는 그 방향으로 진행할 때 왼쪽→오른쪽 순서, "|" 구분.
        def lane_count(key):
            return int(t[key]) if t.get(key, "").isdigit() else None
        if oneway:
            lanes_fwd, lanes_bwd = lanes, 0
            turn_fwd, turn_bwd = t.get("turn:lanes"), None
        else:
            lanes_fwd, lanes_bwd = lane_count("lanes:forward"), lane_count("lanes:backward")
            turn_fwd, turn_bwd = t.get("turn:lanes:forward"), t.get("turn:lanes:backward")
        split = lambda v: v.split("|") if v is not None else []
        out_roads.append({
            "osm_way_id": e["id"],
            "name": t.get("name", ""),
            "highway": hw,
            "oneway": oneway,
            "lanes": lanes, "lanes_source": lanes_src,
            "width_m": round(width, 2), "width_source": width_src,
            # null = OSM 에 없음 (모름). 일방통행은 forward = lanes, backward = 0.
            "lanes_forward": lanes_fwd, "lanes_backward": lanes_bwd,
            "turn_lanes_forward": split(turn_fwd), "turn_lanes_backward": split(turn_bwd),
            "bridge": t.get("bridge") == "yes",
            "layer": int(t.get("layer", "0")) if t.get("layer", "0").lstrip("-").isdigit() else 0,
            # [경도, 위도, NAVD88 정표고 m, 타원체고 m]
            "points": [[round(lon, 7), round(lat, 7), round(h, 3), round(h + GEOID_HEIGHT_M, 3)] for (lon, lat), h in zip(pts, smooth)],
        })
    doc = {
        "format": "worlddrive-roads-v1",
        "attribution": [
            "Road geometry, lane counts and turn lanes © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright",
            "Elevation: U.S. Geological Survey 3DEP (Elevation Point Query Service), public domain",
        ],
        "osm_base_timestamp": d.get("osm3s", {}).get("timestamp_osm_base"),
        "osm_fetch": d.get("worlddrive_source"),
        "geoid_height_m": GEOID_HEIGHT_M,
        "geoid_note": "NOAA NGS GEOID18 at 1550 Ocean Ave, applied to the whole area (approximation)",
        "sample_spacing_m": SAMPLE_SPACING_M,
        "roads": out_roads,
    }
    with open(OUT, "w") as f:
        json.dump(doc, f, ensure_ascii=False, indent=1)
    allh = [p[2] for r in out_roads for p in r["points"]]
    print(f"도로 {len(out_roads)}개, 점 {sum(len(r['points']) for r in out_roads)}개, 정표고 {min(allh):.1f}~{max(allh):.1f} m → {OUT}")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "fetch":
        fetch()
    elif cmd == "build":
        build()
    else:
        sys.exit(__doc__)
