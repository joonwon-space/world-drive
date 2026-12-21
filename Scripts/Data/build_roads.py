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
MAIN_NAME = "Ocean Avenue"
# Ocean Avenue way 들 + 그 노드를 공유하는 교차 도로(차량용 등급만). 교차 도로는 build 에서 교차점 기준 CROSS_CLIP_M 까지만 쓴다.
CROSS_HIGHWAYS = "primary|secondary|tertiary|residential|unclassified|living_street"
QUERY = ('[out:json][timeout:90];way["highway"]["name"="%s"](%f,%f,%f,%f)->.main;node(w.main)->.n;'
         'way(bn.n)["highway"~"^(%s)$"]->.cross;(.main;.cross;);out body geom;') % ((MAIN_NAME,) + BBOX + (CROSS_HIGHWAYS,))
CROSS_CLIP_M = 150.0
OVERPASS = [
    "https://overpass-api.de/api/interpreter",
    "https://overpass.private.coffee/api/interpreter",
    "https://maps.mail.ru/osm/tools/overpass/api/interpreter",
]
# NOAA NGS GEOID18 at origin (1550 Ocean Ave). 구간 내 변화는 측정하지 않음 (근사).
GEOID_HEIGHT_M = -35.756
SAMPLE_SPACING_M = 10.0
LANE_WIDTH_M = 3.5
DEFAULT_LANES = {"primary": 4, "secondary": 2, "tertiary": 2, "residential": 2, "unclassified": 2, "living_street": 2}
SHOULDER_M = 1.0  # ARoadSurfaceActor::ShoulderM 과 같게
END_OVERLAP_M = 1.0  # ARoadSurfaceActor::EndOverlapM 과 같게
CORNER_SHRINK_MAX_M = 1.0
DEBUG_CUT = os.environ.get("WD_DEBUG_CUT") == "1"
MIN_JUNCTION_ANGLE_DEG = 45.0  # 이보다 비스듬히 만나는 교차 도로는 제외
BLEND_M = 20.0  # 교차 도로가 주 도로 가장자리에서 DEM 높이로 넘어가는 거리
MAX_CROSS_EASED_GRADE = 0.20  # 완화 뒤 최종 경사 상한
MAX_CROSS_GRADE = 0.15  # 교차 도로 조각의 최대 경사. 넘으면 DEM 오차(절벽 가장자리 등)일 수 있어 제외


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


def key_of(lon, lat):
    return f"{lon:.7f},{lat:.7f}"


def clip_around(geom, junction_idx, limit_m):
    """교차점(정점 인덱스)들에서 경로 거리 limit_m 이내 구간만 남긴다. 연속된 한 구간의 (경도, 위도) 목록."""
    cum = [0.0]
    for a, b in zip(geom, geom[1:]):
        cum.append(cum[-1] + dist_m(a, b))
    lo = max(0.0, min(cum[j] for j in junction_idx) - limit_m)
    hi = min(cum[-1], max(cum[j] for j in junction_idx) + limit_m)
    span = max(cum[j] for j in junction_idx) - min(cum[j] for j in junction_idx)
    if span > 2.0 * limit_m:
        print(f"  주의: 교차점 사이가 {span:.0f} m — 그 사이 구간도 통째로 남는다 (현재 데이터에서는 없음)")

    def at(s):
        for i in range(len(geom) - 1):
            if cum[i] <= s <= cum[i + 1]:
                t = 0.0 if cum[i + 1] == cum[i] else (s - cum[i]) / (cum[i + 1] - cum[i])
                return (geom[i][0] + (geom[i + 1][0] - geom[i][0]) * t, geom[i][1] + (geom[i + 1][1] - geom[i][1]) * t)
        return geom[-1]
    inner = [g for g, c in zip(geom, cum) if lo < c < hi]
    return [at(lo)] + inner + [at(hi)]


def width_of(t):
    hw = t.get("highway", "")
    oneway = t.get("oneway") in ("yes", "1", "true", "-1")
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
    return lanes, lanes_src, width, width_src


