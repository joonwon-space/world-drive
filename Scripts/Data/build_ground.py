#!/usr/bin/env python3
"""다운타운 전체의 땅 (WD-078 1c): 주행면의 가장자리 + USGS 3DEP 높이 격자 → 하나의 삼각망.

네트워크를 쓰지 않는다. 표준 라이브러리만 쓴다. Google 자료를 쓰지 않는다. 설명과 형식: Content/WorldData/Ground/README.md

  python3 -I Scripts/Data/build_ground.py                    # 만들어 쓴다
  python3 -I Scripts/Data/build_ground.py --check            # 다시 만들어 커밋된 파일과 바이트가 같은지 본다
  python3 -I Scripts/Data/build_ground.py --report           # 커밋된 파일을 읽어 통과 기준의 숫자를 다시 잰다
  python3 -I Scripts/Data/build_ground.py --figures 폴더      # 높이 그림(PNG)과 Ocean Ave 를 가로지르는 단면(SVG)

방법
  1) 주행면의 경계 변을 그대로 고정선으로 넣은 제약 들로네 삼각망. 길 안의 삼각형은 버린다 — 주행면을 덮는 면이 생길 수 없다.
  2) 어느 점이든 높이는 함수 하나(Field)에서 나온다: 격자의 값. 차도는 격자에서 읽은 종단과 가로 기울기로 고르게 편 면, 주행면 옆은 그 가장자리에 맞춘다.
  3) 삼각망은 성긴 점에서 시작해, 함수와 가장 많이 다른 자리에 점을 더한다 (오차 기준, 삼각형 수의 한도 MAX_TRIANGLES).
  4) 물가는 격자의 높이가 수면이 되는 선이다. 그 바깥 SEA_OUT_M 에서 땅이 끝난다. 부두와 그 다리는 땅이 아니라 따로 적는다.
  5) 격자에 없는 것: 범위 밖(가장 가까운 가장자리의 높이), I-10 을 넘는 다리(양 끝을 이은 둑), 물속. 파일의 assumed_vertices 에 표시한다.
"""
import argparse
import hashlib
import heapq
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_buildings as bb  # noqa: E402
import city_osm  # noqa: E402
import city_roads as cr  # noqa: E402
import elevation_grid as eg  # noqa: E402
import ground_mesh as gm  # noqa: E402
import road_surface as rs  # noqa: E402
from city_roads import INCLINE, dist, ray, side, steps  # noqa: E402,F401

FORMAT = "worlddrive-ground-v1"
GENERATOR_VERSION = 4
OUT = os.path.join(rs.ROOT, "Content", "WorldData", "Ground", "santa_monica_ground.json")
BBOX = [34.0034, -118.5152, 34.0284, -118.4871]   # 건물 원본의 범위 = 격자의 범위
ORTHO_TO_UP_M = eg.ORTHO_TO_UP_M
EARTH_R_M = 6371000.0
R2 = math.sqrt(0.5)
TILE_M = 200
ROAD_REACH_M = 250.0       # 길 가장자리에서 이만큼은 반드시 땅이 있다 (WD-075: 185 km/h 로 벗어난 차가 끝에 닿지 않는 폭)
BUILDING_REACH_M = 50.0
SEAM_GAP_M = 4.0           # 길 가장자리에서 이보다 가까운 안쪽 점은 두지 않는다
SEAM_SLOPE = 0.15          # 이음에서 SEAM_FLAT_M 까지 땅의 높이를 가두는 원뿔의 기울기 (8.5°). 땅의 기울기 한도가 아니다: 원뿔 안에서는 더 가파를 수 있다. WD-075 의 실제 차량: 꺾임 13.2° 는 통과, 16.0° 는 땅→도로 20 km/h 에서 기준을 넘음
SEAM_FLAT_M = 12.0
SEAM_FADE_M = 20.0         # 주행면과 격자의 높이 차(중앙 0.10 m)를 이 거리에 걸쳐 없앤다
CENTER_M = 0.3             # 차도의 중심선과 격자의 차이의 한도
SPIKE_M = 2.0              # 길 없는 곳의 땅이 한 자리라도 격자와 이보다 다르면 실패
LIMIT_M = 3.0              # 통과 기준: 기단이 드러나거나 묻히는 한도
DATA_DIFFERS_M = 1.0       # 건물 자료(ele - height)의 땅이 격자와 이보다 다르면 적어 둔다
# 차도를 고르게
ROAD_STEP_M = 5.0
ROAD_SMOOTH_M = 10.0       # 종단과 가로 기울기를 앞뒤 이만큼으로 고르게
ROAD_FALL_MAX = 0.05       # 가로 기울기의 한도
FIT_M = 0.2                # 노면에 속하는 표본: 맞춘 선에서 이만큼 안
SHOULDER_M = 3.0           # 차도 끝에서 격자로 돌아가는 폭
ROW_M = 15.0               # 차도 가장자리에 놓는 점의 간격
BRIDGE_GAP_M = 0.7         # 다리의 양 끝을 이은 선보다 격자가 이만큼 낮으면 다리가 자료에 없는 것이다
BRIDGE_SIDE_M = 5.0        # 다리의 둑은 차도 끝에서 이만큼 더 넓다 (옆의 보도)
# 삼각망
MAX_TRIANGLES = 70000      # 지시: 1b(48,784)의 1.5배 안
ERROR_M = 0.06             # 이보다 작은 차이에는 점을 더하지 않는다
CANDIDATE_M = 2.5
COARSE_M = 40
RIM_M = 10
OUTSIDE_M = 20
EDGE_FADE_M = 25.0
ROAD_WEIGHT = 4.0          # 차도 위의 차이는 이만큼 무겁게 본다
# 물가와 부두
PCH = [1033720993, 1033720994, 1033720995, 1033720996, 1033720997, 1033720998, 148252636, -1025128677, -1033721001, -406492669, -1033721002, -72951366, -13359975]   # 북서 → 남동, 육지 쪽 차도
INCLINE_PATH = [1303375811, 721068248]                          # California Incline 옆의 자전거·보행 길
PCH_SEA = [1033721000, 716996402, 72951356, 72951379, 707863879, 37044302]   # 바다 쪽 차도
MOOMAT = [[-709496375, -1272526723, -13374902], [13276697, 709496376]]   # Moomat Ahiko Way 의 두 차도, 아래 → 위
PARK = "r6649262"
PIER = "w22728853"
PIER_BRIDGE = [-443668574, -196182506]     # Ocean Ave → 부두, 위 → 아래
BRIDGE_CLEAR_M = 5.0       # 부두 다리의 노면에서 아래 Moomat 노면까지 (어림: 통과 높이 4.5 m + 바닥판)
SEA_OUT_M = 30.0           # 물가에서 이만큼 바깥까지 땅이 있다 (물 아래)
SEA_DEPTH_M = 1.5          # 그 끝의 깊이 (지어냄)
WET_M = 0.15               # 정표고가 이보다 낮으면 물이다 (격자의 수면은 -0.04 m 로 평평하다)
COAST_REACH_M = 450.0      # 해안선에서 육지 쪽으로 이만큼은 빈 칸을 두지 않는다


