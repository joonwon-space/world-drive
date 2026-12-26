#!/usr/bin/env python3
"""다운타운 전체의 땅 (WD-078 1단계): 도로 가장자리 + 건물의 땅 높이 + USGS 점 → 하나의 삼각망.

네트워크를 쓰지 않는다. 표준 라이브러리만 쓴다. Google 자료를 쓰지 않는다. 설명과 형식: Content/WorldData/Ground/README.md

  python3 -I Scripts/Data/build_ground.py                    # 만들어 쓴다
  python3 -I Scripts/Data/build_ground.py --check            # 다시 만들어 커밋된 파일과 바이트가 같은지 본다
  python3 -I Scripts/Data/build_ground.py --report           # 커밋된 파일을 읽어 통과 기준의 숫자를 다시 잰다
  python3 -I Scripts/Data/build_ground.py --cross-validate   # 건물을 빼고 예측한 오차
  python3 -I Scripts/Data/build_ground.py --figures 폴더      # 높이 그림(PNG)과 Ocean Ave 를 가로지르는 단면(SVG)

방법
  1) 주행면의 경계 변을 그대로 고정선으로 넣은 제약 들로네 삼각망. 길 안의 삼각형은 버린다 — 주행면을 덮는 면이 생길 수 없다.
  2) 높이는 "막"(라플라스) 하나다. 도로 가장자리는 고정, 건물은 바닥 전체의 평균이 그 건물의 땅 높이에 가까워지게 당긴다.
  3) 길 가까이에는 기울기 원뿔(SEAM_*), 건물 둘레에는 땅 높이 ± PAD_M 의 상자를 씌운다. 부딪히면 길이 이긴다. 진 건물은 예외 목록에 남는다.
  4) Ocean Ave 서쪽의 절벽은 자료가 없어 아래쪽 선(PCH 의 자리)과 위쪽 선을 지어 넣는다 (bluff()).
"""
import argparse
import hashlib
import json
import math
import os
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_buildings as bb  # noqa: E402
import ground_mesh as gm  # noqa: E402
import road_surface as rs  # noqa: E402

FORMAT = "worlddrive-ground-v1"
GENERATOR_VERSION = 1
OUT = os.path.join(rs.ROOT, "Content", "WorldData", "Ground", "santa_monica_ground.json")
CACHES = [os.path.join(rs.ROOT, "Data", "Roads", n) for n in ("usgs_3dep_elevation_cache.json", "usgs_3dep_elevation_cache_downtown.json")]
ROADS_OSM = os.path.join(rs.ROOT, "Data", "Roads", "santa_monica_downtown_osm.json")
BBOX = [34.0034, -118.5152, 34.0284, -118.4871]   # 건물 원본의 범위
ORTHO_TO_UP_M = -35.756 - rs.ORIGIN_LLH[2]        # 정표고(NAVD88) → 원점의 up. build_roads.py 의 지오이드고와 같은 값
EARTH_R_M = 6371000.0
TILE_M = 200
ROAD_REACH_M = 250.0       # 길 가장자리에서 이만큼은 반드시 땅이 있다 (WD-075: 185 km/h 로 벗어난 차가 끝에 닿지 않는 폭)
BUILDING_REACH_M = 50.0
SEAM_GAP_M = 4.0           # 길 가장자리에서 이보다 가까운 안쪽 점은 두지 않는다
SEAM_SLOPE = 0.15          # 이음에서 SEAM_FLAT_M 까지 땅의 기울기 한도 (8.5°). WD-075 의 실제 차량: 꺾임 13.2° 는 통과, 16.0° 는 땅→도로 20 km/h 에서 기준을 넘음
SEAM_FLAT_M = 12.0
SEAM_SLOPE_FAR = 0.5       # 그 다음 SEAM_END_M 까지. 그 밖은 막지 않는다 (절벽)
SEAM_END_M = 30.0
PAD_M = 2.5                # 건물의 외곽선이 지나는 삼각형의 점은 그 건물의 땅 높이에서 이만큼 안
LIMIT_M = 3.0              # 통과 기준: 기단이 드러나거나 묻히는 한도
BUILDING_PULL = 10.0       # 건물 한 채가 막을 당기는 세기 (막의 변 무게는 약 1.2). 교차 검증에서 1·3·10 가운데 10 이 가장 나았다
DEM_PULL = 10.0
SUSPECT_M = 3.0            # screen() 1)
CLIFF_SLOPE = 0.7          # screen() 2)
BLUFF_SLOPE = 1.0          # 지어낸 값: 절벽 면의 기울기 (45°)
# 절벽 아래 도로(PCH, 바다에서 먼 쪽 길)의 OSM way. 고도 자료는 없고 자리만 쓴다
PCH_WAYS = [1033721000, 716996402, 72951356, 72951379, 707863879, 37044302]
PCH_HALF_M = 7.0           # 중심선에서 절벽 아래까지: 차로 3개의 절반 + 갓길 (어림)
PCH_TO_HOUSE_M = 11.0      # PCH 원본이 끊긴 북서쪽: 집의 육지 쪽 끝에서 PCH 중심선까지. 원본이 있는 구간에서 잰 가장 가까운 거리(10.2~12.6 m)
PLATEAU_M = 0.2            # 절벽 위 공원이 길 가장자리보다 높은 만큼 (길가 건물의 중앙값 0.23 m)


def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def dist(a, b):
    dx, dy = a[0] - b[0], a[1] - b[1]
    return math.sqrt(dx * dx + dy * dy)


def ring_points(flat):
    return [(flat[i] / 1000.0, flat[i + 1] / 1000.0) for i in range(0, len(flat), 2)]