def build():
    d = json.load(open(RAW))
    cache = json.load(open(ELEV_CACHE)) if os.path.exists(ELEV_CACHE) else {}
    elements = sorted(d["elements"], key=lambda e: e["id"])
    S, W, N, E = BBOX

    def is_main(e):
        # 범위(BBOX) 안에 점이 있는 Ocean Avenue 만 주 도로. 범위 밖 Ocean Avenue 가 교차 도로로 딸려 오면 교차 도로로 다룬다.
        return e.get("tags", {}).get("name") == MAIN_NAME and any(S <= g["lat"] <= N and W <= g["lon"] <= E for g in e["geometry"])
    main_nodes = {n for e in elements if is_main(e) for n in e["nodes"]}
    roads, skipped = [], []
    for e in elements:
        t = e.get("tags", {})
        geom = [(g["lon"], g["lat"]) for g in e["geometry"]]
        role = "main" if is_main(e) else "cross"
        if role == "cross":
            # 교량·터널·다른 층은 DEM(지반고)으로 높이를 만들 수 없어 제외한다.
            if t.get("bridge") or t.get("tunnel") or t.get("layer", "0") != "0":
                skipped.append((e["id"], t.get("name"), "bridge/tunnel/layer"))
                continue
            junctions = [i for i, n in enumerate(e["nodes"]) if n in main_nodes]
            if not junctions:
                skipped.append((e["id"], t.get("name"), "no junction"))
                continue
            geom = clip_around(geom, junctions, CROSS_CLIP_M)
        roads.append((e, t, resample(geom), role))
    for s_ in skipped:
        print("교차 도로 제외:", *s_)

    keys = sorted({key_of(lon, lat) for _, _, pts, _ in roads for lon, lat in pts} - set(cache))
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

    def smoothed(pts):
        ortho = [cache[key_of(lon, lat)] for lon, lat in pts]
        # 3점 이동 평균 (DEM 격자 잡음 완화). 양 끝점은 그대로.
        return [ortho[0]] + [(ortho[i - 1] + ortho[i] + ortho[i + 1]) / 3.0 for i in range(1, len(ortho) - 1)] + ([ortho[-1]] if len(ortho) > 1 else [])

    # 교차 도로는 Ocean Ave 주행면과 겹치지 않게 교차점에서 (주 도로 반폭 + 갓길) 안쪽을 잘라 낸다.
    # 주행면은 횡단 경사 0 이라, 겹치면 경사가 다른 두 면 중 높은 쪽이 턱이 된다 (자동 테스트로 확인한 문제).
    # 잘린 끝점 높이 = 그 점을 주 도로 중심선에 투영한 위치의 주 도로 높이 → 주 도로 가장자리와 이어진다.
    # 겹침은 ARoadSurfaceActor::EndOverlapM(1 m, 갓길 안)만 남는다.
    mains = []
    junction_keys = set()
    for e, t, pts, role in roads:
        if role != "main":
            continue
        mains.append((pts, smoothed(pts), width_of(t)[2] * 0.5 + SHOULDER_M))
        junction_keys |= {key_of(g["lon"], g["lat"]) for g in e["geometry"]}

    def on_main_surface(p):
        """점이 주 도로 주행면(띠 메시: 반폭 + 갓길, 양 끝 END_OVERLAP_M 연장) 위면 그 선분 방향(동, 북 단위 벡터), 아니면 None.
        ARoadSurfaceActor 와 같은 모양."""
        c = math.cos(math.radians(p[1]))
        for mp, _, half in mains:
            n = len(mp)
            for i, (a, b) in enumerate(zip(mp, mp[1:])):
                ax, ay = (a[0] - p[0]) * 111320.0 * c, (a[1] - p[1]) * 111320.0
                bx, by = (b[0] - p[0]) * 111320.0 * c, (b[1] - p[1]) * 111320.0
                L = math.hypot(bx - ax, by - ay)
                if L == 0:
                    continue
                ux, uy = (bx - ax) / L, (by - ay) / L
                along = -(ax * ux + ay * uy)  # a 에서 p 까지 진행 방향 거리
                lo = -END_OVERLAP_M if i == 0 else 0.0
                hi = L + (END_OVERLAP_M if i == n - 2 else 0.0)
                if lo <= along <= hi and abs(-ax * uy + ay * ux) <= half:
                    return (ux, uy)
        return None

    def main_height_at(p):
        best = (1e18, None)
        for mp, mh, _ in mains:
            for (a, ha), (b, hb) in zip(zip(mp, mh), zip(mp[1:], mh[1:])):
                # 점 p 를 원점으로 한 국소 평면(m)
                ax, ay = (a[0] - p[0]) * 111320.0 * math.cos(math.radians(p[1])), (a[1] - p[1]) * 111320.0
                bx, by = (b[0] - p[0]) * 111320.0 * math.cos(math.radians(p[1])), (b[1] - p[1]) * 111320.0
                L2 = (bx - ax) ** 2 + (by - ay) ** 2
                u = 0.0 if L2 == 0 else max(0.0, min(1.0, -(ax * (bx - ax) + ay * (by - ay)) / L2))
                dx, dy = ax + (bx - ax) * u, ay + (by - ay) * u
                dd = dx * dx + dy * dy
                if dd < best[0]:
                    best = (dd, ha + (hb - ha) * u)
        return best[1]

    def cut_out(pts, sm, intervals):
        cum = [0.0]
        for a, b in zip(pts, pts[1:]):
            cum.append(cum[-1] + dist_m(a, b))
        # 잘라 낼 구간 [a, b] (교차점 jc 포함). 바깥으로 움직인 끝(a < jc, b > jc)만 남기는 가장자리 점이고,
        # 교차점 자체(움직이지 않은 끝)는 주 도로 위이므로 버린다.
        edges = {a for a, b, jc in intervals if a < jc} | {b for a, b, jc in intervals if b > jc}

        def inside(sv):
            # 어느 구간 안쪽(경계 제외)이거나, 움직이지 않은 교차점 쪽 끝(= 주 도로 중심선 위)이면 잘라 낸다.
            # 한 구간의 가장자리가 다른 구간 안쪽에 들어가면 그것도 잘라 낸다 (구간이 겹칠 때).
            return any(a < sv < b or (sv == jc and (a == jc or b == jc)) for a, b, jc in intervals)

        def at(sv):
            for i in range(len(pts) - 1):
                if cum[i] <= sv <= cum[i + 1]:
                    t_ = 0.0 if cum[i + 1] == cum[i] else (sv - cum[i]) / (cum[i + 1] - cum[i])
                    return (pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t_, pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t_)
            return pts[-1]
        pieces, cur = [], []
        for sv in sorted(set(cum) | edges):
            if inside(sv):
                if len(cur) >= 2:
                    pieces.append(cur)
                cur = []
                continue
            if sv in edges:
                q = at(sv)
                cur.append((q, main_height_at(q)))
            elif any(abs(sv - x) < 3.0 for x in edges):
                # 가장자리 점 바로 옆 DEM 점은 버린다: 주 도로 높이 → DEM 높이 변화를 짧은 거리에 몰아 급경사·턱이 되지 않게
                continue
            else:
                i = cum.index(sv)
                cur.append((pts[i], sm[i]))
        if len(cur) >= 2:
            pieces.append(cur)
        # 5 m 미만 조각은 버린다
        pieces = [pc for pc in pieces if sum(dist_m(a[0], b[0]) for a, b in zip(pc, pc[1:])) >= 5.0]
        return pieces, {at(x) for x in edges}

    def ease_from_edges(piece, edge_pts):
        """주 도로 가장자리에서 시작하는 끝: BLEND_M 안쪽을 1 m 간격으로 촘촘히 하고, 높이를 주 도로 높이 → DEM 높이로
        부드럽게(smoothstep) 바꾼다. 가장자리에서 경사가 한 번에 꺾여 턱이 되지 않게 한다.
        양 끝이 모두 가장자리면 각 끝은 길이의 절반까지만 쓴다."""
        total = sum(dist_m(a[0], b[0]) for a, b in zip(piece, piece[1:]))
        both = piece[0][0] in edge_pts and piece[-1][0] in edge_pts
        blend = min(BLEND_M, total * (0.5 if both else 1.0))
        for flip in (False, True):
            pc = list(reversed(piece)) if flip else piece
            if pc[0][0] not in edge_pts:
                piece = pc if not flip else piece
                continue
            dense, acc = [pc[0]], 0.0
            for (a, ha), (b, hb) in zip(pc, pc[1:]):
                seg = dist_m(a, b)
                k = 1
                while acc + 1.0 * k < blend and 1.0 * k < seg - 0.5:
                    t_ = 1.0 * k / seg
                    dense.append(((a[0] + (b[0] - a[0]) * t_, a[1] + (b[1] - a[1]) * t_), ha + (hb - ha) * t_))
                    k += 1
                dense.append((b, hb))
                acc += seg
            h0 = dense[0][1]
            out, acc = [dense[0]], 0.0
            for (a, _), (b, hb) in zip(dense, dense[1:]):
                acc += dist_m(a, b)
                x = min(1.0, acc / blend)
                w = x * x * (3.0 - 2.0 * x)
                out.append((b, h0 * (1.0 - w) + hb * w))
            piece = list(reversed(out)) if flip else out
        return piece

    def max_grade(piece):
        return max((abs(b[1] - a[1]) / max(dist_m(a[0], b[0]), 0.1) for a, b in zip(piece, piece[1:])), default=0.0)

    out_roads = []
    trimmed = 0
    pieces_all = []
    for e, t, pts, role in roads:
        sm = smoothed(pts)
        if role == "main":
            pieces_all.append((e, t, role, [(list(zip(pts, sm)), False, False)]))
            continue
        cum = [0.0]
        for a, b in zip(pts, pts[1:]):
            cum.append(cum[-1] + dist_m(a, b))
        # 교차점마다 0.25 m 씩 바깥으로 가며 주 도로 주행면을 벗어나는 거리를 찾는다 (반폭으로 어림하지 않음:
        # 주 도로가 그 교차점에서 끝나면 주행면이 없어 구멍이 생기기 때문).
        def at_cum(sv):
            for i in range(len(pts) - 1):
                if cum[i] <= sv <= cum[i + 1]:
                    t_ = 0.0 if cum[i + 1] == cum[i] else (sv - cum[i]) / (cum[i + 1] - cum[i])
                    return (pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t_, pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t_)
            return pts[-1]
        def overlaps_main(sv):
            return on_main_surface(at_cum(sv)) is not None

        cross_half = width_of(t)[2] * 0.5 + SHOULDER_M

        def corners_on_main(sv, sign):
            q = at_cum(sv)
            a_, b_ = at_cum(max(0.0, sv - 0.5)), at_cum(min(cum[-1], sv + 0.5))
            c = math.cos(math.radians(q[1]))
            dx, dy = (b_[0] - a_[0]) * 111320.0 * c, (b_[1] - a_[1]) * 111320.0
            n = math.hypot(dx, dy)
            if n == 0:
                return True
            dx, dy = dx / n, dy / n
            back = -sign * END_OVERLAP_M  # 띠가 교차점 쪽으로 늘어나는 끝
            for side in (-1.0, 1.0):
                ex = back * dx + side * -dy * cross_half
                ey = back * dy + side * dx * cross_half
                if on_main_surface((q[0] + ex / (111320.0 * c), q[1] + ey / 111320.0)) is None:
                    return False
            return True

        # 비스듬히(45° 미만) 갈라지는 길(나란한 분기·연결로)은 띠 메시가 주 도로와 옆으로 겹치거나 틈이 생겨 제외한다.
        shallow = None
        for i, p in enumerate(pts):
            if key_of(*p) not in junction_keys:
                continue
            md = on_main_surface(p)
            for j in (i - 1, i + 1):
                if md is None or not 0 <= j < len(pts):
                    continue
                c = math.cos(math.radians(p[1]))
                dx, dy = (pts[j][0] - p[0]) * 111320.0 * c, (pts[j][1] - p[1]) * 111320.0
                n = math.hypot(dx, dy)
                if n > 0:
                    ang = math.degrees(math.acos(min(1.0, abs(dx * md[0] + dy * md[1]) / n)))
                    if ang < MIN_JUNCTION_ANGLE_DEG:
                        shallow = ang
        if shallow is not None:
            print("교차 도로 제외:", e["id"], t.get("name"), f"교차 각도 {shallow:.0f}° < {MIN_JUNCTION_ANGLE_DEG:.0f}° (나란한 분기, 주행면 겹침)")
            continue

        intervals = []
        for i, p in enumerate(pts):
            if key_of(*p) not in junction_keys:
                continue
            ends = []
            for sign in (-1.0, 1.0):
                sv = cum[i]
                while 0.0 <= sv + sign * 0.25 <= cum[-1] and overlaps_main(sv + sign * 0.25):
                    sv += sign * 0.25
                edge0 = sv
                # 교차 도로 띠의 시작 모서리(끝 연장 END_OVERLAP_M 포함, 좌우 반폭)가 주 도로 위에 있어야 틈이 없다.
                # 주 도로가 그 근처에서 끝나 모서리가 비면 자르는 길이를 줄여 교차 도로가 더 덮게 한다.
                # 최대 CORNER_SHRINK_MAX_M 까지만 줄인다 (더 줄이면 주 도로와 크게 겹쳐 턱이 생김).
                while sv != cum[i] and abs(sv - edge0) < CORNER_SHRINK_MAX_M and not corners_on_main(sv, sign):
                    sv -= sign * 0.25
                    if (sv - cum[i]) * sign < 0:
                        sv = cum[i]
                if DEBUG_CUT:
                    print("  cut", e["id"], t.get("name"), "sign", sign, "edge", round(edge0, 2), "->", round(sv, 2), "jc", round(cum[i], 2))
                ends.append(sv)
            intervals.append((ends[0], ends[1], cum[i]))
        trimmed += len(intervals)
        pcs, edge_pts = cut_out(pts, sm, intervals)
        # 경사 검사는 DEM 높이 그대로(완화 전)로 한다
        steep = [pc for pc in pcs if max_grade(pc) > MAX_CROSS_GRADE]
        for pc in steep:
            print("교차 도로 조각 제외:", e["id"], t.get("name"), f"경사 {max_grade(pc) * 100:.0f}% > {MAX_CROSS_GRADE * 100:.0f}% (DEM 오차 가능, 확인 전 제외)")
        pcs = [ease_from_edges(pc, edge_pts) for pc in pcs if pc not in steep]
        # 완화(smoothstep)는 가운데 경사를 키운다. 최종 경사도 제한한다.
        eased_steep = [pc for pc in pcs if max_grade(pc) > MAX_CROSS_EASED_GRADE]
        for pc in eased_steep:
            print("교차 도로 조각 제외:", e["id"], t.get("name"), f"완화 후 경사 {max_grade(pc) * 100:.0f}% > {MAX_CROSS_EASED_GRADE * 100:.0f}%")
        pcs = [(pc, pc[0][0] in edge_pts, pc[-1][0] in edge_pts) for pc in pcs if pc not in eased_steep]
        if not pcs:
            if not steep:
                print("교차 도로 제외:", e["id"], t.get("name"), "주 도로 밖 부분이 5 m 미만")
            continue
        pieces_all.append((e, t, role, pcs))

    for e, t, role, pcs in pieces_all:
        for piece, edge_start, edge_end in pcs:
            pts = [q for q, _ in piece]
            smooth = [h for _, h in piece]
            hw = t.get("highway", "")
            oneway = t.get("oneway") in ("yes", "1", "true", "-1")
            if t.get("oneway") == "-1":
                # 역방향 일방통행: 점 순서를 뒤집어 진행 방향 = 점 순서로 맞춘다 (turn:lanes 는 진행 방향 기준이라 그대로).
                pts = list(reversed(pts))
                smooth = list(reversed(smooth))
                edge_start, edge_end = edge_end, edge_start
            lanes, lanes_src, width, width_src = width_of(t)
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
                "role": role,
            # 교차 도로 조각의 끝이 Ocean Ave 주행면 가장자리에서 잘린 끝인지 (이음매 검사용)
            "edge_start": edge_start, "edge_end": edge_end,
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
    print(f"주 도로 {sum(r['role'] == 'main' for r in out_roads)}개, 교차 도로 조각 {sum(r['role'] == 'cross' for r in out_roads)}개 (교차점에서 잘라 낸 곳 {trimmed})")
    print(f"도로 {len(out_roads)}개, 점 {sum(len(r['points']) for r in out_roads)}개, 정표고 {min(allh):.1f}~{max(allh):.1f} m → {OUT}")


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "fetch":
        fetch()
    elif cmd == "build":
        build()
    else:
        sys.exit(__doc__)