def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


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
                g = orthometric(c, b["ground_mm"] / 1000.0 + bb.ORIGIN_ORTHO_M)
            self.buildings.append({"id": b["id"], "rings": rings, "c": c, "g": g, "use": b["use"], "h": b["height_mm"] / 1000.0})
        self.grid = eg.Grid()
        self.city = city_osm.City()
        self.pier = self.city.area(PIER)[2][0]
        for b in self.buildings:
            b["deck"] = bb.inside(b["c"], self.pier)
        self.seam_xyz = [tuple(tuple(c / 1000.0 for c in self.road_mm[i]) for i in e) for e in self.seam_edges]
        self.seam = gm.Segments([(a[:2], b[:2]) for a, b in self.seam_xyz])
        self.walls = gm.Segments([(r[i - 1], r[i]) for b in self.buildings if not b["deck"] for r in b["rings"] for i in range(len(r))])
        self._waterline()

    def _waterline(self):
        """물가의 선 [(u, w)]: OSM 의 해안선을 따라가며, 격자가 수면으로 내려가는 자리를 찾는다. 격자 밖은 가장 가까운 찾은 자리와 같은 만큼 OSM 의 선을 옮긴다."""
        coast = {}
        for t, p, _ in self.city.ways.values():
            if t.get("natural") == "coastline":
                for q in p:
                    coast[(q[1] - q[0]) * R2] = (q[0] + q[1]) * R2
        self.coast = osm = sorted(coast.items())
        rows = []
        for k in range(int(osm[0][0] // 20) + 1, int(osm[-1][0] // 20) + 1):
            u, found = k * 20.0, None
            w0 = -self.inland_of_coast((-u * R2, u * R2))       # 이 u 에서 해안선의 w
            for out in range(-40, 120):         # 육지 쪽 40 m 에서 바다 쪽으로. 10 m 를 이어서 물이면 물가다
                z = [self.grid.ortho(((w0 - o - u) * R2, (w0 - o + u) * R2)) for o in range(out, out + 10, 3)]
                if None in z:
                    break
                if max(z) < WET_M:
                    found = out
                    break
            rows.append([u, w0, found])
        seen = sorted(r[2] for r in rows if r[2] is not None)
        self.coast_shift = seen[len(seen) // 2]
        self.coast_found = sum(r[2] is not None for r in rows), len(rows)
        hit = [i for i, r in enumerate(rows) if r[2] is not None]
        off = [rows[min(hit, key=lambda k: abs(k - i))][2] for i in range(len(rows))]
        off = [sorted(off[max(0, i - 2):i + 3])[len(off[max(0, i - 2):i + 3]) // 2] for i in range(len(off))]     # 방파제·배수로 같은 한두 줄의 튐
        self.coast = [(r[0], r[1] - o) for r, o in zip(rows, off)]

    def inland_of_coast(self, p):
        """해안선에서 육지 쪽으로의 거리 (북동 방향, m). 바다면 음수."""
        u, w, c = (p[1] - p[0]) * R2, (p[0] + p[1]) * R2, self.coast
        k = 1
        while k < len(c) - 1 and c[k][0] < u:
            k += 1
        (u0, w0), (u1, w1) = c[k - 1], c[k]
        return w - (w0 + (w1 - w0) * (u - u0) / (u1 - u0))


def cut(line, k, at):
    """축 k 의 값이 at 보다 작은 앞부분을 잘라 낸다."""
    i = next(i for i, p in enumerate(line) if p[k] > at)
    if i == 0:
        return line
    a, b = line[i - 1], line[i]
    t = (at - a[k]) / (b[k] - a[k])
    p = [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t]
    p[k] = at
    return [tuple(p)] + line[i:]


class Pier:
    """부두로 내려가는 다리와 바닥판. 격자에 없으므로 자리는 OSM, 높이는 어림이다."""

    def __init__(self, inp, ground):
        g = sorted(b["g"] for b in inp.buildings if b["deck"] and b["g"] is not None and b["g"] > -20.0)
        self.deck, self.deck_from = g[len(g) // 2], g
        path = inp.city.path(PIER_BRIDGE)
        a, b = min(inp.seam_xyz, key=lambda e: dist(((e[0][0] + e[1][0]) / 2, (e[0][1] + e[1][1]) / 2), path[0]))
        self.bridge_seam = (a, b)
        dots = steps([((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)] + path[1:], 5.0)
        over = gm.Segments([s for ids in MOOMAT for s in zip(inp.city.path(ids), inp.city.path(ids)[1:])])
        cross = [(s, ground(p)) for s, p in dots if over.nearest(p, 6.0)]
        top, end = (a[2] + b[2]) / 2, dots[-1][0]
        knots = [(0.0, top), (cross[0][0], min(top, max(z for _, z in cross) + BRIDGE_CLEAR_M)), (cross[-1][0], min(top, max(z for _, z in cross) + BRIDGE_CLEAR_M)), (end, self.deck)]
        self.clear_m = round(knots[1][1] - max(z for _, z in cross), 2)
        self.bridge = [(p[0], p[1], between(knots, s)) for s, p in dots]
        self.bridge_line = gm.Segments([(p[:2], q[:2]) for p, q in zip(self.bridge, self.bridge[1:])])

    def bridge_z(self, p, reach):
        got = self.bridge_line.nearest(p, reach)
        if not got:
            return None
        a, b = self.bridge[got[1]], self.bridge[got[1] + 1]
        return a[2] + (b[2] - a[2]) * got[2]

    def under_bridge(self, p):
        z = self.bridge_z(p, 9.0)
        return None if z is None or dist(p, self.bridge[0]) < 10.0 else z - 1.0


def between(knots, s):
    for (a, za), (b, zb) in zip(knots, knots[1:]):
        if s <= b:
            return za + (zb - za) * max(0.0, s - a) / (b - a) if b > a else zb
    return knots[-1][1]


def level(rows, center, reach=FIT_M):
    """가로로 잰 (중심에서의 거리, 높이)에 맞는 노면: (중심의 높이, 가로 기울기).

    어림한 폭이 벽 너머까지 나가면 벽 아래의 표본이 섞인다. 최소제곱은 그것에 끌려가므로, 중심을 지나며(reach) 가장 많은 표본이 붙는 선을 먼저 찾고 그 표본만으로 맞춘다.
    """
    best = (-1, 0.0, center, 0.0)
    lines = [(center, 0.0)]
    for i, (a, za) in enumerate(rows):
        for b, zb in rows[i + 1:]:
            f = (zb - za) / (b - a)
            if abs(f) <= ROAD_FALL_MAX and abs(za - f * a - center) <= reach:
                lines.append((za - f * a, f))
    for z, f in lines:
        gaps = [abs(h - z - f * o) for o, h in rows]
        best = max(best, (sum(g <= reach for g in gaps), -round(sum(g for g in gaps if g <= reach), 6), z, f))
    _, _, z, f = best
    near = [(o, h) for o, h in rows if abs(h - z - f * o) <= reach] or [(0.0, center)]
    mo, mz = sum(o for o, _ in near) / len(near), sum(h for _, h in near) / len(near)
    spread = sum((o - mo) ** 2 for o, _ in near)
    f = sum((o - mo) * (h - mz) for o, h in near) / spread if spread > 1.0 else 0.0
    f = max(-ROAD_FALL_MAX, min(ROAD_FALL_MAX, f))
    return mz - f * mo, f


class Field:
    """땅의 높이 함수. at(p) = 동·북(m) → 위(m)."""

    def __init__(self, inp):
        self.inp = inp
        self._outside()
        self.pier = Pier(inp, self.raw)
        self.widths = cr.road_widths(inp.city, inp.walls)
        self._roads()
        b = self.pier.bridge_line.segs
        self.busy = {}
        for name, segs, reach in (("road", [r[0] for r in self.pieces], self.reach), ("seam", inp.seam.segs, SEAM_FADE_M), ("pier", b, 9.0)):
            for a, c in segs:
                for x in range(int((min(a[0], c[0]) - reach) // 10), int((max(a[0], c[0]) + reach) // 10) + 1):
                    for y in range(int((min(a[1], c[1]) - reach) // 10), int((max(a[1], c[1]) + reach) // 10) + 1):
                        self.busy.setdefault((x, y), set()).add(name)

    def raw(self, p):
        """차도와 이음을 손대기 전의 땅. 격자 밖은 _outside() 의 막."""
        h = self.inp.grid.ortho(p)
        if h is None:
            h = self._outside_at(p) if self.inp.grid.beyond(p) else 0.0     # 격자 안의 값 없는 칸은 모두 먼바다다
        return orthometric(p, h)

    def _outside(self):
        """격자 밖의 정표고(지어낸 값): 격자의 가장자리, 바다(0 m), 격자 안에서 그대로 이은 PCH 를 고정한 라플라스 막. OUTSIDE_M 간격."""
        inp, m = self.inp, OUTSIDE_M
        seam = [c for a, b in inp.seam.segs + inp.walls.segs for c in (a, b)]
        x0, x1 = (int(f(c[0] for c in seam) + k * (ROAD_REACH_M + 2 * TILE_M)) // m for f, k in ((min, -1), (max, 1)))
        y0, y1 = (int(f(c[1] for c in seam) + k * (ROAD_REACH_M + 2 * TILE_M)) // m for f, k in ((min, -1), (max, 1)))
        path = inp.city.path(PCH)
        last = next(q for q in path if not inp.grid.beyond(q))
        pch = gm.Segments([e for e in zip(path, path[1:]) if inp.grid.beyond(e[0])])
        self.out, self.out_box, free = {}, (x0, x1, y0, y1), []
        for i in range(x0, x1 + 1):
            for j in range(y0, y1 + 1):
                p = (float(i * m), float(j * m))
                h = inp.grid.ortho(p)
                if inp.grid.beyond(p):
                    h = 0.0 if inp.inland_of_coast(p) < 0.0 else inp.grid.ortho(last) if pch.nearest(p, 26.0) else None
                    if h is None:
                        free.append((i, j))
                        h = inp.grid.ortho(p, True) or 0.0
                self.out[i, j] = h or 0.0
        near = [(n, [q for q in ((n[0] + 1, n[1]), (n[0] - 1, n[1]), (n[0], n[1] + 1), (n[0], n[1] - 1)) if q in self.out]) for n in free]
        for self.out_rounds in range(1, 2001):
            worst = 0.0
            for n, q in near:
                step = 1.85 * (sum(self.out[k] for k in q) / len(q) - self.out[n])
                self.out[n] += step
                worst = max(worst, abs(step))
            if worst < 0.002:
                break
        else:
            raise ValueError("격자 밖의 막이 풀리지 않았다")

    def _outside_at(self, p):
        """막의 높이. 격자의 가장자리에서 어긋난 만큼은 멀어지며 없앤다."""
        grid = self.inp.grid
        d, h = grid.beyond(p), self._film(p)
        edge = grid.ortho(p, True)
        if d < 4 * EDGE_FADE_M and edge is not None:
            h += (edge - self._film(grid.nearest(p))) * math.exp(-d / EDGE_FADE_M)
        return h

    def _film(self, p):
        x0, x1, y0, y1 = self.out_box         # 땅보다 멀리 가는 길의 끝은 막의 끝 값
        x, y = min(max(p[0] / OUTSIDE_M, x0), x1 - 0.001), min(max(p[1] / OUTSIDE_M, y0), y1 - 0.001)
        i, j = int(x // 1), int(y // 1)
        u, v, o = x - i, y - j, self.out
        return (o[i, j] * (1 - u) + o[i + 1, j] * u) * (1 - v) + (o[i, j + 1] * (1 - u) + o[i + 1, j + 1] * u) * v

    def _roads(self):
        """차도와 다리마다 종단과 가로 기울기. pieces = [((a, b), 길 번호, 점 번호)], lanes[길] = {점, 높이, 가로 기울기, 폭}."""
        city, self.lanes, self.pieces, self.filled = self.inp.city, [], [], []
        jobs = [(w, p, self.widths[w]["left"], self.widths[w]["right"], t) for w, (t, p) in cr.driven_ways(city).items()]
        i10 = gm.Segments([e for w, (t, p, _) in sorted(city.ways.items()) if t.get("highway") in cr.MOTORWAY or w in cr.I10 for e in zip(cr.clean(p), cr.clean(p)[1:])])
        wide = gm.Segments([e for w, p, _, _, t in jobs if t.get("bridge") == "yes" for e in zip(p, p[1:])])
        for w, (t, p, _) in sorted(city.ways.items()):      # I-10 을 넘는 보행·자전거 다리. 차도 다리의 보도는 그 다리의 둑이 덮는다
            if t.get("bridge") == "yes" and t.get("highway") in ("footway", "cycleway", "path"):
                dots = [q for _, q in steps(cr.clean(p), 2.0)]
                if any(i10.nearest(q, 4.0) for q in dots) and not wide.nearest(dots[len(dots) // 2], 16.0):
                    jobs.append((w, cr.clean(p), 1.5, 1.5, t))
        for w, p, left, right, t in jobs:
            dots = steps(p, ROAD_STEP_M)
            mid, fall = [], []
            for i, (_, q) in enumerate(dots):
                n = side(dots, i, 1)
                m = max(3, round(left + right))
                rows = [-0.85 * right + 0.85 * (left + right) * k / m for k in range(m + 1)]
                z, f = level([(o, self.raw((q[0] + n[0] * o, q[1] + n[1] * o))) for o in rows], self.raw(q), 1e9 if self.inp.grid.beyond(q) else FIT_M)      # 격자 밖의 막에는 벽이 없다
                mid.append(z)
                fall.append(f)
            bridge = False
            if t.get("bridge") == "yes":
                a, b, total = mid[0], mid[-1], dots[-1][0]
                line = [a + (b - a) * s / total for s, _ in dots]
                if max(l - m for l, m in zip(line, mid)) > BRIDGE_GAP_M:
                    mid, fall, bridge = line, [fall[0] + (fall[-1] - fall[0]) * s / total for s, _ in dots], True
                    self.filled.append(w)
            if not bridge:
                mid, fall = self._smooth(dots, mid, [bool(self.inp.grid.beyond(q)) for _, q in dots]), self._smooth(dots, fall, [False] * len(dots))
            extra = BRIDGE_SIDE_M if bridge else 0.0
            self.lanes.append({"way": w, "dots": dots, "z": mid, "fall": fall, "left": left + extra, "right": right + extra, "bridge": bridge})
            self.pieces += [((a[1], b[1]), len(self.lanes) - 1, i) for i, (a, b) in enumerate(zip(dots, dots[1:]))]
        self.idx = gm.Boxes([(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])) for (a, b), _, _ in self.pieces], 20.0)
        self.reach = max(max(r["left"], r["right"]) for r in self.lanes) + SHOULDER_M

    @staticmethod
    def _smooth(dots, v, out_of_grid):
        out = []
        for i, (s, _) in enumerate(dots):
            near = [(1.0 - abs(dots[j][0] - s) / (ROAD_SMOOTH_M + ROAD_STEP_M), j) for j in range(max(0, i - 3), min(len(dots), i + 4)) if abs(dots[j][0] - s) < ROAD_SMOOTH_M + ROAD_STEP_M]
            room = min(i, len(dots) - 1 - i)            # 끝에서는 앞뒤를 같은 수만 써서 종단이 눕지 않게
            while any(out_of_grid[j] != out_of_grid[i] for j in range(i - room, i + room + 1) if abs(j - i) <= 3):
                room = min(room, 3) - 1                 # 격자 안의 노면에 격자 밖의 지어낸 높이를 섞지 않는다
            near = [(k, j) for k, j in near if abs(j - i) <= room]
            out.append(sum(k * v[j] for k, j in near) / sum(k for k, _ in near))
        return out

    def road(self, p):
        """(차도로 고르게 한 정도 0~1, 그 높이, 가장 안쪽인 길, 차도 끝까지 안쪽으로 남은 거리) 또는 None."""
        best = {}
        for i in self.idx.near(p[0] - self.reach, p[1] - self.reach, p[0] + self.reach, p[1] + self.reach):
            (a, b), r, k = self.pieces[i]
            dx, dy = b[0] - a[0], b[1] - a[1]
            n = math.sqrt(dx * dx + dy * dy)
            t = ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / (n * n)
            t = 0.0 if t < 0.0 else 1.0 if t > 1.0 else t
            ex, ey = p[0] - a[0] - t * dx, p[1] - a[1] - t * dy
            d = math.sqrt(ex * ex + ey * ey)
            if r not in best or d < best[r][0]:
                best[r] = (d, k, t, (dx * ey - dy * ex) / n)
        top, total, z, own, room = 0.0, 0.0, 0.0, None, 0.0
        for r, (d, k, t, o) in best.items():
            lane = self.lanes[r]
            inner = (lane["left"] if o > 0 else lane["right"]) - d
            w = 1.0 if inner >= 0 else 1.0 + inner / SHOULDER_M
            if w <= 0.0:
                continue
            w = w * w * (3 - 2 * w)
            h = lane["z"][k] + (lane["z"][k + 1] - lane["z"][k]) * t + (lane["fall"][k] + (lane["fall"][k + 1] - lane["fall"][k]) * t) * o
            top = max(top, w)
            w *= (0.3 + max(inner, 0.0)) ** 2           # 나란한 길이 겹치면 더 안쪽인 길을 따른다
            total += w
            z += w * h
            if own is None or inner > room:
                own, room = r, inner
        return (top, z / total, own, room) if total else None

    def at(self, p):
        busy = self.busy.get((int(p[0] // 10), int(p[1] // 10)), ())
        z = self.raw(p)
        if "road" in busy:
            got = self.road(p)
            if got:
                z += got[0] * (got[1] - z)
        if "pier" in busy:
            cap = self.pier.under_bridge(p)
            if cap is not None:
                z = min(z, cap)
        d = self.inp.inland_of_coast(p) if p[0] + p[1] < 200.0 else 1e9
        if d <= 0.0:
            z = min(z, orthometric(p, 0.0)) + SEA_DEPTH_M * max(-1.0, d / SEA_OUT_M)
        elif d < 60.0:
            if d < 10.0:        # 물가의 선은 20 m 마다 찾은 자리라 모래와 조금 어긋난다. 물에 닿게 맞춘다
                z = orthometric(p, 0.0) + (z - orthometric(p, 0.0)) * d / 10.0
            z = max(z, orthometric(p, 0.002 * d))
        if "seam" in busy:
            z = self._seam(p, z)
        return z

    def _seam(self, p, z):
        """주행면 옆: 가장자리의 높이로 끌고, SEAM_FLAT_M 안에서는 높이를 기울기 SEAM_SLOPE 의 원뿔 안에 둔다 (그 안의 기울기는 막지 않는다)."""
        inp, near = self.inp, []
        for i in inp.seam.idx.near(p[0] - SEAM_FADE_M, p[1] - SEAM_FADE_M, p[0] + SEAM_FADE_M, p[1] + SEAM_FADE_M):
            a, b = inp.seam_xyz[i]
            d, q = bb.seg_dist(p, a[:2], b[:2])
            if d < SEAM_FADE_M:
                n = dist(a, b)
                near.append((d, i, q, a[2] + (b[2] - a[2]) * (dist(a, q) / n)))
        if not near:
            return z
        d, i, q, edge = min(near)
        z += (edge - self._beside(i, q)) * (1.0 - d / SEAM_FADE_M)
        lo = max([e - SEAM_SLOPE * d for d, _, _, e in near if d <= SEAM_FLAT_M], default=-1e9)
        hi = min([e + SEAM_SLOPE * d for d, _, _, e in near if d <= SEAM_FLAT_M], default=1e9)
        return (lo + hi) / 2.0 if lo > hi else min(max(z, lo), hi)

    def _beside(self, i, q):
        z, got = self.raw(q), self.road(q)
        return z + got[0] * (got[1] - z) if got else z


def orthometric(p, h):
    return h + ORTHO_TO_UP_M - (p[0] * p[0] + p[1] * p[1]) / (2 * EARTH_R_M)


class Ground:
    """삼각망. 점은 self.pts(mm), 높이는 self.up(mm)."""

    def __init__(self, inp=None):
        self.inp = inp = inp or Inputs()
        self.field = Field(inp)
        self._tiles()
        self._points()
        self._mesh()

    def _tiles(self):
        """구역: 길에서 ROAD_REACH_M, 건물에서 BUILDING_REACH_M 안이 조금이라도 걸치는 칸. 둘러싸이거나 팬 빈 칸도 채운다."""
        inp, tiles = self.inp, set()
        for segs, reach in ((inp.seam.segs, ROAD_REACH_M), (inp.walls.segs, BUILDING_REACH_M)):
            for a, b in segs:
                for x in range(math.floor((min(a[0], b[0]) - reach) / TILE_M), math.floor((max(a[0], b[0]) + reach) / TILE_M) + 1):
                    for y in range(math.floor((min(a[1], b[1]) - reach) / TILE_M), math.floor((max(a[1], b[1]) + reach) / TILE_M) + 1):
                        tiles.add((x, y))
        for x in range(min(t[0] for t in tiles), max(t[0] for t in tiles) + 1):     # 물가까지의 빈 칸
            for y in range(min(t[1] for t in tiles), max(t[1] for t in tiles) + 1):
                gap = [inp.inland_of_coast(((x + i / 4.0) * TILE_M, (y + j / 4.0) * TILE_M)) for i in range(5) for j in range(5)]
                if max(gap) > -SEA_OUT_M and min(gap) < COAST_REACH_M:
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
        tiles = {(x, y) for x in range(x0, x1 + 1) for y in range(y0, y1 + 1)} - sea
        while True:         # 세 이웃 사이에 팬 바깥 칸
            dent = {t for t in sea if sum(n in tiles for n in ((t[0] + 1, t[1]), (t[0] - 1, t[1]), (t[0], t[1] + 1), (t[0], t[1] - 1))) > 2 and inp.inland_of_coast(((t[0] + 0.5) * TILE_M, (t[1] + 0.5) * TILE_M)) > COAST_REACH_M}
            if not dent:
                break
            tiles |= dent
            sea -= dent
        self.tiles, self.corner = tiles, (x0 + 1, y0 + 1)

    def _points(self):
        inp = self.inp
        # 이음의 점이 앞에 온다. 주행면의 정점 그대로
        self.seam_road = sorted({i for e in inp.seam_edges for i in e})
        self.seam_of = {r: i for i, r in enumerate(self.seam_road)}
        pts = [inp.road_mm[i][:2] for i in self.seam_road]
        at, self.kinds, self.rows = {p: i for i, p in enumerate(pts)}, {}, []
        cells = {}

        def put(p, kind=None, room=0.0):
            """점을 놓고 번호를 돌려준다. room 안에 다른 점이 있으면 놓지 않는다."""
            key = (round(p[0] * 1000), round(p[1] * 1000))
            if key in at:
                return at[key]
            c = (int(p[0] // 4), int(p[1] // 4))
            if room and any(dist(p, q) < room for x in (-1, 0, 1) for y in (-1, 0, 1) for q in cells.get((c[0] + x, c[1] + y), ())):
                return None
            at[key] = len(pts)
            pts.append(key)
            cells.setdefault(c, []).append(p)
            if kind:
                self.kinds[at[key]] = kind
            return at[key]
        for kind, out in (("coast", 0.0), ("sea_edge", SEA_OUT_M)):
            line = [((w - out - u) * R2, (w - out + u) * R2) for u, w in inp.coast][::-1]    # 북서 → 남동으로
            line = line[::-1] if line[0][0] > line[-1][0] else line
            line = cut(line, 0, self.corner[0] * float(TILE_M))
            line = cut(line[::-1], 1, self.corner[1] * float(TILE_M))[::-1]
            dots = [put(p, kind) for _, p in steps(line, 20.0)]
            self.rows += list(zip(dots, dots[1:]))
        # 성긴 격자. 칸의 둘레는 이 점들을 이은 변이다
        self.rim = []
        for tx, ty in sorted(self.tiles):
            for i in range(tx * TILE_M // COARSE_M, (tx + 1) * TILE_M // COARSE_M + 1):
                for j in range(ty * TILE_M // COARSE_M, (ty + 1) * TILE_M // COARSE_M + 1):
                    p = (float(i * COARSE_M), float(j * COARSE_M))
                    edge = i * COARSE_M % TILE_M == 0 or j * COARSE_M % TILE_M == 0
                    if inp.seam.nearest(p, SEAM_GAP_M) or inp.inland_of_coast(p) < 4.0 - SEA_OUT_M or self._driven(p) and not edge:
                        continue
                    put(p)
            for (ax, ay), (bx, by), (nx, ny) in (((0, 0), (1, 0), (0, -1)), ((1, 0), (1, 1), (1, 0)), ((0, 1), (1, 1), (0, 1)), ((0, 0), (0, 1), (-1, 0))):
                if (tx + nx, ty + ny) not in self.tiles:
                    n = TILE_M // COARSE_M
                    line = [((tx + ax) * TILE_M + (bx - ax) * COARSE_M * k, (ty + ay) * TILE_M + (by - ay) * COARSE_M * k) for k in range(n + 1)]
                    line = [at.get((x * 1000, y * 1000)) for x, y in line]
                    self.rim += [(a, b) for a, b in zip(line, line[1:]) if a is not None and b is not None]
        fine, self.rim = self.rim, []
        for a, b in fine:           # 바깥 둘레는 RIM_M 간격. 점을 더하지 않는 곳이라 여기서 촘촘히 둔다
            p, q = pts[a], pts[b]
            line = [a] + [put((p[0] / 1000 + (q[0] - p[0]) / 1000 * k * RIM_M / COARSE_M, p[1] / 1000 + (q[1] - p[1]) / 1000 * k * RIM_M / COARSE_M)) for k in range(1, COARSE_M // RIM_M)] + [b]
            self.rim += list(zip(line, line[1:]))
        # 차도의 가장자리
        inside = lambda p: (int(p[0] // TILE_M), int(p[1] // TILE_M)) in self.tiles and not self._at_rim(p, 3.0) and inp.inland_of_coast(p) > 10.0
        for r, lane in enumerate(self.field.lanes):
            dots = lane["dots"]
            keep = [0]          # 놓을 점: ROW_M 마다, 굽은 곳은 더 자주
            for i in range(1, len(dots)):
                a, b = side(dots, keep[-1], 1), side(dots, i, 1)
                if dots[i][0] - dots[keep[-1]][0] >= ROW_M - 0.1 or i == len(dots) - 1 or a[0] * b[0] + a[1] * b[1] < 0.997:
                    keep.append(i)
            for s, name in ((1, "left"), (-1, "right")):
                last = None
                for i in range(len(dots)):
                    if i not in keep and (last is not None or not i):      # 끊겼으면 다음 점에서 바로 다시 잇는다
                        continue
                    n, d = side(dots, i, 1), lane[name] + 0.15
                    p = (dots[i][1][0] + n[0] * s * d, dots[i][1][1] + n[1] * s * d)
                    got = self.field.road(p)
                    i = None
                    if inside(p) and not self._driven(p) and not inp.seam.nearest(p, SEAM_GAP_M) and (got is None or got[2] == r or got[3] < 0.3):
                        i = put(p, "bridge_fill" if lane["bridge"] else None, 0.4)
                    if i is not None and last is not None and i != last:
                        self.rows.append((last, i))
                    last = i
        self.pts = pts

    def _driven(self, p):
        if not hasattr(self, "_road"):
            self._road = gm.Tin([(q[0] / 1000.0, q[1] / 1000.0) for q in self.inp.road_mm], self.inp.road_tris)
        return self._road.find(p) is not None

    def _at_rim(self, p, gap):
        """구역 전체의 바깥 둘레에서 gap 안인가."""
        return any((int((p[0] + x) // TILE_M), int((p[1] + y) // TILE_M)) not in self.tiles for x in (-gap, gap) for y in (-gap, gap))

    def _candidates(self):
        """더할 수 있는 점: CANDIDATE_M 간격의 (높이, 무게). 건물 안, 주행면과 그 둘레, 바깥 둘레, 물속은 뺀다."""
        inp, m = self.inp, CANDIDATE_M
        skip = set()
        for b in inp.buildings:
            if not b["deck"]:
                for r in b["rings"][:1]:
                    skip.update(cells_inside(r, m))
        for t in inp.road_tris:
            skip.update(cells_inside([(inp.road_mm[i][0] / 1000.0, inp.road_mm[i][1] / 1000.0) for i in t], m))
        for a, b in inp.seam.segs:
            for x in range(math.ceil((min(a[0], b[0]) - SEAM_GAP_M) / m), int((max(a[0], b[0]) + SEAM_GAP_M) // m) + 1):
                for y in range(math.ceil((min(a[1], b[1]) - SEAM_GAP_M) / m), int((max(a[1], b[1]) + SEAM_GAP_M) // m) + 1):
                    if (x, y) not in skip and bb.seg_dist((x * m, y * m), a, b)[0] < SEAM_GAP_M:
                        skip.add((x, y))
        out, n = {}, int(TILE_M / m)
        for tx, ty in sorted(self.tiles):
            for i in range(tx * n, (tx + 1) * n):
                for j in range(ty * n, (ty + 1) * n):
                    p = (i * m, j * m)
                    if (i, j) in skip or p[0] + p[1] < 200.0 and inp.inland_of_coast(p) < 6.0 or (i % n < 2 or i % n > n - 2 or j % n < 2 or j % n > n - 2) and self._at_rim(p, 4.0):
                        continue
                    road = "road" in self.field.busy.get((int(p[0] // 10), int(p[1] // 10)), ()) and self.field.road(p)
                    out[i, j] = (self.field.at(p), ROAD_WEIGHT if road and road[3] > 0 else 1.0)
        return out

    def _mesh(self):
        inp = self.inp
        d = gm.Delaunay(self.pts)
        edges = [(self.seam_of[a], self.seam_of[b]) for a, b in inp.seam_edges]
        ends = [i for r in self.rows for i in r if i in self.kinds]     # 물가의 선이 둘레에 닿는 점에서 둘레의 변을 나눈다
        rim = []
        for a, b in self.rim:
            p, q = self.pts[a], self.pts[b]
            on = {i for i in ends if i not in (a, b) and gm.orient(p, q, self.pts[i]) == 0 and min(p[0], q[0]) <= self.pts[i][0] <= max(p[0], q[0]) and min(p[1], q[1]) <= self.pts[i][1] <= max(p[1], q[1])}
            line = [a] + sorted(on, key=lambda i: dist(p, self.pts[i])) + [b]
            rim += list(zip(line, line[1:]))
        for a, b in edges + rim:
            d.constrain(a, b)
        placed = gm.Segments([((self.pts[a][0] / 1e3, self.pts[a][1] / 1e3), (self.pts[b][0] / 1e3, self.pts[b][1] / 1e3)) for a, b in edges])
        self.skipped_edges = 0
        for a, b in self.rows:
            p, q = ((self.pts[i][0] / 1e3, self.pts[i][1] / 1e3) for i in (a, b))
            if d.crosses_fixed(a, b) or placed.nearest(((p[0] + q[0]) / 2, (p[1] + q[1]) / 2), dist(p, q) / 2 + 1.0):
                if "sea_edge" in (self.kinds.get(a), self.kinds.get(b)):
                    raise ValueError("땅의 끝을 넣지 못했다")
                self.skipped_edges += 1
                continue
            d.constrain(a, b)
        self._refine(d)
        self.pts = d.p[3:]
        size, tris = TILE_M * 1000 * 3, []
        for t in d.outside(edges, through=True):
            if inp.inland_of_coast(tuple(sum(self.pts[i][k] for i in t) / 3000.0 for k in (0, 1))) < -SEA_OUT_M:
                continue
            c = tuple(sum(self.pts[i][k] for i in t) // size for k in (0, 1))
            if c in self.tiles:
                tris.append((c, t))
        used = sorted({i for _, t in tris for i in t})      # 쓰지 않는 점(길 안, 바깥)을 뺀다. 이음의 점은 모두 쓰인다
        if used[:len(self.seam_road)] != list(range(len(self.seam_road))):
            raise ValueError("쓰이지 않는 이음의 점이 있다")
        new = {o: n for n, o in enumerate(used)}
        self.pts = [self.pts[i] for i in used]
        self.up = [inp.road_mm[r][2] for r in self.seam_road] + [round(self.heights[i] * 1000) for i in used[len(self.seam_road):]]
        self.kinds = {new[i]: k for i, k in self.kinds.items() if i in new}
        tris = sorted((c, tuple(new[i] for i in t)) for c, t in tris)
        self.tri_tile, self.tris = [c for c, _ in tris], [t for _, t in tris]
        self.xy = [(x / 1000.0, y / 1000.0) for x, y in self.pts]
        for i, p in enumerate(self.xy):
            if i >= len(self.seam_road) and i not in self.kinds and inp.grid.beyond(p):
                self.kinds[i] = "outside_grid"
        self.tin = gm.Tin(self.xy, self.tris)

    def _refine(self, d):
        """함수와 가장 많이 다른 자리부터 점을 더한다."""
        z = [0.0] * 3 + [self.inp.road_mm[r][2] / 1000.0 for r in self.seam_road]
        z += [self.field.at((x / 1000.0, y / 1000.0)) for x, y in self.pts[len(self.seam_road):]]
        spots, m = self._candidates(), CANDIDATE_M
        self.spots, heap, seen = len(spots), [], {}

        def scan(t):
            v = d.tri[t]
            seen[t] = tuple(v)
            if min(v) < 3:
                return
            (ax, ay), (bx, by), (cx, cy) = (d.p[i] for i in v)
            ax, ay, bx, by, cx, cy = ax / 1e3, ay / 1e3, bx / 1e3, by / 1e3, cx / 1e3, cy / 1e3
            za, zb, zc = (z[i] for i in v)
            full = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax)
            gx = ((zb - za) * (cy - ay) - (by - ay) * (zc - za)) / full
            gy = ((bx - ax) * (zc - za) - (zb - za) * (cx - ax)) / full
            best, where = ERROR_M, None
            for j in range(math.ceil(min(ay, by, cy) / m), int(max(ay, by, cy) // m) + 1):
                y, lo, hi = j * m, 1e9, -1e9
                for px, py, qx, qy in ((ax, ay, bx, by), (bx, by, cx, cy), (cx, cy, ax, ay)):
                    if py != qy and min(py, qy) <= y <= max(py, qy):
                        x = px + (qx - px) * (y - py) / (qy - py)
                        lo, hi = min(lo, x), max(hi, x)
                for i in range(math.ceil(lo / m), int(hi // m) + 1 if hi > -1e8 else -10 ** 9):
                    got = spots.get((i, j))
                    if got:
                        e = abs(za + gx * (i * m - ax) + gy * (y - ay) - got[0]) * got[1]
                        if e > best:
                            best, where = e, (i, j)
            if where:
                heapq.heappush(heap, (-best, where, t, seen[t]))
        for t in range(len(d.tri)):
            scan(t)
        inside = sum(min(v) >= 3 for v in d.tri)
        out = sum(1 for v in d.tri if min(v) >= 3 and self._outside_land(d, v))
        while heap and inside - out + 2 <= MAX_TRIANGLES:
            e, where, t, was = heapq.heappop(heap)
            if seen.get(t) != was or tuple(d.tri[t]) != was:
                continue
            q = (round(where[0] * m * 1000), round(where[1] * m * 1000))
            got = spots.pop(where)
            d.last = t
            if any(abs(d.p[i][0] - q[0]) < 900 and abs(d.p[i][1] - q[1]) < 900 for i in d.tri[t]) or self._thin(d, t, q):
                scan(t)
                continue
            d.p.append(q)
            d.at.append(0)
            z.append(got[0])
            d._insert(len(d.p) - 1)
            for u, _ in d._around(len(d.p) - 1):
                scan(u)
            inside += 2
        self.worst_left = round(-heap[0][0], 3) if heap else ERROR_M
        self.heights = z[3:]

    @staticmethod
    def _thin(d, t, q):
        """고정된 변에 바싹 붙어 가는 삼각형을 만드는 점인가."""
        v = d.tri[t]
        for k in range(3):
            a, b = v[(k + 1) % 3], v[(k + 2) % 3]
            if (min(a, b), max(a, b)) in d.fixed and gm.orient(d.p[a], d.p[b], q) < 700 * dist(d.p[a], d.p[b]):
                return True
        return False

    def _outside_land(self, d, v):
        p = tuple(sum(d.p[i][k] for i in v) / 3000.0 for k in (0, 1))
        return (int(p[0] // TILE_M), int(p[1] // TILE_M)) not in self.tiles or self.inp.inland_of_coast(p) < -SEA_OUT_M or self._driven(p)


def cells_inside(ring, m):
    """다각형 안의 (i, j): 점 (i·m, j·m) 이 안에 있는 것."""
    out = []
    for j in range(math.ceil(min(p[1] for p in ring) / m), int(max(p[1] for p in ring) // m) + 1):
        y, xs = j * m, []
        for i in range(len(ring)):
            a, b = ring[i - 1], ring[i]
            if (a[1] > y) != (b[1] > y):
                xs.append((b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
        xs.sort()
        for a, b in zip(xs[::2], xs[1::2]):
            out += [(i, j) for i in range(math.ceil(a / m), int(b // m) + 1)]
    return out


def outline_heights(tris, tin_xy, b, z):
    """외곽선(안뜰 포함) 아래 땅의 (최저, 최고, 길이로 잰 가운데 값). 길 위에 놓인 부분은 땅이 없어 빠진다."""
    spots = []
    for _, _, cuts in b["walk"]:
        for t, w0, w1 in cuts:
            v = [z[i] for i in tris[t]]
            h = [sum(x * y for x, y in zip(w, v)) for w in (w0, w1)]
            xy = [tuple(sum(w[k] * tin_xy[tris[t][k]][c] for k in range(3)) for c in (0, 1)) for w in (w0, w1)]
            spots += [(h[0], dist(*xy)), (h[1], dist(*xy))]
    spots.sort()
    half, done = sum(s[1] for s in spots) / 2.0, 0.0
    for h, w in spots:
        done += w
        if done >= half:
            return spots[0][0], spots[-1][0], h
    raise ValueError("외곽선 아래에 땅이 없다: %s" % b["id"])


def walk(b, tin):
    b["walk"] = [(r[i - 1], p, tin.along(r[i - 1], p)) for r in b["rings"] for i, p in enumerate(r)]


def document(g):
    """삼각망 → 파일의 글. 이음의 높이는 주행면의 정수를 그대로 쓴다."""
    inp, ns, pier = g.inp, len(g.seam_road), g.field.pier
    zq = [h / 1000.0 for h in g.up]
    support = [min(999, math.ceil(inp.grid.beyond(p))) for p in g.xy]
    rows, over, differ, gone = [], [], [], []
    for b in inp.buildings:
        if b["deck"]:
            rows.append([b["id"]] + [round(pier.deck * 1000)] * 3 + ["deck"])
            continue
        walk(b, g.tin)
        lo, hi, mid = outline_heights(g.tris, g.xy, b, zq)
        row = [b["id"], round(mid * 1000), round(lo * 1000), round(hi * 1000), "grid" if not inp.grid.beyond(b["c"]) else "outside_grid"]
        rows.append(row)
        if max(row[1] - row[2], row[3] - row[1]) > LIMIT_M * 1000:
            raw = [inp.grid.ortho(p) for ring in b["rings"] for k in range(len(ring)) for _, p in steps([ring[k - 1], ring[k]], 1.0)]
            raw = [h for h in raw if h is not None]
            real = max(raw) - min(raw) if raw else None
            near = min(inp.seam.nearest(p, 1e4)[0] for ring in b["rings"] for p in ring)
            if real is None:
                why, cause = "격자 밖이라 외곽선 아래 땅의 높이가 지어낸 것이다", "no_data"
            elif real > LIMIT_M:
                why, cause = "비탈에 선 건물: 원본 격자에서 잰 외곽선 아래의 높이 차가 %.1f m 다" % real, "slope"
            else:
                why, cause = "우리가 만든 비탈: 원본 격자의 높이 차는 %.1f m 뿐인데 여기서는 %.1f m 다. %.0f m 떨어진 주행면의 높이에 땅을 맞추느라 깎거나 돋웠다" % (real, (row[3] - row[2]) / 1000.0, near), "seam"
            over.append({"id": b["id"], "exposed_mm": row[1] - row[2], "buried_mm": row[3] - row[1], "grid_relief_mm": None if real is None else round(real * 1000), "cause": cause, "why": why})
        if b["g"] is not None:
            off = max(lo - b["g"], b["g"] - hi, 0.0)
            if off > DATA_DIFFERS_M:
                differ.append([b["id"], round(b["g"] * 1000), row[1]])
            if off > LIMIT_M:
                gone.append({"id": b["id"], "why": "건물 자료(ele - height)의 땅 %.1f m 가 격자(%.1f ~ %.1f m)와 다르다" % (b["g"], lo, hi)})
    kinds = lambda k: sorted(i for i, v in g.kinds.items() if v == k)
    head = {
        "format": FORMAT, "generator_version": GENERATOR_VERSION,
        "attribution": ["Road geometry and building footprints © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright",
                        "Elevation: U.S. Geological Survey, National Map 3D Elevation Program (3DEP), public domain"],
        "license": "ODbL-1.0 (OpenStreetMap 파생 데이터베이스). 고도는 USGS 3DEP (퍼블릭 도메인).",
        "sources": [{"file": os.path.relpath(p, rs.ROOT).replace(os.sep, "/"), "sha256": sha(p)} for p in (rs.SURFACE_OUT, bb.RAW, city_osm.RAW, eg.PATH)],
        "coordinate_system": {"frame": "local_enu", "units": "mm", "origin_llh": list(rs.ORIGIN_LLH), "to_unreal_cm": "X = east/10, Y = -north/10, Z = up/10 (+ 주행면 액터 위치)", "winding": "ENU 를 위에서 볼 때 반시계 (주행면과 같다)"},
        "parameters": {"seam_slope": SEAM_SLOPE, "seam_flat_m": SEAM_FLAT_M, "seam_fade_m": SEAM_FADE_M, "road_smooth_m": ROAD_SMOOTH_M, "road_fall_max": ROAD_FALL_MAX, "shoulder_m": SHOULDER_M, "error_m": ERROR_M, "max_triangles": MAX_TRIANGLES, "sea_out_m": SEA_OUT_M, "sea_depth_m_assumed": SEA_DEPTH_M, "road_reach_m": ROAD_REACH_M},
        "tile_size_mm": TILE_M * 1000, "vertex_count": len(g.up), "triangle_count": len(g.tris), "seam_vertex_count": ns,
        "assumed_vertices": {k: kinds(k) for k in ("outside_grid", "bridge_fill", "sea_edge")}, "coast": kinds("coast"),
        "bridges_filled": g.field.filled, "coast_osm_shift_m": inp.coast_shift,
        "sea_edge": kinds("sea_edge"),
        "sea": {"orthometric_m": 0.0, "up_mm_at_origin": round(ORTHO_TO_UP_M * 1000), "earth_radius_m": EARTH_R_M, "note": "물의 높이(up) = up_mm_at_origin - (x² + y²) / (2 × 지구 반지름). 원점에서 2 km 떨어지면 0.31 m 낮다"},
        "pier": {"osm_id": PIER, "deck_mm": round(pier.deck * 1000), "outline_mm": [round(c * 1000) for p in inp.pier for c in p], "bridge_seam_surface_vertices": [r for e, x in zip(inp.seam_edges, inp.seam_xyz) if x == pier.bridge_seam for r in e],
                 "bridge_mm": [round(c * 1000) for p in pier.bridge for c in p], "clear_over_moomat_m": pier.clear_m,
                 "note": "땅이 아니고 격자에도 없다. 자리는 OSM, 바닥판의 높이는 부두 위 건물 %d채의 땅 높이(%.1f ~ %.1f m)의 가운데 값, 다리의 높이는 어림(양 끝과 Moomat 위의 통과 높이)" % (len(pier.deck_from), pier.deck_from[0], pier.deck_from[-1])},
        "exceptions": {"limit_m": LIMIT_M, "note": "over_limit: 바닥(base) 기준으로 외곽선에서 기단이 limit_m 넘게 드러나거나 묻히는 건물. rejected_ground: 자료의 땅 높이가 격자와 limit_m 넘게 다른 건물. data_differs: %.0f m 넘게 다른 건물 [id, 자료 mm, 여기의 base mm]" % DATA_DIFFERS_M,
                       "over_limit": over, "rejected_ground": gone, "data_differs": differ}}
    compact = lambda o: json.dumps(o, ensure_ascii=False, separators=(",", ":"))
    tiles = {}
    for c, t in zip(g.tri_tile, g.tris):
        tiles.setdefault(c, []).extend(t)
    parts = [compact(head)[1:-1], '"seam_surface_vertex":' + compact(g.seam_road), '"vertices_mm":' + compact([c for p, h in zip(g.pts, g.up) for c in (p[0], p[1], h)]), '"support_m":' + compact(support),
             '"tiles":[\n' + ",\n".join('{"tile":%s,"triangles":%s}' % (compact(c), compact(v)) for c, v in sorted(tiles.items())) + "\n]",
             '"buildings":[\n' + ",\n".join(compact(r) for r in rows) + "\n]"]
    return "{" + ",\n".join(parts) + "}\n"


def generate():
    g = Ground()
    return document(g), g


def sea_area2(sea, owned, size):
    """땅의 끝 선과, 칸들의 바깥 둘레 가운데 바다 쪽이 둘러싼 넓이의 두 배. 정수라 정확하다. 칸의 둘레를 선의 한 끝에서 다른 끝까지 걷는다."""
    go = {}
    for x, y in owned:
        for a, b, n in (((0, 0), (1, 0), (0, -1)), ((1, 0), (1, 1), (1, 0)), ((1, 1), (0, 1), (0, 1)), ((0, 1), (0, 0), (-1, 0))):
            if (x + n[0], y + n[1]) not in owned:
                go.setdefault(((x + a[0]) * size, (y + a[1]) * size), []).append(((x + b[0]) * size, (y + b[1]) * size))
    on = lambda p, a, b: gm.orient(a, b, p) == 0 and min(a[0], b[0]) <= p[0] <= max(a[0], b[0]) and min(a[1], b[1]) <= p[1] <= max(a[1], b[1])
    edges = [(a, b) for a, ends in go.items() for b in ends]
    for start, end, line in ((sea[0], sea[-1], sea), (sea[-1], sea[0], sea[::-1])):      # 둘레는 칸을 왼쪽에 두고 돈다. 바다 쪽을 도는 방향은 하나뿐이다
        at = next((e for e in edges if on(start, *e)), None)
        stop = next((e for e in edges if on(end, *e)), None)
        if at is None or stop is None:
            raise ValueError("땅의 끝이 칸의 둘레에 닿지 않는다")
        ring, b = [start], at[1]
        while not (at == stop):
            ring.append(b)
            if len(go[b]) != 1 or len(ring) > len(edges) + 1:
                break
            at = (b, go[b][0])
            b = at[1]
        else:
            ring += line[::-1]          # end → start
            a2 = sum(p[0] * q[1] - q[0] * p[1] for p, q in zip(ring, ring[1:]))
            if 0 < a2 < len(owned) * size * size:
                return a2
    raise ValueError("바다 쪽 둘레를 찾지 못했다")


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
    sea = doc["sea_edge"]
    shoreline = {(a, b) for a, b in zip(sea, sea[1:])} | {(b, a) for a, b in zip(sea, sea[1:])}
    m["sea_edge_missing"] = sum((a, b) not in use and (b, a) not in use for a, b in zip(sea, sea[1:]))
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
        if ok or (a, b) in shoreline:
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
    sea2 = sea_area2([pts[i][:2] for i in sea], owned, size)
    m["area_sea_side_m2"] = round(sea2 / 2e6, 1)
    m["area_balance_mm2"] = sum(twice) + road2 + sea2 - 2 * len(owned) * size * size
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
    worst, off = [], 0
    m["buildings_on_pier"] = sum(b[4] == "deck" for b in doc["buildings"])
    for b in inp.buildings:
        row = base[b["id"]]
        if row[4] == "deck":
            continue
        walk(b, tin)
        lo, hi, _ = outline_heights(tris, xy, b, z)
        off = max(off, abs(lo * 1000 - row[2]), abs(hi * 1000 - row[3]))
        show, bury = row[1] / 1000.0 - lo, hi - row[1] / 1000.0
        worst.append((max(show, bury), b["id"], round(show, 2), round(bury, 2)))
    worst.sort(reverse=True)
    m["buildings"] = len(worst)
    m["over_3m"] = [w[1:] for w in worst if w[0] > LIMIT_M]
    m["over_3m_not_listed"] = [w[1] for w in worst if w[0] > LIMIT_M and w[1] not in listed]
    s = sorted(w[0] for w in worst)
    m["plinth_m"] = {"median": round(s[len(s) // 2], 2), "p95": round(s[int(len(s) * 0.95)], 2), "max": round(s[-1], 2)}
    m["file_outline_error_mm"] = round(off, 2)
    # 건물 자료(ele - height)는 격자와 따로 만들어진 것이라 독립된 대조가 된다
    d = sorted(abs(b["g"] - base[b["id"]][1] / 1000.0) for b in inp.buildings if b["g"] is not None and not b["deck"])
    m["building_data_against_ground_m"] = {"buildings": len(d), "median": round(d[len(d) // 2], 2), "p95": round(d[int(len(d) * 0.95)], 2), "over_1": sum(x > 1 for x in d), "over_3": sum(x > 3 for x in d)}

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
    # 7) 격자와의 차이. 5 m 간격으로, 건물 자리·차도와 그 옆 SHOULDER_M·주행면 옆 SEAM_FADE_M·물속·값 없는 곳·다리 아래는 뺀다
    widths = cr.road_widths(inp.city, inp.walls)
    lanes = [((a, b), max(widths[w]["left"], widths[w]["right"]) + SHOULDER_M) for w, (t, p) in cr.driven_ways(inp.city).items() for a, b in zip(p, p[1:])]
    line = gm.Segments([x[0] for x in lanes])
    reach = max(x[1] for x in lanes)
    step, built = 5.0, set()
    for b in inp.buildings:
        built.update(cells_inside(b["rings"][0], step))
    for w in doc["bridges_filled"]:
        for _, p in steps(cr.clean(inp.city.ways[w][1]), step):
            built.update((int(p[0] // step) + x, int(p[1] // step) + y) for x in range(-4, 6) for y in range(-4, 6))
    bridge = gm.Segments([((doc["pier"]["bridge_mm"][i] / 1000.0, doc["pier"]["bridge_mm"][i + 1] / 1000.0),) * 2 for i in range(0, len(doc["pier"]["bridge_mm"]), 3)])
    gaps = {"open": [], "road": [], "seam": []}
    n, beyond = int(TILE_M / step), 0
    for tx, ty in sorted(owned):
        for i in range(tx * n, (tx + 1) * n):
            for j in range(ty * n, (ty + 1) * n):
                p = (i * step, j * step)
                if (i, j) in built or inp.inland_of_coast(p) < 0.0 or bridge.nearest(p, 12.0):
                    continue
                h, at = inp.grid.ortho(p), tin.find(p)
                if h is None or at is None:
                    beyond += h is None
                    continue
                near = [lanes[k][1] for k in line.idx.near(p[0] - reach, p[1] - reach, p[0] + reach, p[1] + reach) if bb.seg_dist(p, *lanes[k][0])[0] < lanes[k][1]]
                kind = "seam" if inp.seam.nearest(p, SEAM_FADE_M) else "road" if near else "open"
                gaps[kind].append((abs(sum(z[i] * w for i, w in zip(tris[at[0]], at[1])) - orthometric(p, h)), round(p[0]), round(p[1])))
    m["ground_against_grid_m"] = {}
    for k, v in gaps.items():
        v.sort()
        q = lambda f: round(v[min(len(v) - 1, int(len(v) * f))][0], 3)
        m["ground_against_grid_m"][k] = {"samples": len(v), "median": q(0.5), "p95": q(0.95), "p99": q(0.99), "max": v[-1]}
    both = sorted(gaps["open"] + gaps["seam"])
    m["ground_against_grid_m"]["open_and_seam"] = {"samples": len(both), "median": round(both[len(both) // 2][0], 3), "p95": round(both[int(len(both) * 0.95)][0], 3)}
    m["samples_outside_grid"] = beyond
    # 8) 차도의 중심선과 격자. 가로 기울기 검사는 길 전체가 가라앉거나 들린 것을 못 본다 (CONSULT-076 재심 P2-1). 다리, 격자 밖, 높이를 주행면에 맞추는 SEAM_FADE_M 안은 뺀다
    center = []
    for w, (t, p) in cr.driven_ways(inp.city).items():
        if w in doc["bridges_filled"]:
            continue
        for _, q in steps(p, 2.0):
            h, at = inp.grid.ortho(q), tin.find(q)
            if h is not None and at is not None and not inp.seam.nearest(q, SEAM_FADE_M) and not bridge.nearest(q, 12.0):
                center.append((round(sum(z[i] * k for i, k in zip(tris[at[0]], at[1])) - orthometric(q, h), 3), w, t.get("name", ""), round(q[0]), round(q[1])))
    d = sorted(abs(c[0]) for c in center)
    m["road_center_against_grid_m"] = {"samples_every_2m": len(d), "median": d[len(d) // 2], "p95": d[int(len(d) * 0.95)], "max": d[-1]}
    m["road_center_off"] = sorted((c for c in center if abs(c[0]) > CENTER_M), key=lambda c: -abs(c[0]))
    m["assumed_vertices"] = {k: len(v) for k, v in doc["assumed_vertices"].items()}
    return m


def failures(m):
    """통과 기준 (지시서 WD-078 1단계와 1c). 빈 목록이면 통과."""
    zero = ("seam_height_mismatch", "edges_used_twice_same_way", "seam_edges_without_ground", "open_edges_inside", "sea_edge_missing", "flipped_or_flat_triangles", "area_balance_mm2")
    out = ["%s = %s" % (k, m[k]) for k in zero if m[k]]
    if m["road_covered_m2"] > 1e-3:
        out.append("노면을 덮는 땅 %.4f m²" % m["road_covered_m2"])
    if m["over_3m_not_listed"]:
        out.append("예외 목록에 없는 3 m 초과 건물: " + ", ".join(m["over_3m_not_listed"]))
    g = m["ground_against_grid_m"]["open_and_seam"]
    if g["median"] > 0.10 or g["p95"] > 0.40:
        out.append("길 없는 곳의 땅이 격자와 다르다: %s" % g)
    if m["ground_against_grid_m"]["open"]["max"][0] > SPIKE_M:
        out.append("땅에 혹이나 구덩이가 있다: 격자와 %s" % (m["ground_against_grid_m"]["open"]["max"],))
    if m["road_center_off"]:
        out.append("차도의 중심선이 격자와 %.1f m 넘게 다르다: %d곳, 가장 큰 것 %s" % (CENTER_M, len(m["road_center_off"]), m["road_center_off"][0]))
    if m["triangles"] > 1.5 * 48784:
        out.append("삼각형이 너무 많다: %d" % m["triangles"])
    if m["seam_kink_deg"]["over_13.2"]:
        out.append("이음의 꺾임 13.2° 초과 %d곳" % m["seam_kink_deg"]["over_13.2"])
    return out


def main():
    ap = argparse.ArgumentParser(description="다운타운 전체의 땅 (오프라인)")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--report", action="store_true")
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
    text, g = generate()
    print("점 %d, 삼각형 %d, 구역 %d, 남은 가장 큰 차이 %.3f m" % (len(g.pts), len(g.tris), len(set(g.tri_tile)), g.worst_left))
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
