#!/usr/bin/env python3
"""
도로망 주행면(보이지 않는 충돌 삼각망) 생성 모듈 (WD-044 — 도로망 2단계 ①: 데이터 계약 + 난제 교차로 기하 검증).

도로망 그래프(santa_monica_network.json, OSM ODbL + USGS 3DEP)에서 "한 장의 공유 정점 삼각망" 을 만든다.
설계는 CONSULT-039 / D-16: 일반 도로는 띠, 교차로·복잡한 이음부는 국소 삼각망, 접합부는 정점 공유,
교차로 높이는 경사 평면 + 좌우 경계별 3차 Hermite 전이, 붙은 교차로는 기하 충돌 영역으로 군집화.

이 모듈은 전체 도로망 생성기가 아니다(WD-045). 지정한 노드 주변의 국소 주행면(시험용 "형태")만 만든다.
다만 겹침 분석·군집·평면 맞춤은 도로망 전체에 대해 한 번 계산한다(국소 결과가 전체 생성과 같아지게).

표준 라이브러리만 쓴다. 네트워크 요청 없음(build_road_network 를 import 하면 소켓이 막힌다).
Google 3D Tiles 는 쓰지 않는다. 결과는 충돌·경로 계산용이며 게임 화면에 지도로 그리지 않는다.
스키마(worlddrive-road-surface-v1)와 좌표계는 docs/ROAD_NETWORK_PLAN.md 8장.
"""
import bisect
import collections
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import build_road_network as net  # noqa: E402  (import 하면서 소켓 연결을 막는다)

FORMAT = "worlddrive-road-surface-v1"
GENERATOR_VERSION = 1
ROOT = net.ROOT
CASES_DIR = os.path.join(ROOT, "Data", "Roads", "SurfaceCases")

# 지오레퍼런스 원점 (Source/WorldDriveWorld/Private/GeoOrigin.cpp 의 OceanAvenueOrigin 과 같은 값)
ORIGIN_LLH = (-118.495715430707, 34.012023653627, -16.4)

# ── 생성 파라미터 (모든 노드에 같은 값. 노드별 예외 없음)
P = {
    "shoulder_m": net.SHOULDER_M,        # 갓길 (v1 ARoadSurfaceActor::ShoulderM 과 같음)
    "scan_step_m": 0.25,                 # 겹침 탐색: 단면 간격
    "cut_margin_m": 1.0,                 # 마지막 겹침 위치에서 절단 단면까지의 여유 (하한)
    "cut_margin_width_ratio": 0.1,       # 넓은 도로는 여유 = 폭 × 이 값 (절단 단면 옆 얇은 삼각형 방지)
    "min_body_m": 2.0,                   # 절단 뒤 남는 엣지 몸통이 이보다 짧으면 엣지를 통째로 교차로 면에 흡수
    "min_link_m": 8.0,                   # 전이가 필요한 두 노드 사이 몸통이 이보다 짧으면 흡수 (두 교차로를 한 군집으로)
    "transition_m": 20.0,                # 전이 구간 길이 (자문 권고 15~25 m)
    "transition_step_m": 1.0,            # 전이 구간 단면 간격 하한
    "transition_step_width_ratio": 0.1,  # 넓은 도로는 간격 = 폭 × 이 값 (얇은 삼각형 방지: atan(0.1) = 5.7°)
    "min_strip_m": 1.0,                  # 양쪽 전이 사이에 남는 일반 띠가 이보다 짧으면 한 번의 전이로 잇는다
    "simple_joint_min_angle_deg": 165.0,  # 차수 2 이고 두 방향 사이 각이 이 이상이면 "단순 이음" (전이 없음)
    "miter_max_span_deg": 60.0,          # 폭이 같은 바깥 모서리: 이 각까지는 마이터, 넘으면 둥근 이음
    "round_step_deg": 15.0,              # 둥근 이음의 각 간격
    "simplify_tol_m": 0.02,              # 외곽에서 이 거리 안의 거의 일직선 정점은 뺀다 (절단 단면 끝점은 유지)
    "snap_tol_mm": 5,                    # 이 거리 안의 점은 같은 점으로 본다
    "core_grid_m": 3.0,                  # 여러 노드가 합쳐진 군집(높이가 한 평면이 아님)의 내부 격자 점 간격
    "core_grid_clearance_m": 1.2,        # 내부 격자 점과 외곽 사이 최소 거리
    "plane_grade_span_m": 20.0,          # 평면 경사 맞춤에 쓰는 진입부 길이
    "plane_main_weight": 4.0,            # 기존 Ocean Ave(legacy_role=main) 진입부 가중 배율
    "stub_m": 10.0,                      # 국소 형태에서 전이 뒤에 남기는 일반 띠 길이
    "min_station_gap_m": 0.5,            # 띠 단면 사이 최소 간격 (가까운 표본점은 생략 — 조건은 build_body)
    "plane_node_sep_m": 15.0,            # 군집 안의 차수 2 이하 노드는 다른 평면 노드에서 이만큼 떨어져야 자기 평면을 낸다
    "idw_power": 2.0,                    # 여러 노드가 합쳐진 군집: 노드 평면을 섞는 거리 역수 가중의 지수
}

KIND_STRIP, KIND_TRANSITION, KIND_JUNCTION = 0, 1, 2
KIND_NAMES = ("strip", "transition", "junction")


class SurfaceError(RuntimeError):
    """생성 실패. 임의로 볼록화하거나 구멍을 메워 통과시키지 않고 이유를 알린다."""


# ── 좌표: WGS84 경위도·타원체고 → ECEF → 원점 기준 지역 ENU (m)

_A = 6378137.0
_F = 1.0 / 298.257223563
_E2 = _F * (2.0 - _F)


def ecef(lon, lat, h):
    lam, phi = math.radians(lon), math.radians(lat)
    n = _A / math.sqrt(1.0 - _E2 * math.sin(phi) ** 2)
    return ((n + h) * math.cos(phi) * math.cos(lam), (n + h) * math.cos(phi) * math.sin(lam), (n * (1.0 - _E2) + h) * math.sin(phi))


_O_ECEF = ecef(*ORIGIN_LLH)
_LAM0, _PHI0 = math.radians(ORIGIN_LLH[0]), math.radians(ORIGIN_LLH[1])


def enu(lon, lat, h):
    """(경도, 위도, 타원체고) → 원점 접평면의 (동, 북, 상) m. 평면 근사(상수 배율)가 아니라 ECEF 를 거친다."""
    x, y, z = ecef(lon, lat, h)
    dx, dy, dz = x - _O_ECEF[0], y - _O_ECEF[1], z - _O_ECEF[2]
    sl, cl, sp, cp = math.sin(_LAM0), math.cos(_LAM0), math.sin(_PHI0), math.cos(_PHI0)
    return (-sl * dx + cl * dy, -sp * cl * dx - sp * sl * dy + cp * dz, cp * cl * dx + cp * sl * dy + sp * dz)


def q(v):
    """m → mm 정수"""
    return int(round(v * 1000.0))


def qp(p):
    return (q(p[0]), q(p[1]))


# ── 작은 기하 도구

