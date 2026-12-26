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
  4) Ocean Ave 서쪽의 절벽과 그 둘레의 길(PCH, California Incline, Moomat Ahiko Way)은 자리만 OSM 에 있고 높이가 없다. 양 끝의 아는 높이를 이은 띠로 넣는다 (shore()).
  5) 해안선(OSM)은 정표고 0 m 다. 그 바깥 SEA_OUT_M 에서 땅이 끝난다. 부두와 그 다리는 땅이 아니라 따로 적는다.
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
import city_osm  # noqa: E402
import ground_mesh as gm  # noqa: E402
import road_surface as rs  # noqa: E402

FORMAT = "worlddrive-ground-v1"
GENERATOR_VERSION = 3
OUT = os.path.join(rs.ROOT, "Content", "WorldData", "Ground", "santa_monica_ground.json")
CACHES = [os.path.join(rs.ROOT, "Data", "Roads", n) for n in ("usgs_3dep_elevation_cache.json", "usgs_3dep_elevation_cache_downtown.json")]
BBOX = [34.0034, -118.5152, 34.0284, -118.4871]   # 건물 원본의 범위
ORTHO_TO_UP_M = -35.756 - rs.ORIGIN_LLH[2]        # 정표고(NAVD88) → 원점의 up. build_roads.py 의 지오이드고와 같은 값
EARTH_R_M = 6371000.0
R2 = math.sqrt(0.5)
TILE_M = 200
ROAD_REACH_M = 250.0       # 길 가장자리에서 이만큼은 반드시 땅이 있다 (WD-075: 185 km/h 로 벗어난 차가 끝에 닿지 않는 폭)
BUILDING_REACH_M = 50.0
SEAM_GAP_M = 4.0           # 길 가장자리에서 이보다 가까운 안쪽 점은 두지 않는다
SEAM_SLOPE = 0.15          # 이음에서 SEAM_FLAT_M 까지 땅의 기울기 한도 (8.5°). WD-075 의 실제 차량: 꺾임 13.2° 는 통과, 16.0° 는 땅→도로 20 km/h 에서 기준을 넘음
SEAM_FLAT_M = 12.0
SEAM_SLOPE_FAR = 0.5       # 그 다음 SEAM_END_M 까지. 그 밖은 막지 않는다 (절벽)
SEAM_END_M = 30.0
PAD_M = 2.5                # 건물의 외곽선이 지나는 삼각형의 점은 그 건물의 땅 높이에서 이만큼 안
PIN_SLIP_M = 0.3           # 정해 둔 높이가 제한에 밀려도 되는 한도. 이음 SEAM_FLAT_M 안에서는 길이 이긴다
LIMIT_M = 3.0              # 통과 기준: 기단이 드러나거나 묻히는 한도
BUILDING_PULL = 10.0       # 건물 한 채가 막을 당기는 세기 (막의 변 무게는 약 1.2). 교차 검증에서 1·3·10 가운데 10 이 가장 나았다
DEM_PULL = 10.0
SUSPECT_M = 3.0            # screen() 1)
TOWER_M2, TOWER_COAST_M = 60.0, 60.0   # screen() 3)
CLIFF_SLOPE = 0.7          # screen() 2)
# 절벽 둘레의 길 (OSM way, 음수는 거꾸로). 자리만 쓴다 — 높이는 OSM 에 없다
PCH = [1033720993, 1033720994, 1033720995, 1033720996, 1033720997, 1033720998, 148252636, -1025128677, -1033721001, -406492669, -1033721002, -72951366, -13359975]   # 북서 → 남동, 육지 쪽 차도
PCH_SEA = [1033721000, 716996402, 72951356, 72951379, 707863879, 37044302]   # 바다 쪽 차도
PCH_SPLIT = 1025128677     # 여기부터 두 차도로 갈라진다
INCLINE = [1290364467, 1317546300, 23008980]                    # California Incline, 아래 → 위
INCLINE_PATH = [1303375811, 721068248]                          # 그 옆의 자전거·보행 길
MOOMAT = [[-709496375, -1272526723, -13374902], [13276697, 709496376]]   # Moomat Ahiko Way 의 두 차도, 아래 → 위
TOP_PATH = 32920934        # Palisades Park 의 절벽 끝을 따라가는 길 (Incline 남쪽)
PARK = "r6649262"
PIER = "w22728853"
PIER_BRIDGE = [-443668574, -196182506]     # Ocean Ave → 부두, 위 → 아래
CREST_BACK_M = 3.0         # 절벽 끝은 그 길에서 이만큼 바다 쪽 (어림)
PARK_IS_CREST_M = 40.0     # 공원 경계가 PCH 에서 이보다 멀면 절벽 끝으로 본다. 가까운 곳(Incline 남쪽)의 경계는 절벽 아래의 땅 경계다
CREST_SLOPE = 2.0          # 절벽 면의 가장 가파른 기울기 (63°)
RAMP_HALF_M = 4.5          # Moomat 한 쪽 차도의 절반 (2차로 + 갓길)
MOOMAT_BESIDE_M = 8.6      # Moomat 의 두 차도가 이보다 가까우면 한 포장이다 (잰 간격 8.2~8.3 m)
WALL_FROM_M = 9.0          # 두 중심선이 이만큼 벌어지면 PCH 와 Moomat 이 옹벽으로 갈라져 높이가 달라진다 (잰 간격 9.0~9.2 m 가 80 m 이어진다)
MOUTH_CLEAR_M = 5.5        # McClure 터널 입구 위를 지나는 Moomat 의 노면과 PCH 노면의 차이 (어림: 통과 높이 4.5 m + 바닥판)
BRIDGE_CLEAR_M = 5.0       # 부두 다리의 노면에서 아래 Moomat 노면까지 (어림: 통과 높이 4.5 m + 바닥판)
BRIDGE_TOP_GRADE = 0.04    # 부두 다리가 Moomat 을 건널 때까지의 경사 (어림)
SEA_OUT_M = 30.0           # 해안선에서 이만큼 바깥까지 땅이 있다 (물 아래)
SEA_DEPTH_M = 1.5          # 그 끝의 깊이 (어림)
COAST_REACH_M = 450.0      # 해안선에서 육지 쪽으로 이만큼은 빈 칸을 두지 않는다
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
        self.city = city_osm.City()
        self.pier = self.city.area(PIER)[2][0]
        coast = {}
        for t, p, _ in self.city.ways.values():
            if t.get("natural") == "coastline":
                for q in p:
                    coast[(q[1] - q[0]) * R2] = (q[0] + q[1]) * R2
        self.coast = sorted(coast.items())
        for b in self.buildings:
            b["deck"] = bb.inside(b["c"], self.pier)
        self.seam_xyz = [tuple(tuple(c / 1000.0 for c in self.road_mm[i]) for i in e) for e in self.seam_edges]
        self.seam = gm.Segments([(a[:2], b[:2]) for a, b in self.seam_xyz])

    def inland_of_coast(self, p):
        """해안선에서 육지 쪽으로의 거리 (북동 방향, m). 바다면 음수."""
        u, w, c = (p[1] - p[0]) * R2, (p[0] + p[1]) * R2, self.coast
        k = 1
        while k < len(c) - 1 and c[k][0] < u:
            k += 1
        (u0, w0), (u1, w1) = c[k - 1], c[k]
        return w - (w0 + (w1 - w0) * (u - u0) / (u1 - u0))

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
    3) 물가의 작은 건물(인명구조 망루): 다리 위에 선 것이라 ele - height 가 모래의 높이가 아니다.
    """
    with open(bb.RAW, encoding="utf-8") as f:
        tags = {("w" if e["type"] == "way" else "r") + str(e["id"]): e.get("tags", {}) for e in json.load(f)["elements"]}
    have = [b for b in inp.buildings if b["g"] is not None and not b["deck"]]
    out = {}
    for b in have:
        d, a2 = inp.inland_of_coast(b["c"]), abs(bb.area2(b["rings"][0]))
        if d < TOWER_COAST_M and a2 < 2 * TOWER_M2:
            out[b["id"]] = "해안선에서 %.0f m 의 %.0f m² 짜리 건물(인명구조 망루로 보임): 다리 위에 선 것이라 자료의 땅 높이(%.1f m)가 모래의 높이가 아니다" % (d, a2 / 2, b["g"])
            continue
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


def steps(path, gap):
    """선을 따라 gap 마다의 (거리, 점). 양 끝을 포함한다."""
    total = sum(dist(a, b) for a, b in zip(path, path[1:]))
    n = max(1, round(total / gap))
    want, out, s, k = [total * i / n for i in range(n + 1)], [], 0.0, 0
    for a, b in zip(path, path[1:]):
        d = dist(a, b)
        while k <= n and (want[k] <= s + d or k == n and b is path[-1]):
            t = min(1.0, (want[k] - s) / d) if d else 0.0
            out.append((want[k], (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)))
            k += 1
        s += d
    return out


def side(dots, i, reach=2):
    """i 번째 점에서 진행 방향의 왼쪽 단위 벡터. 앞뒤 reach 개로 고르게."""
    a, b = dots[max(0, i - reach)][1], dots[min(len(dots) - 1, i + reach)][1]
    n = dist(a, b)
    return -(b[1] - a[1]) / n, (b[0] - a[0]) / n


def orthometric(p, h):
    return h + ORTHO_TO_UP_M - (p[0] * p[0] + p[1] * p[1]) / (2 * EARTH_R_M)


class Shore:
    """절벽·절벽 둘레의 길·물가. lines = [(종류, [(x, y, z) 또는 None(끊김)])] 가 높이를 정해 두는 점이다.

    실제인 것: 길·공원·해안선의 자리(OSM), 절벽 아래 집들의 땅 높이, 위쪽 길 가장자리의 높이, 해안선이 정표고 0 m 라는 것.
    어림: 길이 양 끝의 아는 높이 사이를 고르게 오르내린다는 것(부두 다리를 지나는 Moomat 은 통과 높이로 한 점 더), 절벽 면이 아래·위 선 사이의 평면이라는 것, 물 아래의 깊이.
    """

    def __init__(self, inp, bad):
        self.inp, city = inp, inp.city
        self.low = [b for b in inp.buildings if b["g"] is not None and b["g"] < -10.0 and not b["deck"] and b["id"] not in bad]
        self.strips = []        # (종류, 중심선 Segments, [(x, y, z)], 왼쪽 폭, 오른쪽 폭)
        self.lines = []
        self._pier()
        self._pch()
        self._ramps()
        self._crest()

    def _pier(self):
        inp = self.inp
        g = sorted(b["g"] for b in inp.buildings if b["deck"] and b["g"] is not None and b["g"] > -20.0)
        self.deck = g[len(g) // 2]
        self.deck_from = g
        path = inp.city.path(PIER_BRIDGE)
        a, b = min(((a, b) for a, b in inp.seam_xyz), key=lambda e: dist(((e[0][0] + e[1][0]) / 2, (e[0][1] + e[1][1]) / 2), path[0]))
        self.bridge_seam = (a, b)
        path = [((a[0] + b[0]) / 2, (a[1] + b[1]) / 2)] + path[1:]
        dots = steps(path, 5.0)
        # Moomat 을 건너는 자리
        over = gm.Segments([s for ids in MOOMAT for s in zip(inp.city.path(ids), inp.city.path(ids)[1:])])
        cross = [s for s, p in dots if over.nearest(p, 6.0)]
        self.bridge_cross = (min(cross), max(cross))
        top, end = (a[2] + b[2]) / 2, dots[-1][0]
        flat = max(cross) + 5.0
        z = lambda s: top - BRIDGE_TOP_GRADE * s if s <= flat else top - BRIDGE_TOP_GRADE * flat + (self.deck - top + BRIDGE_TOP_GRADE * flat) * (s - flat) / (end - flat)
        self.bridge = [(p[0], p[1], z(s)) for s, p in dots]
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

    def _strip(self, kind, dots, z, left, right, avoid=lambda q: False):
        """길을 가로질러 평평한 띠. 먼저 놓은 띠와 겹치는 점, 주행면에 너무 가까운 점은 놓지 않는다."""
        ends = ([], [])
        rows = [ends[0], [], [], ends[1]]
        for i, (s, p) in enumerate(dots):
            nx, ny = side(dots, i)
            for row, o in zip(rows, (left(i), 0.0, -right(i) / 2.0 if right(i) > 10.0 else None, -right(i))):
                q = None if o is None else (p[0] + nx * o, p[1] + ny * o, z[i])
                if q and (avoid(q) or self.on_strip(q, 0.4) or self.inp.seam.nearest(q[:2], SEAM_GAP_M)):
                    q = None
                row.append(q)
        for k, row in enumerate(rows):
            if k in (0, 3):
                self.lines.append((kind, row))
            else:
                for q in row:
                    self.lines.append((kind, [q]))
        self.strips.append((kind, gm.Segments([(a[1], b[1]) for a, b in zip(dots, dots[1:])]), z, max(left(i) for i in range(len(dots))), max(right(i) for i in range(len(dots))), left, right, dots))

    def on_strip(self, p, more):
        for _, line, _, l, r, left, right, dots in self.strips:
            got = line.nearest(p[:2], max(l, r) + more)
            if got:
                if (got[1] == 0 and got[2] == 0.0 or got[1] == len(line.segs) - 1 and got[2] == 1.0) and got[0] > more:
                    continue                # 띠의 끝 너머
                a, b = line.segs[got[1]]
                over = gm.orient(a, b, p) > 0
                half = left if over else right
                if got[0] < min(half(got[1]), half(got[1] + 1)) + more:
                    return True
        return False

    def _pch(self):
        city = self.inp.city
        path = city.path(PCH)
        n, m = dist(path[-2], path[-1]), dist(path[0], path[1])     # 터널 입구에서 바다 쪽 차도가 조금 더 가므로, 자료의 북서쪽 끝에서는 길의 끝까지 평평하게 띠를 10 m 늘린다
        dots = steps([tuple(path[0][c] + (path[0][c] - path[1][c]) * 10.0 / m for c in (0, 1))] + path + [tuple(path[-1][c] + (path[-1][c] - path[-2][c]) * 10.0 / n for c in (0, 1))], 10.0)
        sea = city.path(PCH_SEA)
        sea = gm.Segments(list(zip(sea, sea[1:])))
        apart = [min(13.0, sea.nearest(p, 60.0)[0]) if sea.nearest(p, 60.0) else 13.0 for _, p in dots]
        split = city.ways[PCH_SPLIT][1][-1]
        k = min(range(len(dots)), key=lambda i: dist(dots[i][1], split))
        # 높이: 가까운 절벽 아래 집 6채의 거리 무게 평균을 앞뒤 100 m 로 고르게
        raw = []
        for _, p in dots:
            near = sorted((dist(b["c"], p), b["id"], b["g"]) for b in self.low)[:6]
            raw.append(sum(g / (d + 5.0) for d, _, g in near) / sum(1.0 / (d + 5.0) for d, _, g in near))
        z = [sum(raw[max(0, i - 10):i + 11]) / len(raw[max(0, i - 10):i + 11]) for i in range(len(raw))]
        self.pch, self.pch_z = dots, z
        # 갈라진 뒤 두 점(20 m)까지는 넓게 둔다: 합쳐진 차도(중심선에서 10.7 m)가 갈라지는 점까지 그 폭이다
        # 차도의 절반 + 보도. 육지 쪽 보도의 자리(중심선에서 5~6 m)에서. Moomat 이 나란히 붙어 오르는 곳은 그 사이에 옹벽이 선다
        up = city.path(MOOMAT[0])
        up = gm.Segments(list(zip(up, up[1:])))
        beside = [(lambda g: g[0] if g else 1e9)(up.nearest(p, 60.0)) for _, p in dots]
        self.pch_left = lambda i: 13.0 if i <= k + 2 else min(7.5, max(0.5, beside[i] - RAMP_HALF_M - 0.6)) if beside[i] >= WALL_FROM_M or i > len(dots) - 8 else 7.5
        self._strip("pch", dots, z, self.pch_left, lambda i: 13.0 if i < k else apart[i] + 5.5,
                    avoid=lambda q: beside[-1] < 60.0 and dist(q, path[-1]) < 25.0 and (up.nearest(q[:2], 60.0) or (1e9,))[0] < RAMP_HALF_M + 0.4)     # 터널 입구 앞을 가로지르는 Moomat 의 자리는 비운다

    def pch_height(self, p):
        i = min(range(len(self.pch)), key=lambda i: dist(self.pch[i][1], p))
        return self.pch_z[i]

    def _ramps(self):
        inp, city = self.inp, self.inp.city
        self.profile = {}
        for name, ids in (("moomat_out", MOOMAT[0]), ("moomat_in", MOOMAT[1]), ("incline", INCLINE)):
            path = city.path(ids)
            dots = steps(path, 5.0 if name == "incline" else 10.0)      # Incline 은 PCH 에서 휘어 나가는 곳이 짧다
            total = dots[-1][0]
            low, high = self.pch_height(path[0]), inp.road_edge(path[-1])[1]
            line = self.strips[0][1]
            free = next(s for s, p in steps(path, 1.0) if (not self.on_strip(p, 6.0) if name != "moomat_out" else line.nearest(p, 99.0)[0] >= WALL_FROM_M))      # PCH 에서 갈라진 뒤부터 오른다
            low = self.pch_height(next(p for s, p in steps(path, 1.0) if s >= free))
            knots = [(0.0, low), (free, low), (total, high)]
            if name != "incline":
                under = [(s, self.bridge_z(p, 6.0)) for s, p in steps(path, 1.0) if self.bridge_z(p, 6.0) is not None]
                mouth = min((dist(p, city.path(PCH)[-1]), s) for s, p in steps(path, 1.0))
                if mouth[0] < 18.0:     # 터널 입구 바로 위를 지난다
                    knots.insert(2, (mouth[1], low + MOUTH_CLEAR_M))
                if under:
                    s = max(u[0] for u in under)
                    knots.insert(-1, (s, min(u[1] for u in under) - BRIDGE_CLEAR_M))
                    if name == "moomat_in":     # 위쪽 끝에서 두 차도가 한 포장으로 붙는다: 높이도 옆 차도와 같다
                        for t, p in dots:
                            got = out[0].nearest(p, MOOMAT_BESIDE_M)
                            if t > s + 15.0 and got and 0.0 < got[2] < 1.0:
                                knots.insert(-1, (t, out[1][got[1]] + (out[1][got[1] + 1] - out[1][got[1]]) * got[2]))
            z = []
            for s, p in dots:
                if s <= free:           # PCH 와 같은 포장: 높이도 PCH 를 따른다
                    z.append(self.pch_height(p))
                    continue
                (a, za), (b, zb) = next(((p, q) for p, q in zip(knots, knots[1:]) if s <= q[0] + 1e-6))
                z.append(za + (zb - za) * (s - a) / (b - a))
            self.profile[name] = [[round(a, 1), round(b, 2)] for a, b in knots]
            half = 5.5 if name == "incline" else RAMP_HALF_M
            self._strip(name, dots, z, lambda i, h=half: h, lambda i, h=half: h)
            if name == "moomat_out":
                out = self.strips[-1][1:3]
        _, line, z, *_ = self.strips[-1]
        dots = steps(city.path(INCLINE_PATH), 10.0)
        self._strip("incline", dots, [(lambda g: z[g[1]] + (z[g[1] + 1] - z[g[1]]) * g[2])(line.nearest(p, 1e4)) for _, p in dots], lambda i: 2.0, lambda i: 2.0)

    def _crest(self):
        """절벽 끝. Incline 북쪽은 공원의 경계, 남쪽은 절벽을 따라가는 공원 길에서 CREST_BACK_M 바다 쪽."""
        inp, city = self.inp, self.inp.city
        rings = [(r[i - 1], r[i]) for r in city.area(PARK)[2] for i in range(len(r))]
        top = city.ways[TOP_PATH][1]
        top = list(zip(top, top[1:]))
        far = []
        for i, (_, p) in enumerate(self.pch):
            n = side(self.pch, i, 4)
            hit = lambda segs: [k for k in (ray(p, n, a, b) for a, b in segs) if k is not None]
            park = [k for k in hit(rings) if PARK_IS_CREST_M < k < 150.0]
            path = [k - CREST_BACK_M for k in hit(top) if 15.0 < k < 150.0]
            far.append(min(path) if path else min(park) if park else None)
        row, self.crest_from = [], {"park": 0, "path": 0}
        for i, (_, p) in enumerate(self.pch):
            if far[i] is None:
                row.append(None)
                continue
            n, toe = side(self.pch, i, 4), self.pch_left(i)
            q = (p[0] + n[0] * far[i], p[1] + n[1] * far[i])
            z = inp.road_edge(q)[1] + PLATEAU_M
            reach = max(far[i], toe + (z - self.pch_z[i]) / CREST_SLOPE)
            q = (p[0] + n[0] * reach, p[1] + n[1] * reach)
            d, edge = inp.road_edge(q)
            row.append(None if d < SEAM_FLAT_M or self.on_strip(q, 2.0) else (q[0], q[1], edge + PLATEAU_M))
        self.lines.append(("crest", row))

    def finish(self, x0, y0):
        """물가: 해안선(정표고 0)과 땅의 끝. 구역의 서쪽 끝 x0 와 남쪽 끝 y0 의 칸 선까지."""
        for kind, out, h in (("coast", 0.0, 0.0), ("sea_edge", SEA_OUT_M, -SEA_DEPTH_M)):
            line = [((w - out - u) * R2, (w - out + u) * R2) for u, w in self.inp.coast][::-1]    # 북서 → 남동으로
            line = line[::-1] if line[0][0] > line[-1][0] else line
            line = cut(line, 0, x0 * float(TILE_M))
            line = cut(line[::-1], 1, y0 * float(TILE_M))[::-1]
            self.lines.append((kind, [(p[0], p[1], orthometric(p, h)) for _, p in steps(line, 20.0)]))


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


def ray(p, n, a, b):
    """p 에서 방향 n 으로 선분 ab 까지의 거리."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    den = n[0] * dy - n[1] * dx
    if abs(den) < 1e-9:
        return None
    k = ((a[0] - p[0]) * dy - (a[1] - p[1]) * dx) / den
    m = ((a[0] - p[0]) * n[1] - (a[1] - p[1]) * n[0]) / den
    return k if 0.0 <= m < 1.0 and k > 0.0 else None