class Inputs:
    def __init__(self):
        with open(rs.SURFACE_OUT, encoding="utf-8") as f:
            s = json.load(f)
        v, t, e = s["vertices_mm"], s["triangles"], s["boundary_edges"]
        self.road_mm = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
        self.road_tris = [tuple(t[i:i + 3]) for i in range(0, len(t), 3)]
        ends = e["side"] + e["end"] + e["open"]
        self.seam_edges = list(zip(ends[::2], ends[1::2]))     # 길을 왼쪽에 둔 방향
        text, _ = bb.build(argparse.Namespace(bbox=BBOX, center_nodes=None, radius=0.0, simplify=0.10))
        self.buildings = []
        for b in json.loads(text)["buildings"]:
            rings = [ring_points(r) for r in b["rings_mm"]]
            c = (sum(p[0] for p in rings[0]) / len(rings[0]), sum(p[1] for p in rings[0]) / len(rings[0]))
            g = None
            if b["ground_mm"] is not None:
                # build_buildings 의 ground_mm 은 (표고 - 19.34)이라 지구의 휨과 지오이드고 차이(0.016 m)가 빠져 있다. 주행면과 같은 접평면 높이로 바꾼다
                g = b["ground_mm"] / 1000.0 + bb.ORIGIN_ORTHO_M + ORTHO_TO_UP_M - (c[0] * c[0] + c[1] * c[1]) / (2 * EARTH_R_M)
            self.buildings.append({"id": b["id"], "rings": rings, "c": c, "g": g, "use": b["use"], "h": b["height_mm"] / 1000.0, "raw_g": b["ground_mm"]})
        self.dem = []
        for path in CACHES:
            with open(path, encoding="utf-8") as f:
                for key, h in json.load(f).items():
                    lon, lat = (float(x) for x in key.split(","))
                    x, y, up = rs.enu(lon, lat, h + ORTHO_TO_UP_M + rs.ORIGIN_LLH[2])
                    self.dem.append((round(x, 3), round(y, 3), round(up, 4)))
        self.dem.sort()
        with open(ROADS_OSM, encoding="utf-8") as f:
            ways = {e["id"]: [tuple(round(c, 3) for c in rs.enu(g["lon"], g["lat"], rs.ORIGIN_LLH[2])[:2]) for g in e["geometry"]] for e in json.load(f)["elements"] if e["type"] == "way"}
        self.pch = []
        for w in PCH_WAYS:
            self.pch += ways[w] if not self.pch else ways[w][1:]
        del self.pch[:2]       # 맨 앞의 짧은 두 변은 차로가 갈라지는 자리라 길의 방향이 아니다
        self.seam_xyz = [tuple(tuple(c / 1000.0 for c in self.road_mm[i]) for i in e) for e in self.seam_edges]
        self.seam = gm.Segments([(a[:2], b[:2]) for a, b in self.seam_xyz])

    def road_edge(self, p, limit=1e5):
        """가장 가까운 길 가장자리의 (거리, 높이)."""
        got = self.seam.nearest(p, limit)
        if got is None:
            return None
        d, i, t = got
        a, b = self.seam_xyz[i]
        return d, a[2] + (b[2] - a[2]) * t


def plane_guess(q, points):
    """둘레 점들의 거리 무게 평면. 기울어진 땅에서도 치우치지 않게."""
    s = [0.0] * 9
    for x, y, z in points:
        dx, dy = x - q[0], y - q[1]
        w = 1.0 / (dx * dx + dy * dy + 100.0)
        for k, v in enumerate((w, w * dx, w * dy, w * dx * dx, w * dx * dy, w * dy * dy, w * z, w * dx * z, w * dy * z)):
            s[k] += v
    ridge = 100.0 * s[0]       # 점이 한 줄로 서면 평균 쪽으로
    a, b, c, d, e, f = s[0], s[1], s[2], s[3] + ridge, s[4], s[5] + ridge
    det = a * (d * f - e * e) - b * (b * f - e * c) + c * (b * e - d * c)
    return (s[6] * (d * f - e * e) - b * (s[7] * f - e * s[8]) + c * (s[7] * e - d * s[8])) / det


def screen(inp):
    """땅의 자료로 쓰지 않을 건물 {id: 까닭}. 이웃과 다르다는 것만으로는 빼지 않는다 — 비탈·축대일 수 있고, 그런 건물은 뒤의 상자와 예외 목록이 다룬다.

    1) 손으로 적은 ele: 이 원본의 ele 는 LA 카운티 자료를 옮긴 것이라 모두 소수점이 있다(2,681개). 소수점이 없는 셋은 사람이 이름과 함께 적은 것이고,
       이웃 8채로 어림한 땅과 SUSPECT_M 넘게 다르면 "지붕의 표고" 가 아니라고 본다.
    2) 절벽 위 길가에 붙어 있는데 땅은 절벽 아래인 것: 길 가장자리와 10 m 넘게 다르고, 맞으려면 CLIFF_SLOPE 를 넘는 비탈이 길 바로 옆에 있어야 한다.
    """
    with open(bb.RAW, encoding="utf-8") as f:
        tags = {("w" if e["type"] == "way" else "r") + str(e["id"]): e.get("tags", {}) for e in json.load(f)["elements"]}
    have = [b for b in inp.buildings if b["g"] is not None]
    out = {}
    for b in have:
        ele = tags[b["id"].split(".")[0]]["ele"]
        if "." not in ele:
            near = sorted((o for o in have if o is not b and "." in tags[o["id"].split(".")[0]]["ele"]), key=lambda o: (dist(o["c"], b["c"]), o["id"]))[:8]
            guess = plane_guess(b["c"], [o["c"] + (o["g"],) for o in near])
            as_ground = float(ele) + ORTHO_TO_UP_M - (b["c"][0] ** 2 + b["c"][1] ** 2) / (2 * EARTH_R_M)
            if abs(b["g"] - guess) > SUSPECT_M:
                out[b["id"]] = "손으로 적은 ele %s: 지붕의 표고로 보면 땅이 %.1f m 로 이웃(%.1f m)과 %.1f m 다르다. 땅의 표고로 보면 %.1f m 로 이웃과 맞는다" % (ele, b["g"], guess, abs(b["g"] - guess), as_ground)
            continue
        near = [e for e in (inp.road_edge(p, 64.0) for p in b["rings"][0]) if e]
        if near:
            d, z = min(near)
            if abs(b["g"] - z) > 10.0 and abs(b["g"] - z) > CLIFF_SLOPE * d:
                out[b["id"]] = "길 가장자리에서 %.0f m 인데 땅이 길보다 %.1f m %s. 맞으려면 길 바로 옆이 기울기 %.1f 의 벼랑이어야 한다. ele 가 틀린 까닭은 모른다" % (d, abs(b["g"] - z), "낮다" if b["g"] < z else "높다", abs(b["g"] - z) / max(d, 0.1))
    return out


