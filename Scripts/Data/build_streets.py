#!/usr/bin/env python3
"""주행면 밖의 길·물가·공원의 면과, 차선·신호·나무의 자리 (WD-078 1b). 땅(build_ground.py) 위에 얹는다.

네트워크를 쓰지 않는다. 표준 라이브러리만 쓴다. Google 자료를 쓰지 않는다. 설명과 형식: Content/WorldData/Streets/README.md

  python3 -I Scripts/Data/build_streets.py                    # 만들어 쓴다
  python3 -I Scripts/Data/build_streets.py --check            # 다시 만들어 커밋된 파일과 바이트가 같은지 본다
  python3 -I Scripts/Data/build_streets.py --report           # 커밋된 파일을 읽어 통과 기준의 숫자를 다시 잰다
  python3 -I Scripts/Data/build_streets.py --figures 폴더      # 위에서 본 그림과 해변 단면
  python3 -I Scripts/Data/build_streets.py --survey           # 달릴 수 있는 도로망을 넓힐 때의 숫자 (요청하지 않는다)

방법: 땅의 삼각망에 길의 경계선을 더 넣어 잘게 나누고, 조각마다 종류를 하나 매긴다. 땅 전체가 한 겹의 면이라 겹침·틈·높이 차이가 생길 자리가 없다.
"""
import argparse
import json
import math
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_buildings as bb  # noqa: E402
import build_ground as bg  # noqa: E402
import city_roads as cr  # noqa: E402
import city_osm  # noqa: E402
import ground_mesh as gm  # noqa: E402
import road_surface as rs  # noqa: E402
from city_roads import ARTERIAL, I10, LANE_M, LANES_DEFAULT, MOTORWAY, PARK_LANE_M, ROW_STEP_M, SIDEWALK_HALF_M  # noqa: E402

FORMAT = "worlddrive-streets-v1"
GENERATOR_VERSION = 3
OUT = os.path.join(rs.ROOT, "Content", "WorldData", "Streets", "santa_monica_streets.json")
NETWORK = os.path.join(rs.ROOT, "Content", "WorldData", "Roads", "santa_monica_network.json")

NOTHING = gm.Segments([])
# 뒤에 있는 것이 이긴다
KINDS = ["ground", "bluff", "scrub", "sand", "park", "grass", "verge", "paved", "pitch", "track", "water", "parking", "service", "path", "steps", "plaza", "sidewalk", "cycleway", "road"]
RANK = {k: i for i, k in enumerate(KINDS)}
WAY_KINDS = ("parking", "service", "path", "steps", "plaza", "sidewalk", "cycleway", "road")
AREAS = {("leisure", "park"): "park", ("leisure", "garden"): "grass", ("leisure", "dog_park"): "grass", ("landuse", "grass"): "grass", ("leisure", "pitch"): "pitch", ("leisure", "playground"): "pitch",
         ("leisure", "track"): "track", ("leisure", "swimming_pool"): "water", ("natural", "water"): "water", ("natural", "scrub"): "scrub", ("natural", "sand"): "sand", ("natural", "beach"): "sand"}

# 폭의 어림 (m). OSM 에 width 가 거의 없다
HALF_M = {"alley": 2.7, "driveway": 1.6, "drive-through": 1.8, "": 2.7, "parking_aisle": 8.2, "sidewalk": SIDEWALK_HALF_M, "crossing": 1.2, "footway": 1.0, "path": 1.0, "boardwalk": 1.3, "steps": 1.2, "cycleway": 2.0, "pedestrian": 12.0}
PAVED_USES = ("commercial", "retail")
TAPER_M = 8.0              # 주행면의 끝 폭에서 어림한 폭까지
BLUFF_SLOPE = 0.5          # 땅의 삼각형이 이보다 가파르면 비탈면으로 적는다
ON_SEAM_M = 0.01           # 선 전체가 주행면의 가장자리에서 이만큼 안이면 가장자리와 같은 선으로 본다
BORDER_LOST_M = (10.0, 5.0)    # 못 넣은 경계선의 길이의 한도: 모두 더해서, 하나가. 주행면의 가장자리 앞에서 멈춘 선의 끝이다
STOP_M = 0.2               # 주행면 가장자리의 변을 나누지 않도록 경계선은 그 앞에서 멈춘다
GAP_SAND_M, GAP_PARK_M = 5.0, 14.0   # _fill()
CROSS_STEP_M = 2.0
CROSS_LIMIT = 0.12         # 차도의 가로 기울기가 이보다 크면 예외 목록에 까닭이 있어야 한다
CROSS_EXCEPTIONS = [       # (이름, way, 까닭). 자료 없이 다듬지 않는다 (CONSULT-076)
    ("북서쪽 끝", [13338768, 397470299, 1053897875, 122732991], "높이 격자의 서쪽·북쪽 끝에 걸친 곳. 나란한 세 길이 실제로 층이 져 있는데 어림한 폭이 서로 맞닿아 그 사이의 턱이 차도에 들어온다. 격자 밖의 부분은 높이 자료가 없다"),
    ("땅의 동쪽 끝", [30603728, 508828383, 1051461978], "높이 격자와 땅이 함께 끝나는 둘레. 밖은 지어낸 높이이고, 둘레에는 점을 더 놓지 않아 노면이 조금 비틀린다"),
    ("턱 옆의 좁은 길", [23113706, 742373726, 1504318070, 742373266, 1272526718, 151174046], "옆에 벽이나 비탈이 바로 붙은 길. 어림한 폭이 실제 노면보다 넓은 곳에서 격자에 있는 턱의 시작이 차도의 끝에 걸린다"),
    ("주행면과 만나는 자리", [43973986, 953420142], "주행면의 높이와 격자의 높이가 0.1 ~ 0.2 m 다른 자리에서 맞닿은 길. 주행면을 그대로 두기로 해서 그 차이가 남는다"),
]
KIND_BASIS = {             # 면의 종류가 무엇에 근거하는가
    "osm_area": ["scrub", "sand", "park", "grass", "pitch", "track", "water"],
    "osm_line_assumed_width": ["service", "path", "steps", "plaza", "sidewalk", "cycleway", "road"],
    "assumed": ["verge", "paved", "parking"],
    "slope": ["bluff"], "none": ["ground"],
    "note": "assumed: verge·paved 는 차도와 보도의 사이라는 것만 실제이고 잔디·포장이라는 것은 지어냈다. parking 은 통로의 선을 넓힌 것. sand·park 에도 원본의 면 밖을 채운 삼각형이 있다 (tiles[].filled)"}
TREE_STEP_M = {"verge": 10.0, "paved": 14.0}


def dist(a, b):
    return bg.dist(a, b)


def simplify(p, tol=0.12):
    """꺾이지 않는 점을 뺀다 (양 끝은 남는다)."""
    keep, stack = {0, len(p) - 1}, [(0, len(p) - 1)]
    while stack:
        i, j = stack.pop()
        far = max(((bb.seg_dist(p[k], p[i], p[j])[0], k) for k in range(i + 1, j)), default=(0.0, 0))
        if far[0] > tol:
            keep.add(far[1])
            stack += [(i, far[1]), (far[1], j)]
    return [p[i] for i in sorted(keep)]