class Ground:
    """삼각망과 풀 준비. solve() 가 높이를 정한다."""

    def __init__(self, inp=None):
        self.inp = inp = inp or Inputs()
        self.bad = screen(inp)
        self.shore = Shore(inp, self.bad)
        self._points()
        self._mesh()
        self._constraints()

    def _points(self):
        inp = self.inp
        shore = self.shore
        outline = [(p, r[i - 1]) for b in inp.buildings if not b["deck"] for r in b["rings"] for i, p in enumerate(r)]
        built = gm.Segments(outline)
        # 구역: 길에서 ROAD_REACH_M, 건물에서 BUILDING_REACH_M 안이 조금이라도 걸치는 칸. 둘러싸인 빈 칸도 채운다
        tiles = set()
        for segs, reach in ((inp.seam.segs, ROAD_REACH_M), (outline, BUILDING_REACH_M)):
            for a, b in segs:
                for x in range(math.floor((min(a[0], b[0]) - reach) / TILE_M), math.floor((max(a[0], b[0]) + reach) / TILE_M) + 1):
                    for y in range(math.floor((min(a[1], b[1]) - reach) / TILE_M), math.floor((max(a[1], b[1]) + reach) / TILE_M) + 1):
                        tiles.add((x, y))
        # 해안선까지의 빈 칸
        for x in range(min(t[0] for t in tiles), max(t[0] for t in tiles) + 1):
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
        self.tiles = tiles

        # 이음의 점이 앞에 온다. 주행면의 정점 그대로
        self.seam_road = sorted({i for e in inp.seam_edges for i in e})
        self.seam_of = {r: i for i, r in enumerate(self.seam_road)}
        pts = [inp.road_mm[i][:2] for i in self.seam_road]
        self.pins, self.kinds, self.pin_edges, at = {}, {}, [], {}
        shore.finish(x0 + 1, y0 + 1)
        for kind, line in shore.lines:
            last = None
            for p in line:
                if p is None:
                    last = None
                    continue
                key = (round(p[0] * 1000), round(p[1] * 1000))
                if key not in at:
                    at[key] = len(pts)
                    self.pins[len(pts)], self.kinds[len(pts)] = p[2], kind
                    pts.append(key)
                if last is not None and last != at[key]:
                    self.pin_edges.append((last, at[key]))
                last = at[key]
        pinned = gm.Segments([(((pts[i][0]) / 1000.0, pts[i][1] / 1000.0),) * 2 for i in self.pins])
        good = [b for b in inp.buildings if b["g"] is not None and not b["deck"] and b["id"] not in self.bad]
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
                    if d < SEAM_GAP_M or pinned.nearest(p, 5.0) or inp.inland_of_coast(p) < 4.0 - SEA_OUT_M or pinned.nearest(p, 12.0) and shore.on_strip(p, 1.0):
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
        # 띠의 옆 변과 물가의 변. 서로 엇갈리거나 점에 바싹 붙는 변은 넣지 않는다 (땅의 끝은 반드시 넣는다)
        placed = gm.Segments([((self.pts[a][0] / 1e3, self.pts[a][1] / 1e3), (self.pts[b][0] / 1e3, self.pts[b][1] / 1e3)) for a, b in edges])
        self.skipped_edges = []
        for a, b in self.pin_edges:
            p, q = ((self.pts[i][0] / 1e3, self.pts[i][1] / 1e3) for i in (a, b))
            if d.crosses_fixed(a, b) or placed.nearest(((p[0] + q[0]) / 2, (p[1] + q[1]) / 2), dist(p, q) / 2 + 1.0):
                if "sea_edge" in (self.kinds[a], self.kinds[b]):
                    raise ValueError("땅의 끝을 넣지 못했다")
                self.skipped_edges.append([self.kinds[a]] + [round((self.pts[a][k] + self.pts[b][k]) / 2) for k in (0, 1)] + [round(dist(p, q) * 1000)])
                continue
            d.constrain(a, b)
        size = TILE_M * 1000 * 3
        tris = []
        for t in d.outside(edges, through=True):
            if self.inp.inland_of_coast(tuple(sum(self.pts[i][k] for i in t) / 3000.0 for k in (0, 1))) < -SEA_OUT_M:
                continue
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
        self.kinds = {new[i]: k for i, k in self.kinds.items() if i in new}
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
                if d <= (SEAM_FLAT_M if i in self.pins else SEAM_END_M):     # 절벽 아래 길의 정해 둔 높이를 위쪽 길의 먼 원뿔이 끌어올리지 않는다
                    ab = dist(a, b)
                    z = a[2] + (b[2] - a[2]) * (dist(a, q) / ab)
                    rise = SEAM_SLOPE * min(d, SEAM_FLAT_M) + SEAM_SLOPE_FAR * max(0.0, d - SEAM_FLAT_M)
                    lo, hi = max(lo, z - rise), min(hi, z + rise)
            if lo > hi:
                self.torn.append((round(lo - hi, 2), i))
                lo = hi = (lo + hi) / 2.0
            self.lo[i], self.hi[i] = lo, hi
        # 부두 다리 아래의 땅은 다리보다 낮다
        for i in range(ns, n):
            z = self.shore.under_bridge(self.xy[i])
            if z is not None and i not in self.pins:
                self.hi[i] = min(self.hi[i], max(z, self.lo[i]))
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
        use = [b for b in self.inp.buildings if b["g"] is not None and not b["deck"] and b["id"] not in self.bad and not b["deck"] and b["id"] not in leave_out]
        lo, hi = list(self.cone[0]), list(self.cone[1])
        if pads:
            wants = {}
            for b in use:
                for v in b["ring"]:
                    if v >= ns and v not in self.pins:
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
        moved = [(self.kinds[i], self.xy[i], round(z[i] - v, 2)) for i, v in self.pins.items() if abs(z[i] - v) > PIN_SLIP_M]
        if moved:
            raise ValueError("정해 둔 높이가 제한에 밀렸다: %s" % moved[:5])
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
    data = list(inp.seam.segs) + [(p, r[i - 1]) for b in inp.buildings if b["g"] is not None and not b["deck"] and b["id"] not in g.bad for r in b["rings"] for i, p in enumerate(r)]
    sh = g.shore
    coast = next(line for kind, line in sh.lines if kind == "coast")
    data = gm.Segments(data + [(p[:2], p[:2]) for p in g.dem_used] + [(p[:2], q[:2]) for p, q in zip(coast, coast[1:])])
    support = [0] * ns + [min(999, int(data.nearest(p, 1e5)[0])) for p in g.xy[ns:]]
    rows, over = [], []
    for b in inp.buildings:
        if b["deck"]:
            rows.append([b["id"]] + [round(sh.deck * 1000)] * 3 + ["deck"])
            continue
        lo, hi = outline_range(g, b, zq)
        known = b["g"] is not None and not b["deck"] and b["id"] not in g.bad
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
        "sources": [{"file": os.path.relpath(p, rs.ROOT).replace(os.sep, "/"), "sha256": sha(p)} for p in [rs.SURFACE_OUT, bb.RAW, city_osm.RAW] + CACHES],
        "coordinate_system": {"frame": "local_enu", "units": "mm", "origin_llh": list(rs.ORIGIN_LLH), "to_unreal_cm": "X = east/10, Y = -north/10, Z = up/10 (+ 주행면 액터 위치)", "winding": "ENU 를 위에서 볼 때 반시계 (주행면과 같다)"},
        "parameters": {"seam_slope": SEAM_SLOPE, "seam_flat_m": SEAM_FLAT_M, "seam_slope_far": SEAM_SLOPE_FAR, "seam_end_m": SEAM_END_M, "pad_m": PAD_M, "crest_slope_limit": CREST_SLOPE, "sea_out_m": SEA_OUT_M, "sea_depth_m_assumed": SEA_DEPTH_M, "road_reach_m": ROAD_REACH_M},
        "tile_size_mm": TILE_M * 1000, "vertex_count": len(up), "triangle_count": len(g.tris), "seam_vertex_count": ns,
        "bluff_assumed_vertices": sorted(i for i, k in g.kinds.items() if k not in ("coast", "sea_edge")),
        "assumed_vertices": {k: sorted(i for i, v in g.kinds.items() if v == k) for k in ("crest", "pch", "incline", "moomat_out", "moomat_in", "coast")},
        "pin_slip_limit_mm": round(PIN_SLIP_M * 1000), "pinned_up_mm": [[i, round(h * 1000)] for i, h in sorted(g.pins.items())], "pin_edges_skipped": sorted(g.skipped_edges),
        "sea_edge": [i for i in sorted(g.kinds) if g.kinds[i] == "sea_edge"],
        "sea": {"orthometric_m": 0.0, "up_mm_at_origin": round(ORTHO_TO_UP_M * 1000), "earth_radius_m": EARTH_R_M, "note": "물의 높이(up) = up_mm_at_origin - (x² + y²) / (2 × 지구 반지름). 원점에서 2 km 떨어지면 0.31 m 낮다"},
        "ramps_assumed_up_m": sh.profile,
        "pier": {"osm_id": PIER, "deck_mm": round(sh.deck * 1000), "outline_mm": [round(c * 1000) for p in inp.pier for c in p], "bridge_seam_surface_vertices": [r for e, x in zip(inp.seam_edges, inp.seam_xyz) if x == sh.bridge_seam for r in e],
                 "bridge_mm": [round(c * 1000) for p in sh.bridge for c in p], "note": "땅이 아니다. 자리는 OSM, 바닥판의 높이는 부두 위 건물 %d채의 땅 높이(%.1f ~ %.1f m)의 가운데 값, 다리의 높이는 양 끝 사이의 어림" % (len(sh.deck_from), sh.deck_from[0], sh.deck_from[-1])},
        "exceptions": exceptions}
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
    worst, bad, off = [], [], 0
    m["buildings_on_pier"] = sum(b[4] == "deck" for b in doc["buildings"])
    holder = argparse.Namespace(tris=tris)
    for b in inp.buildings:
        row = base[b["id"]]
        if row[4] == "deck":
            continue
        b["walk"] = [(r[i - 1], p, tin.along(r[i - 1], p)) for r in b["rings"] for i, p in enumerate(r)]
        lo, hi = outline_range(holder, b, z)
        off = max(off, abs(lo * 1000 - row[2]), abs(hi * 1000 - row[3]))
        show, bury = row[1] / 1000.0 - lo, hi - row[1] / 1000.0
        worst.append((max(show, bury), b["id"], round(show, 2), round(bury, 2), row[4]))
        if max(show, bury) > LIMIT_M and not b["deck"] and b["id"] not in listed:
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
    # 정해 둔 높이가 파일에서 지켜졌는가
    slip = sorted(((abs(pts[i][2] - h), pts[i][0] // 1000, pts[i][1] // 1000) for i, h in doc["pinned_up_mm"]), reverse=True)
    m["pins"] = len(slip)
    m["pins_missing"] = len(set(i for k in doc["assumed_vertices"].values() for i in k) | set(sea)) - len(slip)
    m["pin_slip_mm"] = {"over_20": sum(s[0] > 20 for s in slip), "max": slip[0]}
    m["pin_edges_skipped"] = {"count": len(doc["pin_edges_skipped"]), "by_kind": {k: sum(e[0] == k for e in doc["pin_edges_skipped"]) for k in sorted({e[0] for e in doc["pin_edges_skipped"]})}}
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
    zero = ("seam_height_mismatch", "edges_used_twice_same_way", "seam_edges_without_ground", "open_edges_inside", "sea_edge_missing", "flipped_or_flat_triangles", "area_balance_mm2")
    out = ["%s = %s" % (k, m[k]) for k in zero if m[k]]
    if m["road_covered_m2"] > 1e-3:
        out.append("노면을 덮는 땅 %.4f m²" % m["road_covered_m2"])
    if m["pin_slip_mm"]["max"][0] > PIN_SLIP_M * 1000 or m["pins_missing"]:
        out.append("정해 둔 높이가 밀렸거나 없다: %s, 없는 것 %d" % (m["pin_slip_mm"], m["pins_missing"]))
    if m["over_3m_not_listed"]:
        out.append("예외 목록에 없는 3 m 초과 건물: " + ", ".join(m["over_3m_not_listed"]))
    return out


def cross_validate(g):
    """건물을 묶음으로 빼고 풀어, 뺀 건물의 바닥 평균을 예측한다."""
    use = [b for b in g.inp.buildings if b["g"] is not None and not b["deck"] and b["id"] not in g.bad]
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