def bluff(inp, bad):
    """Ocean Ave 서쪽 절벽의 아래 선과 위 선 위의 점 [(x, y, z)] (지어낸 것).

    실제인 것: PCH 의 자리(OSM), 절벽 아래 집들의 땅 높이, 위쪽 길 가장자리의 높이. 지어낸 것: 절벽 면의 기울기, 위쪽 공원이 평평하다는 것, PCH 가 끊긴 북서쪽 구간의 자리.
    """
    low = [b for b in inp.buildings if b["g"] is not None and b["g"] < -10.0 and b["id"] not in bad]
    r2 = math.sqrt(0.5)
    along, inland = lambda p: (p[1] - p[0]) * r2, lambda p: (p[0] + p[1]) * r2      # Ocean Ave 는 거의 북서-남동
    start = along(inp.pch[0])
    bins = {}
    for b in low:
        for p in b["rings"][0]:
            if along(p) > start + 20.0 and inp.road_edge(p)[0] < 200.0:
                k = int((along(p) - start) // 60.0)
                bins[k] = max(bins.get(k, (-1e9,)), (inland(p), along(p)))
    # 집의 줄이 바다 쪽으로 물러난 칸은 이웃 칸의 선을 따른다
    line = []
    for k in sorted(bins):
        w, u = bins[k]
        if w >= max(bins.get(k - 1, (w,))[0], bins.get(k + 1, (w,))[0]) - 25.0:
            line.append((u, w + PCH_TO_HOUSE_M))
    far = [((w - u) * r2, (w + u) * r2) for u, w in reversed(line)]
    path = far + inp.pch
    # 10 m 간격, 육지 쪽(진행 방향의 왼쪽)으로 옮긴다. 방향은 앞뒤 40 m 로 고르게 해서 꺾인 곳에서 위 선이 벌어지지 않게 한다
    dots, carry = [], 0.0
    for a, b in zip(path, path[1:]):
        n = dist(a, b)
        while carry < n:
            dots.append((a[0] + (b[0] - a[0]) * carry / n, a[1] + (b[1] - a[1]) * carry / n))
            carry += 10.0
        carry -= n
    out = []
    for i, c in enumerate(dots):
        a, b = dots[max(0, i - 4)], dots[min(len(dots) - 1, i + 4)]
        n = dist(a, b)
        nx, ny = -(b[1] - a[1]) / n, (b[0] - a[0]) / n
        toe = (c[0] + nx * PCH_HALF_M, c[1] + ny * PCH_HALF_M)
        d, top = inp.road_edge(toe)
        near = sorted((dist(o["c"], toe), o["id"], o["g"]) for o in low)[:6]
        bottom = sum(g / (q + 5.0) for q, _, g in near) / sum(1.0 / (q + 5.0) for q, _, g in near)
        rise = min((top + PLATEAU_M - bottom) / BLUFF_SLOPE, d - SEAM_FLAT_M)
        if d < 40.0 or rise < 5.0:      # Moomat Ahiko Way 가 내려오는 곳부터는 길이 땅의 높이를 준다
            continue
        crest = (toe[0] + nx * rise, toe[1] + ny * rise)
        out.append((toe + (bottom,), crest + (inp.road_edge(crest)[1] + PLATEAU_M,)))
    # 선이 꺾이는 자리에서 겹쳐 비탈 가운데로 들어간 점은 버린다 (뾰족한 돌기가 된다)
    center = gm.Segments(list(zip(path, path[1:])))
    foot = gm.Segments([(a[:2], b[:2]) for (a, _), (b, _) in zip(out, out[1:]) if dist(a, b) < 40.0])
    return [a for a, _ in out if center.nearest(a, 200.0)[0] > PCH_HALF_M - 0.2] + [b for a, b in out if foot.nearest(b, 200.0)[0] > dist(a, b) - 1.5]


class Ground:
    """삼각망과 풀 준비. solve() 가 높이를 정한다."""

    def __init__(self, inp=None):
        self.inp = inp = inp or Inputs()
        self.bad = screen(inp)
        self.cliff = bluff(inp, self.bad)
        self._points()
        self._mesh()
        self._constraints()

    def _points(self):
        inp = self.inp
        outline = [(p, r[i - 1]) for b in inp.buildings for r in b["rings"] for i, p in enumerate(r)]
        built = gm.Segments(outline)
        # 구역: 길에서 ROAD_REACH_M, 건물에서 BUILDING_REACH_M 안이 조금이라도 걸치는 칸. 둘러싸인 빈 칸도 채운다
        tiles = set()
        for segs, reach in ((inp.seam.segs, ROAD_REACH_M), (outline, BUILDING_REACH_M)):
            for a, b in segs:
                for x in range(math.floor((min(a[0], b[0]) - reach) / TILE_M), math.floor((max(a[0], b[0]) + reach) / TILE_M) + 1):
                    for y in range(math.floor((min(a[1], b[1]) - reach) / TILE_M), math.floor((max(a[1], b[1]) + reach) / TILE_M) + 1):
                        tiles.add((x, y))
        x0, x1 = min(t[0] for t in tiles) - 1, max(t[0] for t in tiles) + 1
        y0, y1 = min(t[1] for t in tiles) - 1, max(t[1] for t in tiles) + 1
        sea, stack = {(x0, y0)}, [(x0, y0)]
        while stack:
            x, y = stack.pop()
            for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if x0 <= n[0] <= x1 and y0 <= n[1] <= y1 and n not in tiles and n not in sea:
                    sea.add(n)
                    stack.append(n)
        self.tiles = tiles = {(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)} - sea

        # 이음의 점이 앞에 온다. 주행면의 정점 그대로
        self.seam_road = sorted({i for e in inp.seam_edges for i in e})
        self.seam_of = {r: i for i, r in enumerate(self.seam_road)}
        pts = [inp.road_mm[i][:2] for i in self.seam_road]
        self.pins = {}
        for x, y, z in self.cliff:
            self.pins[len(pts)] = z
            pts.append((round(x * 1000), round(y * 1000)))
        pinned = gm.Segments([(((pts[i][0]) / 1000.0, pts[i][1] / 1000.0),) * 2 for i in self.pins])
        good = [b for b in inp.buildings if b["g"] is not None and b["id"] not in self.bad]
        idx = gm.Boxes([b["c"] + b["c"] for b in good], 60.0)
        steep = [b["c"] for b in good if any(abs(good[i]["g"] - b["g"]) > 3.0 for i in idx.near(b["c"][0] - 40, b["c"][1] - 40, b["c"][0] + 40, b["c"][1] + 40))]
        rough = gm.Segments([(c, c) for c in steep])
        step, seen = 10, set()
        for tx, ty in sorted(tiles):
            for i in range(tx * TILE_M // step, (tx + 1) * TILE_M // step + 1):
                for j in range(ty * TILE_M // step, (ty + 1) * TILE_M // step + 1):
                    if (i, j) in seen:      # 이웃 구역과 나눠 갖는 변의 점은 한 번만
                        continue
                    seen.add((i, j))
                    p = (float(i * step), float(j * step))
                    d = inp.seam.nearest(p, 260.0)
                    d = d[0] if d else 1e9
                    if d < SEAM_GAP_M or pinned.nearest(p, 5.0):
                        continue
                    if d < 40.0 or pinned.nearest(p, 50.0) or rough.nearest(p, 50.0):
                        level = 1
                    elif d < 250.0 or built.nearest(p, 40.0):
                        level = 2
                    else:
                        level = 4
                    if i % level == 0 and j % level == 0:
                        pts.append((i * step * 1000, j * step * 1000))
        self.pts = pts

    def _mesh(self):
        d = gm.Delaunay(self.pts)
        edges = [(self.seam_of[a], self.seam_of[b]) for a, b in self.inp.seam_edges]
        for a, b in edges:
            d.constrain(a, b)
        size = TILE_M * 1000 * 3
        tris = []
        for t in d.outside(edges):
            c = tuple(sum(self.pts[i][k] for i in t) // size for k in (0, 1))
            if c in self.tiles:
                tris.append((c, t))
        # 쓰지 않는 점(길 안, 바깥)을 뺀다. 이음의 점은 모두 쓰인다
        used = sorted({i for _, t in tris for i in t})
        if used[:len(self.seam_road)] != list(range(len(self.seam_road))):
            raise ValueError("쓰이지 않는 이음의 점이 있다")
        new = {o: n for n, o in enumerate(used)}
        self.pts = [self.pts[i] for i in used]
        self.pins = {new[i]: z for i, z in self.pins.items() if i in new}
        tris = sorted((c, tuple(new[i] for i in t)) for c, t in tris)
        self.tri_tile, self.tris = [c for c, _ in tris], [t for _, t in tris]
        self.xy = [(x / 1000.0, y / 1000.0) for x, y in self.pts]
        self.tin = gm.Tin(self.xy, self.tris)

    def _constraints(self):
        inp, n = self.inp, len(self.pts)
        ns = len(self.seam_road)
        self.lo, self.hi = [-1e9] * n, [1e9] * n
        self.torn = []
        # 이음의 원뿔
        for i in range(ns, n):
            p = self.xy[i]
            lo, hi = -1e9, 1e9
            for k in inp.seam.idx.near(p[0] - SEAM_END_M, p[1] - SEAM_END_M, p[0] + SEAM_END_M, p[1] + SEAM_END_M):
                a, b = inp.seam_xyz[k]
                d, q = bb.seg_dist(p, a[:2], b[:2])
                if d <= SEAM_END_M:
                    ab = dist(a, b)
                    z = a[2] + (b[2] - a[2]) * (dist(a, q) / ab)
                    rise = SEAM_SLOPE * min(d, SEAM_FLAT_M) + SEAM_SLOPE_FAR * max(0.0, d - SEAM_FLAT_M)
                    lo, hi = max(lo, z - rise), min(hi, z + rise)
            if lo > hi:
                self.torn.append((round(lo - hi, 2), i))
                lo = hi = (lo + hi) / 2.0
            self.lo[i], self.hi[i] = lo, hi
        self.cone = (list(self.lo), list(self.hi))
        for b in inp.buildings:
            b["walk"] = [(r[i - 1], p, self.tin.along(r[i - 1], p)) for r in b["rings"] for i, p in enumerate(r)]
            b["ring"] = sorted({v for _, _, cuts in b["walk"] for t, _, _ in cuts for v in self.tris[t]})
            b["row"] = self._mean_row(b)
        self.dem_rows, self.dem_used = [], []
        for x, y, z in inp.dem:
            if inp.seam.nearest((x, y), SEAM_GAP_M):
                continue
            at = self.tin.find((x, y))
            if at:
                self.dem_rows.append((z, DEM_PULL, [(self.tris[at[0]][k], at[1][k]) for k in range(3)]))
                self.dem_used.append((x, y, z))
        w = gm.stiffness(self.xy, self.tris)
        self.links = [[] for _ in range(n)]
        for (a, b), v in sorted(w.items()):
            self.links[a].append((b, v))
            self.links[b].append((a, v))

    def _mean_row(self, b):
        """건물 바닥의 평균 높이를 삼각망 점들의 무게로."""
        x0, y0, x1, y1 = bb.box(b["rings"][0])
        step = max(4.0, math.sqrt((x1 - x0) * (y1 - y0) / 200.0))
        spots = []
        for i in range(int((x1 - x0) / step) + 1):
            for j in range(int((y1 - y0) / step) + 1):
                p = (x0 + (i + 0.5) * step, y0 + (j + 0.5) * step)
                if bb.inside(p, b["rings"][0]) and not any(bb.inside(p, h) for h in b["rings"][1:]):
                    spots.append(p)
        got = {}
        n = 0
        for p in spots or [b["c"]] + b["rings"][0]:
            at = self.tin.find(p)
            if at:
                n += 1
                for k in range(3):
                    v = self.tris[at[0]][k]
                    got[v] = got.get(v, 0.0) + at[1][k]
        return [(v, a / n) for v, a in sorted(got.items())]

    def solve(self, leave_out=frozenset(), z=None, pads=True, tol=0.002):
        """leave_out 의 건물은 자료로도 상자로도 쓰지 않는다 (교차 검증)."""
        ns, n = len(self.seam_road), len(self.pts)
        use = [b for b in self.inp.buildings if b["g"] is not None and b["id"] not in self.bad and b["id"] not in leave_out]
        lo, hi = list(self.cone[0]), list(self.cone[1])
        if pads:
            wants = {}
            for b in use:
                for v in b["ring"]:
                    if v >= ns:
                        q = wants.setdefault(v, [-1e9, 1e9])
                        q[0], q[1] = max(q[0], b["g"] - PAD_M), min(q[1], b["g"] + PAD_M)
            for v, (a, b) in wants.items():
                if a > b:
                    a = b = (a + b) / 2.0
                lo[v], hi[v] = min(max(a, lo[v]), hi[v]), max(min(b, hi[v]), lo[v])   # 길의 원뿔이 이긴다
        if z is None:
            seam_z = [self.inp.road_mm[i][2] / 1000.0 for i in self.seam_road]
            idx = gm.Boxes([b["c"] + b["c"] for b in use], 100.0)
            z = seam_z + [0.0] * (n - ns)
            for i in range(ns, n):
                p = self.xy[i]
                r = 60.0
                while True:
                    near = [use[k] for k in idx.near(p[0] - r, p[1] - r, p[0] + r, p[1] + r)]
                    if near or r > 2000:
                        break
                    r *= 2
                terms = [(dist(b["c"], p), b["g"]) for b in near]
                e = self.inp.road_edge(p, r)
                terms += [e] if e else []
                z[i] = sum(g / (d * d + 25.0) for d, g in terms) / sum(1.0 / (d * d + 25.0) for d, _ in terms)
        else:
            z = list(z)
        for i, v in self.pins.items():
            z[i] = v
        for i in range(ns, n):
            z[i] = min(max(z[i], lo[i]), hi[i])
        free = [i for i in range(ns, n) if i not in self.pins]
        rows = [(b["g"], BUILDING_PULL, b["row"]) for b in use] + self.dem_rows
        self.iterations, self.change = gm.relax(z, free, self.links, rows, lo, hi, tol)
        if self.change >= tol:
            raise ValueError("높이가 수렴하지 않았다: %d번, 마지막 변화 %.4f m" % (self.iterations, self.change))
        self.bounds = (lo, hi)
        return z


def predict(b, z):
    return sum(a * z[v] for v, a in b["row"])


def outline_range(g, b, z):
    """외곽선(안뜰 포함) 아래 땅의 (최저, 최고). 삼각형마다의 끝점으로 정확히. 길 위에 놓인 부분은 땅이 없어 빠진다."""
    lo, hi = 1e9, -1e9
    for _, _, cuts in b["walk"]:
        for t, w0, w1 in cuts:
            v = [z[i] for i in g.tris[t]]
            for w in (w0, w1):
                h = w[0] * v[0] + w[1] * v[1] + w[2] * v[2]
                lo, hi = min(lo, h), max(hi, h)
    return lo, hi


def document(g, z):
    """풀린 높이 → 파일의 글. 이음의 높이는 주행면의 정수를 그대로 쓴다."""
    inp, ns = g.inp, len(g.seam_road)
    up = [inp.road_mm[r][2] for r in g.seam_road] + [round(h * 1000) for h in z[ns:]]
    zq = [h / 1000.0 for h in up]
    # 높이 자료(길 가장자리, 쓴 건물의 외곽선, USGS 점)에서 떨어진 거리. 클수록 어림이다
    data = list(inp.seam.segs) + [(p, r[i - 1]) for b in inp.buildings if b["g"] is not None and b["id"] not in g.bad for r in b["rings"] for i, p in enumerate(r)]
    data = gm.Segments(data + [(p[:2], p[:2]) for p in g.dem_used])
    support = [0] * ns + [min(999, int(data.nearest(p, 1e5)[0])) for p in g.xy[ns:]]
    rows, over = [], []
    for b in inp.buildings:
        lo, hi = outline_range(g, b, zq)
        known = b["g"] is not None and b["id"] not in g.bad
        base = b["g"] if known else (lo + hi) / 2.0
        source = "data" if known else ("rejected" if b["id"] in g.bad else "terrain")
        row = [b["id"], round(base * 1000), round(lo * 1000), round(hi * 1000), source]
        rows.append(row)
        if max(row[1] - row[2], row[3] - row[1]) > LIMIT_M * 1000:
            over.append(row)
    held = set()
    for r in over:
        b = next(b for b in inp.buildings if b["id"] == r[0])
        d, rz = min(e for e in (inp.road_edge(p, 1000.0) for p in b["rings"][0]) if e)
        steep = r[3] - r[2] > 2 * PAD_M * 1000
        held.add(r[0])
        r_why = []
        if any(v < ns or abs(zq[v] - g.cone[0][v]) < 0.002 or abs(zq[v] - g.cone[1][v]) < 0.002 for v in b["ring"]):
            r_why.append("길 가장자리(%.0f m, 높이 %.1f m)의 기울기 제한이 건물의 땅 높이 %.1f m 를 이긴다" % (d, rz, b["g"]) if b["g"] is not None else "길 가장자리 옆")
        if len(r_why) == 0 or steep:
            r_why.append("비탈의 붙어 선 건물: 이웃과 땅 높이가 달라, 두 건물의 외곽선이 함께 쓰는 점은 그 가운데 높이가 된다 (외곽선 아래 땅의 차이 %.1f m)" % ((r[3] - r[2]) / 1000.0))
        r.append("; ".join(r_why))
    exceptions = {"limit_m": LIMIT_M, "note": "over_limit: 바닥(base) 기준으로 외곽선에서 기단이 limit_m 넘게 드러나거나 묻히는 건물. rejected_ground: 땅의 자료로 쓰지 않은 건물과 까닭",
                  "over_limit": [{"id": r[0], "exposed_mm": r[1] - r[2], "buried_mm": r[3] - r[1], "why": r[5]} for r in over],
                  "rejected_ground": [{"id": k, "why": v} for k, v in sorted(g.bad.items())]}
    head = {
        "format": FORMAT, "generator_version": GENERATOR_VERSION,
        "attribution": ["Road geometry, building footprints and building elevations © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright",
                        "Elevation: U.S. Geological Survey 3D Elevation Program (3DEP), public domain"],
        "license": "ODbL-1.0 (OpenStreetMap 파생 데이터베이스). 고도는 USGS 3DEP (퍼블릭 도메인).",
        "sources": [{"file": os.path.relpath(p, rs.ROOT).replace(os.sep, "/"), "sha256": sha(p)} for p in [rs.SURFACE_OUT, bb.RAW, ROADS_OSM] + CACHES],
        "coordinate_system": {"frame": "local_enu", "units": "mm", "origin_llh": list(rs.ORIGIN_LLH), "to_unreal_cm": "X = east/10, Y = -north/10, Z = up/10 (+ 주행면 액터 위치)", "winding": "ENU 를 위에서 볼 때 반시계 (주행면과 같다)"},
        "parameters": {"seam_slope": SEAM_SLOPE, "seam_flat_m": SEAM_FLAT_M, "seam_slope_far": SEAM_SLOPE_FAR, "seam_end_m": SEAM_END_M, "pad_m": PAD_M, "bluff_slope_assumed": BLUFF_SLOPE, "road_reach_m": ROAD_REACH_M},
        "tile_size_mm": TILE_M * 1000, "vertex_count": len(up), "triangle_count": len(g.tris), "seam_vertex_count": ns,
        "bluff_assumed_vertices": sorted(g.pins), "exceptions": exceptions}
    compact = lambda o: json.dumps(o, ensure_ascii=False, separators=(",", ":"))
    tiles = {}
    for c, t in zip(g.tri_tile, g.tris):
        tiles.setdefault(c, []).extend(t)
    parts = [compact(head)[1:-1], '"seam_surface_vertex":' + compact(g.seam_road), '"vertices_mm":' + compact([c for p, h in zip(g.pts, up) for c in (p[0], p[1], h)]), '"support_m":' + compact(support),
             '"tiles":[\n' + ",\n".join('{"tile":%s,"triangles":%s}' % (compact(c), compact(v)) for c, v in sorted(tiles.items())) + "\n]",
             '"buildings":[\n' + ",\n".join(compact(r[:5]) for r in rows) + "\n]"]
    return "{" + ",\n".join(parts) + "}\n"


def generate():
    g = Ground()
    return document(g, g.solve()), g


def slope_of(p, q, r):
    ux, uy, uz, vx, vy, vz = q[0] - p[0], q[1] - p[1], q[2] - p[2], r[0] - p[0], r[1] - p[1], r[2] - p[2]
    n = ux * vy - uy * vx
    return ((uz * vy - uy * vz) / n, (ux * vz - uz * vx) / n)


def measure(doc, inp):
    """파일만 보고 통과 기준을 잰다 (만들 때의 값을 쓰지 않는다)."""
    v = doc["vertices_mm"]
    pts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
    tris = [tuple(t["triangles"][i:i + 3]) for t in doc["tiles"] for i in range(0, len(t["triangles"]), 3)]
    m = {"vertices": len(pts), "triangles": len(tris), "tiles": len(doc["tiles"])}
    size = doc["tile_size_mm"]

    # 1) 이음: 정점이 주행면과 정수까지 같고, 주행면의 경계 변마다 땅의 변이 정확히 하나 있다 (변 가운데에 끼인 점도 없다)
    seam = doc["seam_surface_vertex"]
    m["seam_height_mismatch"] = sum(pts[i] != inp.road_mm[r] for i, r in enumerate(seam))
    m["seam_vertices"] = len(seam)
    back = {r: i for i, r in enumerate(seam)}
    use = {}
    for n, t in enumerate(tris):
        for k in range(3):
            e = (t[k], t[(k + 1) % 3])
            use.setdefault(e, []).append(n)
    m["edges_used_twice_same_way"] = sum(len(x) > 1 for x in use.values())
    seam_edges = [(back[b], back[a]) for a, b in inp.seam_edges]          # 땅 쪽에서 본 방향
    m["seam_edges"] = len(seam_edges)
    m["seam_edges_without_ground"] = sum(e not in use for e in seam_edges)
    # 2) 나머지 열린 변은 모두 바깥 끝(구역 칸의 변) 위에 있어야 한다 = 구역 사이·안쪽에 틈이 없다
    owned = {tuple(t["tile"]) for t in doc["tiles"]}
    known, holes, rim = set(seam_edges), 0, 0.0
    for a, b in use:
        if (b, a) in use or (a, b) in known:
            continue
        p, q = pts[a], pts[b]
        side = [k for k in (0, 1) if p[k] == q[k] and p[k] % size == 0]
        ok = False
        if side:
            k = side[0]
            mid = (p[1 - k] + q[1 - k]) // 2 // size
            c = p[k] // size
            pair = [(c - 1, mid), (c, mid)] if k == 0 else [(mid, c - 1), (mid, c)]
            ok = (pair[0] in owned) != (pair[1] in owned)
        if ok:
            rim += dist(p, q) / 1000.0
        else:
            holes += 1
    m["open_edges_inside"] = holes
    m["rim_length_m"] = round(rim)
    # 3) 덮임: 뒤집힌 삼각형이 없고, 땅의 넓이 + 길의 넓이 = 칸의 넓이 (정수라 정확하다). 그리고 노면 삼각형과 직접 겹쳐 본다
    twice = [gm.orient(*(pts[i] for i in t)) for t in tris]
    m["flipped_or_flat_triangles"] = sum(a <= 0 for a in twice)
    road2 = sum(inp.road_mm[a][0] * inp.road_mm[b][1] - inp.road_mm[b][0] * inp.road_mm[a][1] for a, b in inp.seam_edges)
    m["area_ground_m2"] = round(sum(twice) / 2e6, 1)
    m["area_road_m2"] = round(road2 / 2e6, 1)
    m["area_balance_mm2"] = sum(twice) + road2 - 2 * len(owned) * size * size
    xy = [(p[0] / 1000.0, p[1] / 1000.0) for p in pts]
    tin = gm.Tin(xy, tris)
    over = 0.0
    road_xy = [(p[0] / 1000.0, p[1] / 1000.0) for p in inp.road_mm]
    for t in inp.road_tris:
        q = [road_xy[i] for i in t]
        q = q if bb.area2(q) > 0 else q[::-1]
        for n in tin.idx.near(min(p[0] for p in q), min(p[1] for p in q), max(p[0] for p in q), max(p[1] for p in q)):
            piece = bb.clip([xy[i] for i in tris[n]], q)
            if piece:
                over += abs(bb.area2(piece)) / 2.0
    m["road_covered_m2"] = over
    m["thin_triangles_under_5mm"] = sum(a / max(dist(pts[t[k]], pts[t[(k + 1) % 3]]) for k in range(3)) < 5.0 for a, t in zip(twice, tris))

    # 4) 건물
    z = [p[2] / 1000.0 for p in pts]
    base = {b[0]: b for b in doc["buildings"]}
    listed = {e["id"] for e in doc["exceptions"]["over_limit"]}
    worst, bad, off = [], [], 0
    holder = argparse.Namespace(tris=tris)
    for b in inp.buildings:
        b["walk"] = [(r[i - 1], p, tin.along(r[i - 1], p)) for r in b["rings"] for i, p in enumerate(r)]
        lo, hi = outline_range(holder, b, z)
        row = base[b["id"]]
        off = max(off, abs(lo * 1000 - row[2]), abs(hi * 1000 - row[3]))
        show, bury = row[1] / 1000.0 - lo, hi - row[1] / 1000.0
        worst.append((max(show, bury), b["id"], round(show, 2), round(bury, 2), row[4]))
        if max(show, bury) > LIMIT_M and b["id"] not in listed:
            bad.append(b["id"])
    worst.sort(reverse=True)
    m["buildings"] = len(worst)
    m["building_base_source"] = {k: sum(w[4] == k for w in worst) for k in ("data", "terrain", "rejected")}
    m["over_3m"] = [w[1:] for w in worst if w[0] > LIMIT_M]
    m["over_3m_not_listed"] = bad
    s = sorted(w[0] for w in worst)
    m["plinth_m"] = {"median": round(s[len(s) // 2], 2), "p95": round(s[int(len(s) * 0.95)], 2), "max": round(s[-1], 2)}
    m["file_outline_error_mm"] = round(off, 2)

    # 5) 이음의 꺾임: 변의 가운데에서 직각으로 앞뒤 1.5 m (WD-075 의 재는 법)
    road = gm.Tin(road_xy, inp.road_tris)
    kinks, narrow = [], 0
    for a, b in inp.seam_edges:
        p, q = inp.road_mm[a], inp.road_mm[b]
        n = dist(p, q)
        mid = ((p[0] + q[0]) / 2000.0, (p[1] + q[1]) / 2000.0)
        h = (p[2] + q[2]) / 2000.0
        o = ((q[1] - p[1]) / n, -(q[0] - p[0]) / n)
        out = tin.find((mid[0] + 1.5 * o[0], mid[1] + 1.5 * o[1]))
        ins = road.find((mid[0] - 1.5 * o[0], mid[1] - 1.5 * o[1]))
        if not out or not ins:
            narrow += 1
            continue
        go = (sum(z[i] * w for i, w in zip(tris[out[0]], out[1])) - h) / 1.5
        gi = (h - sum(inp.road_mm[i][2] / 1000.0 * w for i, w in zip(inp.road_tris[ins[0]], ins[1]))) / 1.5
        kinks.append((round(math.degrees(math.atan(go) - math.atan(gi)), 1), round(mid[0], 1), round(mid[1], 1), round(math.degrees(math.atan(gi)), 1), round(math.degrees(math.atan(go)), 1)))
    kinks.sort(key=lambda k: (-abs(k[0]), k))
    m["seam_kink_deg"] = {"measured": len(kinks), "no_room": narrow, "max": kinks[0][0], "over_8.5": sum(abs(k[0]) > 8.5 for k in kinks), "over_10.1": sum(abs(k[0]) > 10.1 for k in kinks), "over_13.2": sum(abs(k[0]) > 13.2 for k in kinks)}
    far = []
    for k in kinks:
        if abs(k[0]) > 8.5 and all(dist(k[1:3], f[1:3]) > 8.0 for f in far):
            far.append(k)
    m["seam_kink_places"] = far
    # 6) 가파른 땅. 이음의 원뿔이 미치는 곳과 그 밖
    steep = {"over_0.5": 0.0, "over_1.0": 0.0}
    top = (0.0,)
    for t, a in zip(tris, twice):
        gx, gy = slope_of(*(pts[i] for i in t))
        s = math.sqrt(gx * gx + gy * gy)
        if a / max(dist(pts[t[k]], pts[t[(k + 1) % 3]]) for k in range(3)) >= 100.0:     # 폭 10 cm 가 안 되는 조각의 기울기는 뜻이 없다
            top = max(top, (round(s, 2), round(sum(pts[i][0] for i in t) / 3000.0), round(sum(pts[i][1] for i in t) / 3000.0)))
        for k in steep:
            if s > float(k[5:]):
                steep[k] += a / 2e6
    m["steep_ground_m2"] = {k: round(x) for k, x in steep.items()}
    m["steepest"] = top
    sup = doc["support_m"]
    by = {"0-20": 0.0, "20-50": 0.0, "50-100": 0.0, "100+": 0.0}
    for t, a in zip(tris, twice):
        s = sum(sup[i] for i in t) / 3.0
        by["0-20" if s < 20 else "20-50" if s < 50 else "50-100" if s < 100 else "100+"] += a / 2e6
    m["area_by_distance_to_height_data_m2"] = {k: round(x) for k, x in by.items()}
    return m


def failures(m):
    """통과 기준 (지시서 WD-078 1단계). 빈 목록이면 통과."""
    zero = ("seam_height_mismatch", "edges_used_twice_same_way", "seam_edges_without_ground", "open_edges_inside", "flipped_or_flat_triangles", "area_balance_mm2")
    out = ["%s = %s" % (k, m[k]) for k in zero if m[k]]
    if m["road_covered_m2"] > 1e-3:
        out.append("노면을 덮는 땅 %.4f m²" % m["road_covered_m2"])
    if m["over_3m_not_listed"]:
        out.append("예외 목록에 없는 3 m 초과 건물: " + ", ".join(m["over_3m_not_listed"]))
    return out


def cross_validate(g):
    """건물을 묶음으로 빼고 풀어, 뺀 건물의 바닥 평균을 예측한다."""
    use = [b for b in g.inp.buildings if b["g"] is not None and b["id"] not in g.bad]
    full = g.solve()
    kinds = {"scattered (10묶음, 흩어서)": [{b["id"] for i, b in enumerate(use) if i % 10 == k} for k in range(10)],
             "blocks (100 m 칸을 통째로)": [{b["id"] for b in use if int(b["c"][0] // 100) % 3 + 3 * (int(b["c"][1] // 100) % 3) == k} for k in range(9)]}
    out = {}
    for name, folds in kinds.items():
        err = []
        for f in folds:
            z = g.solve(f, full)
            err += [(abs(predict(b, z) - b["g"]), round(predict(b, z) - b["g"], 2), b["id"], round(b["c"][0]), round(b["c"][1])) for b in use if b["id"] in f]
        err.sort()
        at = lambda q: round(err[min(len(err) - 1, int(len(err) * q))][0], 3)
        out[name] = {"buildings": len(err), "median_m": at(0.5), "p95_m": at(0.95), "p99_m": at(0.99), "max_m": at(1.0), "over_3m": sum(e[0] > 3 for e in err), "worst": [e[1:] for e in err[:-13:-1]]}
    return out


def main():
    ap = argparse.ArgumentParser(description="다운타운 전체의 땅 (오프라인)")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--cross-validate", action="store_true")
    ap.add_argument("--figures", metavar="폴더")
    ap.add_argument("--out", default=OUT)
    args = ap.parse_args()
    if args.report or args.figures:
        with open(args.out, encoding="utf-8") as f:
            doc = json.load(f)
        inp = Inputs()
        if args.figures:
            import ground_figures
            print("\n".join(ground_figures.draw(doc, inp, args.figures)))
        if args.report:
            m = measure(doc, inp)
            for k, v in m.items():
                print("%s: %s" % (k, json.dumps(v, ensure_ascii=False)))
            bad = failures(m)
            print("판정: " + ("통과" if not bad else "실패 — " + "; ".join(bad)))
            sys.exit(1 if bad else 0)
        return
    if args.cross_validate:
        for k, v in cross_validate(Ground()).items():
            print(k + ": " + json.dumps(v, ensure_ascii=False))
        return
    text, g = generate()
    print("점 %d, 삼각형 %d, 구역 %d, 풀이 %d번" % (len(g.pts), len(g.tris), len(set(g.tri_tile)), g.iterations))
    if args.check:
        with open(args.out, encoding="utf-8", newline="") as f:
            same = f.read() == text
        print("일치" if same else "다름: " + args.out)
        sys.exit(0 if same else 1)
    os.makedirs(os.path.dirname(args.out), exist_ok=True)
    with open(args.out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("저장:", args.out, len(text.encode()), "바이트")


if __name__ == "__main__":
    main()