class Prim:
    """종류 하나의 다각형. show[k] = 변 k(점 k → k+1)가 경계로 쓰이는가."""
    __slots__ = ("ring", "rank", "show", "box", "rows", "way", "holes")

    def __init__(self, ring, kind, way=None, show=None, holes=()):
        if bb.area2(ring) < 0:
            ring = ring[::-1]
            show = show and [show[(len(ring) - 2 - k) % len(ring)] for k in range(len(ring))]
        self.ring, self.rank, self.way = ring, RANK[kind], way
        self.show, self.holes = show or [True] * len(ring), holes
        self.box = bb.box(ring)
        self.rows = None
        if len(ring) > 12 or holes:
            self.rows = {}
            for r in [ring] + list(holes):
                for i in range(len(r)):
                    a, b = r[i - 1], r[i]
                    for y in range(int(min(a[1], b[1]) // 10), int(max(a[1], b[1]) // 10) + 1):
                        self.rows.setdefault(y, []).append((a, b))

    def edges(self, box=None):
        if self.rows is None:
            return [(self.ring[k], self.ring[(k + 1) % len(self.ring)]) for k in range(len(self.ring))]
        return sorted({e for y in range(int(box[1] // 10), int(box[3] // 10) + 1) for e in self.rows.get(y, ())})

    def has(self, p):
        if not (self.box[0] < p[0] < self.box[2] and self.box[1] < p[1] < self.box[3]):
            return False
        if self.rows is None:
            return bb.inside(p, self.ring)
        odd = False
        for a, b in self.rows.get(int(p[1] // 10), ()):
            if (a[1] > p[1]) != (b[1] > p[1]) and p[0] < (b[0] - a[0]) * (p[1] - a[1]) / (b[1] - a[1]) + a[0]:
                odd = not odd
        return odd


def ribbon(path, left, right, kind, way, cap=None, cap_end=None):
    """선을 따라가는 띠의 조각들. left/right 는 점마다의 폭. cap = 첫 단면의 (왼쪽 점, 오른쪽 점)."""
    n = len(path)
    units = []
    for a, b in zip(path, path[1:]):
        d = dist(a, b)
        units.append(((b[0] - a[0]) / d, (b[1] - a[1]) / d))
    cuts = []
    for i in range(n):
        u, v = units[max(0, i - 1)], units[min(n - 2, i)]
        c = u[0] * v[0] + u[1] * v[1]
        if c < 0.5:                         # 60° 넘게 꺾이면 조각마다 직각으로 끊고 둥근 이음을 놓는다
            cuts.append([(-u[1], u[0]), (-v[1], v[0])])
        else:
            m = (-(u[1] + v[1]), u[0] + v[0])
            k = 2.0 / (m[0] * m[0] + m[1] * m[1])
            cuts.append([(m[0] * k, m[1] * k)] * 2)
    out = []
    for i in range(n - 1):
        a, b, na, nb = path[i], path[i + 1], cuts[i][1], cuts[i + 1][0]
        la, ra = (a[0] + na[0] * left[i], a[1] + na[1] * left[i]), (a[0] - na[0] * right[i], a[1] - na[1] * right[i])
        lb, rb = (b[0] + nb[0] * left[i + 1], b[1] + nb[1] * left[i + 1]), (b[0] - nb[0] * right[i + 1], b[1] - nb[1] * right[i + 1])
        if i == 0 and cap:
            la, ra = cap
        if i == n - 2 and cap_end:
            lb, rb = cap_end
        quad = [ra, rb, lb, la]
        if all(gm.orient(quad[k - 1], quad[k], quad[(k + 1) % 4]) > 0 for k in range(4)):
            out.append(Prim(quad, kind, way, [True, i == n - 2 or cuts[i + 1][0] != cuts[i + 1][1], True, i == 0 or cuts[i][0] != cuts[i][1]]))
        else:                               # 안쪽 모서리에서 뒤집힌 조각: 직각으로 끊는다
            u = units[i]
            s = lambda p, o: (p[0] - u[1] * o, p[1] + u[0] * o)
            out.append(Prim([s(a, -right[i]), s(b, -right[i + 1]), s(b, left[i + 1]), s(a, left[i])], kind, way))
            cuts[i] = [cuts[i][0], (0.0, 0.0)]
            for k in (i, i + 1):
                if 0 < k < n - 1:
                    out.append(disc(path[k], min(left[k], right[k]), units[max(0, k - 1)], kind, way))
            continue
        if i and cuts[i][0] != cuts[i][1]:
            out.append(disc(a, min(left[i], right[i]), units[i], kind, way))
    return out


def disc(c, r, u, kind, way):
    return Prim([(c[0] + r * (u[1] * math.cos(t) + u[0] * math.sin(t)), c[1] + r * (-u[0] * math.cos(t) + u[1] * math.sin(t))) for t in (k * math.pi / 6 for k in range(12))], kind, way)


class Streets:
    def __init__(self, inp=None, doc=None):
        self.inp = inp = inp or bg.Inputs()
        if doc is None:
            with open(bg.OUT, encoding="utf-8") as f:
                doc = json.load(f)
        self.doc, self.city = doc, inp.city
        v = doc["vertices_mm"]
        self.gp = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
        self.gt, self.gtile = [], []
        for t in doc["tiles"]:
            for i in range(0, len(t["triangles"]), 3):
                self.gt.append(tuple(t["triangles"][i:i + 3]))
                self.gtile.append(tuple(t["tile"]))
        self.ground = gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in self.gp], self.gt)
        self.road = gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in inp.road_mm], inp.road_tris)
        self.tiles = set(self.gtile)
        self.walls = gm.Segments([(r[i - 1], r[i]) for b in inp.buildings if not b["deck"] for r in b["rings"] for i in range(len(r))])
        self.homes = gm.Boxes([bb.box(b["rings"][0]) for b in inp.buildings], 40.0)
        self.pch = gm.Segments([(a, b) for a, b in zip(self.city.path(bg.PCH), self.city.path(bg.PCH)[1:])])
        inc = self.city.path(bg.INCLINE)
        self.incline = gm.Segments(list(zip(inc, inc[1:])))
        b = doc["pier"]["bridge_mm"]
        self.bridge = [(b[i] / 1000.0, b[i + 1] / 1000.0, b[i + 2] / 1000.0) for i in range(0, len(b), 3)]
        self.bridge_line = gm.Segments([(p[:2], q[:2]) for p, q in zip(self.bridge, self.bridge[1:])])
        with open(NETWORK, encoding="utf-8") as f:
            self.driven = {}
            for e in json.load(f)["edges"]:
                self.driven[e["osm_way_id"]] = max(self.driven.get(e["osm_way_id"], 0.0), e["width_m"] / 2 + 1.0)
        self._ends()
        self._sort_ways()
        self._widths()
        self._prims()

    # ── 자리 판정
    def height(self, p):
        """땅 또는 주행면의 높이. 둘 다 없으면 None."""
        at = self.ground.find(p)
        if at:
            return sum(self.gp[i][2] * w for i, w in zip(self.gt[at[0]], at[1])) / 1000.0
        at = self.road.find(p)
        return sum(self.inp.road_mm[i][2] * w for i, w in zip(self.inp.road_tris[at[0]], at[1])) / 1000.0 if at else None

    def in_building(self, p):
        for i in self.homes.near(p[0], p[1], p[0], p[1]):
            b = self.inp.buildings[i]
            if bb.inside(p, b["rings"][0]) and not any(bb.inside(p, h) for h in b["rings"][1:]):
                return b["id"]
        return None

    def _ends(self):
        """주행면의 끊긴 끝: [(a, b)] 길을 왼쪽에 둔 방향으로, 이어진 변은 하나로."""
        with open(rs.SURFACE_OUT, encoding="utf-8") as f:
            e = json.load(f)["boundary_edges"]["end"]
        go = dict(zip(e[::2], e[1::2]))
        self.ends = []
        for a in sorted(set(go) - set(go.values())):
            b = a
            while b in go:
                b = go[b]
            self.ends.append(tuple((self.inp.road_mm[i][0] / 1000.0, self.inp.road_mm[i][1] / 1000.0) for i in (a, b)))
        self.end_idx = gm.Boxes([(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])) for a, b in self.ends], 50.0)

    # ── 어느 길을 어떻게
    def _sort_ways(self):
        self.use, self.omit, self.flush = {}, [], []
        near_tiles = lambda p: any((int(q[0] // bg.TILE_M), int(q[1] // bg.TILE_M)) in self.tiles for q in p)
        for w, (t, p, _) in sorted(self.city.ways.items()):
            h = t.get("highway")
            if not h or not near_tiles(p) or t.get("area") == "yes":
                continue
            dots = [q for _, q in bg.steps(p, 4.0)]
            part = lambda f: sum(bool(f(q)) for q in dots) / len(dots)
            on = [q for q in dots if self.height(q) is not None]
            why = None
            foot = h not in ARTERIAL and h not in MOTORWAY and h != "service"
            pier_part = part(lambda q: bb.inside(q, self.inp.pier))
            if h in ("construction", "corridor", "elevator"):
                why = "길이 아님 (%s)" % h
            elif h in MOTORWAY or w in I10:
                why = "I-10: 터널이거나 파인 길, 또는 그 위를 넘는 연결로. 파인 자리는 땅에 있지만 다리 아래와 터널 속은 한 겹의 땅으로 만들 수 없다"
            elif t.get("layer") in ("1", "2") and self.bridge_line.nearest(p[len(p) // 2], 9.0) and self.bridge_line.nearest(dots[len(dots) // 2], 9.0):
                why = "부두로 내려가는 다리 (땅 파일의 pier.bridge_mm)"
            elif pier_part > 0.5 and t.get("tunnel") != "yes":
                why = "부두 위 (땅 파일의 pier.outline_mm)"
            elif w not in bg.INCLINE_PATH and foot and (t.get("bridge") == "yes" or t.get("layer") == "1" and h != "cycleway") and (part(lambda q: self.pch.nearest(q, 25.0)) > 0 or part(lambda q: self.incline.nearest(q, 7.0)) > 0):
                why = "PCH 나 California Incline 을 넘는 보행자 다리: 땅이 아니고 높이 자료가 없다"
            elif t.get("tunnel") == "yes" and not (foot and pier_part > 0) or t.get("layer") == "-1" and t.get("tunnel") != "yes":
                why = "땅 아래 (tunnel/layer -1)"
            elif t.get("tunnel") != "building_passage" and t.get("covered") != "yes" and part(self.in_building) > 0.5:
                why = "절반 넘게 건물 안 (주차 건물의 통로, 건물 안 통로)"
            elif not on:
                continue
            if why:
                self.omit.append((w, h, t.get("name", ""), round(sum(dist(a, b) for a, b in zip(p, p[1:]))), why))
                continue
            if t.get("bridge") == "yes":
                self.flush.append(w)
            self.use[w] = (t, [q for i, q in enumerate(p) if i == 0 or q != p[i - 1]])

    def _kind(self, t):
        h = t["highway"]
        if h in ARTERIAL:
            return "road", ""
        if h == "service":
            s = t.get("service", "")
            return ("parking" if s == "parking_aisle" else "service"), (s if s in HALF_M else "")
        if h == "footway" and t.get("footway") in ("sidewalk", "crossing", "traffic_island"):
            return "sidewalk", "crossing" if t["footway"] == "crossing" else "sidewalk"
        if h == "pedestrian":
            return "plaza", h
        if h in ("steps", "cycleway"):
            return h, h
        return "path", "boardwalk" if t.get("bridge") == "boardwalk" else "path"

    def _widths(self):
        """way → {"left", "right"(끝), "walk_left", …}. 차도는 땅과 같은 폭(city_roads), 나머지는 HALF_M."""
        driven = cr.road_widths(self.city, self.walls)
        self.width = {}
        for w, (t, p) in self.use.items():
            kind, sub = self._kind(t)
            if kind == "road":
                self.width[w] = driven[w]
                continue
            _, L, R = cr.side_looks(p, NOTHING, self.walls)
            out = {"lanes": int(t["lanes"]) if t.get("lanes", "").isdigit() else None, "source": "assumed"}
            for name, seen in (("left", L), ("right", R)):
                wall, d = cr.pick(seen["wall"], 0.1), HALF_M[sub]
                if wall is not None and kind in ("parking", "service", "plaza"):
                    d = min(d, max(wall - 0.2, 1.5 if kind != "parking" else 3.0))
                out[name] = round(d, 2)
            self.width[w] = out

    # ── 조각
    def _split_driven(self, p):
        """선을 주행면 안팎으로 나눈다: [(안인가, [점], 첫 끝의 단면, 마지막 끝의 단면)]."""
        marks = []
        for i, (a, b) in enumerate(zip(p, p[1:])):
            got = [(0.0, a, None)]
            for k in self.end_idx.near(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])):
                e = self.ends[k]
                d = (b[0] - a[0], b[1] - a[1])
                n = math.sqrt(d[0] ** 2 + d[1] ** 2)
                m = bg.ray(a, (d[0] / n, d[1] / n), *e)
                if m is not None and 0.0 < m < n:
                    got.append((m, (a[0] + d[0] * m / n, a[1] + d[1] * m / n), e))
            for s in inp_cross(self.inp.seam, a, b):
                if all(abs(s - g[0]) > 0.05 for g in got):
                    n = dist(a, b)
                    got.append((s, (a[0] + (b[0] - a[0]) * s / n, a[1] + (b[1] - a[1]) * s / n), None))
            marks += [g[1:] for g in sorted(got, key=lambda g: g[0])]
        marks.append((p[-1], None))
        parts = []
        for (a, ca), (b, cb) in zip(marks, marks[1:]):
            if dist(a, b) < 1e-6:
                continue
            inside = self.road.find(((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)) is not None
            if parts and parts[-1][0] == inside:
                parts[-1][1].append(b)
                parts[-1][3] = cb
            else:
                parts.append([inside, [a, b], ca, cb])
        return parts

    def _prims(self):
        P = []
        for ident, t, outer, inner in self.city.areas:
            kind = next((k for (a, b), k in AREAS.items() if t.get(a) == b), None)
            if t.get("area") == "yes" and "highway" in t and t.get("layer") not in ("-1",) and t.get("highway") in ("pedestrian", "footway"):
                kind = "plaza"
            if t.get("leisure") == "pitch" and t.get("surface") == "sand":
                kind = "sand"
            if kind and not (ident[0] == "w" and self.inp.pier and bb.inside(outer[0][0], self.inp.pier) and kind == "plaza"):
                for r in outer:
                    P.append(Prim(r, kind, ident, holes=[h for h in inner if bb.inside(h[0], r)]))
                    for h in P[-1].holes:
                        P.append(None)      # 안쪽 고리의 변은 아래에서
                        P[-1] = ("hole", h, RANK[kind], P[-2])
        nodes = {}
        for w, (t, p) in self.use.items():
            kind, sub = self._kind(t)
            wd = self.width[w]
            for part in self._split_driven(p):
                inside, line, cap0, cap1 = part
                line = simplify(line)
                if dist(line[0], line[-1]) < 0.05 and len(line) < 3:
                    continue
                L, R = wd["left"], wd["right"]
                if inside:
                    if kind != "road":
                        continue            # 주행면 위의 보도·횡단은 면이 아니라 lines 로
                    have = self.driven.get(w, 0.0)
                    L, R = (x if x >= have + 1.0 else 0.0 for x in (L, R))
                    if have and (L or R):
                        P += ribbon(line, [L or 0.5] * len(line), [R or 0.5] * len(line), kind, w)
                    self._apron(P, w, t, wd, line)
                    continue
                left, right, c0, c1 = [L] * len(line), [R] * len(line), None, None
                if kind == "road" and cap0:
                    c0 = (cap0[1], cap0[0])     # 주행면에서 나가는 방향으로 볼 때 왼쪽 = b
                    if dist(line[0], line[1]) > TAPER_M + 2:
                        line, left, right = taper(line, left, right)
                if kind == "road" and cap1:
                    c1 = (cap1[0], cap1[1])
                    if dist(line[-1], line[-2]) > TAPER_M + 2:
                        line, right, left = taper(line[::-1], right, left)
                        line, right, left = line[::-1], right[::-1], left[::-1]
                P += ribbon(line, left, right, kind, w, c0, c1)
                if kind == "road":
                    self._apron(P, w, t, wd, line)
            for q, u in ((p[0], (p[0], p[1])), (p[-1], (p[-2], p[-1]))):
                nodes.setdefault((q, kind), []).append((min(wd["left"], wd["right"]), w, u))
        for (q, kind), ends in sorted(nodes.items()):
            if len(ends) > 1 and kind != "parking":
                r, w, (a, b) = max(ends)
                d = dist(a, b)
                P.append(disc(q, r, ((b[0] - a[0]) / d, (b[1] - a[1]) / d), kind, w))
        keep = lambda b: any((x, y) in self.tiles for x in range(int(b[0] // bg.TILE_M), int(b[2] // bg.TILE_M) + 1) for y in range(int(b[1] // bg.TILE_M), int(b[3] // bg.TILE_M) + 1))
        self.prims = [q for q in P if isinstance(q, Prim) and keep(q.box)]
        self.holes = [q for q in P if not isinstance(q, Prim)]
        self.idx = gm.Boxes([q.box for q in self.prims], 40.0)

    def _apron(self, P, w, t, wd, line):
        """차도와 보도 사이(와 상가 앞 보도의 나머지). 주택가는 잔디 띠, 그 밖은 포장."""
        if t["highway"] in ("trunk", "trunk_link"):
            return
        paved = t.get("abutters") in PAVED_USES or t["highway"] in ("primary", "secondary", "secondary_link")
        wd["apron"] = "paved" if paved else "verge"
        L, R = (((d + (2.0 if paved else 0.0)) if d is not None and d < 16.0 else 0.0) for d in (wd["walk_left"], wd["walk_right"]))
        for side in ("left", "right"):
            wall = wd["wall_" + side]
            if side == "left" and wall is not None:
                L = min(L, max(wall, 0.0))
            elif wall is not None:
                R = min(R, max(wall, 0.0))
        if L or R:
            P += ribbon(line, [L or 0.5] * len(line), [R or 0.5] * len(line), wd["apron"], w)

    # ── 경계선
    def border(self):
        """서로 다른 종류가 만나는 선의 조각들 (m)."""
        out = []
        jobs = [(q.ring[k], q.ring[(k + 1) % len(q.ring)], q.rank, q) for q in self.prims for k in range(len(q.ring)) if q.show[k]]
        jobs += [(h[k - 1], h[k], rank, owner) for _, h, rank, owner in self.holes for k in range(len(h))]
        for a, b, rank, own in jobs:
            n = dist(a, b)
            if n < 1e-3:
                continue
            box = (min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]))
            if not any((x, y) in self.tiles for x in range(int(box[0] // bg.TILE_M), int(box[2] // bg.TILE_M) + 1) for y in range(int(box[1] // bg.TILE_M), int(box[3] // bg.TILE_M) + 1)):
                continue
            rivals = [self.prims[i] for i in self.idx.near(*box)]
            rivals = [q for q in rivals if q.rank >= rank and q is not own]
            u = ((b[0] - a[0]) / n, (b[1] - a[1]) / n)
            cuts = [0.0, n]
            for q in rivals:
                for c, d in q.edges(box):
                    k = bg.ray(a, u, c, d)
                    if k is not None and k < n:
                        cuts.append(k)
            cuts += inp_cross(self.inp.seam, a, b)
            cuts.sort()
            run = None
            for s, e in zip(cuts, cuts[1:]):
                if e - s < 1e-4:
                    continue
                m = (a[0] + u[0] * (s + e) / 2, a[1] + u[1] * (s + e) / 2)
                if self.road.find(m) or any(q.has(m) for q in rivals):
                    if run:
                        out.append(run)
                    run = None
                elif run:
                    run[1] = e
                else:
                    run = [s, e, a, u]
            if run:
                out.append(run)
        lines = []
        for s, e, a, u in out:
            p, q = (a[0] + u[0] * s, a[1] + u[1] * s), (a[0] + u[0] * e, a[1] + u[1] * e)
            for side in (0, 1):             # 주행면의 변 위에서 끝나면 정점에 붙이거나 앞에서 멈춘다
                x, o = (p, q) if side == 0 else (q, p)
                near = self.inp.seam.nearest(x, STOP_M)
                if near and near[0] < STOP_M / 2:
                    ends = sorted((dist(x, v), v) for v in self.inp.seam.segs[near[1]])
                    if ends[0][0] < 0.12:
                        x = ends[0][1]
                    else:
                        n = dist(x, o)
                        if n < 2 * STOP_M:
                            x = o
                        else:
                            x = (x[0] + (o[0] - x[0]) * STOP_M / n, x[1] + (o[1] - x[1]) * STOP_M / n)
                p, q = (x, q) if side == 0 else (p, x)
            on_seam = (self.inp.seam.nearest((p[0] + (q[0] - p[0]) * k / 8, p[1] + (q[1] - p[1]) * k / 8), 0.5) for k in range(9))
            if dist(p, q) > 0.02 and not all(x and x[0] < ON_SEAM_M for x in on_seam):     # 가장자리와 겹친 선은 이미 있는 선이다
                lines.append((p, q))
        return lines

    # ── 나누기
    def mesh(self):
        edges = {}
        for t in self.gt:
            for k in range(3):
                e = min(t[k], t[(k + 1) % 3]), max(t[k], t[(k + 1) % 3])
                edges[e] = edges.get(e, 0) + 1
        seam = [(self.doc_seam(a), self.doc_seam(b)) for a, b in self.inp.seam_edges]
        o = gm.Overlay([p[:2] for p in self.gp], sorted(edges), seam, [e for e, n in edges.items() if n == 1])
        mm = lambda p: (round(p[0] * 1000), round(p[1] * 1000))
        lines = sorted(self.border(), key=lambda s: (int(s[0][0] // 100), int(s[0][1] // 100) * (1 if int(s[0][0] // 100) % 2 else -1), s))
        for a, b in lines:
            o.line(mm(a), mm(b))
        self.dropped, self.borders = o.dropped, len(lines)
        self.lost = sorted([(a[0] + b[0]) // 2, (a[1] + b[1]) // 2, round(dist(a, b))] for a, b in o.lost)
        n0 = len(self.gp)
        base = [None] * n0
        kinds, tris, homes, filled = [], [], [], []
        slope = [math.sqrt(sum(c * c for c in bg.slope_of(*(self.gp[i] for i in t)))) for t in self.gt]
        low = [False] * len(self.prims)
        up = {}
        for t in o.tri:
            if min(t) < 3:
                continue
            t = tuple(i - 3 for i in t)
            q = tuple(sum(o.p[i + 3][k] for i in t) / 3000.0 for k in (0, 1))
            at = self.ground.find(q)
            if at is None:
                continue
            for i in t:
                if i >= n0 and i not in up:
                    c = self.gt[at[0]]
                    a, b, d = (self.gp[k] for k in c)
                    p = o.p[i + 3]
                    full = gm.orient(a, b, d)
                    up[i] = round((gm.orient(p, b, d) * a[2] + gm.orient(a, p, d) * b[2] + gm.orient(a, b, p) * d[2]) / full)
            rank = 1 if slope[at[0]] > BLUFF_SLOPE else 0
            for i in self.idx.near(q[0], q[1], q[0], q[1]):
                if self.prims[i].rank > rank and self.prims[i].has(q):
                    rank = self.prims[i].rank
            fill = rank == 0
            if fill:
                rank = self._fill(q)
            if rank in (RANK["scrub"], RANK["park"]) and slope[at[0]] > BLUFF_SLOPE:
                rank = 1
            filled.append(fill and rank > 1)
            kinds.append(rank)
            tris.append(t)
            homes.append(self.gtile[at[0]])
        used = sorted({i for t in tris for i in t if i >= n0})
        new = {i: n0 + k for k, i in enumerate(used)}
        self.extra = [(o.p[i + 3][0], o.p[i + 3][1], up[i]) for i in used]
        self.out, self.filled = {}, {}
        for tile, rank, t, fill in sorted(zip(homes, kinds, (tuple(new.get(i, i) for i in t) for t in tris), filled)):
            if fill:
                self.filled.setdefault(tile, {}).setdefault(KINDS[rank], []).append(len(self.out.get(tile, {}).get(rank, ())) // 3)
            self.out.setdefault(tile, {}).setdefault(rank, []).extend(t)

    def _fill(self, q):
        """원본의 면들 사이에 남은 틈. 물 아래와 해변 길의 옆은 모래, Ocean Ave 와 Palisades Park 의 경계 사이는 공원으로 본다 (어림)."""
        d = self.inp.inland_of_coast(q)
        if d < 0.0:
            return RANK["sand"]
        if d < 300.0 and self._edge("sand").nearest(q, GAP_SAND_M):
            return RANK["sand"]
        if self._edge("park").nearest(q, GAP_PARK_M) and self.inp.seam.nearest(q, GAP_PARK_M):
            return RANK["park"]
        return 0

    def _edge(self, kind):
        if not hasattr(self, "_edges"):
            ring = lambda rings: gm.Segments([(r[i - 1], r[i]) for r in rings for i in range(len(r))])
            self._edges = {"sand": ring([r for _, t, outer, _ in self.city.areas if t.get("natural") == "beach" for r in outer]), "park": ring(self.city.area(bg.PARK)[2])}
        return self._edges[kind]

    def doc_seam(self, r):
        if not hasattr(self, "_seam_of"):
            self._seam_of = {v: i for i, v in enumerate(self.doc["seam_surface_vertex"])}
        return self._seam_of[r]

    # ── 선과 물건
    def lines(self):
        """차선과 길찾기에 쓸 중심선. 점마다 높이가 있고, 10 m 보다 성기지 않다."""
        car = {w for w, (t, _) in self.use.items() if self._kind(t)[0] in ("road", "service", "parking")}
        count = {}
        for w in car:
            for n in self.city.ways[w][2]:
                count[n] = count.get(n, 0) + 1
        roads, walks, crossings = [], [], []
        filled = set(self.doc["bridges_filled"])
        for w, (t, p) in sorted(self.use.items()):
            kind, sub = self._kind(t)
            wd = self.width[w]
            p, ids = self.city.ways[w][1:]
            pts, joints, driven, last = [], [], [], None
            for i, q in enumerate(p):
                if i:
                    a = p[i - 1]
                    n = max(1, math.ceil(dist(a, q) / 10.0))
                    more = [(a[0] + (q[0] - a[0]) * k / n, a[1] + (q[1] - a[1]) * k / n) for k in range(1, n)]
                else:
                    more = []
                for c in more + [q]:
                    z = self.height(c)
                    if z is None:
                        last = None
                        continue
                    pts += [round(c[0] * 1000), round(c[1] * 1000), round(z * 1000)]
                    driven.append(1 if self.road.find(c) else 0)
                    last = c
                if last is not None and last == q and count.get(ids[i], 0) > 1:
                    joints.append([len(pts) // 3 - 1, ids[i]])
            if len(pts) < 6:
                continue
            if w in car:
                num = lambda k: int(t[k]) if t.get(k, "").isdigit() else None
                roads.append({"id": w, "class": t["highway"], "service": t.get("service", ""), "name": t.get("name", ""), "kind": kind, "oneway": {"yes": 1, "1": 1, "-1": -1}.get(t.get("oneway"), 0),
                              "lanes": wd["lanes"], "lanes_used": wd.get("lanes_used"), "lanes_forward": num("lanes:forward"), "lanes_backward": num("lanes:backward"), "lanes_both_ways": num("lanes:both_ways"),
                              "turn_lanes": t.get("turn:lanes", ""), "turn_lanes_forward": t.get("turn:lanes:forward", ""), "turn_lanes_backward": t.get("turn:lanes:backward", ""),
                              "left_mm": round(wd["left"] * 1000), "right_mm": round(wd["right"] * 1000), "maxspeed": t.get("maxspeed", ""), "flush_bridge": w in self.flush,
                              "height_source": "driving_surface" if all(driven) else "bridge_fill" if w in filled else "partly_outside_grid" if any(self.inp.grid.beyond(q) for q in p) else "driving_surface_and_grid" if any(driven) else "elevation_grid",
                              "joints": joints, "on_surface": runs(driven), "points_mm": pts})
            elif sub == "crossing":
                crossings.append({"id": w, "markings": t.get("crossing:markings", ""), "signals": t.get("crossing:signals", ""), "island": t.get("crossing:island", ""), "on_surface": runs(driven), "points_mm": pts})
        controls = []
        self.kept_lines = {r["id"] for r in roads}
        for n, (t, q) in sorted(self.city.nodes.items()):
            h = t.get("highway")
            z = self.height(q) if h in ("traffic_signals", "stop", "give_way", "crossing") else None
            if z is None:
                continue
            controls.append([h, n, round(q[0] * 1000), round(q[1] * 1000), round(z * 1000), t.get("direction", "") or t.get("traffic_signals:direction", ""), t.get("crossing:markings", ""), sorted(w for w in self.kept_lines if n in self.city.ways[w][2])])
        bans = [[i, t.get("restriction", ""), [list(m) for m in ms]] for i, t, ms in self.city.restrictions]
        return roads, crossings, controls, bans

    def objects(self):
        """나무와 길가의 물건. source: osm(그 자리의 점) / osm_row(줄은 실제, 간격은 어림) / invented(지어낸 자리)."""
        out = []
        put = lambda kind, q, source, note="": (lambda z: out.append([kind, round(q[0] * 1000), round(q[1] * 1000), round(z * 1000), source, note]) if z is not None else None)(self.height(q))
        trees = []
        self.lost_trees = 0
        for n, (t, q) in sorted(self.city.nodes.items()):
            if t.get("natural") == "tree":
                trees.append(q)
                self.lost_trees += self.height(q) is None
                put("tree", q, "osm", t.get("species") or t.get("genus") or t.get("leaf_type") or "")
            elif t.get("highway") in ("street_lamp", "bus_stop"):
                put(t["highway"], q, "osm", t.get("name", ""))
        for w, (t, p, _) in sorted(self.city.ways.items()):
            if t.get("natural") == "tree_row":
                for _, q in bg.steps(p, ROW_STEP_M):
                    trees.append(q)
                    put("tree", q, "osm_row", t.get("species") or t.get("genus") or t.get("leaf_type") or "")
        real = gm.Segments([(q, q) for q in trees])
        block = gm.Segments([(a, b) for w, (t, p) in self.use.items() if self._kind(t)[1] in ("crossing", "steps") for a, b in zip(p, p[1:])])
        cars = [(w, gm.Segments(list(zip(p, p[1:]))), bb.box(p)) for w, (t, p) in self.use.items() if self._kind(t)[0] in ("road", "service")]
        cidx = gm.Boxes([c[2] for c in cars], 60.0)
        placed = {}
        for w, (t, p) in sorted(self.use.items()):
            wd = self.width[w]
            if wd.get("apron") is None:
                continue
            step = TREE_STEP_M[wd["apron"]]
            total = sum(dist(a, b) for a, b in zip(p, p[1:]))
            if total < 2 * step:
                continue
            dots = bg.steps(p, step)
            for s, name in ((1.0, "left"), (-1.0, "right")):
                walk = wd["walk_" + name]
                edge = max(wd[name], self.driven.get(w, 0.0))
                if walk is None or walk > 16.0 or walk - SIDEWALK_HALF_M - edge < 0.9:
                    continue
                off = (edge + walk - SIDEWALK_HALF_M) / 2.0
                for i in range(1, len(dots) - 1):
                    n = bg.side(dots, i, 1)
                    q = (dots[i][1][0] + n[0] * s * off, dots[i][1][1] + n[1] * s * off)
                    if real.nearest(q, 6.0) or block.nearest(q, 3.5) or self.walls.nearest(q, 1.5) or self.in_building(q) or self.road.find(q) or self.inp.seam.nearest(q, 0.7):
                        continue
                    bad = False
                    for c in cidx.near(q[0] - 12, q[1] - 12, q[0] + 12, q[1] + 12):
                        v, seg, _ = cars[c]
                        got = seg.nearest(q, 12.0)
                        reach = max(self.width[v]["left"], self.width[v]["right"], self.driven.get(v, 0.0)) + (0.5 if v == w or self._kind(self.use[v][0])[0] != "road" else 3.0)
                        if got and got[0] < min(reach, off - 0.05 if v == w else 1e9):
                            bad = True
                    cell = (int(q[0] // 6), int(q[1] // 6))
                    if bad or any(dist(q, o) < 6.0 for x in (-1, 0, 1) for y in (-1, 0, 1) for o in placed.get((cell[0] + x, cell[1] + y), ())):
                        continue
                    placed.setdefault(cell, []).append(q)
                    put("tree", q, "invented", "")
        return sorted(out)


def inp_cross(seam, a, b):
    """선분 ab 가 주행면 가장자리와 만나는 자리들 (a 에서의 거리)."""
    n = dist(a, b)
    if n < 1e-6:
        return []
    u = ((b[0] - a[0]) / n, (b[1] - a[1]) / n)
    out = []
    for i in seam.idx.near(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])):
        k = bg.ray(a, u, *seam.segs[i])
        if k is not None and k < n:
            out.append(k)
    return out


def taper(line, left, right):
    a, b = line[0], line[1]
    d = dist(a, b)
    m = (a[0] + (b[0] - a[0]) * TAPER_M / d, a[1] + (b[1] - a[1]) * TAPER_M / d)
    return [a, m] + line[1:], [left[0]] + left, [right[0]] + right


def runs(flags):
    """1 이 이어지는 구간 [처음, 끝] (점 번호)."""
    out = []
    for i, f in enumerate(flags):
        if f and (not out or out[-1][1] != i - 1):
            out.append([i, i])
        elif f:
            out[-1][1] = i
    return out


def document(s):
    s.mesh()
    roads, crossings, controls, bans = s.lines()
    objects = s.objects()
    src = [bg.OUT, rs.SURFACE_OUT, NETWORK, bb.RAW, city_osm.RAW]
    head = {
        "format": FORMAT, "generator_version": GENERATOR_VERSION,
        "attribution": s.doc["attribution"], "license": s.doc["license"],
        "sources": [{"file": os.path.relpath(p, rs.ROOT).replace(os.sep, "/"), "sha256": bg.sha(p)} for p in src],
        "coordinate_system": s.doc["coordinate_system"], "tile_size_mm": bg.TILE_M * 1000,
        "kinds": KINDS, "ground_vertex_count": len(s.gp), "extra_vertex_count": len(s.extra), "triangle_count": sum(len(t) for k in s.out.values() for t in k.values()) // 3,
        "assumed_widths_m": {"lane": LANE_M, "parking_lane": PARK_LANE_M, "half": HALF_M, "lanes_default": LANES_DEFAULT},
        "border_pieces": s.borders, "border_pieces_dropped": s.dropped, "border_pieces_dropped_at": s.lost,
        "kind_basis": KIND_BASIS, "crossfall": crossfall_list(s, roads), "trees_on_assumed_road": trees_on_road(s, objects),
        "heights_note": "주행면 위가 아니면 땅 파일의 면에서 읽은 값이다. 그 땅은 USGS 3DEP 격자이고, 차도는 가로로 고르게 폈다. 격자 밖(partly_outside_grid)과 자료에 없는 다리(bridge_fill)는 어림이다 (roads[].height_source)",
        "omitted_ways": [list(o) for o in s.omit], "flush_bridges": s.flush,
        "tunnel_mouths": mouths(s),
    }
    compact = lambda o: json.dumps(o, ensure_ascii=False, separators=(",", ":"))
    rows = lambda name, v: '"%s":[\n%s\n]' % (name, ",\n".join(compact(x) for x in v))
    parts = [compact(head)[1:-1], '"extra_vertices_mm":' + compact([c for p in s.extra for c in p]),
             '"tiles":[\n' + ",\n".join('{"tile":%s,"filled":%s,"faces":{%s}}' % (compact(c), compact(s.filled.get(c, {})), ",".join('"%s":%s' % (KINDS[r], compact(t)) for r, t in sorted(k.items()))) for c, k in sorted(s.out.items())) + "\n]",
             rows("roads", roads), rows("crossings", crossings), rows("controls", controls), rows("turn_restrictions", bans), rows("objects", objects)]
    return "{" + ",\n".join(parts) + "}\n"


def face_tin(s):
    pts = list(s.gp) + list(s.extra)
    faces = [(KINDS[r], tuple(t[i:i + 3])) for k in s.out.values() for r, t in k.items() for i in range(0, len(t), 3)]
    return pts, faces, gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in pts], [t for _, t in faces], 10.0)


def crossfall_list(s, roads):
    """가로 기울기가 CROSS_LIMIT 를 넘는 구간. 까닭은 CROSS_EXCEPTIONS 에 사람이 적은 것만 붙는다."""
    s.faces = face_tin(s)
    bad = [x for x in cross_sections({"roads": roads}, *s.faces, s.inp) if x[0] > CROSS_LIMIT]
    rows = []
    for name, ways, why in CROSS_EXCEPTIONS:
        for w in ways:
            mine = [x for x in bad if x[3] == w]
            if mine:
                rows.append({"way": w, "place": name, "length_m": round(sum(x[7] for x in mine)), "length_over_20_m": round(sum(x[7] for x in mine if x[0] > 0.2)), "max": max(x[0] for x in mine),
                             "box_m": [math.floor(min(x[5] for x in mine)), math.floor(min(x[6] for x in mine)), math.ceil(max(x[5] for x in mine)), math.ceil(max(x[6] for x in mine))], "why": why})
    return {"limit": CROSS_LIMIT, "step_m": CROSS_STEP_M, "exceptions": rows}


def trees_on_road(s, objects):
    _, faces, tin = s.faces
    at = lambda o: tin.find((o[1] / 1000.0, o[2] / 1000.0))
    return [[o[1], o[2], o[4]] for o in objects if o[0] == "tree" and (lambda g: g and faces[g[0]][0] == "road")(at(o))]


def mouths(s):
    """터널 입구: PCH 가 끊기는 자리. 길이 여기서 끝나고 뒤의 땅이 벽처럼 선다."""
    out = []
    for w, end in ((13359975, 0), (37044302, -1)):
        p = s.city.ways[w][1]
        q, r = p[end], p[1 if end == 0 else -2]
        n = dist(q, r)
        z = s.height((q[0] + (r[0] - q[0]) / n, q[1] + (r[1] - q[1]) / n))
        out.append({"way": w, "x_mm": round(q[0] * 1000), "y_mm": round(q[1] * 1000), "up_mm": round(z * 1000), "into": [round((q[0] - r[0]) / n, 3), round((q[1] - r[1]) / n, 3)], "width_mm": round((s.width[w]["left"] + s.width[w]["right"]) * 1000)})
    return out


def generate():
    s = Streets()
    return document(s), s


def unpack(doc, ground):
    """파일 → (점 mm, [(종류, 삼각형)])."""
    v = ground["vertices_mm"] + doc["extra_vertices_mm"]
    pts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
    return pts, [(k, tuple(f[i:i + 3])) for t in doc["tiles"] for k, f in t["faces"].items() for i in range(0, len(f), 3)]


def measure(doc, ground, inp):
    """파일만 보고 통과 기준을 잰다."""
    pts, faces = unpack(doc, ground)
    v = ground["vertices_mm"]
    gpts = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
    gtris = [tuple(t["triangles"][i:i + 3]) for t in ground["tiles"] for i in range(0, len(t["triangles"]), 3)]
    here = {s["file"]: s["sha256"] for s in doc["sources"]}
    m = {"vertices": len(pts), "triangles": len(faces), "stale_sources": [f for f, h in here.items() if bg.sha(os.path.join(rs.ROOT, f)) != h]}

    # 1) 한 겹: 변마다 양쪽에 하나씩, 열린 변은 땅의 열린 변뿐, 넓이의 합 = 땅의 넓이, 삼각형의 가운데가 다른 삼각형 안에 들지 않는다
    use = {}
    for _, t in faces:
        for k in range(3):
            e = (t[k], t[(k + 1) % 3])
            use[e] = use.get(e, 0) + 1
    guse = {(t[k], t[(k + 1) % 3]) for t in gtris for k in range(3)}
    rim = [(a, b) for a, b in guse if (b, a) not in guse]
    back = {r: i for i, r in enumerate(ground["seam_surface_vertex"])}
    seam = {(back[b], back[a]) for a, b in inp.seam_edges}
    m["edges_used_twice_same_way"] = sum(n > 1 for n in use.values())
    m["seam_edges_without_face"] = sum(e not in use for e in seam)
    outer = gm.Segments([(gpts[a][:2], gpts[b][:2]) for a, b in rim if (a, b) not in seam], 50000.0)
    m["open_edges_inside"], on_rim = 0, 0
    cross = lambda x, a, b: x[a][0] * x[b][1] - x[b][0] * x[a][1]
    for a, b in use:
        if (b, a) not in use and (a, b) not in seam:
            q = ((pts[a][0] + pts[b][0]) / 2, (pts[a][1] + pts[b][1]) / 2)
            if outer.nearest(q, 2.0):       # mm
                on_rim += cross(pts, a, b)
            else:
                m["open_edges_inside"] += 1
    twice = [gm.orient(*(pts[i] for i in t)) for _, t in faces]
    m["flipped_or_flat"] = sum(a <= 0 for a in twice)
    m["area_m2"] = round(sum(twice) / 2e6, 2)
    # 비스듬한 바깥 둘레(바다 끝)를 나누는 점은 mm 로 반올림되어 선에서 1 mm 안쪽으로 벗어난다. 그 위의 변만으로 잰 넓이를 따로 내어 뺀다 (안쪽 구멍의 둘레는 넣지 않으므로 구멍은 그대로 남는다)
    m["rim_rounding_m2"] = round((on_rim - sum(cross(gpts, a, b) for a, b in rim if (a, b) not in seam)) / 2e6, 4)
    m["area_minus_ground_m2"] = round((sum(twice) - sum(gm.orient(*(gpts[i] for i in t)) for t in gtris)) / 2e6, 4)
    xy = [(p[0] / 1000.0, p[1] / 1000.0) for p in pts]
    tin = gm.Tin(xy, [t for _, t in faces], 10.0)
    m["centers_in_two_faces"] = 0
    for n, (_, t) in enumerate(faces):
        q = tuple(sum(pts[i][k] for i in t) / 3.0 for k in (0, 1))
        w = (q[0] / 1000.0, q[1] / 1000.0)
        for o in tin.idx.near(*w, *w):
            if o != n:
                a, b, c = (pts[i] for i in faces[o][1])
                if gm.orient(a, b, q) > 0 and gm.orient(b, c, q) > 0 and gm.orient(c, a, q) > 0:
                    m["centers_in_two_faces"] += 1

    # 2) 주행면을 덮는 면
    over = 0.0
    for t in inp.road_tris:
        q = [(inp.road_mm[i][0] / 1000.0, inp.road_mm[i][1] / 1000.0) for i in t]
        q = q if bb.area2(q) > 0 else q[::-1]
        for n in tin.idx.near(*bb.box(q)):
            piece = bb.clip([xy[i] for i in faces[n][1]], q)
            if piece:
                over += abs(bb.area2(piece)) / 2.0
    m["road_covered_m2"] = over

    # 3) 땅과의 높이 차이: 점과 삼각형의 가운데
    gtin = gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in gpts], gtris)
    worst, lost = {"way": 0.0, "all": 0.0}, 0
    for k, t in faces:
        for w in ((0.998, 0.001, 0.001), (0.001, 0.998, 0.001), (0.001, 0.001, 0.998), (1 / 3, 1 / 3, 1 / 3)):
            q = [sum(pts[i][c] * a for i, a in zip(t, w)) / 1000.0 for c in range(3)]
            at = gtin.find(q)
            if at is None:
                lost += 1
                continue
            d = abs(q[2] * 1000.0 - sum(gpts[i][2] * a for i, a in zip(gtris[at[0]], at[1])))
            worst["all"] = max(worst["all"], d)
            if k in WAY_KINDS:
                worst["way"] = max(worst["way"], d)
    m["height_off_ground_mm"] = {k: round(x, 2) for k, x in worst.items()}
    m["samples_without_ground"] = lost

    # 4) 종류별 넓이와 건물 겹침
    area, hit, homes, by = {}, {}, {}, {}
    for (k, t), a in zip(faces, twice):
        area[k] = area.get(k, 0.0) + a / 2e6
    for b in inp.buildings:
        if b["deck"]:
            continue
        for n in tin.idx.near(*bb.box(b["rings"][0])):
            k, t = faces[n]
            if k not in WAY_KINDS:
                continue
            q = [xy[i] for i in t]
            a = 0.0
            for i, r in enumerate(b["rings"]):
                piece = bb.clip(r, q)
                a += (-1 if i else 1) * abs(bb.area2(piece)) / 2.0 if piece else 0.0
            if a > 0.0:
                hit[k] = hit.get(k, 0.0) + a
                by[b["id"], k] = by.get((b["id"], k), 0.0) + a
    for (b, k), a in by.items():
        if a > 1.0:
            homes[k] = homes.get(k, 0) + 1
    m["area_by_kind_m2"] = {k: round(area.get(k, 0.0)) for k in doc["kinds"]}
    m["overlap_with_buildings_m2"] = {k: round(x) for k, x in sorted(hit.items())}
    m["buildings_overlapped_over_1m2"] = dict(sorted(homes.items()))
    m["most_overlapped"] = [[b, k, round(a)] for (b, k), a in sorted(by.items(), key=lambda x: (-x[1], x[0]))[:12]]

    # 5) 길의 기울기: 주행면 밖의 차도를 10 m 이상 떨어진 점으로
    steep = []
    for r in doc["roads"]:
        p = [r["points_mm"][i:i + 3] for i in range(0, len(r["points_mm"]), 3)]
        for i in range(len(p)):
            j = next((j for j in range(i + 1, len(p)) if dist(p[i], p[j]) >= 10000.0), None)
            if j and r["kind"] == "road" and not any(a <= i and j <= b for a, b in r["on_surface"]):
                steep.append((round(abs(p[j][2] - p[i][2]) / dist(p[i], p[j]), 3), r["id"], r["name"], round(p[i][0] / 1000), round(p[i][1] / 1000)))
    steep.sort(reverse=True)
    m["road_grade"] = {"samples": len(steep), "over_0.10": sum(x[0] > 0.10 for x in steep), "over_0.15": sum(x[0] > 0.15 for x in steep), "over_0.20": sum(x[0] > 0.20 for x in steep)}
    seen = set()
    m["steepest_roads"] = [x for x in steep if not (x[1] in seen or seen.add(x[1]))][:12]
    # 차도 폭 전체의 가로 기울기와, 2 m 간격으로 잰 길을 따른 기울기
    cross = cross_sections(doc, pts, faces, tin, inp)
    metres = lambda i, over: round(sum(x[7] for x in cross if x[i] > over))
    m["crossfall"] = {"measured_m": round(sum(x[7] for x in cross)), "m_over_0.12": metres(0, 0.12), "m_over_0.20": metres(0, 0.20), "m_over_0.30": metres(0, 0.30), "edge_to_center_m_over_0.20": metres(1, 0.20), "max": max(cross)[:1] + max(cross)[3:7]}
    m["grade_every_2m"] = {"m_over_0.12": metres(2, 0.12), "m_over_0.20": metres(2, 0.20), "max": (lambda x: [x[2]] + list(x[3:7]))(max(cross, key=lambda x: x[2]))}
    allowed = {e["way"]: e for e in doc["crossfall"]["exceptions"]}
    m["crossfall_exceptions"] = [[e["way"], e["place"], e["length_m"], e["max"]] for e in allowed.values()]
    m["crossfall_not_listed"] = []
    for x in cross:
        e = allowed.get(x[3])
        if x[0] > CROSS_LIMIT and not (e and e["why"] and x[0] <= e["max"] + 0.005 and e["box_m"][0] <= x[5] <= e["box_m"][2] and e["box_m"][1] <= x[6] <= e["box_m"][3]):
            m["crossfall_not_listed"].append([x[0], x[3], x[4], x[5], x[6]])
    m["crossfall_not_listed"].sort(reverse=True)
    trees = [[o[1], o[2], o[4]] for o in doc["objects"] if o[0] == "tree" and (lambda g: g and faces[g[0]][0] == "road")(tin.find((o[1] / 1000.0, o[2] / 1000.0)))]
    m["trees_on_road"], m["trees_on_road_not_listed"] = len(trees), len([t for t in trees if t not in doc["trees_on_assumed_road"]])
    # 6) 물건
    kinds = {}
    for o in doc["objects"]:
        kinds[o[0] + "/" + o[4]] = kinds.get(o[0] + "/" + o[4], 0) + 1
    m["objects"] = kinds
    m["border_dropped_m"] = {"total": round(sum(x[2] for x in doc["border_pieces_dropped_at"]) / 1000.0, 2), "longest": max(((x[2] / 1000.0, x[0] // 1000, x[1] // 1000) for x in doc["border_pieces_dropped_at"]), default=(0.0, 0, 0)), "unrecorded": doc["border_pieces_dropped"] - len(doc["border_pieces_dropped_at"])}
    m["border_pieces_dropped"] = "%d / %d" % (doc["border_pieces_dropped"], doc["border_pieces"])
    m["thin_under_5mm"] = sum(a / max(dist(pts[t[k]], pts[t[(k + 1) % 3]]) for k in range(3)) < 5.0 for a, (_, t) in zip(twice, faces))
    return m


def cross_sections(doc, pts, faces, tin, inp):
    """차도를 따라 CROSS_STEP_M 마다, 차도 폭 전체를 1 m 이하 간격으로 가로질러 잰다. 주행면 위는 주행면의 높이를 쓴다 (주행면끼리의 구간은 우리가 만든 것이 아니라 뺀다).

    돌려주는 것: [(이웃한 두 점 사이의 가장 큰 기울기, 가운데와 차도 끝 사이의 기울기, 길을 따른 기울기, way, 이름, x, y, 표본이 맡은 길이)]
    """
    road = gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in inp.road_mm], inp.road_tris)

    def at(p):
        got = road.find(p)
        if got:
            return sum(inp.road_mm[i][2] * w for i, w in zip(inp.road_tris[got[0]], got[1])) / 1000.0, "surface"
        got = tin.find(p)
        if got is None:
            return None
        kind, t = faces[got[0]]
        return sum(pts[i][2] * w for i, w in zip(t, got[1])) / 1000.0, kind
    out = []
    for r in doc["roads"]:
        if r["kind"] != "road":
            continue
        line = [(r["points_mm"][i] / 1000.0, r["points_mm"][i + 1] / 1000.0) for i in range(0, len(r["points_mm"]), 3)]
        total = sum(dist(a, b) for a, b in zip(line, line[1:]))
        count = max(1, math.ceil(total / CROSS_STEP_M))
        step, left, right = total / count, r["left_mm"] / 1000.0 - 0.1, r["right_mm"] / 1000.0 - 0.1
        n = math.ceil(left + right)
        offs = sorted([-right + (left + right) * k / n for k in range(n + 1)] + [0.0])
        k, done, last = 0, 0.0, None
        for i in range(count):
            s = (i + 0.5) * step
            while k < len(line) - 2 and done + dist(line[k], line[k + 1]) < s:
                done += dist(line[k], line[k + 1])
                k += 1
            a, b = line[k], line[k + 1]
            d = dist(a, b)
            u = ((b[0] - a[0]) / d, (b[1] - a[1]) / d)
            c = (a[0] + u[0] * (s - done), a[1] + u[1] * (s - done))
            row = [(o, at((c[0] - u[1] * o, c[1] + u[0] * o))) for o in offs]
            mid = at(c)
            if mid is None:
                last = None
                continue
            row = [(o, q if q and q[1] in ("road", "surface") else None) for o, q in row]
            pairs = [(abs(q[0] - p[0]) / (o - w)) for (w, p), (o, q) in zip(row, row[1:]) if p and q and not p[1] == q[1] == "surface" and o - w > 0.2]
            ends = [abs(q[0] - mid[0]) / abs(o) for o, q in (row[0], row[-1]) if q and abs(o) > 0.5 and not q[1] == mid[1] == "surface"]
            along = abs(mid[0] - last) / step if last is not None and mid[1] != "surface" else 0.0
            last = mid[0]
            if pairs:
                out.append((round(max(pairs), 3), round(max(ends, default=0.0), 3), round(along, 3), r["id"], r["name"], round(c[0], 1), round(c[1], 1), step))
    return out


def failures(m):
    out = ["%s = %s" % (k, m[k]) for k in ("stale_sources", "edges_used_twice_same_way", "seam_edges_without_face", "open_edges_inside", "flipped_or_flat", "centers_in_two_faces", "samples_without_ground") if m[k]]
    if abs(m["area_minus_ground_m2"] - m["rim_rounding_m2"]) > 0.01:
        out.append("넓이의 합이 땅과 %.4f m² 다르다" % m["area_minus_ground_m2"])
    if m["road_covered_m2"] > 1e-3:
        out.append("주행면을 덮는 면 %.4f m²" % m["road_covered_m2"])
    if m["height_off_ground_mm"]["way"] > 20.0:
        out.append("땅에서 %.1f mm 뜨거나 묻힌 길" % m["height_off_ground_mm"]["way"])
    if m["crossfall_not_listed"]:
        out.append("예외 목록에 없는 차도의 가로 기울기 %d%% 초과 %d곳, 가장 큰 것 %s" % (CROSS_LIMIT * 100, len(m["crossfall_not_listed"]), m["crossfall_not_listed"][0]))
    if m["trees_on_road_not_listed"]:
        out.append("차도 위의 나무 %d그루가 목록에 없다" % m["trees_on_road_not_listed"])
    if m["border_dropped_m"]["unrecorded"] or m["border_dropped_m"]["total"] > BORDER_LOST_M[0] or m["border_dropped_m"]["longest"][0] > BORDER_LOST_M[1]:
        out.append("못 넣은 경계선 %s" % m["border_dropped_m"])
    return out


LOOPS = [       # 후보: (이름, 차례로 지나는 거리)
    ("1 다운타운 한 바퀴", ["Ocean Avenue", "Wilshire Boulevard", "Lincoln Boulevard", "Santa Monica Boulevard"]),
    ("2 Colorado 까지", ["Ocean Avenue", "Wilshire Boulevard", "Lincoln Boulevard", "Colorado Avenue"]),
    ("북쪽까지", ["Ocean Avenue", "Montana Avenue", "Lincoln Boulevard", "Santa Monica Boulevard"]),
    ("남쪽", ["Ocean Avenue", "Colorado Avenue", "4th Street", "Pico Boulevard"]),
]


def survey(inp=None):
    """달릴 수 있는 길을 넓힐 때의 숫자. 높이는 격자에서만 가져오고 요청하지 않는다. 주행면은 바꾸지 않는다.

    지금 도로망의 조건을 그대로 쓴다: 다리·터널·layer·통행 불가는 빼고, 10 m 마다의 높이를 3점 평균하고, 15% 를 넘으면 의심으로 본다.
    """
    import heapq
    import build_roads as br
    import build_road_network as net
    inp = inp or bg.Inputs()
    grid, city = inp.grid, inp.city
    with open(NETWORK, encoding="utf-8") as f:
        have = json.load(f)["edges"]
    driven = {(e["osm_way_id"], n) for e in have for n in (e["from"], e["to"])}
    have_nodes = {int(n) for _, n in driven if str(n).isdigit()}
    group = lambda h: "arterial" if h in ("primary", "secondary", "tertiary", "secondary_link", "tertiary_link") else "local" if h in ("residential", "unclassified") else "alley" if h == "service" else "trunk" if h in ("trunk", "trunk_link") else "motorway" if h in MOTORWAY else None
    uses, edges, out = {}, [], {}
    ways = {w: x for w, x in sorted(city.ways.items()) if group(x[0].get("highway")) and not (x[0]["highway"] == "service" and x[0].get("service") != "alley")}
    for t, p, ids in ways.values():
        for n in ids:
            uses[n] = uses.get(n, 0) + 1
    for w, (t, p, ids) in ways.items():
        g, cuts = group(t["highway"]), [0] + [i for i in range(1, len(ids) - 1) if uses[ids[i]] > 1] + [len(ids) - 1]
        row = out.setdefault(g, {"km_in_grid": 0.0, "km_blocked_bridge_tunnel_layer_access": 0.0, "km_usable": 0.0, "km_over_15_percent": 0.0, "km_partly_outside_grid": 0.0})
        for a, b in zip(cuts, cuts[1:]):
            dots = bg.steps(p[a:b + 1], br.SAMPLE_SPACING_M)
            length = dots[-1][0]
            z = [grid.ortho(q) for _, q in dots]
            if length < net.MIN_EDGE_M or all(v is None for v in z):
                continue
            if None in z:
                row["km_partly_outside_grid"] += length
                continue
            row["km_in_grid"] += length
            if net.excluded_reason(t):
                row["km_blocked_bridge_tunnel_layer_access"] += length
                continue
            m = [z[0]] + [sum(z[i - 1:i + 2]) / 3.0 for i in range(1, len(z) - 1)] + [z[-1]]
            grade = max(abs(v - u) / max(d[0] - c[0], 0.1) for u, v, c, d in zip(m, m[1:], dots, dots[1:]))
            if grade > br.MAX_CROSS_GRADE:
                row["km_over_15_percent"] += length
                continue
            row["km_usable"] += length
            edges.append((ids[a], ids[b], length, grade, w, t.get("name", ""), g))
    # Ocean Ave(지금의 도로망)와 끊기지 않고 이어지는 만큼
    for label, gs in (("arterial", ("arterial",)), ("arterial_local", ("arterial", "local")), ("arterial_local_alley", ("arterial", "local", "alley"))):
        link, got, stack = {}, set(have_nodes), list(have_nodes)
        for e in edges:
            if e[6] in gs:
                link.setdefault(e[0], []).append(e[1])
                link.setdefault(e[1], []).append(e[0])
        while stack:
            for n in link.get(stack.pop(), ()):
                if n not in got:
                    got.add(n)
                    stack.append(n)
        out["km_connected_to_present_network " + label] = round(sum(e[2] for e in edges if e[6] in gs and e[0] in got) / 1000, 1)
    out["km_present_network"] = round(sum(e["length_m"] for e in have) / 1000, 1)
    # 한 바퀴의 후보. 일방통행을 지키며 두 방향을 따로 본다 (회전 금지는 보지 않는다)
    link, at = {}, {}
    for w, (t, p, ids) in ways.items():
        at.update(zip(ids, p))
    for e in edges:
        t = ways[e[4]][0]
        if t.get("oneway") != "-1":
            link.setdefault(e[0], []).append((e[1], e))
        if not net.is_oneway(t) or t.get("oneway") == "-1":
            link.setdefault(e[1], []).append((e[0], e))
    names_at = {}
    for a, row in link.items():
        for b, e in row:
            names_at.setdefault(a, set()).add(e[5])
            names_at.setdefault(b, set()).add(e[5])
    road = gm.Tin([(q[0] / 1000.0, q[1] / 1000.0) for q in inp.road_mm], inp.road_tris)

    def on_road(e):
        """이 구간에서 지금의 주행면 위에 있는 길이."""
        t, p, ids = ways[e[4]]
        a = ids.index(e[0])
        dots = [q for _, q in bg.steps(p[a:ids.index(e[1], a + 1) + 1], 2.0)]
        return e[2] * sum(road.find(q) is not None for q in dots) / len(dots)

    def ring(names):
        """거리를 차례로 지나 제자리로 오는 가장 짧은 길."""
        best = None
        for start in sorted(n for n, x in names_at.items() if {names[0], names[-1]} <= x):
            heap, seen = [(0.0, start, 0, ())], set()
            while heap:
                d, n, stage, path = heapq.heappop(heap)
                if (n, stage) in seen or best and d >= best[0]:
                    continue
                seen.add((n, stage))
                if n == start and stage == len(names) - 1 and path:
                    best = (d, path)
                    break
                if stage + 1 < len(names) and names[stage + 1] in names_at.get(n, ()):
                    heapq.heappush(heap, (d, n, stage + 1, path))
                for b, e in link.get(n, ()):
                    if e[5] == names[stage]:
                        heapq.heappush(heap, (d + e[2], b, stage, path + (e,)))
        return best
    out["loops"] = []
    for label, names in LOOPS:
        row = {"loop": label, "streets": names}
        for way, order in (("as_listed", names), ("reversed", names[::-1])):
            got = ring(order)
            row[way] = got and {"km": round(got[0] / 1000, 2), "km_already_drivable": round(sum(on_road(e) for e in got[1]) / 1000, 2), "max_grade": round(max(e[3] for e in got[1]), 3),
                                "km_on_oneway": round(sum(e[2] for e in got[1] if net.is_oneway(ways[e[4]][0])) / 1000, 2)}
        out["loops"].append(row)
    for k, v in out.items():
        if isinstance(v, dict):
            out[k] = {a: round(x / 1000, 1) for a, x in v.items()}
    return out


def main():
    ap = argparse.ArgumentParser(description="주행면 밖의 길·물가·공원 (오프라인)")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--report", action="store_true")
    ap.add_argument("--survey", action="store_true")
    ap.add_argument("--figures", metavar="폴더")
    ap.add_argument("--out", default=OUT)
    args = ap.parse_args()
    if args.survey:
        for k, v in survey().items():
            print("%s: %s" % (k, json.dumps(v, ensure_ascii=False)))
        return
    if args.report or args.figures:
        with open(args.out, encoding="utf-8") as f:
            doc = json.load(f)
        with open(bg.OUT, encoding="utf-8") as f:
            ground = json.load(f)
        inp = bg.Inputs()
        if args.figures:
            import street_figures
            print("\n".join(street_figures.draw(doc, Streets(inp, ground), args.figures)))
        if args.report:
            m = measure(doc, ground, inp)
            for k, v in m.items():
                print("%s: %s" % (k, json.dumps(v, ensure_ascii=False)))
            bad = failures(m)
            print("판정: " + ("통과" if not bad else "실패 — " + "; ".join(bad)))
            sys.exit(1 if bad else 0)
        return
    text, s = generate()
    print("길 %d (뺀 것 %d), 경계선 %d (못 넣은 것 %d), 더한 점 %d, 삼각형 %d" % (len(s.use), len(s.omit), s.borders, s.dropped, len(s.extra), sum(len(t) for k in s.out.values() for t in k.values()) // 3))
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