def orient(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def poly_area2(poly):
    return sum(poly[i - 1][0] * poly[i][1] - poly[i][0] * poly[i - 1][1] for i in range(len(poly)))


def point_in_poly(p, poly):
    x, y = p
    inside = False
    j = len(poly) - 1
    for i in range(len(poly)):
        xi, yi = poly[i]
        xj, yj = poly[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


def segs_cross(a, b, c, d):
    """선분 ab 와 cd 가 만나는가 (끝점 닿음 포함)."""
    d1, d2, d3, d4 = orient(a, b, c), orient(a, b, d), orient(c, d, a), orient(c, d, b)
    if ((d1 > 0) != (d2 > 0)) and ((d3 > 0) != (d4 > 0)) and d1 != 0 and d2 != 0 and d3 != 0 and d4 != 0:
        return True
    for p, s0, s1, dd in ((c, a, b, d1), (d, a, b, d2), (a, c, d, d3), (b, c, d, d4)):
        if dd == 0 and min(s0[0], s1[0]) <= p[0] <= max(s0[0], s1[0]) and min(s0[1], s1[1]) <= p[1] <= max(s0[1], s1[1]):
            return True
    return False


def point_seg_dist2(p, a, b):
    vx, vy = b[0] - a[0], b[1] - a[1]
    wx, wy = p[0] - a[0], p[1] - a[1]
    vv = vx * vx + vy * vy
    t = 0.0 if vv == 0 else max(0.0, min(1.0, (wx * vx + wy * vy) / vv))
    dx, dy = wx - t * vx, wy - t * vy
    return dx * dx + dy * dy


def min_angle_deg(a, b, c):
    def ang(p, u, v):
        ux, uy, vx, vy = u[0] - p[0], u[1] - p[1], v[0] - p[0], v[1] - p[1]
        den = math.hypot(ux, uy) * math.hypot(vx, vy)
        if den == 0:
            return 0.0
        return math.degrees(math.acos(max(-1.0, min(1.0, (ux * vx + uy * vy) / den))))
    return min(ang(a, b, c), ang(b, c, a), ang(c, a, b))


def hermite(s, s0, z0, g0, s1, z1, g1):
    """3차 Hermite. g 는 ds 에 대한 기울기."""
    ln = s1 - s0
    if ln <= 0:
        return z0
    t = (s - s0) / ln
    t2, t3 = t * t, t * t * t
    return (2 * t3 - 3 * t2 + 1) * z0 + (t3 - 2 * t2 + t) * ln * g0 + (-2 * t3 + 3 * t2) * z1 + (t3 - t2) * ln * g1


# ── 도로망 읽기

class Edge:
    """엣지 하나의 중심선(ENU m)과 띠 경계. 경계는 v1 런타임(RoadMesh::BuildRibbon)과 같은 규칙:
    표본점마다 앞뒤 점으로 접선을 구해 수평으로 반폭만큼 벌리고, 표본점 사이는 직선으로 잇는다."""

    def __init__(self, doc_edge):
        e = doc_edge
        self.id, self.a, self.b = e["id"], e["from"], e["to"]
        self.width = e["width_m"]
        self.half = e["width_m"] * 0.5 + P["shoulder_m"]
        self.main = e.get("legacy_role") == "main"
        self.name = e.get("name", "")
        self.pts = [enu(p[0], p[1], p[3]) for p in e["points"]]
        n = len(self.pts)
        self.cum = [0.0]
        for i in range(1, n):
            self.cum.append(self.cum[-1] + math.hypot(self.pts[i][0] - self.pts[i - 1][0], self.pts[i][1] - self.pts[i - 1][1]))
        self.L = self.cum[-1]
        self.left, self.right = [], []
        for i in range(n):
            p0, p1 = self.pts[max(i - 1, 0)], self.pts[min(i + 1, n - 1)]
            tx, ty = p1[0] - p0[0], p1[1] - p0[1]
            ln = math.hypot(tx, ty)
            tx, ty = tx / ln, ty / ln
            c = self.pts[i]
            self.left.append((c[0] - ty * self.half, c[1] + tx * self.half))  # 진행 방향의 지리적 왼쪽
            self.right.append((c[0] + ty * self.half, c[1] - tx * self.half))

    def locate(self, s):
        s = max(0.0, min(self.L, s))
        i = min(max(bisect.bisect_right(self.cum, s) - 1, 0), len(self.cum) - 2)
        t = (s - self.cum[i]) / (self.cum[i + 1] - self.cum[i])
        return i, t

    def section(self, s):
        """진행거리 s 의 (중심 xyz, 왼쪽 xy, 오른쪽 xy)."""
        i, t = self.locate(s)
        a, b = self.pts[i], self.pts[i + 1]
        la, lb, ra, rb = self.left[i], self.left[i + 1], self.right[i], self.right[i + 1]
        return ((a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t),
                (la[0] + (lb[0] - la[0]) * t, la[1] + (lb[1] - la[1]) * t),
                (ra[0] + (rb[0] - ra[0]) * t, ra[1] + (rb[1] - ra[1]) * t))

    def z(self, s):
        return self.section(s)[0][2]

    def slope(self, s, after=True):
        """중심선 종단 기울기 dz/ds. 표본점 위에서는 after 로 앞·뒤 구간을 고른다."""
        i, t = self.locate(s)
        if t <= 1e-9 and not after and i > 0:
            i -= 1
        elif t >= 1.0 - 1e-9 and after and i < len(self.cum) - 2:
            i += 1
        return (self.pts[i + 1][2] - self.pts[i][2]) / (self.cum[i + 1] - self.cum[i])

    def ribbon(self, s0, s1):
        """[s0, s1] 구간 띠의 외곽 (반시계: 오른쪽 경계 앞으로, 왼쪽 경계 뒤로)."""
        mids = [k for k in range(len(self.cum)) if s0 + 1e-6 < self.cum[k] < s1 - 1e-6]
        c0, l0, r0 = self.section(s0)
        c1, l1, r1 = self.section(s1)
        return [r0] + [self.right[k] for k in mids] + [r1, l1] + [self.left[k] for k in reversed(mids)] + [l0]

    def end_dir(self, at_a):
        """끝 노드에서 바깥(엣지 안쪽)으로 나가는 단위 방향."""
        if at_a:
            p0, p1 = self.pts[0], self.pts[1]
        else:
            p0, p1 = self.pts[-1], self.pts[-2]
        dx, dy = p1[0] - p0[0], p1[1] - p0[1]
        ln = math.hypot(dx, dy)
        return (dx / ln, dy / ln)

    def from_node(self, at_a, d):
        """노드에서 d 만큼 들어간 곳의 엣지 진행거리."""
        return d if at_a else self.L - d


def station_gap(e):
    """띠 단면 사이 최소 간격: 폭에 비례 (얇은 삼각형 방지)."""
    return max(P["min_station_gap_m"], e.half * 2 * P["transition_step_width_ratio"])


def clear_of_samples(e, s, sgn):
    """진행거리 s 를 sgn 방향으로 조금 옮겨, 중심선 표본점과 아주 가깝지만 같지는 않은 자리를 피한다.
    표본점이 바로 앞에 있으면 그 표본점으로, 바로 뒤에 있으면 그 표본점에서 간격만큼 떨어진 곳으로."""
    g = station_gap(e)
    for _ in range(4):
        near = [c for c in e.cum[1:-1] if abs(c - s) < g - 1e-9 and abs(c - s) > 1e-9]
        if not near:
            break
        ahead = [c for c in near if (c - s) * sgn > 0]
        if ahead:
            s = min(ahead, key=lambda c: abs(c - s))
        else:
            s = max(near, key=lambda c: (c - s) * sgn) + sgn * g
    return max(0.0, min(e.L, s))


class Network:
    def __init__(self, path=None):
        self.path = path or net.OUT
        with open(self.path, encoding="utf-8") as f:
            self.doc = json.load(f)
        self.sha256 = net.sha256(self.path)
        self.nodes = {n["id"]: n for n in self.doc["nodes"]}
        self.edges = collections.OrderedDict((e["id"], Edge(e)) for e in self.doc["edges"])
        self.inc = collections.defaultdict(list)  # 노드 → [(엣지, 노드가 from 쪽인가)]
        self.pos = {}
        for e in self.edges.values():
            if e.a == e.b:
                raise SurfaceError("자기 고리 엣지 %s 는 지원하지 않는다" % e.id)
            self.inc[e.a].append((e, True))
            self.inc[e.b].append((e, False))
            self.pos.setdefault(e.a, e.pts[0])
            self.pos.setdefault(e.b, e.pts[-1])
        for nid in self.inc:
            # 노드를 도는 반시계 순서 (같은 각이면 id 순)
            self.inc[nid].sort(key=lambda it: (math.atan2(it[0].end_dir(it[1])[1], it[0].end_dir(it[1])[0]), it[0].id))


# ── 도로망 전체 분석: 겹침 → 절단 거리 → 흡수 엣지 → 군집 → 노드 평면

class Analysis:
    def __init__(self, nw):
        self.nw = nw
        self.problems = []  # 전체 도로망에서 찾은 문제 (형태와 무관한 것도 기록)
        self._scan()
        self._clusters()
        self._planes()

    def _scan(self):
        nw = self.nw
        cell = 25.0
        grid = collections.defaultdict(list)
        self.fold_quads = []
        for e in nw.edges.values():
            for i in range(len(e.pts) - 1):
                quad = (e.right[i], e.right[i + 1], e.left[i + 1], e.left[i])
                if not (orient(quad[0], quad[1], quad[2]) > 0 and orient(quad[1], quad[2], quad[3]) > 0
                        and orient(quad[2], quad[3], quad[0]) > 0 and orient(quad[3], quad[0], quad[1]) > 0):
                    self.fold_quads.append((e.id, i))
                xs, ys = [p[0] for p in quad], [p[1] for p in quad]
                item = (e, quad, min(xs), min(ys), max(xs), max(ys))
                for gx in range(int(math.floor(min(xs) / cell)), int(math.floor(max(xs) / cell)) + 1):
                    for gy in range(int(math.floor(min(ys) / cell)), int(math.floor(max(ys) / cell)) + 1):
                        grid[(gx, gy)].append(item)
        if self.fold_quads:
            self.problems.append("띠가 접힌 구간(볼록 사각형이 아님): %s" % self.fold_quads)
        self.cut = {}       # (엣지 id, 노드 id) → 노드에서 절단 단면까지 거리
        self.foreign = []   # 노드를 공유하지 않는 엣지끼리의 겹침 (엣지, 노드, 상대 엣지, 상대 노드)
        step = P["scan_step_m"]
        for e in nw.edges.values():
            reach = {e.a: 0.0, e.b: 0.0}
            n = int(math.ceil(e.L / step))
            for k in range(n + 1):
                s = min(e.L, k * step)
                c, l, r = e.section(s)
                x0, x1, y0, y1 = min(l[0], r[0]), max(l[0], r[0]), min(l[1], r[1]), max(l[1], r[1])
                seen = set()
                for gx in range(int(math.floor(x0 / cell)), int(math.floor(x1 / cell)) + 1):
                    for gy in range(int(math.floor(y0 / cell)), int(math.floor(y1 / cell)) + 1):
                        for f, quad, qx0, qy0, qx1, qy1 in grid.get((gx, gy), ()):
                            if f is e or f.id in seen or qx1 < x0 or qx0 > x1 or qy1 < y0 or qy0 > y1:
                                continue
                            if (point_in_poly(l, quad) or point_in_poly(r, quad)
                                    or any(segs_cross(l, r, quad[j - 1], quad[j]) for j in range(4))):
                                seen.add(f.id)
                                shares_a, shares_b = e.a in (f.a, f.b), e.b in (f.a, f.b)
                                if shares_a and not shares_b:
                                    end = e.a
                                elif shares_b and not shares_a:
                                    end = e.b
                                else:
                                    end = e.a if s <= e.L * 0.5 else e.b
                                    if not shares_a and not shares_b:
                                        fa = math.hypot(c[0] - f.pts[0][0], c[1] - f.pts[0][1])
                                        fb = math.hypot(c[0] - f.pts[-1][0], c[1] - f.pts[-1][1])
                                        self.foreign.append((e.id, end, f.id, f.a if fa <= fb else f.b))
                                d = s if end == e.a else e.L - s
                                reach[end] = max(reach[end], d)
            for nid in (e.a, e.b):
                deg = len(nw.inc[nid])
                margin = max(P["cut_margin_m"], e.half * 2 * P["cut_margin_width_ratio"])
                d = 0.0 if deg <= 1 else min(e.L, reach[nid] + margin)
                if 0.0 < d < e.L:
                    sgn = 1.0 if nid == e.a else -1.0
                    d = min(e.L, abs(clear_of_samples(e, e.from_node(nid == e.a, d), sgn) - (0.0 if nid == e.a else e.L)))
                self.cut[(e.id, nid)] = d

    def _clusters(self):
        nw = self.nw
        parent = {nid: nid for nid in nw.inc}

        def find(x):
            while parent[x] != x:
                parent[x] = parent[parent[x]]
                x = parent[x]
            return x

        def union(x, y):
            x, y = find(x), find(y)
            if x != y:
                parent[max(x, y)] = min(x, y)

        self.absorbed = set()

        def needs_transition(nid):
            deg = len(nw.inc[nid])
            return deg >= 3 or (deg == 2 and self._joint_angle(nid) < P["simple_joint_min_angle_deg"])

        for e in nw.edges.values():
            # 양 끝이 모두 전이가 필요한 노드면, 그 사이 몸통이 전이 하나를 담을 만큼은 돼야 한다 (아니면 한 군집)
            need = P["min_link_m"] if needs_transition(e.a) and needs_transition(e.b) else P["min_body_m"]
            if self.cut[(e.id, e.a)] + self.cut[(e.id, e.b)] + need > e.L:
                self.absorbed.add(e.id)
                union(e.a, e.b)
        for _eid, n1, _fid, n2 in self.foreign:
            union(n1, n2)
        self.cluster_of = {nid: find(nid) for nid in nw.inc}
        self.members = collections.defaultdict(list)
        for nid, c in sorted(self.cluster_of.items()):
            self.members[c].append(nid)
        self.kind = {}  # 군집 → "plane" | "blend" | "fold" | "end"
        for c, ms in self.members.items():
            if len(ms) == 1 and len(nw.inc[ms[0]]) <= 1:
                self.kind[c] = "end"  # 차수 1: 교차로 면 없음. 띠가 그 자리에서 끝난다
            elif len(ms) == 1 and len(nw.inc[ms[0]]) == 2 and self._joint_angle(ms[0]) >= P["simple_joint_min_angle_deg"]:
                self.kind[c] = "fold"
            elif len(ms) == 1:
                self.kind[c] = "plane"
            else:
                self.kind[c] = "blend"

    def _joint_angle(self, nid):
        (e1, a1), (e2, a2) = self.nw.inc[nid]
        d1, d2 = e1.end_dir(a1), e2.end_dir(a2)
        return math.degrees(math.acos(max(-1.0, min(1.0, d1[0] * d2[0] + d1[1] * d2[1]))))

    def _planes(self):
        """노드마다 기준 평면 z = h0 + a·(x - x0) + b·(y - y0). h0 는 노드 높이로 고정.
        경사 (a, b) 는 진입부 띠의 경사 벡터(종단 경사 × 진행 방향, 횡단 0)의 가중 평균 —
        "평면과 각 진입부 띠 면의 경사 차" 의 가중 최소제곱 해다. 넓은 도로·기존 Ocean Ave 가 우선한다."""
        self.plane, self.weight = {}, {}
        for nid, arms in self.nw.inc.items():
            x0, y0, h0 = self.nw.pos[nid]
            gx = gy = wsum = 0.0
            for e, at_a in arms:
                span = min(e.L, P["plane_grade_span_m"])
                c = e.section(e.from_node(at_a, span))[0]
                dx, dy = c[0] - x0, c[1] - y0
                dist = math.hypot(dx, dy)
                g = (c[2] - h0) / dist
                # 짧은 엣지의 한 표본으로 경사를 정하지 않게 길이에 비례해 가중을 줄인다
                w = e.half * min(1.0, dist / 15.0) * (P["plane_main_weight"] if e.main else 1.0)
                gx += w * g * dx / dist
                gy += w * g * dy / dist
                wsum += w
            self.plane[nid] = (x0, y0, h0, gx / wsum, gy / wsum)
            self.weight[nid] = wsum

    def plane_nodes(self, cluster):
        """군집에서 자기 평면을 내는 노드. 차수 3 이상과, 우선 도로(기존 Ocean Ave, legacy_role=main)가 닿는 노드는 모두.
        그 밖(흡수된 엣지 끝의 이음점·끝점)은 이미 고른 노드에서 plane_node_sep_m 이상 떨어졌을 때만 —
        가까운 작은 노드의 평면이 큰 도로 면을 끌고 가지 않게. 평면이 없는 노드의 높이는 지켜지지 않는다(품질 요약에 잔차 기록)."""
        ms = self.members[cluster]
        chosen = [m for m in ms if len(self.nw.inc[m]) >= 3 or any(e.main for e, _ in self.nw.inc[m])]
        rest = sorted((m for m in ms if m not in chosen), key=lambda m: (-self.weight[m], m))
        for m in rest:
            x, y = self.nw.pos[m][:2]
            if not chosen or all(math.hypot(x - self.nw.pos[c][0], y - self.nw.pos[c][1]) >= P["plane_node_sep_m"] for c in chosen):
                chosen.append(m)
        return sorted(chosen)

    def zcore(self, cluster):
        """군집의 교차로 면 높이 함수 z(x, y)."""
        ms = self.members[cluster]
        kind = self.kind[cluster]
        if kind == "plane":
            x0, y0, h0, a, b = self.plane[ms[0]]
            return lambda x, y: h0 + a * (x - x0) + b * (y - y0)
        if kind == "blend":
            # 평면을 내는 노드들의 평면을 거리 역수 × 노드 중요도(진입부 폭 합)로 섞는다. 각 평면 노드에서 높이가 정확히 맞는다.
            planes = [self.plane[m] + (self.weight[m],) for m in self.plane_nodes(cluster)]
            pw = P["idw_power"] * 0.5

            def zb(x, y):
                num = den = 0.0
                for x0, y0, h0, a, b, wn in planes:
                    d2 = (x - x0) ** 2 + (y - y0) ** 2
                    if d2 < 1e-12:
                        return h0
                    w = wn / d2 ** pw
                    num += w * (h0 + a * (x - x0) + b * (y - y0))
                    den += w
                return num / den
            return zb
        if kind == "fold":
            # 단순 이음: 평면 없이 각 진입부의 띠 높이를 그대로 쓴다 (가까운 쪽 중심선의 높이)
            arms = [(e, at_a, self.cut[(e.id, ms[0])]) for e, at_a in self.nw.inc[ms[0]]]

            def zf(x, y):
                best = None
                for e, at_a, d in arms:
                    s_lo, s_hi = (0.0, d) if at_a else (e.L - d, e.L)
                    i0, _ = e.locate(s_lo)
                    i1, _ = e.locate(s_hi)
                    for i in range(i0, i1 + 1):
                        ax, ay = e.pts[i][0], e.pts[i][1]
                        bx_, by_ = e.pts[i + 1][0], e.pts[i + 1][1]
                        vx, vy = bx_ - ax, by_ - ay
                        t = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy)
                        s = max(s_lo, min(s_hi, e.cum[i] + t * (e.cum[i + 1] - e.cum[i])))
                        c = e.section(s)[0]
                        dist = math.hypot(x - c[0], y - c[1])
                        if best is None or dist < best[0] - 1e-9:
                            best = (dist, c[2])
                return best[1]
            return zf
        raise SurfaceError("차수 1 노드에는 교차로 면이 없다")


# ── 다각형 합집합 (국소, 완전 탐색). 좌표는 mm 정수. 입력 다각형은 반시계·단순.

class Snapper:
    """가까운 점(snap_tol_mm 안)을 같은 점으로 만든다. 먼저 등록한 점이 대표가 된다."""

    def __init__(self):
        self.cells = collections.defaultdict(list)
        self.tol = P["snap_tol_mm"]

    def snap(self, p):
        cx, cy = p[0] // 8, p[1] // 8
        for gx in (cx - 1, cx, cx + 1):
            for gy in (cy - 1, cy, cy + 1):
                for o in self.cells.get((gx, gy), ()):
                    if abs(o[0] - p[0]) <= self.tol and abs(o[1] - p[1]) <= self.tol:
                        return o
        self.cells[(cx, cy)].append(p)
        return p


def union_outline(polys, snapper):
    """다각형들의 합집합 경계를 고리 목록으로 돌려준다 (바깥 고리는 반시계, 구멍은 시계)."""
    tol2 = float(P["snap_tol_mm"]) ** 2
    segs = []
    for pi, poly in enumerate(polys):
        for i in range(len(poly)):
            a, b = poly[i - 1], poly[i]
            if a != b:
                segs.append((a, b, pi))
    splits = [set() for _ in segs]
    boxes = [(min(a[0], b[0]) - 3, min(a[1], b[1]) - 3, max(a[0], b[0]) + 3, max(a[1], b[1]) + 3) for a, b, _ in segs]
    order = sorted(range(len(segs)), key=lambda i: boxes[i][0])
    for oi, i in enumerate(order):
        a, b, pi = segs[i]
        bi = boxes[i]
        for j in order[oi + 1:]:
            bj = boxes[j]
            if bj[0] > bi[2]:
                break
            if segs[j][2] == pi or bj[3] < bi[1] or bj[1] > bi[3]:
                continue
            c, d, _ = segs[j]
            touched = False
            for p, s0, s1, target in ((c, a, b, i), (d, a, b, i), (a, c, d, j), (b, c, d, j)):
                if point_seg_dist2(p, s0, s1) <= tol2:
                    touched = True
                    if p != s0 and p != s1:
                        splits[target].add(p)
            if touched:
                continue
            d1, d2, d3, d4 = orient(a, b, c), orient(a, b, d), orient(c, d, a), orient(c, d, b)
            if d1 != 0 and d2 != 0 and d3 != 0 and d4 != 0 and ((d1 > 0) != (d2 > 0)) and ((d3 > 0) != (d4 > 0)):
                x = snapper.snap((int(round(c[0] + (d[0] - c[0]) * d1 / (d1 - d2))), int(round(c[1] + (d[1] - c[1]) * d1 / (d1 - d2)))))
                if x != a and x != b:
                    splits[i].add(x)
                if x != c and x != d:
                    splits[j].add(x)
    eps = 4.0
    kept = set()
    for i, (a, b, pi) in enumerate(segs):
        vx, vy = b[0] - a[0], b[1] - a[1]
        chain = [a] + sorted(splits[i], key=lambda p: ((p[0] - a[0]) * vx + (p[1] - a[1]) * vy, p)) + [b]
        for u, v in zip(chain, chain[1:]):
            if u == v:
                continue
            ln = math.hypot(v[0] - u[0], v[1] - u[1])
            mx, my = (u[0] + v[0]) * 0.5, (u[1] + v[1]) * 0.5
            ep = min(eps, ln * 0.25)  # 짧은 조각은 시험점을 가까이 (조각 길이보다 멀리 벗어나지 않게)
            pr = (mx + (v[1] - u[1]) / ln * ep, my - (v[0] - u[0]) / ln * ep)  # 진행 방향의 오른쪽 = 자기 다각형 바깥
            if not any(k != pi and point_in_poly(pr, polys[k]) for k in range(len(polys))):
                kept.add((u, v))
    for u, v in sorted(kept):
        if (v, u) in kept:  # 두께 0 의 틈: 양쪽을 지워 한 면으로 잇는다
            kept.discard((u, v))
            kept.discard((v, u))
    out = collections.defaultdict(list)
    for u, v in sorted(kept):
        out[u].append(v)
    loops = []
    unused = set(kept)
    for start in sorted(kept):
        if start not in unused:
            continue
        loop = [start[0]]
        u, v = start
        unused.discard(start)
        guard = 0
        while v != loop[0]:
            loop.append(v)
            cands = [w for w in out[v] if (v, w) in unused]
            if not cands:
                raise SurfaceError("합집합 경계가 닫히지 않는다 (점 %s 에서 끊김)" % (v,))
            if len(cands) > 1:
                # 고리가 한 점에서 맞닿는 곳: 가장 오른쪽으로 꺾는 변을 골라 고리를 분리한다
                base = math.atan2(u[1] - v[1], u[0] - v[0])
                cands.sort(key=lambda w: (math.atan2(w[1] - v[1], w[0] - v[0]) - base) % (2 * math.pi))
            w = cands[0]
            unused.discard((v, w))
            u, v = v, w
            guard += 1
            if guard > len(kept) + 5:
                raise SurfaceError("합집합 경계 추적이 끝나지 않는다")
        loops.append(loop)
    return loops


def simplify_loop(loop, required):
    """거의 일직선인 정점과 아주 가까운 정점을 뺀다. required(절단 단면 끝점)는 유지."""
    tol2 = (P["simplify_tol_m"] * 1000.0) ** 2
    pts = list(loop)
    changed = True
    while changed and len(pts) > 3:
        changed = False
        i = 0
        while i < len(pts) and len(pts) > 3:
            p = pts[i]
            if p not in required:
                a, b = pts[i - 1], pts[(i + 1) % len(pts)]
                if a != b and point_seg_dist2(p, a, b) <= tol2:
                    del pts[i]
                    changed = True
                    continue
            i += 1
    return pts


def loop_is_simple(loop):
    n = len(loop)
    for i in range(n):
        a, b = loop[i - 1], loop[i]
        for j in range(i + 1, n):
            c, d = loop[j - 1], loop[j]
            if a in (c, d) or b in (c, d):
                continue
            if segs_cross(a, b, c, d):
                return False
    return len(set(loop)) == n


def ear_clip(poly):
    """단순 다각형(반시계, mm 정수)의 삼각분할. 귀 가운데 가장 뭉툭한 것부터 자른다 (결정적)."""
    idx = list(range(len(poly)))
    tris = []
    while len(idx) > 3:
        best = None
        m = len(idx)
        for k in range(m):
            i0, i1, i2 = idx[k - 1], idx[k], idx[(k + 1) % m]
            a, b, c = poly[i0], poly[i1], poly[i2]
            if orient(a, b, c) <= 0:
                continue
            ok = True
            for j in idx:
                if j in (i0, i1, i2):
                    continue
                p = poly[j]
                if orient(a, b, p) >= 0 and orient(b, c, p) >= 0 and orient(c, a, p) >= 0:
                    ok = False
                    break
            if ok:
                quality = min_angle_deg(a, b, c)
                if best is None or quality > best[0] + 1e-9:
                    best = (quality, k)
        if best is None:
            raise SurfaceError("삼각분할 실패: 자를 귀가 없다 (정점 %d개 남음)" % len(idx))
        k = best[1]
        tris.append((poly[idx[k - 1]], poly[idx[k]], poly[idx[(k + 1) % m]]))
        del idx[k]
    a, b, c = (poly[i] for i in idx)
    if orient(a, b, c) <= 0:
        raise SurfaceError("삼각분할 실패: 마지막 삼각형이 퇴화")
    tris.append((a, b, c))
    return tris


def _edge_map(tris):
    em = {}
    for ti, t in enumerate(tris):
        for k in range(3):
            em[(t[k], t[(k + 1) % 3])] = ti
    return em


def delaunay_flips(tris):
    """내부 변을 뒤집어 최소 내각을 키운다. 외곽 변은 건드리지 않는다."""
    tris = list(tris)
    for _ in range(60):
        em = _edge_map(tris)
        flipped = False
        dirty = set()
        for (u, v) in sorted(em):
            if u > v or (v, u) not in em:
                continue
            t1, t2 = em[(u, v)], em[(v, u)]
            if t1 in dirty or t2 in dirty:
                continue
            w = next(p for p in tris[t1] if p != u and p != v)
            x = next(p for p in tris[t2] if p != u and p != v)
            if orient(x, v, w) <= 0 or orient(w, u, x) <= 0:
                continue
            old = min(min_angle_deg(u, v, w), min_angle_deg(v, u, x))
            new = min(min_angle_deg(u, x, w), min_angle_deg(x, v, w))
            if new > old + 1e-7:
                tris[t1], tris[t2] = (u, x, w), (x, v, w)
                dirty.update((t1, t2))
                flipped = True
        if not flipped:
            break
    return tris


def insert_grid_points(tris, loop, spacing_m, clearance_m):
    """다각형 안쪽에 격자 점을 넣는다(높이가 평면이 아닌 군집용). 외곽에서 clearance 안의 점은 넣지 않는다.
    점을 품은 삼각형을 셋으로 나눈 뒤 내부 변을 뒤집는다. 외곽 변은 나누지 않으므로 띠와의 공유 변이 그대로다."""
    tris = list(tris)
    h = int(round(spacing_m * 1000.0))
    clear2 = (clearance_m * 1000.0) ** 2
    xs, ys = [p[0] for p in loop], [p[1] for p in loop]
    pts = []
    for gy in range(min(ys) // h, max(ys) // h + 2):
        for gx in range(min(xs) // h, max(xs) // h + 2):
            p = (gx * h + (h // 2 if gy % 2 else 0), gy * h)
            if point_in_poly(p, loop) and all(point_seg_dist2(p, loop[i - 1], loop[i]) >= clear2 for i in range(len(loop))):
                pts.append(p)
    for n, p in enumerate(pts):
        for ti, (a, b, c) in enumerate(tris):
            if orient(a, b, p) > 0 and orient(b, c, p) > 0 and orient(c, a, p) > 0:
                tris[ti] = (a, b, p)
                tris += [(b, c, p), (c, a, p)]
                break
        if n % 40 == 39:
            tris = delaunay_flips(tris)
    return delaunay_flips(tris)


# ── 삼각망 조립

class Mesh:
    def __init__(self):
        self.verts = []     # (x mm, y mm, z mm)
        self.index = {}     # (x mm, y mm) → 정점 번호: 같은 위치에는 정점이 하나뿐이다
        self.tris = []      # (a, b, c) 반시계 (ENU 를 위에서 볼 때)
        self.tri_region = []
        self.regions = []
        self.groups = []
        self.end_edges = {}  # frozenset(정점 2개) → "end" | "open"

    def vertex(self, p, z_m):
        i = self.index.get(p)
        zi = q(z_m)
        if i is None:
            self.index[p] = len(self.verts)
            self.verts.append((p[0], p[1], zi))
            return len(self.verts) - 1
        if abs(self.verts[i][2] - zi) > 1:
            raise SurfaceError("같은 위치 %s 에 높이가 다른 정점 (%d mm / %d mm)" % (p, self.verts[i][2], zi))
        return i


def _wedge(node_xy, arm_a, arm_b):
    """노드에서 반시계로 이웃한 두 진입부 사이가 180° 보다 벌어진 곳(굴곡 바깥쪽)을 메우는 다각형.
    폭이 같고 벌어짐이 작으면 마이터(한 점), 아니면 반경을 보간한 둥근 이음."""
    (ea, at_a), (eb, at_b) = arm_a, arm_b
    da, db = ea.end_dir(at_a), eb.end_dir(at_b)
    ta, tb = math.atan2(da[1], da[0]), math.atan2(db[1], db[0])
    gap = (tb - ta) % (2 * math.pi)
    if arm_a is arm_b or (ea is eb and at_a == at_b):
        gap = 2 * math.pi
    span = gap - math.pi
    if span <= 1e-6:
        return None
    wa, wb = ea.half, eb.half
    x0, y0 = node_xy
    start = ta + math.pi / 2
    p_a = (x0 + wa * math.cos(start), y0 + wa * math.sin(start))                  # 진입부 a 의 왼쪽 경계 시작점
    p_b = (x0 + wb * math.cos(start + span), y0 + wb * math.sin(start + span))    # 진입부 b 의 오른쪽 경계 시작점
    if abs(wa - wb) < 1e-9 and math.degrees(span) <= P["miter_max_span_deg"]:
        r = wa / math.cos(span / 2)
        mid = (x0 + r * math.cos(start + span / 2), y0 + r * math.sin(start + span / 2))
        return [(x0, y0), p_a, mid, p_b]
    n = max(1, int(math.ceil(math.degrees(span) / P["round_step_deg"])))
    arc = []
    for k in range(1, n):
        t = k / n
        r = wa + (wb - wa) * t
        arc.append((x0 + r * math.cos(start + span * t), y0 + r * math.sin(start + span * t)))
    return [(x0, y0), p_a] + arc + [p_b]


def build_core(mesh, an, cluster):
    """군집 하나의 교차로 면: 진입부 띠 조각(노드~절단)·흡수 엣지·바깥 모서리의 합집합 외곽을 삼각분할."""
    nw = an.nw
    snapper = Snapper()
    members = an.members[cluster]
    pieces, required, arms_out, internal = [], set(), [], []
    raw = []
    for nid in members:
        for e, at_a in nw.inc[nid]:
            if e.id in an.absorbed:
                if e.id not in internal:
                    internal.append(e.id)
                    raw.append(e.ribbon(0.0, e.L))
                continue
            d = an.cut[(e.id, nid)]
            s = e.from_node(at_a, d)
            c, l, r = e.section(s)
            # 절단 단면 끝점을 먼저 등록해 다른 점이 여기에 붙게 한다 (띠와 공유할 정점)
            lq, rq = snapper.snap(qp(l)), snapper.snap(qp(r))
            if lq != qp(l) or rq != qp(r):
                raise SurfaceError("절단 단면 끝점끼리 너무 가깝다 (엣지 %s)" % e.id)
            required.update((lq, rq))
            arms_out.append({"edge": e.id, "node": nid, "cut_station_mm": q(s), "left": lq, "right": rq})
            raw.append(e.ribbon(0.0, d) if at_a else e.ribbon(s, e.L))
    for nid in members:
        arms = nw.inc[nid]
        if len(arms) < 2:
            continue
        for k in range(len(arms)):
            w = _wedge(nw.pos[nid][:2], arms[k], arms[(k + 1) % len(arms)])
            if w:
                raw.append(w)
    for poly in raw:
        pts = []
        for p in poly:
            sp = snapper.snap(qp(p))
            if not pts or pts[-1] != sp:
                pts.append(sp)
        if len(pts) > 1 and pts[0] == pts[-1]:
            pts.pop()
        if len(pts) >= 3 and poly_area2(pts) > 0:
            pieces.append(pts)
    loops = union_outline(pieces, snapper)
    outer = [lp for lp in loops if poly_area2(lp) > 0]
    holes = [lp for lp in loops if poly_area2(lp) <= 0]
    if len(outer) != 1:
        raise SurfaceError("군집 %s: 교차로 외곽이 %d개 (하나여야 한다)" % (cluster, len(outer)))
    if holes:
        # 도로 사이의 섬, 또는 군집 안에서 고리를 이루는 엣지. 임의로 메우지 않고 실패로 알린다 (구멍 있는 삼각분할은 미구현)
        raise SurfaceError("군집 %s: 교차로 외곽 안에 구멍 %d개 (넓이 %s m²) — 임의로 메우지 않는다" % (
            cluster, len(holes), ["%.2f" % (-poly_area2(h) / 2e6) for h in holes]))
    loop = simplify_loop(outer[0], required)
    if not loop_is_simple(loop):
        raise SurfaceError("군집 %s: 교차로 외곽이 자기 교차한다" % cluster)
    for arm in arms_out:
        i = loop.index(arm["left"])
        if arm["right"] not in (loop[i - 1], loop[(i + 1) % len(loop)]):
            raise SurfaceError("군집 %s: 엣지 %s 의 절단 단면이 외곽의 한 변이 아니다" % (cluster, arm["edge"]))
    tris = delaunay_flips(ear_clip(loop))
    if an.kind[cluster] == "blend":
        tris = insert_grid_points(tris, loop, P["core_grid_m"], P["core_grid_clearance_m"])
    zc = an.zcore(cluster)
    gi = len(mesh.groups)
    ri = len(mesh.regions)
    first = len(mesh.tris)
    for t in sorted(tris):
        ids = tuple(mesh.vertex(p, zc(p[0] / 1000.0, p[1] / 1000.0)) for p in t)
        mesh.tris.append(ids)
        mesh.tri_region.append(ri)
    for arm in arms_out:
        arm["left_vertex"] = mesh.index[arm.pop("left")]
        arm["right_vertex"] = mesh.index[arm.pop("right")]
    kind = an.kind[cluster]
    mesh.groups.append({
        "id": "g" + cluster, "nodes": list(members), "internal_edges": sorted(internal), "height_model": kind,
        "planes": [] if kind == "fold" else [
            {"node": m, "x_mm": q(an.plane[m][0]), "y_mm": q(an.plane[m][1]), "h0_mm": q(an.plane[m][2]),
             "grade_east": round(an.plane[m][3], 6), "grade_north": round(an.plane[m][4], 6),
             "weight": round(an.weight[m], 4)} for m in (an.plane_nodes(cluster) if kind == "blend" else members)],
        "arms": sorted(arms_out, key=lambda a: (a["edge"], a["node"])),
        "outline_vertices": len(loop),
    })
    mesh.regions.append({"kind": KIND_NAMES[KIND_JUNCTION], "group": gi, "tri_first": first, "tri_count": len(mesh.tris) - first})


def edge_plan(an, e):
    """엣지 몸통(양쪽 절단 사이)의 구간 계획: [(s0, s1, 종류, 전이 정보)]. 전이 정보 = (코어 쪽 끝이 s0 인가, 군집) 목록."""
    ca, cb = an.cluster_of[e.a], an.cluster_of[e.b]
    ka, kb = an.kind[ca], an.kind[cb]
    s0, s1 = an.cut[(e.id, e.a)], e.L - an.cut[(e.id, e.b)]
    ta = P["transition_m"] if ka in ("plane", "blend") else 0.0
    tb = P["transition_m"] if kb in ("plane", "blend") else 0.0
    body = s1 - s0
    if ta + tb == 0.0:
        return [(s0, s1, KIND_STRIP, None)]
    ea = clear_of_samples(e, s0 + ta, 1.0) if ta else s0
    eb = clear_of_samples(e, s1 - tb, -1.0) if tb else s1
    if eb - ea >= max(P["min_strip_m"], station_gap(e)):
        plan = []
        if ta:
            plan.append((s0, ea, KIND_TRANSITION, (ca, None)))
        plan.append((ea, eb, KIND_STRIP, None))
        if tb:
            plan.append((eb, s1, KIND_TRANSITION, (None, cb)))
        return plan
    # 전이 사이에 띠가 남지 않는다: 몸통 전체를 한 번의 전이로 잇는다
    return [(s0, s1, KIND_TRANSITION, (ca if ta else None, cb if tb else None))]


def _core_grad(zc, p, d):
    h = 0.5
    return (zc(p[0] + d[0] * h, p[1] + d[1] * h) - zc(p[0] - d[0] * h, p[1] - d[1] * h)) / (2 * h)


def build_body(mesh, an, e, lo, hi, open_lo, open_hi):
    """엣지 몸통의 [lo, hi] 구간을 띠로 만든다. 전이 구간은 좌우 경계를 따로 3차 Hermite 로 잇는다."""
    plan = edge_plan(an, e)
    s_cut_a, s_cut_b = plan[0][0], plan[-1][1]
    zc_a = an.zcore(an.cluster_of[e.a]) if an.kind[an.cluster_of[e.a]] != "end" else None
    zc_b = an.zcore(an.cluster_of[e.b]) if an.kind[an.cluster_of[e.b]] != "end" else None

    def side_xy(s):
        c, l, r = e.section(s)
        return qp(l), qp(r)

    def dir_at(s):
        i, _ = e.locate(s)
        dx, dy = e.pts[i + 1][0] - e.pts[i][0], e.pts[i + 1][1] - e.pts[i][1]
        ln = math.hypot(dx, dy)
        return (dx / ln, dy / ln)

    kind_a, kind_b = an.kind[an.cluster_of[e.a]], an.kind[an.cluster_of[e.b]]

    def end_state(s, p, after):
        """전이의 한쪽 끝 (높이, 기울기): 평면·혼합 코어에 닿으면 코어 함수, 아니면 띠(단순 이음의 높이는 코어 함수)."""
        xy = (p[0] / 1000.0, p[1] / 1000.0)
        for s_cut, zc, kind in ((s_cut_a, zc_a, kind_a), (s_cut_b, zc_b, kind_b)):
            if abs(s - s_cut) < 1e-9 and zc:
                if kind != "fold":
                    return zc(*xy), _core_grad(zc, xy, dir_at(s))
                return zc(*xy), e.slope(s, after)
        return e.z(s), e.slope(s, after)

    herm = {}  # 구간 → ((좌 z0, g0, z1, g1), (우 ...))
    for (p0, p1, kind, info) in plan:
        if kind != KIND_TRANSITION:
            continue
        sides = []
        for side in (0, 1):
            st0 = end_state(p0, side_xy(p0)[side], False)
            st1 = end_state(p1, side_xy(p1)[side], True)
            sides.append((st0[0], st0[1], st1[0], st1[1]))
        herm[(p0, p1)] = sides

    def heights(s, seg):
        p0, p1, kind, info = seg
        lxy, rxy = side_xy(s)
        if kind == KIND_TRANSITION:
            hl, hr = herm[(p0, p1)]
            return hermite(s, p0, hl[0], hl[1], p1, hl[2], hl[3]), hermite(s, p0, hr[0], hr[1], p1, hr[2], hr[3])
        zl = zr = e.z(s)
        # 단순 이음·코어에 닿는 절단 단면의 높이는 코어 함수가 정한다 (정점 하나, 높이 하나)
        if abs(s - s_cut_a) < 1e-9 and zc_a:
            zl, zr = zc_a(lxy[0] / 1000.0, lxy[1] / 1000.0), zc_a(rxy[0] / 1000.0, rxy[1] / 1000.0)
        elif abs(s - s_cut_b) < 1e-9 and zc_b:
            zl, zr = zc_b(lxy[0] / 1000.0, lxy[1] / 1000.0), zc_b(rxy[0] / 1000.0, rxy[1] / 1000.0)
        return zl, zr

    tstep = max(P["transition_step_m"], e.half * 2 * P["transition_step_width_ratio"])
    gap = station_gap(e)
    for seg in plan:
        p0, p1, kind, info = seg
        a, b = max(p0, lo), min(p1, hi)
        if b - a < 1e-6:
            continue
        fixed = [a]
        for k in range(1, len(e.cum) - 1):
            c = e.cum[k]
            if not a + 1e-6 < c < b - 1e-6:
                continue
            # 표본점(중심선 꺾임)은 띠의 외곽을 정하므로 넣는다. 다만 앞 단면·구간 끝에 아주 가깝고,
            # 빼도 외곽(전이가 아니면 높이도)이 허용 오차 안에서만 달라지면 뺀다 (얇은 삼각형 방지).
            if c - fixed[-1] >= gap and b - c >= gap:
                fixed.append(c)
                continue
            dev = max(math.sqrt(point_seg_dist2(e.left[k], e.left[k - 1], e.left[k + 1])),
                      math.sqrt(point_seg_dist2(e.right[k], e.right[k - 1], e.right[k + 1])))
            zdev = abs(e.pts[k][2] - (e.pts[k - 1][2] + (e.pts[k + 1][2] - e.pts[k - 1][2])
                                      * (e.cum[k] - e.cum[k - 1]) / (e.cum[k + 1] - e.cum[k - 1])))
            if dev > P["simplify_tol_m"] or (kind != KIND_TRANSITION and zdev > 0.005):
                fixed.append(c)
        fixed.append(b)
        stations = []
        for u, v in zip(fixed, fixed[1:]):
            n = max(1, int((v - u) / tstep + 1e-9)) if kind == KIND_TRANSITION else 1  # 조각 길이 tstep 이상 2·tstep 미만
            stations += [u + (v - u) * k / n for k in range(n)]
        stations.append(b)
        stations = sorted(set(stations))
        ri = len(mesh.regions)
        first = len(mesh.tris)
        rv, lv = [], []
        for s in stations:
            lxy, rxy = side_xy(s)
            zl, zr = heights(s, seg)
            lv.append(mesh.vertex(lxy, zl))
            rv.append(mesh.vertex(rxy, zr))
        for k in range(len(stations) - 1):
            # v1 띠와 같은 대각선 (오른쪽 뒤 ↔ 왼쪽 앞), ENU 에서 반시계
            mesh.tris.append((rv[k], rv[k + 1], lv[k + 1]))
            mesh.tris.append((rv[k], lv[k + 1], lv[k]))
            mesh.tri_region += [ri, ri]
        mesh.regions.append({"kind": KIND_NAMES[kind], "edge": e.id, "stations_mm": [q(s) for s in stations],
                             "right": rv, "left": lv, "tri_first": first, "tri_count": len(mesh.tris) - first})
        if abs(a - lo) < 1e-9 and open_lo:
            mesh.end_edges[frozenset((rv[0], lv[0]))] = open_lo
        if abs(b - hi) < 1e-9 and open_hi:
            mesh.end_edges[frozenset((rv[-1], lv[-1]))] = open_hi


def build_case(an, seeds, name, title=""):
    """seeds 노드가 속한 군집들과 그 진입부(전이 + 일반 띠 조금)의 국소 주행면 문서를 만든다."""
    nw = an.nw
    clusters = sorted({an.cluster_of[s] for s in seeds})
    mesh = Mesh()
    for c in clusters:
        if an.kind[c] == "end":
            raise SurfaceError("노드 %s 는 차수 1 이라 교차로 면이 없다" % c)
        build_core(mesh, an, c)
    done = []
    coverage = []
    for c in clusters:
        for nid in an.members[c]:
            for e, at_a in nw.inc[nid]:
                if e.id in an.absorbed or e.id in done:
                    continue
                done.append(e.id)
                plan = edge_plan(an, e)
                s0, s1 = plan[0][0], plan[-1][1]
                in_a = an.cluster_of[e.a] in clusters or an.kind[an.cluster_of[e.a]] == "end"
                in_b = an.cluster_of[e.b] in clusters or an.kind[an.cluster_of[e.b]] == "end"
                lo, hi = s0, s1
                if not in_b:
                    first = plan[0]
                    hi = min(s1, (first[1] if first[2] == KIND_TRANSITION else s0) + P["stub_m"])
                    if s1 - hi < 3.0:
                        hi = s1
                if not in_a:
                    last = plan[-1]
                    lo = max(s0, (last[0] if last[2] == KIND_TRANSITION else s1) - P["stub_m"])
                    if lo - s0 < 3.0:
                        lo = s0

                def end_kind(node, at_cut, inside):
                    if not at_cut:
                        return "open"  # 형태를 자른 곳 (전체 주행면에는 없는 끝)
                    if an.kind[an.cluster_of[node]] == "end":
                        return "end"   # 주행면의 실제 끝 (open_end / coverage_end)
                    return None if inside else "open"
                build_body(mesh, an, e, lo, hi, end_kind(e.a, lo == s0, in_a), end_kind(e.b, hi == s1, in_b))
                coverage.append({"edge": e.id, "from_mm": q(0.0 if lo == s0 and in_a else lo), "to_mm": q(e.L if hi == s1 and in_b else hi)})
    for c in clusters:
        for eid in mesh.groups[clusters.index(c)]["internal_edges"]:
            coverage.append({"edge": eid, "from_mm": 0, "to_mm": q(nw.edges[eid].L)})
    return assemble(an, mesh, name, title, list(seeds), coverage)


def assemble(an, mesh, name, title, seeds, coverage):
    nw = an.nw
    ecount = collections.Counter()
    for t in mesh.tris:
        for k in range(3):
            ecount[frozenset((t[k], t[(k + 1) % 3]))] += 1
    side, end, opn = [], [], []
    for t in mesh.tris:
        for k in range(3):
            a, b = t[k], t[(k + 1) % 3]
            key = frozenset((a, b))
            if ecount[key] == 1:
                {"end": end, "open": opn}.get(mesh.end_edges.get(key), side).extend((a, b))
    doc = collections.OrderedDict()
    doc["format"] = FORMAT
    doc["generator_version"] = GENERATOR_VERSION
    doc["attribution"] = list(nw.doc["attribution"])
    doc["license"] = "ODbL-1.0 (OpenStreetMap 파생 데이터베이스). 고도는 USGS 3DEP (퍼블릭 도메인)."
    doc["network"] = {"file": os.path.relpath(nw.path, ROOT).replace(os.sep, "/"), "format": nw.doc["format"], "sha256": nw.sha256}
    doc["coverage"] = {"kind": "case", "name": name, "title": title, "seed_nodes": seeds,
                       "edges": sorted(coverage, key=lambda c: c["edge"]),
                       "note": "국소 시험 형태. 전체 도로망 주행면이 아니다 (WD-045). open 경계는 형태를 자른 곳."}
    doc["coordinate_system"] = {
        "frame": "local_enu", "axes": ["east", "north", "up"], "units": "mm",
        "origin_llh": list(ORIGIN_LLH), "ellipsoid": "WGS84", "vertical_datum": "WGS84_ellipsoid",
        "to_unreal_cm": "X = east/10, Y = -north/10, Z = up/10 (+ 주행면 액터 위치)",
        "winding": "ENU 를 위에서 볼 때 반시계 (v1 RoadMesh::BuildRibbon 과 같은 방향)",
    }
    doc["parameters"] = dict(sorted(P.items()))
    doc["vertex_count"] = len(mesh.verts)
    doc["triangle_count"] = len(mesh.tris)
    doc["vertices_mm"] = [c for v in mesh.verts for c in v]
    doc["triangles"] = [i for t in mesh.tris for i in t]
    doc["triangle_region"] = list(mesh.tri_region)
    doc["regions"] = mesh.regions
    doc["junction_groups"] = mesh.groups
    doc["boundary_edges"] = {"side": side, "end": end, "open": opn}
    doc["excluded_edges"] = []
    doc["quality_summary"] = quality_summary(doc)
    return doc


def dumps(doc):
    """결정적 직렬화. 큰 배열은 한 줄, 영역·군집은 한 줄에 하나."""
    def c(v):
        return json.dumps(v, ensure_ascii=False, separators=(",", ":"))
    lines = []
    for k, v in doc.items():
        if k in ("regions", "junction_groups") and v:
            lines.append(' %s: [\n  %s\n ]' % (json.dumps(k), ",\n  ".join(c(x) for x in v)))
        elif isinstance(v, dict) and k not in ("boundary_edges",):
            lines.append(' %s: {\n  %s\n }' % (json.dumps(k), ",\n  ".join("%s: %s" % (json.dumps(kk), c(vv)) for kk, vv in v.items())))
        else:
            lines.append(' %s: %s' % (json.dumps(k), c(v)))
    return "{\n" + ",\n".join(lines) + "\n}\n"


# ── 읽은 문서에 대한 기하 계산 (생성 코드와 독립: 문서의 정점·삼각형만 본다)

class Surface:
    def __init__(self, doc):
        self.doc = doc
        v = doc["vertices_mm"]
        self.v = [(v[i], v[i + 1], v[i + 2]) for i in range(0, len(v), 3)]
        t = doc["triangles"]
        self.t = [(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]
        self.kind = [KIND_NAMES.index(doc["regions"][r]["kind"]) for r in doc["triangle_region"]]
        self.cell = 2000
        self.grid = collections.defaultdict(list)
        for ti, (a, b, c) in enumerate(self.t):
            xs = (self.v[a][0], self.v[b][0], self.v[c][0])
            ys = (self.v[a][1], self.v[b][1], self.v[c][1])
            for gx in range(min(xs) // self.cell, max(xs) // self.cell + 1):
                for gy in range(min(ys) // self.cell, max(ys) // self.cell + 1):
                    self.grid[(gx, gy)].append(ti)

    def locate(self, x_m, y_m):
        """점 (m) 을 덮는 삼각형들 [(삼각형 번호, 높이 m)]. 변 위의 점은 양쪽 삼각형이 모두 나온다."""
        x, y = x_m * 1000.0, y_m * 1000.0
        out = []
        for ti in self.grid.get((int(x // self.cell), int(y // self.cell)), ()):
            a, b, c = (self.v[i] for i in self.t[ti])
            den = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
            w1 = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / den
            w2 = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / den
            if w1 >= -1e-9 and w2 >= -1e-9 and w1 + w2 <= 1 + 1e-9:
                out.append((ti, (a[2] + w1 * (b[2] - a[2]) + w2 * (c[2] - a[2])) / 1000.0))
        return out

    def height(self, x_m, y_m):
        hits = self.locate(x_m, y_m)
        return hits[0][1] if hits else None

    def normal(self, ti):
        a, b, c = (self.v[i] for i in self.t[ti])
        ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        n = (uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx)
        ln = math.sqrt(n[0] ** 2 + n[1] ** 2 + n[2] ** 2)
        return (n[0] / ln, n[1] / ln, n[2] / ln)

    def gradient(self, ti):
        n = self.normal(ti)
        return (-n[0] / n[2], -n[1] / n[2])


def quality_summary(doc):
    """품질 요약. 문서의 정점·삼각형만으로 계산한다 (시험이 같은 함수를 다시 불러 대조)."""
    sf = Surface(doc)
    min_ang, max_edge, max_slope = 180.0, 0.0, 0.0
    by_kind = [0, 0, 0]
    for ti, (a, b, c) in enumerate(sf.t):
        pa, pb, pc = sf.v[a], sf.v[b], sf.v[c]
        min_ang = min(min_ang, min_angle_deg(pa, pb, pc))
        for u, v in ((pa, pb), (pb, pc), (pc, pa)):
            max_edge = max(max_edge, math.hypot(u[0] - v[0], u[1] - v[1]) / 1000.0)
        g = sf.gradient(ti)
        max_slope = max(max_slope, math.hypot(*g))
        by_kind[sf.kind[ti]] += 1
    em = {}
    for ti, t in enumerate(sf.t):
        for k in range(3):
            em[(t[k], t[(k + 1) % 3])] = ti
    worst_new = worst_strip = 0.0
    for (u, v), t1 in em.items():
        if u < v and (v, u) in em:
            t2 = em[(v, u)]
            n1, n2 = sf.normal(t1), sf.normal(t2)
            ang = math.degrees(math.acos(max(-1.0, min(1.0, n1[0] * n2[0] + n1[1] * n2[1] + n1[2] * n2[2]))))
            if sf.kind[t1] == KIND_STRIP and sf.kind[t2] == KIND_STRIP:
                worst_strip = max(worst_strip, ang)
            else:
                worst_new = max(worst_new, ang)
    return collections.OrderedDict([
        ("triangles", len(sf.t)), ("vertices", len(sf.v)),
        ("triangles_strip", by_kind[0]), ("triangles_transition", by_kind[1]), ("triangles_junction", by_kind[2]),
        ("min_angle_deg", round(min_ang, 3)), ("max_edge_m", round(max_edge, 3)),
        ("max_slope", round(max_slope, 4)),
        ("max_normal_change_deg", round(worst_new, 3)),
        ("max_normal_change_strip_inherited_deg", round(worst_strip, 3)),
    ])


# ── 기하 검증 (자문 8.1). 문서의 삼각망을, 그래프에서 독립적으로 다시 계산한 "의도한 주행 영역" 과 대조한다.

# 합격 기준. 자문 8절의 초기 기준을 그대로 쓴다. 느슨하게 고치지 않는다 — 못 넘으면 실패로 보고한다.
LIMITS = collections.OrderedDict([
    ("overlap_area_m2", 1e-6),               # 삼각형 쌍의 XY 겹침 넓이 합 (mm 정수 좌표의 부동소수 오차만 허용)
    ("coverage_margin_m", 0.05),             # 구멍·삐져나옴 표본에서 경계 근처 이만큼은 판정하지 않는다 (외곽 단순화 0.02 m 보다 큼)
    ("coverage_grid_m", 0.25),               # 표본 격자 간격
    ("min_angle_reject_deg", 2.0),           # 최소 내각: 이 미만은 생성 거부
    ("min_angle_goal_deg", 5.0),             # 최소 내각 목표
    ("max_grade", 0.20),                     # 최종 종단 경사 상한
    ("cross_slope_goal", 0.03),              # 국소 횡단 경사 목표
    ("cross_slope_review", 0.05),            # 횡단 경사: 넘으면 별도 검토
    ("normal_change_goal_deg", 2.0),         # 인접 삼각형 법선 변화 목표
    ("normal_change_review_deg", 3.0),       # 법선 변화: 넘으면 검토 (실패로 센다)
    ("overshoot_m", 0.03),                   # 전이 구간이 양 끝 높이 범위를 벗어나는 양 (원래 중심선이 벗어나는 만큼은 뺀다)
    ("wheel_step_mm", 20.0),                 # 바퀴선 5 cm 간격 높이 차
    ("wheel_grade_change", 0.05),            # 바퀴선 1 m 간격 종단 경사 변화
    ("wheel_track_m", 1.6),                  # 좌우 바퀴 간격
    ("wheel_turn_radius_m", 6.0),            # 교차로에서 도는 경로의 모깎기 반경
    ("wheel_max_turn_deg", 135.0),           # 이보다 크게 꺾는 진입부 쌍은 따라갈 수 없는 경로라 시험하지 않는다
])


def _clip_area(tri, clip):
    """삼각형 tri 를 삼각형 clip(반시계)으로 자른 넓이 (Sutherland–Hodgman)."""
    poly = [(float(p[0]), float(p[1])) for p in tri]
    for i in range(3):
        a, b = clip[i], clip[(i + 1) % 3]
        out = []
        for j in range(len(poly)):
            p, r = poly[j - 1], poly[j]
            dp = (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
            dr = (b[0] - a[0]) * (r[1] - a[1]) - (b[1] - a[1]) * (r[0] - a[0])
            if dp >= 0:
                out.append(p)
            if (dp > 0 and dr < 0) or (dp < 0 and dr > 0):
                t = dp / (dp - dr)
                out.append((p[0] + (r[0] - p[0]) * t, p[1] + (r[1] - p[1]) * t))
        poly = out
        if len(poly) < 3:
            return 0.0
    return abs(sum(poly[i - 1][0] * poly[i][1] - poly[i][0] * poly[i - 1][1] for i in range(len(poly)))) * 0.5


def check_topology(sf):
    v, t = sf.v, sf.t
    res = collections.OrderedDict()
    res["bad_index"] = sum(1 for tri in t for i in tri if not 0 <= i < len(v))
    res["duplicate_positions"] = len(v) - len({(p[0], p[1]) for p in v})
    res["degenerate_or_flipped"] = sum(1 for a, b, c in t if orient(v[a], v[b], v[c]) <= 0)
    res["duplicate_triangles"] = len(t) - len({frozenset(tri) for tri in t})
    directed = collections.Counter((tri[k], tri[(k + 1) % 3]) for tri in t for k in range(3))
    undirected = collections.Counter(frozenset(e) for e in directed.elements())
    res["edges_used_twice_same_direction"] = sum(1 for c in directed.values() if c > 1)
    res["edges_with_more_than_two_triangles"] = sum(1 for c in undirected.values() if c > 2)
    # T 접합: 어떤 변의 안쪽(끝점 제외) 1 mm 안에 놓인 다른 정점
    cell = 4000
    grid = collections.defaultdict(list)
    for i, p in enumerate(v):
        grid[(p[0] // cell, p[1] // cell)].append(i)
    tj = 0
    for e in undirected:
        a, b = tuple(e)
        pa, pb = v[a], v[b]
        for gx in range(min(pa[0], pb[0]) // cell, max(pa[0], pb[0]) // cell + 1):
            for gy in range(min(pa[1], pb[1]) // cell, max(pa[1], pb[1]) // cell + 1):
                for i in grid.get((gx, gy), ()):
                    if i != a and i != b and point_seg_dist2(v[i], pa, pb) <= 1.0:
                        tj += 1
    res["t_junctions"] = tj
    # 경계 변(삼각형 하나)이 문서의 boundary_edges 와 같은가
    b_doc = sf.doc["boundary_edges"]
    listed = collections.Counter()
    for key in ("side", "end", "open"):
        arr = b_doc[key]
        listed.update(frozenset((arr[i], arr[i + 1])) for i in range(0, len(arr), 2))
    actual = {e for e, c in undirected.items() if c == 1}
    res["boundary_list_mismatch"] = len(actual ^ set(listed)) + sum(1 for c in listed.values() if c > 1)
    return res


def check_overlap(sf):
    """XY 에서 삼각형끼리 겹친 넓이의 합 (m²) 과 가장 큰 한 쌍."""
    total = worst = 0.0
    seen = set()
    for cellt in sf.grid.values():
        for i in range(len(cellt)):
            for j in range(i + 1, len(cellt)):
                a, b = cellt[i], cellt[j]
                if (a, b) in seen:
                    continue
                seen.add((a, b))
                ta = [sf.v[k] for k in sf.t[a]]
                tb = [sf.v[k] for k in sf.t[b]]
                if (max(p[0] for p in ta) <= min(p[0] for p in tb) or max(p[0] for p in tb) <= min(p[0] for p in ta)
                        or max(p[1] for p in ta) <= min(p[1] for p in tb) or max(p[1] for p in tb) <= min(p[1] for p in ta)):
                    continue
                area = _clip_area(ta, tb) / 1e6
                total += area
                worst = max(worst, area)
    return collections.OrderedDict([("overlap_area_m2", total), ("worst_pair_m2", worst)])


def intended_area(nw, doc):
    """의도한 주행 영역: 형태가 덮는 엣지 구간의 띠(중심선 ± (반폭 + 갓길)) ∪ 군집 노드의 바깥 모서리 채움.
    생성 코드의 합집합·삼각분할과 독립적으로, 그래프의 중심선에서 직접 만든 다각형 목록이다."""
    polys = []
    for c in doc["coverage"]["edges"]:
        e = nw.edges[c["edge"]]
        s0, s1 = c["from_mm"] / 1000.0, c["to_mm"] / 1000.0
        stations = [s0] + [x for x in e.cum if s0 + 1e-6 < x < s1 - 1e-6] + [s1]
        for a, b in zip(stations, stations[1:]):
            _, la, ra = e.section(a)
            _, lb, rb = e.section(b)
            polys.append([ra, rb, lb, la])
    for g in doc["junction_groups"]:
        for nid in g["nodes"]:
            arms = nw.inc[nid]
            if len(arms) < 2:
                continue
            for k in range(len(arms)):
                w = _wedge(nw.pos[nid][:2], arms[k], arms[(k + 1) % len(arms)])
                if w:
                    polys.append(w)
    return polys


def check_coverage(sf, nw):
    """구멍(의도한 영역 안인데 삼각형이 없음)과 삐져나옴(삼각형이 있는데 의도한 영역 밖) 표본 수."""
    polys = intended_area(nw, sf.doc)
    boxes = [(min(p[0] for p in poly), min(p[1] for p in poly), max(p[0] for p in poly), max(p[1] for p in poly)) for poly in polys]
    step, margin = LIMITS["coverage_grid_m"], LIMITS["coverage_margin_m"]
    cell = 5.0
    grid = collections.defaultdict(list)
    for i, bx in enumerate(boxes):
        for gx in range(int(math.floor(bx[0] / cell)), int(math.floor(bx[2] / cell)) + 1):
            for gy in range(int(math.floor(bx[1] / cell)), int(math.floor(bx[3] / cell)) + 1):
                grid[(gx, gy)].append(i)

    def inside(x, y):
        for i in grid.get((int(math.floor(x / cell)), int(math.floor(y / cell))), ()):
            bx = boxes[i]
            if bx[0] <= x <= bx[2] and bx[1] <= y <= bx[3] and point_in_poly((x, y), polys[i]):
                return True
        return False

    x0, y0 = min(b[0] for b in boxes) - 1.0, min(b[1] for b in boxes) - 1.0
    x1, y1 = max(b[2] for b in boxes) + 1.0, max(b[3] for b in boxes) + 1.0
    holes = extras = inside_n = 0
    worst_hole = None
    offs = ((0, 0), (margin, 0), (-margin, 0), (0, margin), (0, -margin))
    ny, nx = int((y1 - y0) / step) + 1, int((x1 - x0) / step) + 1
    for iy in range(ny):
        y = y0 + iy * step + 0.0137  # 격자 선·정점과 정확히 겹치지 않게 조금 민다
        for ix in range(nx):
            x = x0 + ix * step + 0.0071
            flags = [inside(x + dx, y + dy) for dx, dy in offs]
            on_mesh = bool(sf.locate(x, y))
            if all(flags):
                inside_n += 1
                if not on_mesh:
                    holes += 1
                    worst_hole = worst_hole or (round(x, 3), round(y, 3))
            elif not any(flags) and on_mesh:
                extras += 1
    return collections.OrderedDict([("samples_inside", inside_n), ("holes", holes), ("extras", extras), ("first_hole_xy_m", worst_hole)])


def check_double_cover(sf, nw):
    """표본점이 서로 인접하지 않은 두 삼각형에 동시에 들어가는가 (겹침의 표본 확인. 변·정점 위는 제외하려 내부 점만)."""
    multi = 0
    for ti, (a, b, c) in enumerate(sf.t):
        pa, pb, pc = sf.v[a], sf.v[b], sf.v[c]
        cx, cy = (pa[0] + pb[0] + pc[0]) / 3000.0, (pa[1] + pb[1] + pc[1]) / 3000.0
        if len(sf.locate(cx, cy)) != 1:
            multi += 1
    return multi


def check_slopes(sf, nw):
    """띠·전이: 단면별 종단 경사(좌·우 경계)와 횡단 경사. 교차로 내부: 삼각형 경사 크기."""
    res = collections.OrderedDict([("max_grade_strip", 0.0), ("max_grade_transition", 0.0), ("max_cross_slope_strip", 0.0),
                                   ("max_cross_slope_transition", 0.0), ("max_slope_junction", 0.0), ("max_overshoot_m", 0.0)])
    # 교차로 내부: 삼각형 중심이 어떤 엣지의 띠 안(중심선에서 반폭 + 갓길 안)에 있으면, 그 엣지 진행 방향에 대한
    # 종단·횡단 성분을 잰다. 두 도로가 겹치는 곳에서는 한 도로의 종단 경사가 다른 도로의 횡단 경사다 — 도로마다 따로 센다.
    res["max_grade_junction"] = 0.0
    res["max_cross_slope_junction"] = 0.0
    segs = []
    for c in sf.doc["coverage"]["edges"]:
        e = nw.edges[c["edge"]]
        for i in range(len(e.pts) - 1):
            if e.cum[i + 1] >= c["from_mm"] / 1000.0 - 1e-6 and e.cum[i] <= c["to_mm"] / 1000.0 + 1e-6:
                segs.append((e.pts[i], e.pts[i + 1], e.half))
    for ti, k in enumerate(sf.kind):
        if k != KIND_JUNCTION:
            continue
        g = sf.gradient(ti)
        res["max_slope_junction"] = max(res["max_slope_junction"], math.hypot(*g))
        a, b, c = (sf.v[i] for i in sf.t[ti])
        px, py = (a[0] + b[0] + c[0]) / 3000.0, (a[1] + b[1] + c[1]) / 3000.0
        for p0, p1, half in segs:
            if point_seg_dist2((px, py), p0, p1) <= half * half:
                ux, uy = p1[0] - p0[0], p1[1] - p0[1]
                ln = math.hypot(ux, uy)
                res["max_grade_junction"] = max(res["max_grade_junction"], abs(g[0] * ux + g[1] * uy) / ln)
                res["max_cross_slope_junction"] = max(res["max_cross_slope_junction"], abs(-g[0] * uy + g[1] * ux) / ln)
    for r in sf.doc["regions"]:
        if r["kind"] == "junction":
            continue
        e = nw.edges[r["edge"]]
        name = r["kind"]
        st = [s / 1000.0 for s in r["stations_mm"]]
        for side in ("left", "right"):
            ids = r[side]
            for k in range(len(ids) - 1):
                p, n = sf.v[ids[k]], sf.v[ids[k + 1]]
                run = math.hypot(n[0] - p[0], n[1] - p[1])
                if run > 0:
                    res["max_grade_" + name] = max(res["max_grade_" + name], abs(n[2] - p[2]) / run)
            if name == "transition":
                zs = [sf.v[i][2] / 1000.0 for i in ids]
                lo, hi = min(zs[0], zs[-1]), max(zs[0], zs[-1])
                over = max(max(z - hi for z in zs), max(lo - z for z in zs), 0.0)
                # 원래 중심선(DEM)이 같은 구간에서 양 끝 범위를 벗어나는 만큼은 지형이므로 뺀다
                zc = [e.z(s) for s in st] + [e.pts[i][2] for i in range(len(e.cum)) if st[0] < e.cum[i] < st[-1]]
                clo, chi = min(e.z(st[0]), e.z(st[-1])), max(e.z(st[0]), e.z(st[-1]))
                natural = max(max(z - chi for z in zc), max(clo - z for z in zc), 0.0)
                res["max_overshoot_m"] = max(res["max_overshoot_m"], over - natural)
        for k in range(len(st)):
            l, rr = sf.v[r["left"][k]], sf.v[r["right"][k]]
            w = math.hypot(l[0] - rr[0], l[1] - rr[1])
            res["max_cross_slope_" + name] = max(res["max_cross_slope_" + name], abs(l[2] - rr[2]) / w)
    return collections.OrderedDict((k, round(v, 5)) for k, v in res.items())


def wheel_paths(nw, doc):
    """형태를 가로지르는 주행 경로(중심선, 교차로에서는 모깎기)의 목록. 진입부 쌍마다 하나."""
    cov = {c["edge"]: (c["from_mm"] / 1000.0, c["to_mm"] / 1000.0) for c in doc["coverage"]["edges"]}
    adj = collections.defaultdict(list)
    for eid in sorted(cov):
        e = nw.edges[eid]
        adj[e.a].append((e, e.b))
        adj[e.b].append((e, e.a))
    inner = {n for g in doc["junction_groups"] for n in g["nodes"]}
    ports = sorted(eid for eid, (s0, s1) in cov.items() if not (nw.edges[eid].a in inner and nw.edges[eid].b in inner))
    paths, skipped = [], 0

    def leg(e, start_node, s_from, s_to):
        s0, s1 = cov[e.id]
        a, b = max(s0, min(s1, s_from)), max(s0, min(s1, s_to))
        n = max(1, int(abs(b - a) / 0.25))
        return [e.section(a + (b - a) * k / n)[0][:2] for k in range(n + 1)]

    for i in range(len(ports)):
        for j in range(i + 1, len(ports)):
            e1, e2 = nw.edges[ports[i]], nw.edges[ports[j]]
            src = e1.a if e1.a in inner else e1.b
            dst = e2.a if e2.a in inner else e2.b
            # 군집 안의 최단 경로 (엣지 수가 적어 너비 우선으로 충분, 이웃은 id 순)
            prev = {src: None}
            queue = [src]
            while queue:
                u = queue.pop(0)
                for e, w in sorted(adj[u], key=lambda it: it[0].id):
                    if w in inner and w not in prev:
                        prev[w] = (u, e)
                        queue.append(w)
            if dst not in prev:
                continue
            chain = []
            u = dst
            while prev[u]:
                chain.append((prev[u][1], prev[u][0]))
                u = prev[u][0]
            chain.reverse()
            legs = [leg(e1, None, e1.L if src == e1.b else 0.0, 0.0 if src == e1.b else e1.L)[::-1]]
            for e, frm in chain:
                legs.append(leg(e, frm, 0.0 if frm == e.a else e.L, e.L if frm == e.a else 0.0))
            legs.append(leg(e2, dst, 0.0 if dst == e2.a else e2.L, e2.L if dst == e2.a else 0.0))
            pts, ok = list(legs[0]), True
            for nxt in legs[1:]:
                node = pts[-1]
                r = min(LIMITS["wheel_turn_radius_m"], 0.45 * _plen(pts), 0.45 * _plen(nxt))
                a_pt, a_keep = _back(pts, r)
                b_pt, b_keep = _back(nxt[::-1], r)
                d1 = (node[0] - a_pt[0], node[1] - a_pt[1])
                d2 = (b_pt[0] - node[0], b_pt[1] - node[1])
                turn = math.degrees(math.acos(max(-1.0, min(1.0, (d1[0] * d2[0] + d1[1] * d2[1]) / (math.hypot(*d1) * math.hypot(*d2) or 1.0)))))
                if turn > LIMITS["wheel_max_turn_deg"]:
                    ok = False
                    break
                curve = [((1 - t) ** 2 * a_pt[0] + 2 * t * (1 - t) * node[0] + t * t * b_pt[0],
                          (1 - t) ** 2 * a_pt[1] + 2 * t * (1 - t) * node[1] + t * t * b_pt[1]) for t in [k / 24.0 for k in range(25)]]
                pts = a_keep + curve + b_keep[::-1]
            if ok:
                paths.append((ports[i], ports[j], pts))
            else:
                skipped += 1
    return paths, skipped


def _plen(pts):
    return sum(math.hypot(b[0] - a[0], b[1] - a[1]) for a, b in zip(pts, pts[1:]))


def _back(pts, r):
    """폴리라인 끝에서 r 만큼 되돌아간 점과, 그 점까지의 앞부분."""
    acc = 0.0
    for k in range(len(pts) - 1, 0, -1):
        seg = math.hypot(pts[k][0] - pts[k - 1][0], pts[k][1] - pts[k - 1][1])
        if acc + seg >= r:
            t = (r - acc) / seg
            p = (pts[k][0] + (pts[k - 1][0] - pts[k][0]) * t, pts[k][1] + (pts[k - 1][1] - pts[k][1]) * t)
            return p, pts[:k] + [p]
        acc += seg
    return pts[0], [pts[0]]


def check_wheels(sf, nw):
    """바퀴 궤적(경로 좌우 wheel_track/2)을 5 cm 간격으로 표본해 높이 단차·1 m 경사 변화·접지 누락을 잰다."""
    paths, skipped = wheel_paths(nw, sf.doc)
    half = LIMITS["wheel_track_m"] * 0.5
    worst_step = worst_change = 0.0
    misses = samples = 0
    where_step = where_change = None
    for p1, p2, pts in paths:
        # 5 cm 로 재표본
        dense = [pts[0]]
        carry = 0.0
        for a, b in zip(pts, pts[1:]):
            seg = math.hypot(b[0] - a[0], b[1] - a[1])
            pos = 0.05 - carry
            while pos <= seg:
                dense.append((a[0] + (b[0] - a[0]) * pos / seg, a[1] + (b[1] - a[1]) * pos / seg))
                pos += 0.05
            carry = (carry + seg) % 0.05 if seg else carry
        for sign in (1.0, -1.0):
            zs = []
            for k in range(1, len(dense) - 1):
                tx, ty = dense[k + 1][0] - dense[k - 1][0], dense[k + 1][1] - dense[k - 1][1]
                ln = math.hypot(tx, ty) or 1.0
                x, y = dense[k][0] - ty / ln * half * sign, dense[k][1] + tx / ln * half * sign
                z = sf.height(x, y)
                samples += 1
                if z is None:
                    misses += 1
                zs.append((z, x, y))
            for k in range(1, len(zs)):
                if zs[k][0] is not None and zs[k - 1][0] is not None:
                    d = abs(zs[k][0] - zs[k - 1][0]) * 1000.0
                    if d > worst_step:
                        worst_step, where_step = d, (round(zs[k][1], 2), round(zs[k][2], 2))
            for k in range(0, len(zs) - 40):
                z0, z1, z2 = zs[k][0], zs[k + 20][0], zs[k + 40][0]
                if z0 is not None and z1 is not None and z2 is not None:
                    ch = abs((z2 - z1) - (z1 - z0))  # 1 m 구간 경사의 차 (구간 길이 1 m)
                    if ch > worst_change:
                        worst_change, where_change = ch, (round(zs[k + 20][1], 2), round(zs[k + 20][2], 2))
    return collections.OrderedDict([
        ("paths", len(paths)), ("paths_skipped_sharp_turn", skipped), ("samples", samples), ("misses", misses),
        ("max_step_mm_per_5cm", round(worst_step, 2)), ("max_step_xy_m", where_step),
        ("max_grade_change_per_1m", round(worst_change, 4)), ("max_grade_change_xy_m", where_change)])


def check_all(doc, nw):
    sf = Surface(doc)
    res = collections.OrderedDict()
    res["topology"] = check_topology(sf)
    res["overlap"] = check_overlap(sf)
    res["double_covered_centroids"] = check_double_cover(sf, nw)
    res["coverage"] = check_coverage(sf, nw)
    res["quality"] = quality_summary(doc)
    res["slopes"] = check_slopes(sf, nw)
    res["wheels"] = check_wheels(sf, nw)
    return res


def verdict(res):
    """기준에 못 미친 항목의 목록 (비어 있으면 통과). 목표(goal)에 못 미친 것은 따로 돌려준다."""
    fails, below_goal = [], []
    for k, v in res["topology"].items():
        if v:
            fails.append("%s=%s" % (k, v))
    if res["overlap"]["overlap_area_m2"] > LIMITS["overlap_area_m2"]:
        fails.append("겹침 넓이 %.6f m²" % res["overlap"]["overlap_area_m2"])
    if res["double_covered_centroids"]:
        fails.append("이중으로 덮인 삼각형 중심 %d" % res["double_covered_centroids"])
    if res["coverage"]["holes"]:
        fails.append("구멍 표본 %d" % res["coverage"]["holes"])
    if res["coverage"]["extras"]:
        fails.append("영역 밖 표본 %d" % res["coverage"]["extras"])
    qs, sl, wh = res["quality"], res["slopes"], res["wheels"]
    if qs["min_angle_deg"] < LIMITS["min_angle_reject_deg"]:
        fails.append("최소 내각 %.2f° < %.0f°" % (qs["min_angle_deg"], LIMITS["min_angle_reject_deg"]))
    elif qs["min_angle_deg"] < LIMITS["min_angle_goal_deg"]:
        below_goal.append("최소 내각 %.2f° (목표 %.0f°)" % (qs["min_angle_deg"], LIMITS["min_angle_goal_deg"]))
    if qs["max_normal_change_deg"] > LIMITS["normal_change_review_deg"]:
        fails.append("법선 변화 %.2f° > %.0f°" % (qs["max_normal_change_deg"], LIMITS["normal_change_review_deg"]))
    elif qs["max_normal_change_deg"] > LIMITS["normal_change_goal_deg"]:
        below_goal.append("법선 변화 %.2f° (목표 %.0f°)" % (qs["max_normal_change_deg"], LIMITS["normal_change_goal_deg"]))
    grade = max(sl["max_grade_strip"], sl["max_grade_transition"], sl["max_slope_junction"])
    if grade > LIMITS["max_grade"]:
        fails.append("경사 %.1f%% > 20%%" % (grade * 100))
    cross = max(sl["max_cross_slope_transition"], sl["max_cross_slope_junction"])
    if cross > LIMITS["cross_slope_review"]:
        fails.append("횡단 경사 %.1f%% > 5%%" % (cross * 100))
    elif cross > LIMITS["cross_slope_goal"]:
        below_goal.append("횡단 경사 %.1f%% (목표 3%%)" % (cross * 100))
    if sl["max_overshoot_m"] > LIMITS["overshoot_m"]:
        fails.append("전이 오버슈트 %.3f m" % sl["max_overshoot_m"])
    if wh["misses"]:
        fails.append("바퀴선 접지 누락 %d" % wh["misses"])
    if wh["max_step_mm_per_5cm"] > LIMITS["wheel_step_mm"]:
        fails.append("바퀴선 5 cm 단차 %.1f mm" % wh["max_step_mm_per_5cm"])
    if wh["max_grade_change_per_1m"] > LIMITS["wheel_grade_change"]:
        fails.append("바퀴선 1 m 경사 변화 %.1f%%p" % (wh["max_grade_change_per_1m"] * 100))
    return fails, below_goal


# ── 개발용 증거 그림 (위에서 본 삼각망, 높이를 색으로). 게임 화면에 쓰지 않는다.

def to_svg(doc, nw, title=""):
    sf = Surface(doc)
    xs, ys, zs = [p[0] for p in sf.v], [p[1] for p in sf.v], [p[2] for p in sf.v]
    x0, x1, y0, y1, z0, z1 = min(xs), max(xs), min(ys), max(ys), min(zs), max(zs)
    scale = 1100.0 / max(x1 - x0, y1 - y0)
    pad = 20.0

    def px(p):
        return "%.1f,%.1f" % (pad + (p[0] - x0) * scale, pad + 40 + (y1 - p[1]) * scale)

    def color(z):
        t = 0.0 if z1 == z0 else (z - z0) / float(z1 - z0)
        stops = ((38, 70, 160), (60, 170, 190), (120, 200, 110), (240, 215, 80), (215, 80, 50))
        f = t * (len(stops) - 1)
        i = min(int(f), len(stops) - 2)
        a, b = stops[i], stops[i + 1]
        return "#%02x%02x%02x" % tuple(int(round(a[k] + (b[k] - a[k]) * (f - i))) for k in range(3))

    w, h = pad * 2 + (x1 - x0) * scale, pad * 2 + 70 + (y1 - y0) * scale
    stroke = ("#20304a", "#7a2d8a", "#101010")
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%.0f" height="%.0f" viewBox="0 0 %.0f %.0f" font-family="sans-serif">' % (w, h, w, h),
           '<rect width="100%" height="100%" fill="#f4f4f2"/>',
           '<text x="%.0f" y="18" font-size="14">%s</text>' % (pad, title),
           '<text x="%.0f" y="36" font-size="11">높이 %.2f m (파랑) ~ %.2f m (빨강), ENU 위=북. 선 색: 남색=일반 띠, 보라=전이, 검정=교차로 내부. 삼각형 %d개</text>'
           % (pad, z0 / 1000.0, z1 / 1000.0, len(sf.t))]
    for ti, (a, b, c) in enumerate(sf.t):
        zm = (sf.v[a][2] + sf.v[b][2] + sf.v[c][2]) / 3.0
        out.append('<polygon points="%s %s %s" fill="%s" stroke="%s" stroke-width="0.4"/>' % (px(sf.v[a]), px(sf.v[b]), px(sf.v[c]), color(zm), stroke[sf.kind[ti]]))
    for key, col in (("side", "#000000"), ("end", "#d00000"), ("open", "#ff9900")):
        arr = doc["boundary_edges"][key]
        for i in range(0, len(arr), 2):
            p, r = sf.v[arr[i]], sf.v[arr[i + 1]]
            out.append('<polyline points="%s %s" fill="none" stroke="%s" stroke-width="1.6"/>' % (px(p), px(r), col))
    for g in doc["junction_groups"]:
        for nid in g["nodes"]:
            p = nw.pos[nid]
            out.append('<circle cx="%s" cy="%s" r="3" fill="#ffffff" stroke="#000"/>' % tuple(px((p[0] * 1000, p[1] * 1000)).split(",")))
            out.append('<text x="%s" y="%s" font-size="9" dx="5" dy="-4">%s</text>' % (tuple(px((p[0] * 1000, p[1] * 1000)).split(",")) + (nid,)))
    out.append("</svg>")
    return "\n".join(out) + "\n"
