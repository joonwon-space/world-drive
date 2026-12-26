#!/usr/bin/env python3
"""
도로망 주행면(보이지 않는 충돌 삼각망) 생성 모듈
(WD-044 — 도로망 2단계 ①: 데이터 계약 + 난제 교차로 기하 검증, WD-045 — ②: 전체 주행면 생성기).

도로망 그래프(santa_monica_network.json, OSM ODbL + USGS 3DEP)에서 "한 장의 공유 정점 삼각망" 을 만든다.
설계는 CONSULT-039 / D-16 · D-17: 일반 도로는 띠, 교차로·복잡한 이음부는 국소 삼각망, 접합부는 정점 공유,
교차로 높이는 통과 도로의 종단 형상 + 횡단 기울기(통과 도로가 없으면 경사 평면) + 좌우 경계별 3차 Hermite 전이,
붙은 교차로는 기하 충돌 영역으로 군집화.

build_network 가 도로망 전체의 주행면을, build_case 가 지정한 노드 주변의 국소 주행면(시험용 "형태")을 만든다.
겹침 분석·군집·높이 모델은 도로망 전체에 대해 한 번 계산한다(국소 결과가 전체 생성과 같다).
노드 id·엣지 id 로 갈리는 규칙은 없다.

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
GENERATOR_VERSION = 4  # 4: 차로 수 물려받기 + 차로 이음의 유지 폭을 차로 모델(방향별 차로·회전 전용 차로)로 (WD-054). 2: 통과 도로 높이 모델(D-17)·폭 전환·구멍 있는 군집·엣지 제외 (WD-045). 3: 폭 전환을 "차로 이음" 규칙으로 바꿈 — 넓은 폭을 유지한 뒤 좁힘, 여러 엣지에 걸쳐, 갈림의 쐐기 (WD-050)
ROOT = net.ROOT
CASES_DIR = os.path.join(ROOT, "Data", "Roads", "SurfaceCases")
SURFACE_OUT = os.path.join(ROOT, "Content", "WorldData", "Roads", "santa_monica_surface.json")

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
    "even_transition_m": 30.0,           # 높이를 거리 평균으로 고른 엣지(height_smoothing, WD-080 의 새 길)의 전이 길이. 가로 기울기가 풀리는 비틀림이 20 m 의 절반이 된다
    "even_node_fit_m": 10.0,             # 갈래가 모두 새 길인 노드의 높이를 이 거리 안의 중심선에 맞춘 평면과 견준다 (도로망의 노드는 고르지 않은 원래 값이다)
    "even_node_tol_m": 0.02,             # 그 평면에서 이보다 많이 튀면 평면의 높이로 옮긴다
    "transition_step_m": 1.0,            # 전이 구간 단면 간격 하한
    "transition_step_width_ratio": 0.1,  # 넓은 도로는 간격 = 폭 × 이 값 (얇은 삼각형 방지: atan(0.1) = 5.7°)
    "transition_overshoot_m": 0.02,      # 전이가 양 끝 높이 범위를 벗어나는 양의 상한: 넘으면 코어 쪽 끝의 기울기 맞춤을 줄인다 (검사 기준 0.03 m 보다 작게)
    "min_strip_m": 1.0,                  # 양쪽 전이 사이에 남는 일반 띠가 이보다 짧으면 한 번의 전이로 잇는다
    "simple_joint_min_angle_deg": 165.0,  # 차수 2 이고 두 방향 사이 각이 이 이상이면 "단순 이음" (전이 없음)
    "miter_max_span_deg": 60.0,          # 폭이 같은 바깥 모서리: 이 각까지는 마이터, 넘으면 둥근 이음
    "round_step_deg": 15.0,              # 둥근 이음의 각 간격
    "simplify_tol_m": 0.02,              # 외곽에서 이 거리 안의 거의 일직선 정점은 뺀다 (절단 단면 끝점은 유지)
    "outline_weld_m": 0.09,              # 교차로 외곽에서 이보다 짧은 변은 한 점으로 합친다 (WD-050 — 검사의 경계 여유 0.05 m 의 두 배보다 작게)
    "snap_tol_mm": 5,                    # 이 거리 안의 점은 같은 점으로 본다
    "core_grid_m": 3.0,                  # 여러 노드가 합쳐진 군집(높이가 한 평면이 아님)의 내부 격자 점 간격
    "core_grid_clearance_m": 1.2,        # 내부 격자 점과 외곽 사이 최소 거리
    "core_fan_min_deg": 5.0,             # 통과 도로 격자의 횡단 줄 점: 절단 단면의 끝점에서 본 부채꼴 각이 이보다 작아지는 점은 놓지 않는다 (WD-050 — 넓힌 띠의 긴 단면 옆)
    "core_center_clearance_m": 0.45,     # 통과 도로 중심선 위의 점과 외곽 사이 최소 거리 (절단 단면 옆 표본점을 살리려 작게)
    "plane_grade_span_m": 20.0,          # 평면 경사 맞춤에 쓰는 진입부 길이
    "plane_class_weight": {"primary": 4.0, "secondary": 3.0, "tertiary": 2.0, "other": 1.0},  # 평면 맞춤의 도로 등급별 가중 (legacy_role 을 쓰지 않는다)
    "through_min_angle_deg": 135.0,      # 두 갈래 사이 각이 이 이상이면 "거의 직선으로 이어진다" (통과 도로 후보, D-17)
    "through_cross_slope_max": 0.01,     # 통과 도로 코어의 횡단 기울기 상한. D-18: UE 실측(전이 구간의 잔물결)으로 3% → 1%
    "width_taper_ratio": 10.0,           # 차로 이음(WD-050): 넓은 폭을 유지한 뒤 가장자리를 1 m 좁히는 데 쓰는 길이 (1:10 — 40 km/h 의 차로 감소 구간)
    "width_level_insets_m": [1.0, 1.25],  # 차로 이음의 단계: A 의 가장자리에서 이만큼 안쪽 선까지 넓힌다. 1.0 = 차도 가장자리(갓길 제외) — 바깥 차로의 바깥 바퀴 밖 0.8 m, 1.25 = 차도 가장자리에서 0.25 m 안 — 바퀴 밖 0.55 m (검사의 여유 0.3 m + 0.25 m). 갓길까지(0) 넓히면 UE 에서 교차로 면이 거칠어졌다(13.9)
    "width_cut_growth_max_m": 5.0,       # 차로 이음: 넓혀서 절단 단면이 이보다 더 밀리는 후보는 낮추거나 뺀다 (비스듬한 교차로에서는 2~3 m 밀린다. 나란한 차도와 겹치면 수십 m)
    "width_hold_m": 30.0,                # 차로 이음: 넓은 길에서 좁은 길로 들어간 뒤 넓은 쪽 가장자리를 그대로 유지하는 거리 (검사의 lane_keep_after_m 과 같은 값)
    "lane_model_width_m": 3.5,            # 차로 모델(WD-054)의 차로 폭: 차를 놓는 자리·차로 유지 검사·차로 이음의 유지 폭에 쓴다. 충돌면의 폭(차로 수 × 3.5 m + 갓길)과는 별개의 값이다
    "lane_inherit_max_m": 30.0,          # 차로 수 물려받기(WD-054): lanes 태그가 없는 엣지가 이보다 짧고, 양 끝에서 같은 이름의 태그 있는 엣지로 곧게 이어지면 그 이웃의 차로 수를 쓴다 (width_hold_m 과 같은 값 — 유지 구간보다 짧은 조각)
    "exclude_max_grade": 0.20,           # 엣지 최대 종단 경사(그래프 max_grade)가 이보다 크면 만들지 않는다 (DEM 의심 — 경사 상한 20% 를 지형으로 만들 수 없다)
    "stub_m": 10.0,                      # 국소 형태에서 전이 뒤에 남기는 일반 띠 길이
    "min_station_gap_m": 0.5,            # 띠 단면 사이 최소 간격 (가까운 표본점은 생략 — 조건은 build_body)
    "plane_node_sep_m": 15.0,            # 군집 안의 차수 2 이하 노드는 다른 평면 노드에서 이만큼 떨어져야 자기 평면을 낸다
    "site_fade_m": 5.0,                  # 통과 도로가 있는 군집: 다른 엣지의 중심선(자기 DEM)이 힘을 얻는 거리 척도. 가중 = 폭·등급 / (거리² + 이 값²)
    "idw_power": 2.0,                    # 여러 노드가 합쳐진 군집: 노드 평면을 섞는 거리 역수 가중의 지수
}

KIND_STRIP, KIND_TRANSITION, KIND_JUNCTION = 0, 1, 2
KIND_NAMES = ("strip", "transition", "junction")


# 새 길의 노드를 옮기는 양의 상한 (_level_nodes). 결과를 바꾸는 값이 아니라 넘으면 실패시키는 안전장치라 P(파일에 적히는 생성 파라미터)에 넣지 않는다
EVEN_NODE_MAX_M = 0.05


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


def limit_core_slope(s0, z0, g0, s1, z1, g1, core_at_0, core_at_1, limit):
    """Hermite 가 양 끝 높이 범위를 limit 넘게 벗어나면, 끝의 기울기를 할선 기울기 쪽으로 줄인다 (이분법).
    끝에서 기울기가 덜 맞는 대신(그 단면에 작은 꺾임이 남는다) 전이 안에 웅덩이·둔덕이 생기지 않는다."""
    def over(a0, a1):
        lo, hi = min(z0, z1), max(z0, z1)
        worst = 0.0
        for k in range(1, 40):
            z = hermite(s0 + (s1 - s0) * k / 40.0, s0, z0, a0, s1, z1, a1)
            worst = max(worst, z - hi, lo - z)
        return worst
    if over(g0, g1) <= limit:
        return g0, g1
    sec = (z1 - z0) / (s1 - s0)
    # 먼저 코어 쪽 끝만 줄여 본다. 그래도 넘으면(띠 쪽 기울기가 원인) 띠 쪽 끝도 줄인다.
    for both in (False, True):
        m0, m1 = core_at_0 or both, core_at_1 or both
        if not (m0 or m1):
            continue
        lo_l, hi_l = 0.0, 1.0
        for _ in range(20):
            mid = (lo_l + hi_l) * 0.5
            if over(sec + (g0 - sec) * mid if m0 else g0, sec + (g1 - sec) * mid if m1 else g1) <= limit:
                lo_l = mid
            else:
                hi_l = mid
        g0, g1 = (sec + (g0 - sec) * lo_l if m0 else g0), (sec + (g1 - sec) * lo_l if m1 else g1)
        if over(g0, g1) <= limit + 1e-9:
            break
    return g0, g1


def hermite(s, s0, z0, g0, s1, z1, g1):
    """3차 Hermite. g 는 ds 에 대한 기울기."""
    ln = s1 - s0
    if ln <= 0:
        return z0
    t = (s - s0) / ln
    t2, t3 = t * t, t * t * t
    return (2 * t3 - 3 * t2 + 1) * z0 + (t3 - 2 * t2 + t) * ln * g0 + (-2 * t3 + 3 * t2) * z1 + (t3 - t2) * ln * g1


# ── 도로망 읽기

_CLASS_RANK = {"motorway": 6, "trunk": 5, "primary": 4, "secondary": 3, "tertiary": 2, "unclassified": 1, "residential": 1, "living_street": 0}


def class_rank(highway):
    """도로 등급의 순위 (클수록 큰 길). 연결로(_link)는 본선보다 반 단계 낮다."""
    base = highway[:-5] if highway.endswith("_link") else highway
    return _CLASS_RANK.get(base, 1) - (0.5 if highway.endswith("_link") else 0.0)


def class_weight(highway):
    base = highway[:-5] if highway.endswith("_link") else highway
    w = P["plane_class_weight"]
    return w.get(base, w["other"])


class Edge:
    """엣지 하나의 중심선(ENU m)과 띠 경계. 경계는 v1 런타임(RoadMesh::BuildRibbon)과 같은 규칙:
    표본점마다 앞뒤 점으로 접선을 구해 수평으로 반폭만큼 벌리고, 표본점 사이는 직선으로 잇는다."""

    def __init__(self, doc_edge):
        e = doc_edge
        self.id, self.a, self.b = e["id"], e["from"], e["to"]
        self.width = e["width_m"]
        self.half = e["width_m"] * 0.5 + P["shoulder_m"]
        self.main = e.get("legacy_role") == "main"  # v1 과의 비교(compare_surface_v1)에만 쓴다. 생성 규칙은 이 값을 보지 않는다
        self.even = "height_smoothing" in e  # 높이를 거리 평균으로 고른 새 길 (WD-080). 전이를 길게 잡는 데에만 쓴다
        self.name = e.get("name", "")
        self.highway = e.get("highway", "")
        self.rank = class_rank(self.highway)
        self.oneway = bool(e.get("oneway"))   # True = from → to 로만 달린다. 생성 규칙은 차로 이음의 방향(넓은 쪽 → 좁은 쪽으로 달릴 수 있는가)에만 쓴다
        self.lanes = int(e.get("lanes") or 1)
        # 차로 모델(WD-054)이 쓰는 태그: 방향별 차로 수(없으면 None)와 방향별 turn:lanes (왼쪽 → 오른쪽). forward = from → to
        self.lanes_tagged = e.get("lanes_source") == "osm:lanes"
        self.lanes_f, self.lanes_b = e.get("lanes_forward"), e.get("lanes_backward")
        self.turn_f, self.turn_b = list(e.get("turn_lanes_forward") or ()), list(e.get("turn_lanes_backward") or ())
        self.pts = [enu(p[0], p[1], p[3]) for p in e["points"]]
        n = len(self.pts)
        self.cum = [0.0]
        for i in range(1, n):
            self.cum.append(self.cum[-1] + math.hypot(self.pts[i][0] - self.pts[i - 1][0], self.pts[i][1] - self.pts[i - 1][1]))
        self.L = self.cum[-1]
        # 표본점마다의 반폭(갓길 포함). 차로 이음(WD-050)이 넓힌 곳이 아니면 어디서나 self.half.
        # **좌우가 같다**: 런타임(RoadSurfaceIndex)이 단면의 좌우 정점의 중점을 엣지의 중심선으로 쓴다 — 한쪽만 넓히면 중심선이 밀린다.
        self.halves = [self.half] * n
        self._offsets()

    def half_end(self, at_a):
        return self.halves[0 if at_a else -1]

    def _offsets(self):
        n = len(self.pts)
        self.left, self.right = [], []
        self.span = 2.0 * max(self.halves)     # 띠의 가장 넓은 곳의 폭 (단면 간격·절단 여유의 기준)
        for i in range(n):
            p0, p1 = self.pts[max(i - 1, 0)], self.pts[min(i + 1, n - 1)]
            tx, ty = p1[0] - p0[0], p1[1] - p0[1]
            ln = math.hypot(tx, ty)
            tx, ty = tx / ln, ty / ln
            c = self.pts[i]
            h = self.halves[i]
            self.left.append((c[0] - ty * h, c[1] + tx * h))  # 진행 방향의 지리적 왼쪽
            self.right.append((c[0] + ty * h, c[1] - tx * h))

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
    return max(P["min_station_gap_m"], e.span * P["transition_step_width_ratio"])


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


# ── 차로 (WD-050): 바깥 차로의 자리, 합법적인 방향, 직진 출구

def lane_allows_through(turn):
    """turn:lanes 한 칸이 직진을 허용하는가. 빈 값·none·through 포함이면 True (게임의 RoadLane::LaneAllowsThrough 와 같다)."""
    v = turn.strip()
    return v in ("", "none") or any(part.strip() in ("through", "none") for part in v.split(";"))


def lane_layout(e, forward):
    """차로 모델 (WD-054, D-20): 엣지 e 를 forward(from → to) 또는 그 반대로 달릴 때 **그 방향의 차로들**이 놓이는 자리.
    돌려주는 것 (n, inner, turns): 차로 수 n(태그가 없는 홀수 차로 길은 x.5), 가장 안쪽(왼쪽) 차로의 왼쪽 가장자리가 OSM 선에서
    진행 방향 오른쪽으로 떨어진 거리 inner(차로 폭 단위), 그 방향의 turn:lanes(개수가 n 과 같을 때만, 아니면 빈 목록).
      · 일방통행: 차로 전부가 OSM 선의 좌우에 반씩 (inner = −n/2). 거꾸로 달려도 같은 자리(좌우만 뒤집힌다).
      · 양방향 + lanes:forward/backward 가 있고 합이 lanes 를 넘지 않음: 그 방향의 차로만, OSM 선에서부터 (inner = 남는 차로의 절반 —
        가운데 공용 차로가 있으면 그 반만큼 띄운다). **OSM 선을 두 방향의 경계로 본다** — 포장의 한가운데인지는 모른다(계획 15장).
      · 그 밖(방향별 태그 없음·어긋남): 좌우 대칭 — 차로의 절반씩.
    게임의 RoadLaneModel::Layout 과 같은 규칙이다."""
    if e.lanes <= 1:
        return 1.0, -0.5, []
    if e.oneway:
        n, inner, turns = float(e.lanes), -e.lanes * 0.5, (e.turn_f if forward else [])
    else:
        f, b = e.lanes_f, e.lanes_b
        mine = f if forward else b
        if f is not None and b is not None and f + b <= e.lanes and mine >= 1:
            n, inner, turns = float(mine), (e.lanes - f - b) * 0.5, (e.turn_f if forward else e.turn_b)
        else:
            n, inner, turns = e.lanes * 0.5, 0.0, []
    return n, inner, (turns if len(turns) == n else [])


def lane_is_directional(e, forward):
    """양방향이고 방향별 차로 수(lanes:forward/backward)가 일관되어 lane_layout 이 그 방향의 차로만 센 엣지인가 (게임의 FRoadLaneLayout::bDirectional)."""
    if e.lanes <= 1 or e.oneway or e.lanes_f is None or e.lanes_b is None:
        return False
    return e.lanes_f + e.lanes_b <= e.lanes and (e.lanes_f if forward else e.lanes_b) >= 1


def lane_offset(e, forward, pick="default", lane_w=None):
    """차로 중심이 OSM 선에서 진행 방향 오른쪽으로 떨어진 거리 m (우측 통행). pick: "default" = 직진 가능한 차로 중 가장 오른쪽
    (회전 전용 차로를 건너뛴다. 직진 차로가 없으면 가장 오른쪽), "rightmost" = 가장 오른쪽 차로 (그 밖의 값도 가장 오른쪽).
    기본 차로의 자리는 "어느 가정(OSM 선 = 두 방향의 경계 / 포장의 한가운데)에서도 반대 방향 차로가 아닌 가장 안쪽" 이다 (D-20 보충 2, WD-056):
    max(min(b, c), L/2 − M + 0.5, inner + 0.5) — 방향별 차로 수가 일관된 양방향 엣지에서. 그 밖은 min(b, c) = b = c.
    차로 폭은 lane_model_width_m — 충돌면의 폭과 별개다. 다만 차로가 충돌면의 차도(중심선 ± 폭/2) 밖으로 나가지는 않게 자른다.
    (게임의 RoadLaneModel::OffsetCm 과 같은 규칙. 시험 운전자·복귀 자리·캡처 자리가 그것을 쓴다)"""
    lw = P["lane_model_width_m"] if lane_w is None else lane_w
    n, inner, turns = lane_layout(e, forward)
    k = 0
    if pick == "default" and turns:
        k = next((len(turns) - 1 - i for i in range(len(turns) - 1, -1, -1) if lane_allows_through(turns[i])), 0)
    limit = max(0.0, e.width * 0.5 - lw * 0.5)
    lanes = inner + n - k - 0.5
    if pick == "default" and e.lanes > 1:
        # 기본 차로 (D-20 보충 2, WD-056 — 계획 15.12). 두 가정: OSM 선이 (가) 두 방향의 경계(위의 값 b) / (나) 포장의 한가운데
        # (전체 차로를 좌우에 반씩 — WD-054 전의 식 c). 먼저 둘 중 안쪽(WD-054), 그다음 **어느 가정에서도 반대 방향 차로(·가운데 공용 차로)가
        # 아닌 자리까지** 바깥으로 올린다 (방향별 차로 수가 일관된 양방향 엣지에서만):
        #   (나)에서 그 방향의 차로는 [L/2 − M, L/2] → 차로 중심 ≥ L/2 − M + 0.5,  (가)에서는 [inner, inner + M] → 차로 중심 ≥ inner + 0.5.
        # 대칭·일방통행·한 차로는 b = c 이고 받침이 없다 — 전과 같은 값.
        lanes = min(lanes, e.lanes * 0.5 - k - 0.5)
        if lane_is_directional(e, forward):
            lanes = max(lanes, e.lanes * 0.5 - n + 0.5, inner + 0.5)
    return max(-limit, min(limit, lanes * lw))


_TURN_SIDES = {"right": -1, "slight_right": -1, "sharp_right": -1, "merge_to_right": -1,
               "left": 1, "slight_left": 1, "sharp_left": 1, "merge_to_left": 1}


def turn_exit_sides(nw, e, forward):
    """엣지 e 를 forward 로 달려 닿는 노드에서, 직진이 아닌(두 갈래 사이 각 < through_min_angle_deg) 합법 출구가 있는 쪽: {−1 오른쪽, +1 왼쪽}.
    차수 2 노드(이어지는 길이 하나)에서는 그 길이 곧지 않아도 '회전 출구' 가 아니다 — 모든 차로의 차가 그 길로 간다."""
    nid = e.b if forward else e.a
    arms = nw.inc[nid]
    if len(arms) <= 2:
        return set()
    at_in = next(a for f, a in arms if f is e)
    d_in = e.end_dir(at_in)
    tx, ty = -d_in[0], -d_in[1]   # 진행 방향
    sides = set()
    for f, at_f in arms:
        if f is e or not legal_out(f, nid):
            continue
        d2 = f.end_dir(at_f)
        ang = math.degrees(math.acos(max(-1.0, min(1.0, d_in[0] * d2[0] + d_in[1] * d2[1]))))
        if ang < P["through_min_angle_deg"]:
            sides.add(1 if tx * d2[1] - ty * d2[0] > 0.0 else -1)   # ENU: 반시계가 왼쪽
    return sides


def keep_lane_index(nw, e, forward):
    """지키는 차로가 오른쪽에서 몇 번째인가 (0 = 가장 오른쪽). 오른쪽 끝에서부터, **그 노드에 그 회전의 출구가 실제로 있는** 회전 전용 차로만
    건너뛴다 (CONSULT-050): "회전 전용 차로는 교차로 너머까지 지키지 않는다" 는 그 차로의 차가 그 노드에서 빠져나갈 수 있을 때만 맞다.
    출구가 없으면(차수 2 노드, 그 쪽에 길이 없는 교차로) 그 차로의 차도 직진 출구로 가므로 그 차로를 지킨다."""
    _, _, turns = lane_layout(e, forward)
    if not turns:
        return 0
    sides = turn_exit_sides(nw, e, forward)
    for i in range(len(turns) - 1, -1, -1):
        if lane_allows_through(turns[i]):
            return len(turns) - 1 - i
        parts = [p.strip() for p in turns[i].split(";") if p.strip()]
        wants = {_TURN_SIDES.get(p) for p in parts}
        # 모르는 값(reverse 등)만 있는 차로는 어느 쪽이든 회전 출구가 있으면 빠져나간다고 본다
        leaves = bool(wants & sides) if wants - {None} else bool(sides)
        if not leaves:
            return len(turns) - 1 - i
    return 0


def keep_lane_offset(nw, e, forward):
    """차로 이음과 차로 유지 검사가 지키는 차로의 자리 m. 지키는 차로 = keep_lane_index (직진 가능한 가장 오른쪽 차로 — 다만 그 노드에서
    빠져나갈 수 없는 회전 전용 차로는 건너뛰지 않는다). 그 자리를 두 가정으로 내어 **바깥쪽** 값:
      · OSM 선이 두 방향의 경계 (차로 모델 lane_layout): (inner + n − k − 0.5) × 차로 폭, 충돌면의 차도 안으로 자름
      · OSM 선이 포장의 한가운데 (WD-054 전의 식): 폭/2 − (폭/차로 수)·(k + 0.5)
    어느 가정이 맞는지 모르므로(계획 15장) 보이지 않는 충돌면은 넓은 쪽으로 잡는다(D-20). 차를 놓는 자리(lane_offset)는 이 값보다 바깥이 아니다."""
    if e.lanes <= 1:
        return 0.0
    lw = P["lane_model_width_m"]
    n, inner, _ = lane_layout(e, forward)
    k = keep_lane_index(nw, e, forward)
    limit = max(0.0, e.width * 0.5 - lw * 0.5)
    boundary = max(-limit, min(limit, (inner + n - k - 0.5) * lw))
    centered = e.width * 0.5 - e.width / e.lanes * (k + 0.5)
    return max(boundary, centered)


def lane_right_edge(nw, e, forward):
    """지키는 차로(keep_lane_offset)의 오른쪽 가장자리: OSM 선에서 오른쪽으로의 거리 m. 충돌면의 차도 가장자리(폭/2)를 넘지 않는다.
    차로 이음(WD-050)이 노드 뒤로 이어 가는 선이다 (WD-054 전에는 언제나 폭/2)."""
    return min(e.width * 0.5, keep_lane_offset(nw, e, forward) + P["lane_model_width_m"] * 0.5)


def rightmost_lane_offset(e):
    """가장 오른쪽 차로의 자리를 차로 태그의 해석 없이 낸 값 m: 폭/2 − (폭/차로 수)/2 (WD-050 의 식 그대로 — 방향별 차로·회전 차로를 보지 않는다).
    차로 유지 검사가 차수 2 노드에서 쓰는 **독립된** 기준이다: 생성기의 keep_lane_offset 이 바뀌어도 이 값은 따라 바뀌지 않는다."""
    return 0.0 if e.lanes <= 1 else e.width * 0.5 - e.width / e.lanes * 0.5


def lane_table(nw):
    """(엣지, 방향)마다 놓는 차로(default)와 지키는 차로(keep)의 자리 m — 경로 목록에 실어 게임의 차로 모델과 전부 대조한다 (CONSULT-050).
    일방통행의 역방향은 넣지 않는다. end_degree = 그 방향으로 달려 닿는 노드의 차수."""
    rows = []
    for e in nw.edges.values():
        for fwd in (True, False):
            if e.oneway and not fwd:
                continue
            rows.append(collections.OrderedDict([
                ("edge", e.id), ("forward", 1 if fwd else 0), ("default_m", round(lane_offset(e, fwd), 6)),
                ("keep_m", round(keep_lane_offset(nw, e, fwd), 6)), ("end_degree", len(nw.inc[e.b if fwd else e.a]))]))
    rows.sort(key=lambda r: (r["edge"], -r["forward"]))
    return rows


def legal_in(e, nid):
    """엣지 e 를 노드 nid 쪽으로 달릴 수 있는가 (일방통행은 from → to)."""
    return not e.oneway or e.b == nid


def legal_out(e, nid):
    return not e.oneway or e.a == nid


def straight_exits(nw, e_in, nid):
    """e_in 으로 nid 에 들어온 차가 '거의 직진' 으로 나갈 수 있는 엣지들 [(엣지, 노드가 from 쪽인가, 두 갈래 사이 각)] — 곧은 순.
    직진 = 두 갈래 사이 각이 through_min_angle_deg 이상(통과 도로 판정과 같은 값). 일방통행을 거스르는 출구는 없다."""
    at_in = next(a for f, a in nw.inc[nid] if f is e_in)
    d1 = e_in.end_dir(at_in)
    out = []
    for f, at_a in nw.inc[nid]:
        if f is e_in or not legal_out(f, nid):
            continue
        d2 = f.end_dir(at_a)
        ang = math.degrees(math.acos(max(-1.0, min(1.0, d1[0] * d2[0] + d1[1] * d2[1]))))
        if ang >= P["through_min_angle_deg"]:
            out.append((f, at_a, ang))
    out.sort(key=lambda it: (-it[2], it[0].id))
    return out


def _lane_frame(e, at_a, d):
    """노드(at_a 쪽 끝)에서 d 만큼 떨어진 단면의 (중심 xy, 노드에서 멀어지는 방향 기준 오른쪽 단위 벡터)."""
    c, l, r = e.section(e.from_node(at_a, d))
    ux, uy = r[0] - l[0], r[1] - l[1]
    ln = math.hypot(ux, uy)
    sgn = 1.0 if at_a else -1.0   # 노드가 from 쪽이면 멀어지는 방향 = 엣지의 진행 방향
    return (c[0], c[1]), (ux / ln * sgn, uy / ln * sgn)


class Network:
    def __init__(self, path=None, exclude=True):
        self.path = path or net.OUT
        with open(self.path, encoding="utf-8") as f:
            self.doc = json.load(f)
        self.sha256 = net.sha256(self.path)
        self.nodes = {n["id"]: n for n in self.doc["nodes"]}
        # 제외 규칙 (자문 8.1): 그래프가 잰 최대 종단 경사가 상한을 넘는 엣지는 주행면을 만들지 않는다.
        # 억지로 눌러 지형을 지어내지 않는다. 노드 id·엣지 id 로 고르지 않는다 — 경사 수치로만.
        degree0 = collections.Counter()
        for e in self.doc["edges"]:
            degree0[e["from"]] += 1
            degree0[e["to"]] += 1
        dropped = [e for e in self.doc["edges"] if exclude and e["max_grade"] > P["exclude_max_grade"]]
        gone = {e["id"] for e in dropped}
        self.edges = collections.OrderedDict((e["id"], Edge(e)) for e in self.doc["edges"] if e["id"] not in gone)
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
        self._level_nodes()
        self._inherit_lanes()
        self.excluded = []
        for e in dropped:
            ends = []
            for nid in (e["from"], e["to"]):
                after = len(self.inc.get(nid, ()))
                ends.append({"node": nid, "degree_before": degree0[nid], "degree_after": after,
                             "becomes": ("removed", "surface_end", "joint")[after] if after <= 2 else "junction"})
            self.excluded.append({"edge": e["id"], "name": e.get("name", ""), "length_m": e["length_m"], "max_grade": e["max_grade"],
                                  "reason": "max_grade %.4f > %.2f (DEM 의심: 절벽·옹벽 가장자리의 지반고로는 도로 종단을 만들 수 없다)"
                                            % (e["max_grade"], P["exclude_max_grade"]),
                                  "ends": ends})
        self._tapers()

    def _inherit_lanes(self):
        """차로 수 물려받기 (WD-054, D-20): `lanes` 태그가 없어 도로 등급으로 차로 수를 어림한 엣지가
          · lane_inherit_max_m 보다 짧고,
          · **양 끝에서** 같은 이름 · 같은 통행 방식(일방/양방)이고 `lanes` 태그가 있는 엣지로 곧게(through_min_angle_deg 이상) 이어지면
        두 이웃 가운데 차로가 적은 쪽의 차로 수(와 방향별 차로 수)를 쓴다 — 태그 있는 두 조각 사이의 짧은 조각은 태그가 빠진 것이지
        길이 좁아지는 곳이 아니다(6 → 2 → 5 같은 가짜 병목이 차로 이음의 넓힘을 키웠다). 줄이지는 않는다(어림값보다 클 때만).
        회전 차로는 물려받지 않는다. **그래프 파일은 바꾸지 않는다** — 주행면 파일의 lane_overrides 에 적어 런타임이 같은 값을 쓰게 한다.
        노드 id·엣지 id 로 갈리는 규칙은 없다."""
        self.lane_overrides = []
        docs = {d["id"]: d for d in self.doc["edges"]}
        picks = []
        for e in self.edges.values():
            if e.lanes_tagged or e.L >= P["lane_inherit_max_m"]:
                continue
            ends = []
            for nid, at in ((e.a, True), (e.b, False)):
                d1 = e.end_dir(at)
                best = None
                for f, at_f in self.inc[nid]:
                    if f is e or not f.lanes_tagged or f.name != e.name or not e.name or f.oneway != e.oneway:
                        continue
                    d2 = f.end_dir(at_f)
                    ang = math.degrees(math.acos(max(-1.0, min(1.0, d1[0] * d2[0] + d1[1] * d2[1]))))
                    if ang >= P["through_min_angle_deg"] and (best is None or (-ang, f.id) < (-best[2], best[0].id)):
                        best = (f, at_f, ang, at)
                if best:
                    ends.append(best)
            if len(ends) < 2:
                continue
            f, at_f, _, at = min(ends, key=lambda it: (it[0].lanes, it[0].id))
            if f.lanes <= e.lanes:
                continue
            # 이웃의 방향을 이 엣지의 방향으로 옮긴다: 이 엣지의 from 끝에서 만난 이웃이 그 노드를 to 로 두면(또는 to 끝의 이웃이 from 으로 두면) 같은 방향
            same = at != at_f
            lf, lb = (f.lanes_f, f.lanes_b) if same else (f.lanes_b, f.lanes_f)
            if e.oneway:
                lf, lb = f.lanes, 0
            picks.append((e, f, lf, lb))
        for e, f, lf, lb in picks:
            if lf is not None and lb is not None and lf + lb > f.lanes:
                raise SurfaceError("차로 수 물려받기: 이웃 %s 의 방향별 차로 합 %d 이 차로 수 %d 보다 크다 (런타임이 이 덮어쓰기를 거부한다)" % (f.id, lf + lb, f.lanes))
            d = dict(docs[e.id])
            width = f.lanes * net.br.LANE_WIDTH_M
            d.update({"lanes": f.lanes, "width_m": width, "lanes_forward": lf, "lanes_backward": lb})
            new = Edge(d)
            new.lanes_tagged = False
            self.lane_overrides.append(collections.OrderedDict([
                ("edge", e.id), ("lanes", f.lanes), ("width_m", width), ("lanes_forward", lf), ("lanes_backward", lb),
                ("from_edge", f.id), ("was_lanes", e.lanes), ("was_width_m", e.width)]))
            self.edges[e.id] = new
            for nid in (e.a, e.b):
                self.inc[nid] = [(new if g is e else g, at) for g, at in self.inc[nid]]
        self.lane_overrides.sort(key=lambda x: x["edge"])

    def _level_nodes(self):
        """새 길끼리 만나는 노드의 높이. 도로망은 엣지의 가운데만 거리 평균으로 고르고 양 끝은 원래 값을 둔다. 그래서 볼록한
        교차로에서는 노드 하나만 둘레의 고른 선 위로 솟아 면에 턱이 생긴다 (7th × Arizona 3.5 cm — UE 실측 21.5 cm/s, WD-080).
        둘레 중심선에 맞춘 평면에서 even_node_tol_m 넘게 튀는 노드만 그 평면의 높이로 옮긴다. 옛 길이 닿는 노드는 보지 않는다.
        **측정 잡음을 지우는 것이 아니다**: 두 곳 모두 USGS 격자에서 실제로 볼록한 땅이고, 매끄럽게 달리려고 실제보다 3.5 · 2.7 cm
        낮춘 것이다 (CONSULT-078). DEM 검사는 옮긴 뒤의 높이와 견주므로 이 차이를 보지 못한다 — 그래서 EVEN_NODE_MAX_M 을 넘으면 만들지 않는다."""
        self.leveled = {}
        for nid, arms in sorted(self.inc.items()):
            if len(arms) < 3 or not all(e.even for e, _ in arms):
                continue
            x0, y0, h0 = self.pos[nid]
            m = [[0.0] * 4 for _ in range(3)]
            for e, at_a in arms:
                for k in range(int(min(P["even_node_fit_m"], e.L)) + 1):
                    c = e.section(e.from_node(at_a, float(k)))[0]
                    row = (1.0, c[0] - x0, c[1] - y0, c[2] - h0)
                    for i in range(3):
                        for j in range(4):
                            m[i][j] += row[i] * row[j]
            for i in range(3):          # 세 갈래 이상이 만나는 노드라 언제나 풀린다
                for j in range(3):
                    if j != i:
                        f = m[j][i] / m[i][i]
                        m[j] = [a - f * b for a, b in zip(m[j], m[i])]
            d = m[0][3] / m[0][0]
            if abs(d) > EVEN_NODE_MAX_M:
                raise SurfaceError("노드 %s 의 높이를 %.0f mm 옮겨야 한다 (상한 %.0f mm): 언덕마루 같은 실제 지형을 깎게 된다"
                                   % (nid, d * 1000, EVEN_NODE_MAX_M * 1000))
            if abs(d) > P["even_node_tol_m"]:
                self.leveled[nid] = d
        for nid, d in self.leveled.items():
            self.pos[nid] = (self.pos[nid][0], self.pos[nid][1], self.pos[nid][2] + d)
            for e, at_a in self.inc[nid]:
                i = 0 if at_a else len(e.pts) - 1
                e.pts[i] = (e.pts[i][0], e.pts[i][1], e.pts[i][2] + d)

    def joint_angle(self, nid):
        """차수 2 노드의 두 갈래 사이 각 (180° = 직선)."""
        (e1, a1), (e2, a2) = self.inc[nid]
        d1, d2 = e1.end_dir(a1), e2.end_dir(a2)
        return math.degrees(math.acos(max(-1.0, min(1.0, d1[0] * d2[0] + d1[1] * d2[1]))))

    def _tapers(self):
        """차로 이음 후보 (WD-050 — WD-045 의 "폭 전환" 을 대신한다).
        원칙: **넓은 길의 바깥 차로를 그대로 가는 차가, 좁아지는 곳에서 면 밖으로 나가지 않는다.**
        모든 노드의 모든 합법적인 직진(들어오는 엣지 A → 두 갈래 사이 각 ≥ through_min_angle_deg 인 나가는 엣지 B, 일방통행을 거스르지 않는 것)
        마다, A 의 진행 방향 오른쪽 가장자리(중심선에서 A 의 반폭)를 노드 뒤로 이어 간 선을 B 의 띠가 덮게 한다:
          요구 반폭 g(d) = min( 곧게 이은 선까지의 거리, A 의 반폭 − max(0, 노드에서의 거리 − width_hold_m) / width_taper_ratio )
          · 앞의 항: 차도가 갈라지는 곳처럼 B 가 그 선 쪽으로 다가오면(갈라진 차도의 중심선은 넓은 길의 중심에서 시작한다) 선이 B 의
            제 폭 안으로 들어올 때까지만 메운다 — 쐐기.
          · 뒤의 항: 폭만 줄어드는 이음은 넓은 쪽 가장자리를 width_hold_m 동안 그대로 두고, 그 뒤 1 : width_taper_ratio 로 좁힌다.
        g 가 B 의 제 반폭으로 내려오면 끝난다. B 가 짧아 그 전에 끝나면 **다음 엣지로 이어 간다**(B 의 끝에서 다시 직진 출구들로 —
        교차로를 건너서도). 직진 출구가 없으면(T 자·끝) B 는 끝까지 넓다. 주행면을 줄이는 일은 없다(제 반폭이 하한).
        **띠는 좌우를 같이 넓힌다** — 필요한 것은 진행 방향 오른쪽뿐이지만, 런타임이 단면의 좌우 정점의 중점을 엣지의 중심선으로 쓰므로
        한쪽만 넓히면 중심선(복귀 자리·차로)이 밀린다. 그래서 분리 차도에서는 넓힌 띠가 마주 보는 차도와 겹칠 수 있다(아래의 단계).
        넓힌 폭의 상한은 A 의 반폭이고, 길이의 상한은 width_hold_m + 반폭 차 × width_taper_ratio (+ 표본점 간격)이다.
        반폭은 중심선 표본점에서만 정해지고 그 사이는 직선이다. 표본점 사이에서 요구에 못 미치는 곳: 첫 구간의 쐐기는 삼각형 하나를
        교차로 면에 더해 메우고(fills), 그 밖에는 표본점의 값을 올린다.
        후보마다 **단계**를 만든다(width_level_insets_m): A 의 가장자리(갓길 포함)까지 → 차도 가장자리(갓길 1 m 를 뺀 선)까지 →
        차도 가장자리에서 0.25 m 안쪽 선까지. 마지막 단계에서도 바깥 차로의 바깥 바퀴 밖으로 0.55 m 가 남는다(검사의 여유 0.3 m 보다 크다).
        실제 적용은 Analysis 가 한다: 넓힌 띠가 이웃 도로와 새로 겹쳐 흡수·군집 결과를 바꾸거나 절단 단면을 크게 밀면 한 단계씩 낮추고,
        마지막 단계로도 안 되면 뺀다(계단이 남는다 — taper_skipped, 그리고 차로 유지 검사가 잡는다).
        노드 id·엣지 id 로 갈리는 규칙은 없다."""
        self.taper_candidates = []
        self.taper_skipped = []
        self.taper_applied = []
        self.fills = collections.OrderedDict()
        self.tapers_resolved = False
        hold_m, ratio, fine = P["width_hold_m"], P["width_taper_ratio"], 0.25
        eps = 1e-6
        tol = 0.02   # 표본점 사이의 직선이 요구에 이만큼 못 미치는 것은 둔다 (단면 방향을 보간해서 생기는 mm 단위의 차)

        def chain(nid, e_in, at_in, e_out, at_out, r0, ang0, inset):
            """한 직진(e_in → e_out)의 조각들: A 의 가장자리 선이 중심선에서 r0 일 때."""
            d_in = e_in.end_dir(at_in)
            n0 = (-d_in[1], d_in[0])  # 진행 방향(-d_in)의 오른쪽
            x0, y0 = self.pos[nid][:2]
            pieces = []
            # 사슬: (엣지, 들어가는 끝, 시작 노드, 노드까지의 누적 거리, 곧게 이은 선의 한 점, 선의 오른쪽 법선, 지나온 엣지)
            stack = [(e_out, at_out, nid, 0.0, (x0 + n0[0] * r0, y0 + n0[1] * r0), n0, None, frozenset((e_in.id,)), None, ang0)]
            while stack:
                e, at_a, start, d0, p0, n_line, taper_from, seen, h_prev, ang = stack.pop()
                # 곧게 이은 선은 갈림·꺾이는 이음(단순 이음보다 크게 꺾이는 곳)에서만 본다. 거의 곧은 이음에서는 차가 중심선에서 같은 거리를
                # 지키며 길을 따라간다고 본다 — 두 중심선이 조금 어긋나 있어도(차로가 늘면서 OSM 중심선이 옆으로 밀린 곳) 넓은 쪽 폭을 유지한다
                forks = ang < P["simple_joint_min_angle_deg"]
                dist = e.cum if at_a else [e.L - c for c in reversed(e.cum)]  # 노드에서 표본점까지 (늘어나는 순)
                if taper_from is None and d0 + e.L >= hold_m - eps:
                    # 좁히기 시작하는 곳은 표본점에 맞춘다 (표본점 사이의 직선이 요구 아래로 내려가지 않게)
                    taper_from = d0 + next(d for d in dist if d0 + d >= hold_m - eps)

                def need(d, e=e, at_a=at_a, d0=d0, p0=p0, n_line=n_line, taper_from=taper_from, forks=forks, h_prev=h_prev):
                    c, u = _lane_frame(e, at_a, d)
                    den = u[0] * n_line[0] + u[1] * n_line[1]
                    if forks:
                        line = ((p0[0] - c[0]) * n_line[0] + (p0[1] - c[1]) * n_line[1]) / den if den > 0.2 else float("inf")
                    else:
                        line = h_prev if h_prev is not None else float("inf")   # 앞 엣지의 끝에서 지키던 거리를 넘지 않는다
                    follow = r0 - (max(0.0, d0 + d - taper_from) / ratio if taper_from is not None else 0.0)
                    return min(line, follow)

                steps = max(1, int(math.ceil(e.L / fine)))
                ds = [e.L * k / steps for k in range(steps + 1)]
                gs = [need(d) for d in ds]
                stop = next((k for k, g in enumerate(gs) if g <= e.half + eps), None)
                if stop == 0:
                    # 이 엣지는 들어서는 곳부터 충분히 넓다. 거의 곧은 이음이면 차는 같은 거리를 지키며 이 엣지를 지나간다 — 유지·좁힘이 끝나기
                    # 전에 이 엣지가 끝나고, 지키던 선이 **이 엣지의 제 선(이 엣지에서 지키는 차로의 가장자리)보다 바깥**이면 그 뒤의 엣지로 이어 간다
                    # (WD-054: 지키는 차로가 회전 전용 차로 안쪽인 엣지에서는 제 선이 폭/2 보다 안쪽이다. 전에는 모든 엣지의 선이 폭/2 여서
                    # 이 엣지에서 새로 시작하는 사슬이 같은 일을 했다)
                    far = e.b if at_a else e.a
                    g_end = need(e.L)
                    own = lane_right_edge(self, e, at_a) + P["shoulder_m"] - inset
                    if not forks and g_end > own + eps and len(self.inc[far]) > 1:
                        d_end = e.end_dir(not at_a)
                        c_end, u_end = _lane_frame(e, at_a, e.L)
                        for f, at_f, ang_f in straight_exits(self, e, far):
                            if f.id not in seen and f.id != e.id:
                                stack.append((f, at_f, far, d0 + e.L, (c_end[0] + u_end[0] * g_end, c_end[1] + u_end[1] * g_end),
                                              (-d_end[1], d_end[0]), taper_from, seen | {e.id}, g_end, ang_f))
                    continue
                if stop is not None:
                    gs = gs[:stop] + [e.half] * (len(gs) - stop)
                hs = [max(e.half, need(d)) if stop is None or d < ds[stop] else e.half for d in dist]
                hs[0] = max(e.half, gs[0])
                if h_prev is not None and abs(hs[0] - h_prev) < tol:
                    hs[0] = h_prev   # 거의 곧은 이음: 앞 엣지의 끝 값과 정확히 같게 (가장자리가 한 점에서 만난다)
                # 표본점 사이: 직선이 요구 아래로 내려가는 곳(요구가 꺾이는 곳)이 있으면 — 첫 구간은 쐐기 삼각형으로 메우고,
                # 그 밖에는 먼 쪽 표본점을, 그래도 모자라면 가까운 쪽도 그 구간의 최대 요구까지 올린다
                # (요구의 최대는 A 의 반폭이라 그보다 넓어지지 않는다).
                fill = None
                for i in range(len(dist) - 1):
                    da, db = dist[i], dist[i + 1]
                    inner = [(d, g) for d, g in zip(ds, gs) if da + eps < d < db - eps]

                    def covered(i=i, da=da, db=db, inner=inner):
                        return all(hs[i] + (hs[i + 1] - hs[i]) * (d - da) / (db - da) >= g - tol for d, g in inner)

                    if covered():
                        continue
                    if i == 0:
                        # 쐐기: 첫 구간에서 모자라는 곳은 곧게 이은 선과 B 의 가장자리 사이다 (B 가 그 선 쪽으로 꺾이는 갈림).
                        # 표본점을 올리면 갈림 앞의 띠가 A 의 폭만큼 뚱뚱해져 옆 갈래의 절단 단면까지 민다. 그러지 않고
                        # 노드 · 선의 시작점(앞 엣지의 가장자리 끝) · B 의 첫 표본점 가장자리를 잇는 삼각형을 교차로 면에 더한다.
                        # 모자라는 점이 모두 그 안(또는 선의 시작점보다 뒤 — 앞 엣지의 띠 안)이어야 한다. 아니면 아래의 방법으로.
                        c1, u1 = _lane_frame(e, at_a, db)
                        nx, ny = self.pos[start][:2]
                        tri = [(nx, ny), p0, (c1[0] + u1[0] * hs[1], c1[1] + u1[1] * hs[1])]
                        ok = poly_area2(tri) > 1e-6
                        for d, g in inner:
                            if not ok or hs[0] + (hs[1] - hs[0]) * (d - da) / (db - da) >= g - tol:
                                continue
                            c, u = _lane_frame(e, at_a, d)
                            pt = (c[0] + u[0] * (g - tol), c[1] + u[1] * (g - tol))
                            behind = (pt[0] - p0[0]) * -n_line[1] + (pt[1] - p0[1]) * n_line[0] < 0.0
                            ok = behind or point_in_poly(pt, tri)
                        if ok:
                            fill = {"node": start, "edge": e.id, "poly": [(round(x, 6), round(y, 6)) for x, y in tri]}
                            continue
                    top = max(g for _, g in inner)
                    hs[i + 1] = max(hs[i + 1], top)
                    if not covered():
                        hs[i] = max(hs[i], top)
                hs = [round(h, 6) for h in hs]
                if max(hs) <= e.half + eps:
                    continue
                pieces.append({"edge": e.id, "at_a": at_a, "node": start, "halves": hs, "dist": list(dist), "fill": fill})
                far = e.b if at_a else e.a
                if stop is not None or hs[-1] <= e.half + eps or len(self.inc[far]) <= 1:
                    continue
                c_end, u_end = _lane_frame(e, at_a, e.L)
                d_end = e.end_dir(not at_a)
                for f, at_f, ang_f in straight_exits(self, e, far):
                    if f.id not in seen and f.id != e.id:
                        stack.append((f, at_f, far, d0 + e.L, (c_end[0] + u_end[0] * hs[-1], c_end[1] + u_end[1] * hs[-1]),
                                      (-d_end[1], d_end[0]), taper_from, seen | {e.id}, hs[-1], ang_f))
            pieces.sort(key=lambda x: (x["edge"], x["at_a"]))
            return pieces

        for nid in sorted(self.inc):
            for e_in, at_in in sorted(self.inc[nid], key=lambda it: it[0].id):
                if not legal_in(e_in, nid):
                    continue
                for e_out, at_out, ang in straight_exits(self, e_in, nid):
                    # 이어 가는 선: 들어오는 방향에서 지키는 차로(keep_lane_offset — 직진 가능한 가장 오른쪽 차로)의 오른쪽 가장자리 (WD-054 — 전에는 폭/2).
                    # 단계의 inset 은 전과 같이 "가장자리(갓길 포함)에서 안쪽으로" 다: 1.0 = 그 선, 1.25 = 그 선에서 0.25 m 안쪽
                    edge_r = lane_right_edge(self, e_in, not at_in) + P["shoulder_m"]
                    levels = [chain(nid, e_in, at_in, e_out, at_out, edge_r - inset, ang, inset) for inset in P["width_level_insets_m"]]
                    if levels[0]:
                        self.taper_candidates.append({"node": nid, "edge_in": e_in.id, "edge": e_out.id, "extra": edge_r - e_out.half,
                                                      "levels": levels, "level": 0, "pieces": levels[0]})

    def apply_tapers(self, cands):
        """후보(사슬)들을 엣지의 반폭에 반영한다. 같은 엣지에 여러 사슬이 걸리면 표본점마다 큰 값."""
        touched = {e.id for e in self.edges.values() if max(e.halves) > e.half} | {p["edge"] for c in cands for p in c["pieces"]}
        for eid in touched:
            e = self.edges[eid]
            e.halves = [e.half] * len(e.pts)
        for c in cands:
            for p in c["pieces"]:
                e = self.edges[p["edge"]]
                hs = p["halves"] if p["at_a"] else p["halves"][::-1]   # 조각의 값은 노드에서 멀어지는 순
                e.halves = [max(a, b) for a, b in zip(e.halves, hs)]
        # 단순 이음(차수 2, 거의 직선)의 앞뒤 한 구간은 폭을 일정하게 둔다: 이음의 면(노드 ~ 절단 단면)에서 두 띠의 가장자리가
        # 중심선과 나란해야 폭이 같은 이음과 똑같이 만들어진다 (비스듬한 가장자리끼리 아주 얕은 각으로 만나면 합집합이 깨진다).
        folds = [nid for nid in sorted(self.inc) if len(self.inc[nid]) == 2 and self.joint_angle(nid) >= P["simple_joint_min_angle_deg"]]
        changed = True
        while changed:
            changed = False
            for nid in folds:
                # 넓힌 엣지끼리만 맞춘다. 넓히지 않은 쪽(계단의 넓은 엣지)의 폭으로 끌어올리지 않는다
                ends = [(f, (0, 1) if at else (len(f.pts) - 1, len(f.pts) - 2)) for f, at in self.inc[nid] if f.half_end(at) > f.half]
                if not ends:
                    continue
                v = max(f.halves[i] for f, idx in ends for i in idx)
                for f, idx in ends:
                    for i in idx:
                        if f.halves[i] < v:
                            f.halves[i] = v
                            touched.add(f.id)
                            changed = True
        for eid in sorted(touched):
            self.edges[eid]._offsets()
        self.taper_applied = list(cands)
        # 쐐기 삼각형 (노드 → [다각형]): 교차로 면의 합집합에 들어간다. 같은 것이 두 사슬에서 나오면 한 번만
        self.fills = collections.OrderedDict()
        for c in cands:
            for p in c["pieces"]:
                if p["fill"] and p["fill"]["poly"] not in self.fills.setdefault(p["fill"]["node"], []):
                    self.fills[p["fill"]["node"]].append(p["fill"]["poly"])

    def taper_doc(self):
        """주행면 파일의 width_tapers.applied: 넓힌 조각마다 하나 (사슬이 여러 엣지에 걸치면 엣지마다)."""
        out = []
        for c in self.taper_applied:
            for p in c["pieces"]:
                e = self.edges[p["edge"]]
                hs, dist = p["halves"], p["dist"]
                hold_i = 0
                while hold_i + 1 < len(hs) and hs[hold_i + 1] >= hs[0] - 1e-6:
                    hold_i += 1
                end_i = next((i for i in range(hold_i, len(hs)) if hs[i] <= e.half + 1e-6), len(hs) - 1)
                out.append({"node": p["node"], "edge": e.id,
                            "extra_half_m": round(hs[0] - e.half, 3), "hold_m": round(dist[hold_i], 3),
                            "length_m": round(dist[end_i] - dist[hold_i], 3), "to_edge_end": hs[-1] > e.half + 1e-6,
                            "max_extra_half_m": round(max(hs) - e.half, 3),
                            "from_node": c["node"], "from_edge": c["edge_in"], "inset_m": P["width_level_insets_m"][c["level"]]})
        out.sort(key=lambda x: (x["node"], x["edge"], x["from_node"], x["from_edge"]))
        return out


class ThroughPath:
    """군집을 거의 직선으로 지나는 통과 도로 (D-17). 엣지들을 진행 순서로 이은 중심선과, 그 위의 좌표계
    (진행거리 s, 왼쪽이 + 인 횡단 거리 t). 코어 높이 = 중심선 종단 형상 z(s) + 횡단 기울기 k(s) × t.
    구간 경계는 꺾임의 이등분선이라 (s, t) 가 구간 사이에서 이어진다."""

    def __init__(self, legs, member_nodes):
        self.legs = list(legs)                  # [(엣지, 정방향인가)] — 바깥 갈래, (흡수된 엣지들), 바깥 갈래
        self.edge_ids = [e.id for e, _ in legs]
        pts, halves = [], []
        self.leg_s0 = []                        # 갈래마다 경로 진행거리의 시작
        self.nodes = []                         # 경로가 지나는 군집 노드 [(노드 id, 경로 점 번호)]
        for k, (e, fwd) in enumerate(legs):
            seq = e.pts if fwd else e.pts[::-1]
            hs = e.halves if fwd else e.halves[::-1]
            if pts:
                self.nodes.append((member_nodes[k - 1], len(pts) - 1))
                # 이음 노드의 반폭은 두 엣지 가운데 넓은 쪽
                halves[-1] = max(halves[-1], hs[0])
                seq, hs = seq[1:], hs[1:]
            pts += seq
            halves += hs
        self.pts, self.halves = pts, halves
        self.cum = [0.0]
        for i in range(1, len(pts)):
            self.cum.append(self.cum[-1] + math.hypot(pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]))
        self.L = self.cum[-1]
        acc = 0.0
        for e, fwd in legs:
            self.leg_s0.append(acc)
            acc += e.L
        n = len(pts)
        self.seg = []                           # 구간 단위 방향
        for i in range(n - 1):
            dx, dy = pts[i + 1][0] - pts[i][0], pts[i + 1][1] - pts[i][1]
            ln = math.hypot(dx, dy)
            self.seg.append((dx / ln, dy / ln))
        self.tan = []                           # 점의 접선 = 앞뒤 구간 방향의 이등분
        for i in range(n):
            a = self.seg[max(i - 1, 0)]
            b = self.seg[min(i, n - 2)]
            tx, ty = a[0] + b[0], a[1] + b[1]
            ln = math.hypot(tx, ty)
            self.tan.append((tx / ln, ty / ln))
        self.node_s = [(self.cum[i], nid) for nid, i in self.nodes]
        self.k_nodes = [(s_, 0.0) for s_, _ in self.node_s]   # (진행거리, 횡단 기울기) — Analysis 가 채운다

    def station(self, e, s_edge):
        """엣지의 진행거리 → 경로 진행거리."""
        k = self.edge_ids.index(e.id)
        return self.leg_s0[k] + (s_edge if self.legs[k][1] else e.L - s_edge)

    def at(self, s):
        """경로 진행거리 s 의 (구간 번호, 구간 안 비율)."""
        s = max(0.0, min(self.L, s))
        i = min(max(bisect.bisect_right(self.cum, s) - 1, 0), len(self.cum) - 2)
        return i, (s - self.cum[i]) / (self.cum[i + 1] - self.cum[i])

    def z(self, s):
        i, u = self.at(s)
        return self.pts[i][2] + (self.pts[i + 1][2] - self.pts[i][2]) * u

    def half(self, s):
        i, u = self.at(s)
        return self.halves[i] + (self.halves[i + 1] - self.halves[i]) * u

    def k(self, s):
        ks = self.k_nodes
        if s <= ks[0][0]:
            return ks[0][1]
        for (s0, k0), (s1, k1) in zip(ks, ks[1:]):
            if s <= s1:
                return k0 + (k1 - k0) * (s - s0) / (s1 - s0)
        return ks[-1][1]

    def point(self, s, t):
        """(s, t) → (x, y). 표본점 사이에서는 양 끝 이등분선 방향을 보간한다 (project 의 역)."""
        i, u = self.at(s)
        a, b = self.pts[i], self.pts[i + 1]
        cx, cy = a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u
        if t == 0.0:
            return (cx, cy)
        # 구간 방향에 수직으로 t 만큼 — project 가 재는 t 와 같은 정의. s 는 이등분선 사이 비율로 다시 맞춘다
        d = self.seg[i]
        x, y = cx - d[1] * t, cy + d[0] * t
        ta, tb = self.tan[i], self.tan[i + 1]
        # 점 (x, y) 가 비율 u 의 자리에 오도록 구간 방향으로 민다: a_ = (P - a)·ta, b_ = (b - P)·tb, a_/(a_+b_) = u
        for _ in range(3):
            a_ = (x - a[0]) * ta[0] + (y - a[1]) * ta[1]
            b_ = (b[0] - x) * tb[0] + (b[1] - y) * tb[1]
            want = u * (a_ + b_)
            shift = want - a_
            x, y = x + d[0] * shift, y + d[1] * shift
        return (x, y)

    def project(self, x, y):
        """(x, y) → (s, t). 이등분선 사이에 드는 구간 가운데 중심선에 가장 가까운 것. 없으면 가장 가까운 점."""
        best = None
        for i in range(len(self.seg)):
            a, b = self.pts[i], self.pts[i + 1]
            ta, tb = self.tan[i], self.tan[i + 1]
            a_ = (x - a[0]) * ta[0] + (y - a[1]) * ta[1]
            b_ = (b[0] - x) * tb[0] + (b[1] - y) * tb[1]
            first, last = i == 0, i == len(self.seg) - 1
            if (a_ < -1e-9 and not first) or (b_ < -1e-9 and not last) or a_ + b_ <= 1e-12:
                continue
            u = a_ / (a_ + b_)
            d = self.seg[i]
            t = -(x - a[0]) * d[1] + (y - a[1]) * d[0]
            if best is None or abs(t) < abs(best[1]) - 1e-9:
                best = (self.cum[i] + max(0.0, min(1.0, u)) * (self.cum[i + 1] - self.cum[i]), t)
        if best is None:
            for i in range(len(self.seg)):
                a, d = self.pts[i], self.seg[i]
                ln = self.cum[i + 1] - self.cum[i]
                w = max(0.0, min(ln, (x - a[0]) * d[0] + (y - a[1]) * d[1]))
                px, py = a[0] + d[0] * w, a[1] + d[1] * w
                dist = math.hypot(x - px, y - py)
                if best is None or dist < abs(best[1]) - 1e-9:
                    sign = 1.0 if -(x - a[0]) * d[1] + (y - a[1]) * d[0] >= 0 else -1.0
                    best = (self.cum[i] + w, sign * dist)
        return best

    def height(self, x, y):
        s, t = self.project(x, y)
        return self.z(s) + self.k(s) * t

    def band_distance(self, x, y):
        """통과 도로의 띠(중심선 ± 반폭) 밖으로 나간 거리. 띠 안이면 0."""
        s, t = self.project(x, y)
        return max(0.0, abs(t) - self.half(s))


# ── 도로망 전체 분석: 겹침 → 절단 거리 → 흡수 엣지 → 군집 → 노드 평면 → 통과 도로

class _FillPiece:
    """겹침 탐색에서 쐐기 삼각형을 엣지의 띠 조각처럼 다루기 위한 껍데기 (양 끝이 같은 노드인 엣지처럼 보인다)."""

    def __init__(self, fid, nid, pos):
        self.id, self.a, self.b = fid, nid, nid
        self.pts = [pos, pos]


class Analysis:
    def __init__(self, nw):
        self.nw = nw
        self.problems = []  # 전체 도로망에서 찾은 문제 (형태와 무관한 것도 기록)
        self._scan()
        self._clusters()
        self._resolve_tapers()
        self._planes()
        self._through()
        self._carries()

    def _resolve_tapers(self):
        """차로 이음(Network._tapers 의 후보)을 적용한다. 넓힌 띠 때문에 흡수되는 엣지나 군집의 구성이 달라지거나 절단 단면이
        width_cut_growth_max_m 넘게 밀리면, 그 자리에 닿는 후보를 한 단계씩 낮추고(width_level_insets_m), 더 낮출 수 없으면 뺀다 —
        차로 이음은 겹침 분석의 결과를 바꾸지 않는 곳에만 남는다.
        하나만 낮춰서 풀리면 그것만 낮춘다. 끝에 낮춘 것들을 다시 올려 본다(함께 낮아졌을 뿐인 것을 되돌린다). 순서는 id 순 — 결정적."""
        nw = self.nw
        if nw.tapers_resolved or not nw.taper_candidates:
            nw.tapers_resolved = True
            return

        base_cut = dict(self.cut)

        def state():
            # 흡수된 엣지, 군집의 구성, 그리고 절단 단면이 크게 밀린 엣지 끝(넓힌 띠가 나란한 차도와 길게 겹친 것 — 군집은 그대로여도
            # 교차로 면이 그 차도를 따라 길게 늘어나고 두 띠 사이에 가는 틈이 남는다)
            far = frozenset(k for k, d in self.cut.items() if d > base_cut[k] + P["width_cut_growth_max_m"])
            return frozenset(self.absorbed), frozenset(frozenset(m) for m in self.members.values()), far

        def touches(c, bad):
            return c["node"] in bad or any(nw.edges[p["edge"]].a in bad or nw.edges[p["edge"]].b in bad for p in c["pieces"])

        def set_level(c, level):
            c["level"], c["pieces"] = level, c["levels"][level]

        def run(cands):
            nw.apply_tapers(cands)
            self._scan()
            self._clusters()
            return state()

        base = state()
        order = lambda c: (c["node"], c["edge_in"], c["edge"])  # noqa: E731
        allowed = sorted(nw.taper_candidates, key=order)
        last = len(P["width_level_insets_m"]) - 1
        while allowed:
            now = run(allowed)
            if now == base:
                break
            bad = set()
            for group in now[1] ^ base[1]:
                bad |= group
            for eid in now[0] ^ base[0]:
                bad |= {nw.edges[eid].a, nw.edges[eid].b}
            for eid, _nid in now[2]:
                bad |= {nw.edges[eid].a, nw.edges[eid].b}
            hit = [c for c in allowed if touches(c, bad)] or list(allowed)
            solved = False
            for c in hit:
                if c["level"] < last:
                    set_level(c, c["level"] + 1)
                    if run(allowed) == base:
                        solved = True
                        break
                    set_level(c, c["level"] - 1)
            if solved:
                break
            lower = [c for c in hit if c["level"] < last]
            for c in lower:
                set_level(c, c["level"] + 1)
            if not lower:
                for c in hit:
                    nw.taper_skipped.append({"node": c["node"], "edge": c["edge"], "from_edge": c["edge_in"], "step_m": round(2 * c["extra"], 3),
                                             "reason": "넓히면 이웃 도로와 새로 겹쳐 흡수·군집 결과가 달라진다"})
                allowed = [c for c in allowed if c not in hit]
        for c in allowed:
            while c["level"] > 0:
                set_level(c, c["level"] - 1)
                if run(allowed) != base:
                    set_level(c, c["level"] + 1)
                    break
        run(allowed)
        nw.taper_skipped.sort(key=lambda x: (x["node"], x["edge"], x["from_edge"]))
        nw.tapers_resolved = True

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
        # 차로 이음의 쐐기 삼각형도 겹침 탐색에 넣는다: 그 노드에 닿는 엣지의 절단 단면이 쐐기 밖으로 밀리고,
        # 노드를 공유하지 않는 엣지가 닿으면 한 군집이 된다 (띠의 조각과 같은 취급).
        for nid, polys in nw.fills.items():
            for k, poly in enumerate(polys):
                f = _FillPiece("fill:%s:%d" % (nid, k), nid, nw.pos[nid])
                quad = (poly[0], poly[1], poly[2], poly[2])
                xs, ys = [p[0] for p in quad], [p[1] for p in quad]
                item = (f, quad, min(xs), min(ys), max(xs), max(ys))
                for gx in range(int(math.floor(min(xs) / cell)), int(math.floor(max(xs) / cell)) + 1):
                    for gy in range(int(math.floor(min(ys) / cell)), int(math.floor(max(ys) / cell)) + 1):
                        grid[(gx, gy)].append(item)
        if self.fold_quads:
            msg = "띠가 접힌 구간(볼록 사각형이 아님): %s" % self.fold_quads
            if msg not in self.problems:
                self.problems.append(msg)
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
                                    # 가까운 끝이 차수 1(주행면의 끝 — 교차로 면이 없다)이면 반대쪽 끝의 면에 넣는다
                                    if len(nw.inc[end]) <= 1 and len(nw.inc[e.b if end == e.a else e.a]) > 1:
                                        end = e.b if end == e.a else e.a
                                    if not shares_a and not shares_b:
                                        fa = math.hypot(c[0] - f.pts[0][0], c[1] - f.pts[0][1])
                                        fb = math.hypot(c[0] - f.pts[-1][0], c[1] - f.pts[-1][1])
                                        self.foreign.append((e.id, end, f.id, f.a if fa <= fb else f.b))
                                d = s if end == e.a else e.L - s
                                reach[end] = max(reach[end], d)
            for nid in (e.a, e.b):
                deg = len(nw.inc[nid])
                margin = max(P["cut_margin_m"], e.span * P["cut_margin_width_ratio"])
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
        return self.nw.joint_angle(nid)

    def end_kind(self, nid):
        """엣지 끝이 닿는 곳의 종류: "end"(차수 1 — 주행면이 끝난다. 군집에 묶여 있어도) | "fold" | "plane" | "blend"."""
        return "end" if len(self.nw.inc[nid]) <= 1 else self.kind[self.cluster_of[nid]]

    def is_through_arm(self, e, nid):
        """엣지 e 가 nid 쪽 군집의 통과 도로 갈래인가."""
        tp = self.through.get(self.cluster_of[nid])
        return bool(tp) and e.id in tp.edge_ids

    def _planes(self):
        """노드마다 기준 평면 z = h0 + a·(x - x0) + b·(y - y0). h0 는 노드 높이로 고정.
        경사 (a, b) 는 진입부 띠의 경사 벡터(종단 경사 × 진행 방향, 횡단 0)의 가중 평균 —
        "평면과 각 진입부 띠 면의 경사 차" 의 가중 최소제곱 해다. 넓은 도로·등급이 높은 도로가 우선한다."""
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
                w = e.half * min(1.0, dist / 15.0) * class_weight(e.highway)
                gx += w * g * dx / dist
                gy += w * g * dy / dist
                wsum += w
            self.plane[nid] = (x0, y0, h0, gx / wsum, gy / wsum)
            self.weight[nid] = wsum

    def _through(self):
        """군집마다 통과 도로를 찾는다 (D-17). 통과 도로 = 군집 밖에서 들어와 (흡수된 엣지를 거쳐) 밖으로 나가는 경로 가운데
        지나는 노드마다 꺾임이 작은 것(두 갈래 사이 각 ≥ through_min_angle_deg). 여럿이면 도로 등급 → 폭 → 곧음 순으로 고른다.
        legacy_role 은 보지 않는다. 단순 이음(fold)·끝(end)은 해당 없음."""
        nw = self.nw
        self.through = {}
        for c in sorted(self.members):
            if self.kind[c] not in ("plane", "blend"):
                continue
            ms = set(self.members[c])
            cands = []

            def straight(nid, e_in, a_in, e_out, a_out):
                d1, d2 = e_in.end_dir(a_in), e_out.end_dir(a_out)
                ang = math.degrees(math.acos(max(-1.0, min(1.0, d1[0] * d2[0] + d1[1] * d2[1]))))
                return ang if ang >= P["through_min_angle_deg"] else None

            def walk(nid, e_in, a_in, legs, nodes, bend):
                for e, at_a in nw.inc[nid]:
                    if e is e_in or any(e is l for l, _ in legs):
                        continue
                    ang = straight(nid, e_in, a_in, e, at_a)
                    if ang is None:
                        continue
                    legs2, bend2 = legs + [(e, at_a)], bend + (180.0 - ang)
                    other = e.b if at_a else e.a
                    if e.id in self.absorbed:
                        if other in ms and other not in nodes:
                            if len(nw.inc[other]) == 1:
                                cands.append((legs2, nodes, bend2))  # 통과 도로가 군집 안에서 주행면 끝(차수 1)으로 나간다
                            else:
                                walk(other, e, not at_a, legs2, nodes + [other], bend2)
                    elif not (e.a in ms and e.b in ms):
                        cands.append((legs2, nodes, bend2))

            for nid in sorted(ms):
                for e, at_a in nw.inc[nid]:
                    if e.id in self.absorbed or (e.a in ms and e.b in ms):
                        continue
                    walk(nid, e, at_a, [(e, not at_a)], [nid], 0.0)
            best = None
            for legs, nodes, bend in cands:
                if legs[-1][0].id not in self.absorbed and legs[0][0].id > legs[-1][0].id:
                    continue  # 같은 경로의 반대 방향
                key = (min(e.rank for e, _ in legs), min(e.width for e, _ in legs), -round(bend, 6),
                       tuple(-ord(ch) for ch in "|".join(e.id for e, _ in legs)))
                if best is None or key > best[0]:
                    best = (key, legs, nodes)
            if best is None:
                continue
            tp = ThroughPath(best[1], best[2])
            tp.k_nodes = [(s_, self._cross_grade(tp, s_, nid)) for s_, nid in tp.node_s]
            self.through[c] = tp

    def _carries(self):
        """새 길(height_smoothing)에서 교차로와 단순 이음 사이의 몸통이 짧으면, 전이가 이음을 지나 다음 엣지까지 간다.
        OSM 은 곧은 길을 차로 수가 바뀌는 자리마다 끊는다. 이음에서 가로 기울기를 0 으로 맞추면 12~15 m 안에 비틀려 거칠다
        (UE 실측 18 cm/s, WD-080). 이음을 지나는 동안에도 높이 = 중심선 + 가로 기울기 × 횡단 거리 × (1 → 0 으로 가는 Hermite)."""
        self.carry = {}  # 단순 이음의 군집 → (안쪽 엣지, 바깥 엣지, 안쪽 몸통 길이, 전체 길이, 안쪽 엣지 기준 횡단 기울기, 바깥 엣지 기준)
        T = P["even_transition_m"]
        for c in sorted(self.members):
            if self.kind[c] != "fold":
                continue
            nid = self.members[c][0]
            pair = self.nw.inc[nid]
            if not all(e.even for e, _ in pair):
                continue
            for (x, x_at_a), (y, y_at_a) in (pair, pair[::-1]):
                far = x.b if x_at_a else x.a
                if self.end_kind(far) not in ("plane", "blend") or not self.is_through_arm(x, far):
                    continue
                d = self.cut[(x.id, nid)] + self.cut[(y.id, nid)]
                inner = x.L - self.cut[(x.id, nid)] - self.cut[(x.id, far)]
                y_far = y.b if y_at_a else y.a
                rest = T - inner - d
                room = y.L - self.cut[(y.id, nid)] - self.cut[(y.id, y_far)] - max(P["min_strip_m"], station_gap(y))
                if self.end_kind(y_far) in ("plane", "blend"):
                    room -= P["transition_m"]
                elif self.end_kind(y_far) == "fold":
                    room *= 0.5  # 반대쪽 이음에서도 들어올 수 있다
                rest = min(rest, room)
                if inner >= T or rest < 2.0 * P["transition_step_m"]:
                    continue
                # 전이가 끝나는 단면은 표본점 옆을 피해 조금 옮겨진다 (edge_plan 과 같은 셈) — 거기서 정확히 0 이 되게 한다
                s0, s1 = self.cut[(y.id, y.a)], y.L - self.cut[(y.id, y.b)]
                rest = clear_of_samples(y, s0 + rest, 1.0) - s0 if y_at_a else s1 - clear_of_samples(y, s1 - rest, -1.0)
                tp = self.through[self.cluster_of[far]]
                k = tp.k(tp.station(x, self.cut[(x.id, far)] if not x_at_a else x.L - self.cut[(x.id, far)]))
                fwd = tp.legs[tp.edge_ids.index(x.id)][1]
                kx = k if fwd else -k
                # 안쪽 엣지의 방향으로 이음을 지나면 바깥 엣지는 (이음이 x.b 이고 y.a 이면) 같은 방향이다
                ky = kx if x_at_a != y_at_a else -kx
                self.carry[c] = (x, y, inner, inner + d + rest, kx, ky)
                break

    def carry_at(self, c, e, s):
        """이음 c 를 지나는 전이에서 엣지 e 의 진행거리 s 의 횡단 기울기 (왼쪽이 높으면 +)."""
        x, y, inner, total, kx, ky = self.carry[c]
        nid = self.members[c][0]
        d = s if e.a == nid else e.L - s
        u = inner + self.cut[(x.id, nid)] + (-d if e is x else d)
        return (kx if e is x else ky) * hermite(max(0.0, min(total, u)), 0.0, 1.0, 0.0, total, 0.0, 0.0)

    def _cross_grade(self, tp, s_node, nid):
        """통과 도로의 노드에서 횡단 기울기 k (왼쪽이 높으면 +). 통과 도로가 아닌 갈래 j 의 바깥 방향 d_j 와 종단 경사 g_j 에 대해
        (통과 도로 종단 경사 g_t·t̂ + k·n̂)·d_j = g_j 의 가중 최소제곱 해. 상한 through_cross_slope_max 로 자른다."""
        x0, y0, h0 = self.nw.pos[nid]
        idx = min(range(len(tp.cum)), key=lambda j: abs(tp.cum[j] - s_node))
        tx, ty = tp.tan[idx]
        nx, ny = -ty, tx
        span = P["plane_grade_span_m"]
        s0, s1 = max(0.0, s_node - span), min(tp.L, s_node + span)
        g_t = (tp.z(s1) - tp.z(s0)) / (s1 - s0)
        num = den = 0.0
        for e, at_a in self.nw.inc[nid]:
            if e.id in tp.edge_ids:
                continue
            c = e.section(e.from_node(at_a, min(e.L, span)))[0]
            dx, dy = c[0] - x0, c[1] - y0
            dist = math.hypot(dx, dy)
            dx, dy = dx / dist, dy / dist
            g = (c[2] - h0) / dist
            w = e.half * min(1.0, dist / 15.0) * class_weight(e.highway)
            lat = nx * dx + ny * dy
            num += w * lat * (g - g_t * (tx * dx + ty * dy))
            den += w * lat * lat
        if den < 1e-9:
            return 0.0
        lim = P["through_cross_slope_max"]
        return max(-lim, min(lim, num / den))

    def site_lines(self, cluster):
        """통과 도로가 있는 군집에서, 통과 도로가 아닌 엣지가 코어 안에 있는 부분 [(엣지, 시작, 끝, 가중)].
        흡수된 엣지는 전체, 갈래는 노드~절단 단면."""
        tp = self.through[cluster]
        out, seen = [], set()
        for nid in self.members[cluster]:
            for e, at_a in self.nw.inc[nid]:
                if e.id in tp.edge_ids or e.id in seen:
                    continue
                w = e.half * class_weight(e.highway)
                if e.id in self.absorbed:
                    seen.add(e.id)
                    out.append((e, 0.0, e.L, w))
                elif len(self.nw.inc[nid]) > 1 and self.cut[(e.id, nid)] > 1e-6:
                    d = self.cut[(e.id, nid)]
                    out.append((e, 0.0, d, w) if at_a else (e, e.L - d, e.L, w))
        return out

    def plane_nodes(self, cluster):
        """통과 도로가 없는 군집에서 자기 평면을 내는 노드: 차수 3 이상과 바깥 갈래가 붙는 노드는 모두, 그 밖(흡수된 엣지 사이의 이음점·끝점)은
        이미 고른 노드에서 plane_node_sep_m 이상 떨어졌을 때만 — 가까운 작은 노드의 평면이 면을 끌고 가지 않게.
        평면이 없는 노드의 높이는 지켜지지 않는다(잔차는 check_dem 이 잰다). 통과 도로가 있는 군집은 site_lines 를 쓴다."""
        ms = self.members[cluster]
        sep = P["plane_node_sep_m"]
        # 차수 3 이상이거나 군집 밖으로 나가는 갈래(띠가 붙는 곳)가 있는 노드는 제 높이를 지킨다
        chosen = [m for m in ms if len(self.nw.inc[m]) >= 3
                  or (len(self.nw.inc[m]) >= 2 and any(e.id not in self.absorbed for e, _ in self.nw.inc[m]))]
        rest = sorted((m for m in ms if m not in chosen), key=lambda m: (-self.weight[m], m))
        for m in rest:
            x, y = self.nw.pos[m][:2]
            if not chosen or all(math.hypot(x - self.nw.pos[c][0], y - self.nw.pos[c][1]) >= sep for c in chosen):
                chosen.append(m)
        return sorted(chosen)

    def zcore(self, cluster):
        """군집의 교차로 면 높이 함수 z(x, y)."""
        ms = self.members[cluster]
        kind = self.kind[cluster]
        tp = self.through.get(cluster)
        pw = P["idw_power"] * 0.5
        if tp:
            # 통과 도로의 띠 안: 중심선 종단 형상 + 횡단 기울기 (정확히).
            # 띠 밖: 그 면과, 군집 안에 있는 다른 엣지들의 "자기 중심선 높이(DEM)" 를 섞는다. 통과 도로 면의 가중은
            # 띠에서 나간 거리 제곱의 역수(띠 경계에서 무한대 — 이어진다), 다른 엣지의 가중은 폭·등급 / (중심선까지 거리² + site_fade²).
            # → 띠 바로 옆에서는 통과 도로 면, 멀어질수록(길게 흡수된 엣지·비스듬히 오래 겹치는 갈래) 그 도로의 DEM 으로 돌아간다.
            lines = self.site_lines(cluster)
            if not lines:
                return tp.height
            w_t = max(e.half * class_weight(e.highway) for e, _ in tp.legs)
            fade2 = P["site_fade_m"] ** 2

            def zt(x, y):
                s_, t = tp.project(x, y)
                z_t = tp.z(s_) + tp.k(s_) * t
                d = abs(t) - tp.half(s_)
                if d <= 1e-6:
                    return z_t
                w = w_t / (d * d) ** pw
                num, den = w * z_t, w
                for e, s_lo, s_hi, we in lines:
                    best = None
                    i0, _ = e.locate(s_lo)
                    i1, _ = e.locate(s_hi)
                    for i in range(i0, i1 + 1):
                        ax, ay = e.pts[i][0], e.pts[i][1]
                        vx, vy = e.pts[i + 1][0] - ax, e.pts[i + 1][1] - ay
                        u = ((x - ax) * vx + (y - ay) * vy) / (vx * vx + vy * vy)
                        sc = max(s_lo, min(s_hi, e.cum[i] + u * (e.cum[i + 1] - e.cum[i])))
                        c = e.section(sc)[0]
                        d2 = (x - c[0]) ** 2 + (y - c[1]) ** 2
                        if best is None or d2 < best[0] - 1e-12:
                            best = (d2, c[2])
                    w = we / (best[0] + fade2) ** pw
                    num += w * best[1]
                    den += w
                return num / den
            return zt
        if kind == "plane":
            x0, y0, h0, a, b = self.plane[ms[0]]
            return lambda x, y: h0 + a * (x - x0) + b * (y - y0)
        if kind == "blend":
            # 평면을 내는 노드들의 평면을 거리 역수 × 노드 중요도(진입부 폭 합)로 섞는다. 각 평면 노드에서 높이가 정확히 맞는다.
            planes = [self.plane[m] + (self.weight[m],) for m in self.plane_nodes(cluster)]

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
                            best = (dist, c[2], e, s, (vx * (y - c[1]) - vy * (x - c[0])) / math.hypot(vx, vy))
                if cluster in self.carry:
                    return best[1] + best[4] * self.carry_at(cluster, best[2], best[3])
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


def weld_loop(loop, required):
    """외곽의 아주 짧은 변(outline_weld_m 미만 — 두 띠의 가장자리가 얕은 각으로 만나 생긴 몇 cm 의 턱)을 없앤다: 그 변의 두 끝 가운데
    required 가 아닌 쪽을 뺀다(둘 다 아니면 빼도 넓이가 덜 달라지는 쪽). 달라지는 넓이는 폭이 그 길이보다 좁은 조각이라
    구멍·삐져나옴 검사(경계에서 coverage_margin_m 안은 판정하지 않는다)가 보는 크기보다 작다."""
    tol2 = (P["outline_weld_m"] * 1000.0) ** 2
    pts = list(loop)
    changed = True
    while changed and len(pts) > 3:
        changed = False
        for i in range(len(pts)):
            a, b = pts[i - 1], pts[i]
            if (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 >= tol2:
                continue
            cands = []
            for k in ((i - 1) % len(pts), i):
                if pts[k] not in required:
                    cands.append((abs(orient(pts[k - 1], pts[k], pts[(k + 1) % len(pts)])), k))
            if cands:
                del pts[min(cands)[1]]
                changed = True
                break
    return pts


def densify_loop(loop, keep_edges, spacing_m, snapper):
    """외곽의 긴 변을 spacing 안팎의 조각으로 나눈다 (안쪽 격자 점과 크기를 맞춰 길고 얇은 삼각형을 줄인다).
    keep_edges(절단 단면·끝 단면 — 띠와 공유하거나 끝으로 분류하는 변)는 나누지 않는다."""
    h = spacing_m * 1000.0
    out = []
    for i in range(len(loop)):
        a, b = loop[i - 1], loop[i]
        if frozenset((a, b)) not in keep_edges:
            n = int(math.hypot(b[0] - a[0], b[1] - a[1]) / h + 0.5)
            for k in range(1, n):
                p = snapper.snap((int(round(a[0] + (b[0] - a[0]) * k / n)), int(round(a[1] + (b[1] - a[1]) * k / n))))
                if p != a and p != b and (not out or out[-1] != p):
                    out.append(p)
        out.append(b)
    return out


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


def delaunay_flips(tris, fixed=frozenset()):
    """내부 변을 뒤집어 최소 내각을 키운다. 외곽 변과 fixed(고정한 변, frozenset 쌍)는 건드리지 않는다."""
    tris = list(tris)
    for _ in range(60):
        em = _edge_map(tris)
        flipped = False
        dirty = set()
        for (u, v) in sorted(em):
            if u > v or (v, u) not in em or frozenset((u, v)) in fixed:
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


def insert_point(tris, p):
    """삼각분할에 점 하나를 넣는다 (제자리 수정). 삼각형 안이면 셋으로, 내부 변 위면 양쪽 삼각형을 둘씩으로 나눈다.
    이미 정점이면 그대로. 다각형 밖이면 False. 외곽 변 위의 점은 넣지 않는다(외곽 변은 나누지 않는다) — 실패로 알린다."""
    for ti, (a, b, c) in enumerate(tris):
        d = (orient(a, b, p), orient(b, c, p), orient(c, a, p))
        if d[0] < 0 or d[1] < 0 or d[2] < 0:
            continue
        if p in (a, b, c):
            return True
        if d[0] > 0 and d[1] > 0 and d[2] > 0:
            tris[ti] = (a, b, p)
            tris += [(b, c, p), (c, a, p)]
            return True
        k = d.index(0)
        u, v, w = ((a, b, c), (b, c, a), (c, a, b))[k]
        for tj, t in enumerate(tris):
            for r in range(3):
                if t[r] == v and t[(r + 1) % 3] == u:
                    x = t[(r + 2) % 3]
                    tris[ti] = (u, p, w)
                    tris.append((p, v, w))
                    tris[tj] = (v, p, x)
                    tris.append((p, u, x))
                    return True
        raise SurfaceError("점 %s 가 외곽 변 위에 있다 (외곽 변은 나누지 않는다)" % (p,))
    return False


def enforce_edge(tris, a, b):
    """삼각분할에 변 a–b 가 있게 한다 (제자리 수정). 가로지르는 내부 변을 뒤집어 없앤다 (Sloan 의 방법).
    선분 위에 다른 정점이 있으면 그 정점에서 나눈다. 고정된 변들의 목록(frozenset 쌍)을 돌려준다."""
    verts = {p for t in tris for p in t}
    if a not in verts or b not in verts:
        raise SurfaceError("고정할 변의 끝점이 삼각분할에 없다: %s %s" % (a, b))
    on = [p for p in verts if p != a and p != b and orient(a, b, p) == 0
          and min(a[0], b[0]) <= p[0] <= max(a[0], b[0]) and min(a[1], b[1]) <= p[1] <= max(a[1], b[1])]
    if on:
        chain = [a] + sorted(on, key=lambda p: ((p[0] - a[0]) ** 2 + (p[1] - a[1]) ** 2, p)) + [b]
        out = []
        for u, v in zip(chain, chain[1:]):
            out += enforce_edge(tris, u, v)
        return out

    def crosses(u, v):
        if u in (a, b) or v in (a, b):
            return False
        d1, d2, d3, d4 = orient(a, b, u), orient(a, b, v), orient(u, v, a), orient(u, v, b)
        return d1 != 0 and d2 != 0 and d3 != 0 and d4 != 0 and ((d1 > 0) != (d2 > 0)) and ((d3 > 0) != (d4 > 0))

    em = _edge_map(tris)
    if (a, b) in em or (b, a) in em:
        return [frozenset((a, b))]
    queue = collections.deque()
    for (u, v) in sorted(em):
        if u < v and crosses(u, v):
            if (v, u) not in em:
                raise SurfaceError("고정할 변 %s–%s 가 외곽을 가로지른다" % (a, b))
            queue.append((u, v))
        elif u > v and (v, u) not in em and crosses(u, v):
            raise SurfaceError("고정할 변 %s–%s 가 외곽을 가로지른다" % (a, b))
    guard = 0
    while queue:
        guard += 1
        if guard > 50 * (len(tris) + 10):
            raise SurfaceError("변 %s–%s 를 고정하지 못했다 (뒤집기가 끝나지 않는다)" % (a, b))
        u, v = queue.popleft()
        em = _edge_map(tris)
        t1, t2 = em[(u, v)], em[(v, u)]
        w = next(p for p in tris[t1] if p != u and p != v)
        x = next(p for p in tris[t2] if p != u and p != v)
        if orient(x, v, w) <= 0 or orient(w, u, x) <= 0:
            queue.append((u, v))  # 볼록 사각형이 아니다: 다른 변을 먼저 뒤집은 뒤 다시
            continue
        tris[t1], tris[t2] = (u, x, w), (x, v, w)
        if crosses(w, x):
            queue.append((min(w, x), max(w, x)))
    em = _edge_map(tris)
    if (a, b) not in em and (b, a) not in em:
        raise SurfaceError("변 %s–%s 를 고정하지 못했다" % (a, b))
    return [frozenset((a, b))]


def triangulate(outer, holes):
    """바깥 고리(반시계)와 구멍(시계)으로 된 영역의 삼각분할. 구멍은 메우지 않는다:
    바깥 고리를 귀 자르기 → 구멍의 정점을 넣고 → 구멍의 변을 고정 → 구멍 안의 삼각형을 뺀다."""
    tris = ear_clip(outer)
    if not holes:
        return delaunay_flips(tris)
    for h in holes:
        for p in h:
            if not insert_point(tris, p):
                raise SurfaceError("구멍의 정점 %s 가 바깥 고리 밖에 있다" % (p,))
    for h in holes:
        for i in range(len(h)):
            enforce_edge(tris, h[i - 1], h[i])
    kept = []
    for t in tris:
        c = ((t[0][0] + t[1][0] + t[2][0]) / 3.0, (t[0][1] + t[1][1] + t[2][1]) / 3.0)
        if not any(point_in_poly(c, h) for h in holes):
            kept.append(t)
    return delaunay_flips(kept)


def region_clear(p, loops, clear2):
    """점이 영역 안(첫 고리 안, 나머지 고리=구멍 밖)이고 모든 고리의 변에서 clear 이상 떨어져 있는가."""
    if not point_in_poly(p, loops[0]) or any(point_in_poly(p, h) for h in loops[1:]):
        return False
    return all(point_seg_dist2(p, lp[i - 1], lp[i]) >= clear2 for lp in loops for i in range(len(lp)))


def grid_points(loops, spacing_m, clearance_m, taken, min_gap_m):
    """영역 안쪽의 엇갈린 격자 점 (높이가 평면이 아닌 군집용). 외곽에서 clearance 안, 이미 있는 점(taken)에서 min_gap 안은 뺀다."""
    h = int(round(spacing_m * 1000.0))
    clear2 = (clearance_m * 1000.0) ** 2
    gap2 = (min_gap_m * 1000.0) ** 2
    xs, ys = [p[0] for p in loops[0]], [p[1] for p in loops[0]]
    pts = []
    for gy in range(min(ys) // h, max(ys) // h + 2):
        for gx in range(min(xs) // h, max(xs) // h + 2):
            p = (gx * h + (h // 2 if gy % 2 else 0), gy * h)
            if region_clear(p, loops, clear2) and all((p[0] - o[0]) ** 2 + (p[1] - o[1]) ** 2 >= gap2 for o in taken):
                pts.append(p)
    return pts


def insert_points(tris, pts, fixed=frozenset()):
    """점들을 삼각분할에 넣고 내부 변을 뒤집는다. 외곽 변은 나누지 않으므로 띠와의 공유 변이 그대로다."""
    tris = list(tris)
    for n, p in enumerate(pts):
        insert_point(tris, p)
        if n % 40 == 39:
            tris = delaunay_flips(tris, fixed)
    return delaunay_flips(tris, fixed)


def relieve_short_edges(tris, loop_edges, fixed, min_deg):
    """외곽의 아주 짧은 변(두 띠의 가장자리가 얕은 각으로 만나 생긴 작은 턱·홈의 끝)에 붙은 얇은 삼각형을 푼다:
    그 변 가까이(변 길이의 4배 안쪽)에 점을 하나 넣고 내부 변을 뒤집는다. 외곽은 건드리지 않는다.
    고치는 것은 '가장 짧은 변만 외곽이고 나머지 두 변은 내부' 인 삼각형뿐이다 (다른 모양은 그대로 — 기준 미달이면 생성이 거부된다)."""
    tris = list(tris)
    for _ in range(4):
        add = []
        for t in sorted(tris):
            if min_angle_deg(*t) >= min_deg:
                continue
            k = min(range(3), key=lambda i: (t[i][0] - t[(i + 1) % 3][0]) ** 2 + (t[i][1] - t[(i + 1) % 3][1]) ** 2)
            u, v, w = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
            if (frozenset((u, v)) not in loop_edges or frozenset((v, w)) in loop_edges or frozenset((w, u)) in loop_edges
                    or frozenset((v, w)) in fixed or frozenset((w, u)) in fixed):
                continue
            ln = math.hypot(v[0] - u[0], v[1] - u[1])
            mx, my = (u[0] + v[0]) * 0.5, (u[1] + v[1]) * 0.5
            far = math.hypot(w[0] - mx, w[1] - my)
            if far <= 6.0 * ln:
                continue
            f = 4.0 * ln / far
            pnt = (int(round(mx + (w[0] - mx) * f)), int(round(my + (w[1] - my) * f)))
            if pnt not in (u, v, w) and orient(u, v, pnt) > 0 and orient(v, w, pnt) > 0 and orient(w, u, pnt) > 0:
                add.append(pnt)
        if not add:
            break
        tris = insert_points(tris, add, fixed)
    return tris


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
    wa, wb = ea.half_end(at_a), eb.half_end(at_b)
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


def _fan_angle_deg(p, sections, g_mm):
    """격자 점 p 를 절단 단면(한 변으로 남는 긴 변)의 가까운 끝점에서 볼 때, p 와 그 안쪽 이웃(g_mm 더 먼 점)이 이루는 각.
    단면에 가깝고 끝에서 먼 점은 끝점에서 펼친 부채꼴에 얇은 삼각형을 만든다. 단면이 여럿이면 가장 작은 각."""
    worst = 180.0
    for a, b in sections:
        ux, uy = b[0] - a[0], b[1] - a[1]
        ln = math.hypot(ux, uy)
        if ln <= 0.0:
            continue
        ux, uy = ux / ln, uy / ln
        along = (p[0] - a[0]) * ux + (p[1] - a[1]) * uy
        if along <= 0.0 or along >= ln:
            continue
        d = abs((p[0] - a[0]) * uy - (p[1] - a[1]) * ux)
        x = min(along, ln - along)
        worst = min(worst, math.degrees(math.atan2(d, x) - math.atan2(d, x + g_mm)))
    return worst


def through_points(an, cluster, loops, snapper, sections=()):
    """통과 도로가 있는 군집의 내부 점: 통과 도로 좌표계의 격자 (진행 방향은 표본점 + core_grid_m 이하 간격, 횡단은 core_grid_m 간격,
    띠 안에서만). 표본점(종단 꺾임)의 줄이 삼각형의 변이 되어, 띠 안에서는 삼각망이 "중심선 종단 형상 + 횡단 기울기" 를 그대로 나타낸다.
    돌려주는 것: (점 목록, 중심선 점의 사슬) — 사슬의 이웃한 점 사이 변은 고정한다(중심선이 삼각형 변이 되게)."""
    tp = an.through[cluster]
    nw = an.nw
    # 경로가 코어 안에 있는 범위: 바깥 갈래의 절단 단면 사이 (끝이 군집 안 막다른 끝이면 경로 끝까지)
    first, last = tp.legs[0][0], tp.legs[-1][0]
    n_first = tp.node_s[0][1]
    s_lo = tp.station(first, first.from_node(first.a == n_first, an.cut[(first.id, n_first)]))
    if last.id in an.absorbed:
        s_hi = tp.L
    else:
        n_last = tp.node_s[-1][1]
        s_hi = tp.station(last, last.from_node(last.a == n_last, an.cut[(last.id, n_last)]))
    g = P["core_grid_m"]
    marks = [s_lo] + [c for c in tp.cum if s_lo + 1e-6 < c < s_hi - 1e-6] + [s_hi]
    stations = []
    for u, v in zip(marks, marks[1:]):
        n = max(1, int((v - u) / g + 0.5))
        stations += [u + (v - u) * k / n for k in range(n)]
    stations = [x for x in stations if x > s_lo + 1e-6]  # 절단 단면 위에는 점을 놓지 않는다 (그 변은 띠와 공유하는 변 하나)
    clear2 = (P["core_grid_clearance_m"] * 1000.0) ** 2
    center2 = (P["core_center_clearance_m"] * 1000.0) ** 2
    pts, chain, seen = [], [], set()
    for s_ in stations:
        c = snapper.snap(qp(tp.point(s_, 0.0)))
        if c not in seen and region_clear(c, loops, center2):
            pts.append(c)
            seen.add(c)
            chain.append(c)
        else:
            chain.append(None)
    # 횡단 줄: 중심선 점을 먼저 놓고, 그 뒤의 점은 이미 놓은 점에서 clearance 이상 떨어진 것만 (꺾이는 안쪽에서 줄이 모이는 곳)
    for s_ in stations:
        half = tp.half(s_)
        k = 1
        while k * g <= half + 1e-9:
            for sign in (1.0, -1.0):
                p = snapper.snap(qp(tp.point(s_, sign * k * g)))
                if p not in seen and region_clear(p, loops, clear2) and all(
                        (p[0] - o[0]) ** 2 + (p[1] - o[1]) ** 2 >= clear2 for o in pts) and (
                        _fan_angle_deg(p, sections, g * 1000.0) >= P["core_fan_min_deg"]):
                    pts.append(p)
                    seen.add(p)
            k += 1
    return pts, chain


def build_core(mesh, an, cluster):
    """군집 하나의 교차로 면: 진입부 띠 조각(노드~절단)·흡수 엣지·바깥 모서리의 합집합 외곽을 삼각분할.
    외곽 안에 구멍(분리 차로 사이의 섬)이 있으면 메우지 않고 구멍으로 둔다."""
    nw = an.nw
    snapper = Snapper()
    members = an.members[cluster]
    pieces, required, arms_out, internal = [], set(), [], []
    raw = []
    end_sections = []
    for nid in members:
        for e, at_a in nw.inc[nid]:
            if e.id in an.absorbed:
                if e.id not in internal:
                    internal.append(e.id)
                    raw.append(e.ribbon(0.0, e.L))
                if len(nw.inc[nid]) == 1:
                    # 흡수된 엣지의 막다른 끝: 그 끝 단면은 주행면의 실제 끝이다 (end 경계)
                    _, l, r = e.section(0.0 if at_a else e.L)
                    end_sections.append((snapper.snap(qp(l)), snapper.snap(qp(r))))
                    required.update(end_sections[-1])
                continue
            if len(nw.inc[nid]) == 1:
                continue  # 군집에 묶인 차수 1 노드로 끝나는 엣지: 띠가 그 자리에서 끝난다 (면 없음)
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
    for nid in members:
        raw.extend(nw.fills.get(nid, ()))   # 차로 이음의 쐐기 삼각형 (WD-050)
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
    loop = weld_loop(simplify_loop(outer[0], required), required)
    holes = sorted(weld_loop(simplify_loop(h, required), required) for h in holes)
    kind = an.kind[cluster]
    tp = an.through.get(cluster)
    if kind == "blend" or tp:
        # 안쪽에 점을 넣는 군집: 외곽의 긴 변도 같은 간격으로 나눈다 (절단 단면·끝 단면은 그대로)
        keep = {frozenset((a["left"], a["right"])) for a in arms_out} | {frozenset(x) for x in end_sections}
        loop = densify_loop(loop, keep, P["core_grid_m"], snapper)
        holes = [densify_loop(h, keep, P["core_grid_m"], snapper) for h in holes]
    all_loops = [loop] + holes
    for lp in all_loops:
        if len(lp) < 3 or not loop_is_simple(lp):
            raise SurfaceError("군집 %s: 교차로 외곽이 자기 교차한다" % cluster)
    loop_edges = set()
    for lp in all_loops:
        for i in range(len(lp)):
            loop_edges.add(frozenset((lp[i - 1], lp[i])))
    for arm in arms_out:
        if frozenset((arm["left"], arm["right"])) not in loop_edges:
            raise SurfaceError("군집 %s: 엣지 %s 의 절단 단면이 외곽의 한 변이 아니다" % (cluster, arm["edge"]))
    tris = triangulate(loop, holes)
    fixed = set()
    taken = []
    if tp:
        # 절단 단면은 띠와 공유하는 한 변이라 그 위에 점을 놓을 수 없다: 그 옆의 횡단 줄 점은 얇은 부채꼴을 만들지 않는 것만
        taken, chain = through_points(an, cluster, all_loops, snapper, [(a["left"], a["right"]) for a in arms_out])
        tris = insert_points(tris, taken)
        for u, v in zip(chain, chain[1:]):
            if u is not None and v is not None and u != v:
                fixed.update(enforce_edge(tris, u, v))
        tris = delaunay_flips(tris, fixed)
    if kind == "blend" or tp:
        extra = grid_points(all_loops, P["core_grid_m"], P["core_grid_clearance_m"], taken, P["core_grid_clearance_m"])
        if tp:
            # 통과 도로의 띠 안은 위의 격자가 덮는다. 일반 격자는 띠 밖에만 (고정한 중심선 변 옆에 점이 놓이지 않게)
            extra = [p for p in extra if tp.band_distance(p[0] / 1000.0, p[1] / 1000.0) >= P["core_grid_clearance_m"]]
        tris = insert_points(tris, extra, fixed)
    tris = relieve_short_edges(tris, loop_edges, fixed, P["core_fan_min_deg"])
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
    # 흡수된 엣지의 막다른 끝 단면 위에 놓인 외곽 변은 주행면의 끝이다. 끝 단면의 일부가 나란한 다른 띠에 덮여 있으면
    # (비스듬히 겹치는 두 갈래) 덮이지 않은 부분만 외곽에 남는다 — 그 부분만 end 가 된다.
    tol2 = float(P["snap_tol_mm"] + 1) ** 2
    for lp in all_loops:
        for i in range(len(lp)):
            a, b = lp[i - 1], lp[i]
            if any(point_seg_dist2(a, l, r) <= tol2 and point_seg_dist2(b, l, r) <= tol2 for l, r in end_sections):
                mesh.end_edges[frozenset((mesh.index[a], mesh.index[b]))] = "end"
    on_path = {nid for _, nid in tp.node_s} if tp else set()

    def plane_doc(m):
        if m in on_path:
            # 통과 도로 위 노드: 그 점에서의 접평면 (참고값 — 높이는 through 가 정한다)
            s_ = next(x for x, nid in tp.node_s if nid == m)
            x0, y0 = nw.pos[m][:2]
            gx = (tp.height(x0 + 0.5, y0) - tp.height(x0 - 0.5, y0))
            gy = (tp.height(x0, y0 + 0.5) - tp.height(x0, y0 - 0.5))
            return {"node": m, "x_mm": q(x0), "y_mm": q(y0), "h0_mm": q(tp.z(s_)), "grade_east": round(gx, 6),
                    "grade_north": round(gy, 6), "weight": round(an.weight[m], 4), "role": "through_tangent"}
        return {"node": m, "x_mm": q(an.plane[m][0]), "y_mm": q(an.plane[m][1]), "h0_mm": q(an.plane[m][2]),
                "grade_east": round(an.plane[m][3], 6), "grade_north": round(an.plane[m][4], 6),
                "weight": round(an.weight[m], 4), "role": "plane"}

    if kind == "fold":
        planes = []
    elif tp:
        planes = [plane_doc(m) for m in sorted(on_path)]
    else:
        planes = [plane_doc(m) for m in (an.plane_nodes(cluster) if kind == "blend" else members)]
    group = {
        "id": "g" + cluster, "nodes": list(members), "internal_edges": sorted(internal), "height_model": kind,
        "planes": planes,
        "arms": sorted(arms_out, key=lambda a: (a["edge"], a["node"])),
        "outline_vertices": len(loop),
    }
    if tp:
        # 추가 필드 (WD-045, D-17): 통과 도로. 있으면 코어 높이 = 이 엣지들의 중심선 종단 형상 + 횡단 기울기
        group["through"] = {"edges": list(tp.edge_ids), "nodes": [nid for _, nid in tp.node_s],
                            "cross_grade": [round(k, 6) for _, k in tp.k_nodes],
                            "other_edges": sorted({e.id for e, _, _, _ in an.site_lines(cluster)})}
    if holes:
        group["holes"] = len(holes)  # 추가 필드 (WD-045): 외곽 안의 구멍(섬) 수. 구멍의 변은 boundary_edges.side 에 있다
    mesh.groups.append(group)
    mesh.regions.append({"kind": KIND_NAMES[KIND_JUNCTION], "group": gi, "tri_first": first, "tri_count": len(mesh.tris) - first})


def transition_length(e, body, ends):
    """전이 하나의 길이. 새 길(height_smoothing)은 even_transition_m 까지, 몸통이 짧으면 띠를 남기는 데까지 — 어느 쪽도 transition_m 보다 짧지 않다."""
    base = P["transition_m"]
    if not e.even or not ends:
        return base
    room = (body - 2.0 * max(P["min_strip_m"], station_gap(e))) / ends
    return max(base, min(P["even_transition_m"], room))


def carry_length(an, c):
    """이음을 지나온 전이가 바깥 엣지에서 차지하는 길이."""
    x, y, inner, total, _, _ = an.carry[c]
    nid = an.members[c][0]
    return total - inner - an.cut[(x.id, nid)] - an.cut[(y.id, nid)]


def edge_plan(an, e):
    """엣지 몸통(양쪽 절단 사이)의 구간 계획: [(s0, s1, 종류, 전이 정보)]. 전이 정보 = (코어 쪽 끝이 s0 인가, 군집) 목록."""
    ca, cb = an.cluster_of[e.a], an.cluster_of[e.b]
    ka, kb = an.end_kind(e.a), an.end_kind(e.b)
    s0, s1 = an.cut[(e.id, e.a)], e.L - an.cut[(e.id, e.b)]
    body = s1 - s0
    length = transition_length(e, body, (ka in ("plane", "blend")) + (kb in ("plane", "blend")))
    ta = length if ka in ("plane", "blend") else 0.0
    tb = length if kb in ("plane", "blend") else 0.0
    if ca in an.carry and an.carry[ca][1] is e:
        ta = carry_length(an, ca)
    if cb in an.carry and an.carry[cb][1] is e:
        tb = carry_length(an, cb)
    if any(c in an.carry and an.carry[c][0] is e for c in (ca, cb)):
        return [(s0, s1, KIND_TRANSITION, (ca if ta else None, cb if tb else None))]  # 이음 너머까지 가는 전이의 안쪽: 몸통 전체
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
    kind_a, kind_b = an.end_kind(e.a), an.end_kind(e.b)
    zc_a = an.zcore(an.cluster_of[e.a]) if kind_a != "end" else None
    zc_b = an.zcore(an.cluster_of[e.b]) if kind_b != "end" else None
    thr_a = kind_a in ("plane", "blend") and an.is_through_arm(e, e.a)
    thr_b = kind_b in ("plane", "blend") and an.is_through_arm(e, e.b)
    # 통과 도로의 갈래는 그 군집 쪽 전이에서도 중심선 종단 형상(DEM)을 지킨다: 높이 = 띠 높이 + (코어와의 차를 0 으로 푸는 Hermite).
    # 그 밖의 전이는 코어의 높이·경사에서 띠의 높이·경사로 바로 잇는 Hermite (WD-044 와 같다).

    def side_xy(s):
        c, l, r = e.section(s)
        return qp(l), qp(r)

    def dir_at(s):
        i, _ = e.locate(s)
        dx, dy = e.pts[i + 1][0] - e.pts[i][0], e.pts[i + 1][1] - e.pts[i][1]
        ln = math.hypot(dx, dy)
        return (dx / ln, dy / ln)

    def end_state(s, p, after):
        """전이의 한쪽 끝 (높이, 기울기): 평면·혼합 코어에 닿으면 코어 함수, 아니면 띠(단순 이음의 높이는 코어 함수)."""
        xy = (p[0] / 1000.0, p[1] / 1000.0)
        for s_cut, zc, kind in ((s_cut_a, zc_a, kind_a), (s_cut_b, zc_b, kind_b)):
            if abs(s - s_cut) < 1e-9 and zc:
                if kind != "fold":
                    return zc(*xy), _core_grad(zc, xy, dir_at(s))
                return zc(*xy), e.slope(s, after)
        return e.z(s), e.slope(s, after)

    def end_offset(s, p, inside_after):
        """종단 형상을 지키는 전이의 한쪽 끝 (띠 높이와의 차, 그 기울기)."""
        xy = (p[0] / 1000.0, p[1] / 1000.0)
        for s_cut, zc, kind, thr in ((s_cut_a, zc_a, kind_a, thr_a), (s_cut_b, zc_b, kind_b, thr_b)):
            if abs(s - s_cut) < 1e-9 and zc:
                d = zc(*xy) - e.z(s)
                if kind == "fold" or thr:
                    return d, 0.0
                return d, _core_grad(zc, xy, dir_at(s)) - e.slope(s, inside_after)
        return 0.0, 0.0

    herm = {}  # 구간 → (띠 높이에 더하는 방식인가, 보간 범위 시작, 끝, (좌 z0, g0, z1, g1), (우 ...))
    for (p0, p1, kind, info) in plan:
        if kind != KIND_TRANSITION:
            continue
        joint = next((c for c, at in ((an.cluster_of[e.a], p0 == s_cut_a), (an.cluster_of[e.b], p1 == s_cut_b))
                      if at and c in an.carry and e in an.carry[c][:2]), None)
        if joint is not None:
            herm[(p0, p1)] = joint
            continue
        # 주행면의 끝(차수 1)까지 일반 띠 없이 가는 짧은 몸통: 전이를 그 길이로 줄이지 않는다(급하게 비틀린다).
        # 전이 길이는 그대로 두고 끝에서 자른다 — 끝 단면에 코어와의 차가 조금 남는다. 띠 높이에 더하는 방식으로만 가능하다.
        v0, v1 = p0, p1
        cut_short = False
        if info[1] is None and kind_b == "end" and abs(p1 - e.L) < 1e-9 and info[0] is not None:
            v1, cut_short = max(p1, p0 + P["transition_m"]), True
        elif info[0] is None and kind_a == "end" and abs(p0) < 1e-9 and info[1] is not None:
            v0, cut_short = min(p0, p1 - P["transition_m"]), True
        additive = cut_short or (info[0] is not None and thr_a) or (info[1] is not None and thr_b)
        sides = []
        for side in (0, 1):
            if additive:
                st0 = end_offset(p0, side_xy(p0)[side], True) if v0 == p0 else (0.0, 0.0)
                st1 = end_offset(p1, side_xy(p1)[side], False) if v1 == p1 else (0.0, 0.0)
                g0, g1 = limit_core_slope(v0, st0[0], st0[1], v1, st1[0], st1[1], st0[1] != 0.0, st1[1] != 0.0, P["transition_overshoot_m"])
                st0, st1 = (st0[0], g0), (st1[0], g1)
            else:
                st0 = end_state(p0, side_xy(p0)[side], False)
                st1 = end_state(p1, side_xy(p1)[side], True)
                g0, g1 = limit_core_slope(p0, st0[0], st0[1], p1, st1[0], st1[1], info[0] is not None and kind_a != "fold",
                                          info[1] is not None and kind_b != "fold", P["transition_overshoot_m"])
                st0, st1 = (st0[0], g0), (st1[0], g1)
            sides.append((st0[0], st0[1], st1[0], st1[1]))
        herm[(p0, p1)] = (additive, v0, v1, sides[0], sides[1])

    def heights(s, seg):
        p0, p1, kind, info = seg
        lxy, rxy = side_xy(s)
        if kind == KIND_TRANSITION and isinstance(herm[(p0, p1)], str):
            c, k = e.section(s)[0], an.carry_at(herm[(p0, p1)], e, s)
            half = 0.5 * math.hypot(lxy[0] - rxy[0], lxy[1] - rxy[1]) / 1000.0
            return c[2] + k * half, c[2] - k * half
        if kind == KIND_TRANSITION:
            additive, v0, v1, hl, hr = herm[(p0, p1)]
            base = e.z(s) if additive else 0.0
            return (base + hermite(s, v0, hl[0], hl[1], v1, hl[2], hl[3]),
                    base + hermite(s, v0, hr[0], hr[1], v1, hr[2], hr[3]))
        zl = zr = e.z(s)
        # 단순 이음·코어에 닿는 절단 단면의 높이는 코어 함수가 정한다 (정점 하나, 높이 하나)
        if abs(s - s_cut_a) < 1e-9 and zc_a:
            zl, zr = zc_a(lxy[0] / 1000.0, lxy[1] / 1000.0), zc_a(rxy[0] / 1000.0, rxy[1] / 1000.0)
        elif abs(s - s_cut_b) < 1e-9 and zc_b:
            zl, zr = zc_b(lxy[0] / 1000.0, lxy[1] / 1000.0), zc_b(rxy[0] / 1000.0, rxy[1] / 1000.0)
        return zl, zr

    # 전이의 단면 간격은 엣지의 기본 폭으로 잡는다 (넓힌 폭으로 잡으면 칸이 길어져 전이가 거칠어진다 — UE 실측, 13.9)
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
            if dev > P["simplify_tol_m"] or ((kind != KIND_TRANSITION or isinstance(herm[(p0, p1)], str) or herm[(p0, p1)][0]) and zdev > 0.005):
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
                in_a = an.cluster_of[e.a] in clusters or an.end_kind(e.a) == "end"
                in_b = an.cluster_of[e.b] in clusters or an.end_kind(e.b) == "end"
                lo, hi = s0, s1
                # 형태를 자르는 자리도 중심선 표본점 바로 옆은 피한다 (얇은 삼각형 — WD-044 의 4002638149 "실패" 는 이것이었다)
                if not in_b:
                    first = plan[0]
                    hi = min(s1, clear_of_samples(e, (first[1] if first[2] == KIND_TRANSITION else s0) + P["stub_m"], 1.0))
                    if s1 - hi < 3.0:
                        hi = s1
                if not in_a:
                    last = plan[-1]
                    lo = max(s0, clear_of_samples(e, (last[0] if last[2] == KIND_TRANSITION else s1) - P["stub_m"], -1.0))
                    if lo - s0 < 3.0:
                        lo = s0

                # 구간(일반 띠 ↔ 전이)의 경계 바로 옆도 피한다: 경계에서 단면 간격 안이면 경계에서 자른다 (넓힌 띠에서 얇은 조각이 남는다 — WD-050)
                near = max(station_gap(e), P["transition_step_m"])
                for bound in sorted({seg[0] for seg in plan} | {seg[1] for seg in plan}):
                    if 1e-6 < abs(hi - bound) < near and hi != s1:
                        hi = bound
                    if 1e-6 < abs(lo - bound) < near and lo != s0:
                        lo = bound

                def end_kind(node, at_cut, inside):
                    if not at_cut:
                        return "open"  # 형태를 자른 곳 (전체 주행면에는 없는 끝)
                    if an.end_kind(node) == "end":
                        return "end"   # 주행면의 실제 끝 (open_end / coverage_end)
                    return None if inside else "open"
                build_body(mesh, an, e, lo, hi, end_kind(e.a, lo == s0, in_a), end_kind(e.b, hi == s1, in_b))
                coverage.append({"edge": e.id, "from_mm": q(0.0 if lo == s0 and in_a else lo), "to_mm": q(e.L if hi == s1 and in_b else hi)})
    for c in clusters:
        for eid in mesh.groups[clusters.index(c)]["internal_edges"]:
            coverage.append({"edge": eid, "from_mm": 0, "to_mm": q(nw.edges[eid].L)})
    return assemble(an, mesh, name, title, list(seeds), coverage)


def build_network(an):
    """도로망 전체의 주행면 문서 (WD-045). 모든 군집의 교차로 면 + 모든 엣지 몸통을 한 정점 표에 넣는다."""
    nw = an.nw
    mesh = Mesh()
    for c in sorted(an.members):
        if an.kind[c] != "end":
            build_core(mesh, an, c)
    coverage = []
    for e in nw.edges.values():
        coverage.append({"edge": e.id, "from_mm": 0, "to_mm": q(e.L)})
        if e.id in an.absorbed:
            continue
        plan = edge_plan(an, e)
        s0, s1 = plan[0][0], plan[-1][1]
        build_body(mesh, an, e, s0, s1, "end" if an.end_kind(e.a) == "end" else None, "end" if an.end_kind(e.b) == "end" else None)
    return assemble(an, mesh, "santa_monica", "산타모니카 도로망 전체 (Ocean Ave 범위 + 다운타운 블록 + 넓힌 범위)", [], coverage, kind="network")


def assemble(an, mesh, name, title, seeds, coverage, kind="case"):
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
    doc["coverage"] = {"kind": kind, "name": name, "title": title, "seed_nodes": seeds,
                       "edges": sorted(coverage, key=lambda c: c["edge"]),
                       "note": ("도로망 전체 주행면. excluded_edges 의 엣지는 만들지 않았다. open 경계는 없다." if kind == "network" else
                                "국소 시험 형태. 전체 도로망 주행면이 아니다. open 경계는 형태를 자른 곳.")}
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
    doc["excluded_edges"] = [dict(x) for x in nw.excluded] if kind == "network" else []
    if nw.leveled and kind == "network":
        # 추가 필드 (WD-080): 도로망의 노드 높이에서 옮긴 만큼 (mm)
        doc["leveled_nodes"] = {nid: q(d) for nid, d in sorted(nw.leveled.items())}
    # 추가 필드 (WD-054): 차로 모델. lane_width_m = 생성기가 차로 이음·차로 유지 검사에 쓴 차로 폭(런타임은 제 설정값을 쓴다).
    # overrides = 그래프의 값 대신 쓴 엣지의 차로 수·폭(차로 수 물려받기) — 런타임이 그래프를 읽은 뒤 이 값으로 덮어쓴다(있을 때만 적는다)
    if nw.lane_overrides:
        doc["lane_model"] = {"lane_width_m": P["lane_model_width_m"], "overrides": [dict(x) for x in nw.lane_overrides]}
    if kind == "network":
        # 추가 필드 (WD-045, 항목은 WD-050 에서 바뀜): 차로 이음으로 넓힌 조각과 하지 못한 곳(계단이 남은 곳). 정점에는 이미 반영돼 있다 — 추적용
        doc["width_tapers"] = {
            "applied": nw.taper_doc(),
            "skipped": [dict(x) for x in nw.taper_skipped],
            # +WD-050: 갈림의 쐐기 삼각형 (교차로 면에 더한 것). 노드 · 선의 시작점 · 나가는 엣지의 첫 표본점 가장자리
            "fills": [{"node": nid, "polygon_mm": [list(qp(pt)) for pt in poly]} for nid, polys in sorted(nw.fills.items()) for poly in polys]}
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
        elif k in ("excluded_edges",) and v:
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
    ("through_dem_dev_mm", 20.0),            # D-17: 통과 도로 중심선의 코어 안 높이와 그래프(DEM) 중심선의 차
    ("lane_keep_track_m", 1.9),              # 차로 유지 검사: 좌우 바퀴선 간격 = 차 폭 (WD-050. 차의 윤거 1.8 m 보다 조금 넓게)
    ("lane_keep_margin_m", 0.3),             # 차로 유지 검사: 바깥(오른쪽) 바퀴 밖으로 이만큼 더 면이 있어야 한다. 폭이 같은 길에서는 1.8 m 가 남고(갓길 1 m + 차로 안 0.8 m), 한 차로(3.5 m)가 계단으로 줄면 0.05 m 가 남는다 — 그 사이의 값
    ("lane_keep_after_m", 30.0),             # 차로 유지 검사: 노드를 지난 뒤 이 거리까지 본다 (40 km/h 로 2.7 초 — 차로가 줄어드는 것을 보고 옮기기 전까지)
    ("lane_keep_approach_m", 10.0),          # 차로 유지 검사: 노드 앞 이 거리에서 출발한다
    ("lane_keep_step_m", 0.1),               # 차로 유지 검사: 바퀴선 표본 간격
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
        # 변의 경계 상자를 1 mm 넓혀 찾는다 (바로 옆 칸에 있는 1 mm 안의 정점을 놓치지 않게)
        for gx in range((min(pa[0], pb[0]) - 1) // cell, (max(pa[0], pb[0]) + 1) // cell + 1):
            for gy in range((min(pa[1], pb[1]) - 1) // cell, (max(pa[1], pb[1]) + 1) // cell + 1):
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
            polys.extend(list(p) for p in nw.fills.get(nid, ()))   # 차로 이음의 쐐기 삼각형 (WD-050)
    return polys


def check_coverage(sf, nw):
    """구멍(의도한 영역 안인데 삼각형이 없음)과 삐져나옴(삼각형이 있는데 의도한 영역 밖) 표본 수.
    표본은 의도한 영역의 다각형과 삼각형이 있는 곳 둘레만 훑는다 (도로망 전체에서도 돌 수 있게). 격자 정렬은 전체 범위 기준."""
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
    ox, oy = 0.0071, 0.0137  # 격자 선·정점과 정확히 겹치지 않게 조금 민다
    rows = collections.defaultdict(list)  # 줄 번호 → [(첫 칸, 끝 칸)]
    pad = 0.3
    tri_boxes = []
    for a, b, c in sf.t:
        xs = (sf.v[a][0], sf.v[b][0], sf.v[c][0])
        ys = (sf.v[a][1], sf.v[b][1], sf.v[c][1])
        tri_boxes.append((min(xs) / 1000.0, min(ys) / 1000.0, max(xs) / 1000.0, max(ys) / 1000.0))
    for bx in boxes + tri_boxes:
        i0 = max(0, int(math.floor((bx[0] - pad - x0 - ox) / step)))
        i1 = int(math.ceil((bx[2] + pad - x0 - ox) / step))
        for iy in range(max(0, int(math.floor((bx[1] - pad - y0 - oy) / step))), int(math.ceil((bx[3] + pad - y0 - oy) / step)) + 1):
            rows[iy].append((i0, i1))
    holes = extras = inside_n = 0
    worst_hole = None
    offs = ((margin, 0), (-margin, 0), (0, margin), (0, -margin))
    for iy in sorted(rows):
        y = y0 + iy * step + oy
        done = -1
        for i0, i1 in sorted(rows[iy]):
            for ix in range(max(i0, done + 1), i1 + 1):
                x = x0 + ix * step + ox
                center = inside(x, y)
                on_mesh = bool(sf.locate(x, y))
                if center and on_mesh:
                    inside_n += 1
                elif center and all(inside(x + dx, y + dy) for dx, dy in offs):
                    inside_n += 1
                    holes += 1
                    worst_hole = worst_hole or (round(x, 3), round(y, 3))
                elif on_mesh and not center and not any(inside(x + dx, y + dy) for dx, dy in offs):
                    extras += 1
            done = max(done, i1)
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
    where = {}  # 최대값이 난 자리 (어느 엣지·군집인지 — 띠인지 전이인지 코어인지 구분해 읽게)
    segs = []
    for c in sf.doc["coverage"]["edges"]:
        e = nw.edges[c["edge"]]
        for i in range(len(e.pts) - 1):
            if e.cum[i + 1] >= c["from_mm"] / 1000.0 - 1e-6 and e.cum[i] <= c["to_mm"] / 1000.0 + 1e-6:
                segs.append((e.pts[i], e.pts[i + 1], max(e.halves[i], e.halves[i + 1]), e.id))
    for ti, k in enumerate(sf.kind):
        if k != KIND_JUNCTION:
            continue
        g = sf.gradient(ti)
        res["max_slope_junction"] = max(res["max_slope_junction"], math.hypot(*g))
        a, b, c = (sf.v[i] for i in sf.t[ti])
        px, py = (a[0] + b[0] + c[0]) / 3000.0, (a[1] + b[1] + c[1]) / 3000.0
        gid = sf.doc["junction_groups"][sf.doc["regions"][sf.doc["triangle_region"][ti]]["group"]]["id"]
        for p0, p1, half, eid in segs:
            if point_seg_dist2((px, py), p0, p1) <= half * half:
                ux, uy = p1[0] - p0[0], p1[1] - p0[1]
                ln = math.hypot(ux, uy)
                res["max_grade_junction"] = max(res["max_grade_junction"], abs(g[0] * ux + g[1] * uy) / ln)
                cross = abs(-g[0] * uy + g[1] * ux) / ln
                if cross > res["max_cross_slope_junction"]:
                    res["max_cross_slope_junction"] = cross
                    where["max_cross_slope_junction"] = (gid, "삼각형 %d" % ti, "이 엣지의 진행 방향에서 본 횡단", eid)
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
                # 저장된 높이는 정수 mm 다: 벗어난 양도 정수 mm 로 세고, 판정은 반올림하지 않은 값으로 한다
                zi = [sf.v[i][2] for i in ids]
                lo_i, hi_i = min(zi[0], zi[-1]), max(zi[0], zi[-1])
                over = max(max(z - hi_i for z in zi), max(lo_i - z for z in zi), 0) / 1000.0
                # 원래 중심선(DEM)이 같은 구간에서 양 끝 범위를 벗어나는 만큼은 지형이므로 뺀다
                zc = [e.z(s) for s in st] + [e.pts[i][2] for i in range(len(e.cum)) if st[0] < e.cum[i] < st[-1]]
                clo, chi = min(e.z(st[0]), e.z(st[-1])), max(e.z(st[0]), e.z(st[-1]))
                natural = max(max(z - chi for z in zc), max(clo - z for z in zc), 0.0)
                if over - natural > res["max_overshoot_m"]:
                    res["max_overshoot_m"] = over - natural
                    where["max_overshoot_m"] = (r["edge"], side, r["stations_mm"][0], r["stations_mm"][-1])
        for k in range(len(st)):
            l, rr = sf.v[r["left"][k]], sf.v[r["right"][k]]
            w = math.hypot(l[0] - rr[0], l[1] - rr[1])
            res["max_cross_slope_" + name] = max(res["max_cross_slope_" + name], abs(l[2] - rr[2]) / w)
    out = collections.OrderedDict((k, round(v, 6)) for k, v in res.items())
    out["worst_at"] = where
    return out


def worst_locations(sf):
    """최소 내각과 (일반 띠끼리가 아닌) 최대 법선 변화가 난 삼각형이 어느 면인지 — 일반 띠 / 전이 / 교차로 내부, 엣지 또는 군집."""
    doc = sf.doc

    def describe(ti):
        r = doc["regions"][doc["triangle_region"][ti]]
        return [r["kind"], r.get("edge") or doc["junction_groups"][r["group"]]["id"], ti]
    ang, ti = min((min_angle_deg(sf.v[a], sf.v[b], sf.v[c]), ti) for ti, (a, b, c) in enumerate(sf.t))
    em = {}
    for tj, t in enumerate(sf.t):
        for k in range(3):
            em[(t[k], t[(k + 1) % 3])] = tj
    worst = (0.0, None, None)
    for (u, v), t1 in em.items():
        if u < v and (v, u) in em:
            t2 = em[(v, u)]
            if sf.kind[t1] == KIND_STRIP and sf.kind[t2] == KIND_STRIP:
                continue
            n1, n2 = sf.normal(t1), sf.normal(t2)
            d = math.degrees(math.acos(max(-1.0, min(1.0, n1[0] * n2[0] + n1[1] * n2[1] + n1[2] * n2[2]))))
            if d > worst[0]:
                worst = (d, t1, t2)
    return collections.OrderedDict([
        ("min_angle", [round(ang, 3)] + describe(ti)),
        ("max_normal_change", [round(worst[0], 3)] + (describe(worst[1]) + describe(worst[2]) if worst[1] is not None else []))])


def group_ports(nw, doc, g):
    """군집 하나에 들어오는 진입부의 목록. 노드가 군집에 속하는지가 아니라 **면의 실제 단면과 끝**에서 뽑는다 (CONSULT-042 P1-1):
     - 절단 단면(arms)마다 하나: 그 엣지의 몸통에서 들어온다. 양 끝 노드가 모두 군집에 묶인 엣지도 절단 단면이 있으면 진입부다.
     - 군집 안의 주행면 끝(흡수된 엣지의 차수 1 끝)마다 하나: 그 끝에서 출발해 흡수된 엣지를 따라 들어온다.
    항목 = {edge, node(군집 쪽에서 엣지가 닿는 노드), s_far, s_near(엣지 진행거리: 먼 쪽 → 노드 쪽), kind, inset_far}.
    범위는 절단 단면에서 (전이 + stub) 까지 — 형태 파일이면 그 파일이 덮는 범위로 자른다. 형태를 자른 끝(open 경계)에서만
    0.5 m 안쪽에서 시작한다: 자른 단면은 표본점의 이등분 방향이라 경로에 수직이 아닐 수 있고, 그 끝의 바퀴 표본 몇 개가
    자른 단면 밖에 놓인다. 엣지의 실제 끝과 전체 면의 범위 끝(면이 이어지는 곳)은 줄이지 않는다."""
    reach = P["transition_m"] + P["stub_m"]
    clip = None
    if doc["coverage"]["kind"] != "network":
        clip = {c["edge"]: (c["from_mm"], c["to_mm"]) for c in doc["coverage"]["edges"]}
    internal = set(g["internal_edges"])
    ports = []
    for a in sorted(g["arms"], key=lambda x: (x["edge"], x["node"])):
        e = nw.edges[a["edge"]]
        at_a = a["node"] == e.a
        sc = a["cut_station_mm"] / 1000.0
        far = min(e.L, sc + reach) if at_a else max(0.0, sc - reach)
        inset = False
        if clip is not None:
            f_mm, t_mm = clip[e.id]
            # 형태가 이 엣지를 실제 끝보다 앞에서 잘랐는가 (저장된 진행거리는 mm 반올림이므로 mm 로 비교한다)
            if at_a and t_mm < q(e.L):
                far, inset = min(far, t_mm / 1000.0), far >= t_mm / 1000.0 - 1e-9
            elif not at_a and f_mm > 0:
                far, inset = max(far, f_mm / 1000.0), far <= f_mm / 1000.0 + 1e-9
        ports.append({"edge": e.id, "node": a["node"], "s_far": far, "s_near": 0.0 if at_a else e.L, "kind": "arm", "inset_far": inset})
    for nid in g["nodes"]:
        if len(nw.inc[nid]) == 1 and nw.inc[nid][0][0].id in internal:
            e, at_a = nw.inc[nid][0]
            ports.append({"edge": e.id, "node": e.b if at_a else e.a, "s_far": 0.0 if at_a else e.L, "s_near": e.L if at_a else 0.0,
                          "kind": "surface_end", "inset_far": False})
    return ports


def wheel_paths(nw, doc, g):
    """군집 하나를 가로지르는 주행 경로(중심선, 교차로에서는 모깎기). 진입부 쌍마다 하나.
    돌려주는 것: (경로 [(진입부 a, 진입부 b, 점들)], 제외 {사유: [쌍]}). 제외 사유: sharp_turn(wheel_max_turn_deg 넘게 꺾는다),
    unconnected(군집 안에서 그래프로 이어지지 않는다 — 나란한 분리 차도), same_edge(한 엣지의 양 끝 단면)."""
    ports = group_ports(nw, doc, g)
    inner = set(g["nodes"])
    internal = [nw.edges[eid] for eid in sorted(g["internal_edges"])]
    adj = collections.defaultdict(list)
    for e in internal:
        adj[e.a].append((e, e.b))
        adj[e.b].append((e, e.a))
    paths = []
    skipped = collections.OrderedDict([("sharp_turn", []), ("unconnected", []), ("same_edge", [])])

    def line(e, s_from, s_to):
        n = max(1, int(abs(s_to - s_from) / 0.25))
        return [e.section(s_from + (s_to - s_from) * k / n)[0][:2] for k in range(n + 1)]

    def leg_in(pt):
        e = nw.edges[pt["edge"]]
        far = pt["s_far"]
        if pt["inset_far"]:
            far += -0.5 if pt["s_near"] < far else 0.5
            far = far if (far - pt["s_near"]) * (pt["s_far"] - pt["s_near"]) > 0 else pt["s_far"]
        return line(e, far, pt["s_near"])

    for i in range(len(ports)):
        for j in range(i + 1, len(ports)):
            p1, p2 = ports[i], ports[j]
            tag = ("%s@%s" % (p1["edge"], p1["node"]), "%s@%s" % (p2["edge"], p2["node"]))
            if p1["edge"] == p2["edge"]:
                skipped["same_edge"].append(tag)
                continue
            src, dst = p1["node"], p2["node"]
            # 군집 안의 최단 경로: 흡수된 엣지만 따라간다 (엣지 수가 적어 너비 우선으로 충분, 이웃은 id 순)
            prev = {src: None}
            queue = [src]
            while queue:
                u = queue.pop(0)
                for e, w in sorted(adj[u], key=lambda it: it[0].id):
                    if w in inner and w not in prev and e.id not in (p1["edge"], p2["edge"]):
                        prev[w] = (u, e)
                        queue.append(w)
            if dst not in prev:
                skipped["unconnected"].append(tag)
                continue
            chain = []
            u = dst
            while prev[u]:
                chain.append((prev[u][1], prev[u][0]))
                u = prev[u][0]
            chain.reverse()
            legs = [leg_in(p1)]
            for e, frm in chain:
                legs.append(line(e, 0.0 if frm == e.a else e.L, e.L if frm == e.a else 0.0))
            legs.append(leg_in(p2)[::-1])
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
                paths.append((tag[0], tag[1], pts))
            else:
                skipped["sharp_turn"].append(tag)
    return paths, skipped, ports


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


def _trace_wheels(sf, pts, acc, tag):
    """폴리라인 pts 의 좌우 바퀴선을 5 cm 간격으로 표본해 acc 에 누적한다. 1 m 경사 변화가 기준을 넘는 자리는 acc["over"] 에 적는다."""
    half = LIMITS["wheel_track_m"] * 0.5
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
            acc["samples"] += 1
            if z is None:
                acc["misses"] += 1
                acc["miss_at"] = acc["miss_at"] or (round(x, 2), round(y, 2))
            zs.append((z, x, y))
        for k in range(1, len(zs)):
            if zs[k][0] is not None and zs[k - 1][0] is not None:
                d = abs(zs[k][0] - zs[k - 1][0]) * 1000.0
                if d > acc["step"]:
                    acc["step"], acc["step_at"] = d, (round(zs[k][1], 2), round(zs[k][2], 2))
        local = 0.0
        for k in range(0, len(zs) - 40):
            z0, z1, z2 = zs[k][0], zs[k + 20][0], zs[k + 40][0]
            if z0 is not None and z1 is not None and z2 is not None:
                ch = abs((z2 - z1) - (z1 - z0))  # 1 m 구간 경사의 차 (구간 길이 1 m)
                local = max(local, ch)
                if ch > acc["change"]:
                    acc["change"], acc["change_at"] = ch, (round(zs[k + 20][1], 2), round(zs[k + 20][2], 2))
        if local > LIMITS["wheel_grade_change"]:
            acc["over"][tag] = max(acc["over"].get(tag, 0.0), round(local, 4))


def _new_acc():
    return {"samples": 0, "misses": 0, "miss_at": None, "step": 0.0, "step_at": None, "change": 0.0, "change_at": None, "over": {}}


def check_wheels(sf, nw):
    """바퀴 궤적(경로 좌우 wheel_track/2)을 5 cm 간격으로 표본해 높이 차·1 m 경사 변화·접지 누락을 잰다.
    군집마다 진입부(절단 단면·군집 안의 주행면 끝 — group_ports) 쌍의 경로를 모두 본다. 검사한 쌍과 제외한 쌍을 사유별로 적는다.
    도로망 전체에서는 더: 엣지마다 중심선 전 구간(edge_lines: 일반 띠가 물려받은 DEM 꺾임이 여기서 드러난다).
    "5 cm 단차" 는 5 cm 떨어진 두 표본의 높이 차다 — 면이 이어져 있으므로 수직 턱이 아니라 그 자리의 경사(+ 꺾임)다."""
    doc = sf.doc
    network = doc["coverage"]["kind"] == "network"
    acc = _new_acc()
    n_paths = n_ports = 0
    skipped = collections.OrderedDict([("sharp_turn", []), ("unconnected", []), ("same_edge", [])])
    port_edges, by_group = set(), collections.OrderedDict()
    for g in doc["junction_groups"]:
        paths, sk, ports = wheel_paths(nw, doc, g)
        n_paths += len(paths)
        n_ports += len(ports)
        port_edges.update(p["edge"] for p in ports)
        for k, v in sk.items():
            skipped[k] += [list(t) for t in v]
        by_group[g["id"]] = [len(ports), len(paths)]
        for p1, p2, pts in paths:
            _trace_wheels(sf, pts, acc, g["id"])
    res = collections.OrderedDict([
        ("paths", n_paths), ("paths_skipped_sharp_turn", len(skipped["sharp_turn"])),
        ("ports", n_ports), ("pairs_skipped", collections.OrderedDict((k, len(v)) for k, v in skipped.items())),
        ("samples", acc["samples"]), ("misses", acc["misses"]),
        ("max_step_mm_per_5cm", round(acc["step"], 2)), ("max_step_xy_m", acc["step_at"]),
        ("max_grade_change_per_1m", round(acc["change"], 4)), ("max_grade_change_xy_m", acc["change_at"])])
    res["first_miss_xy_m"] = acc["miss_at"]
    res["skipped_pairs"] = skipped
    res["port_edges"] = sorted(port_edges)
    if network:
        res["groups_ports_paths"] = by_group
        res["groups_over_grade_change"] = dict(sorted(acc["over"].items()))
        lines = _new_acc()
        for c in doc["coverage"]["edges"]:
            e = nw.edges[c["edge"]]
            n = max(1, int(e.L / 0.25))
            _trace_wheels(sf, [e.section(e.L * k / n)[0][:2] for k in range(n + 1)], lines, e.id)
        res["edge_lines"] = collections.OrderedDict([
            ("edges", len(doc["coverage"]["edges"])), ("samples", lines["samples"]), ("misses", lines["misses"]),
            ("first_miss_xy_m", lines["miss_at"]),
            ("max_step_mm_per_5cm", round(lines["step"], 2)), ("max_step_xy_m", lines["step_at"]),
            ("max_grade_change_per_1m", round(lines["change"], 4)), ("max_grade_change_xy_m", lines["change_at"]),
            ("edges_over_grade_change", dict(sorted(lines["over"].items())))])
    return res


# ── 차로 유지 검사 (WD-050): 넓은 길의 바깥 차로를 그대로 가도 면 밖으로 나가지 않는가

def lane_keep_routes(nw):
    """차로 유지 경로의 목록. 모든 노드의 모든 합법적인 직진(들어오는 엣지 → 거의 직선으로 이어지는 나가는 엣지)마다 하나.
    운전자의 모형: 들어오는 엣지의 가장 바깥 차로 중심을 달리다가, 노드를 지난 뒤에도 **안쪽으로 옮기지 않는다** —
      · 나가는 길이 그 차로 쪽으로 다가오면(차도가 갈라지는 곳: 갈라진 차도의 중심선은 넓은 길의 중심에서 시작한다)
        그 길의 바깥 차로에 들 때까지 곧게 간다,
      · 그렇지 않으면 나가는 길의 중심선에서 같은 거리를 지킨다(길이 굽으면 따라 굽는다).
    곧, 나가는 길의 중심선 기준 오른쪽 거리 o(d) = max( min(o₀, 그 길의 바깥 차로), min(o₀, 곧게 간 선의 거리), 그 길의 가장 안쪽 차로 ).
    o₀ = 출발 차로. **차수 2 노드**(이어지는 길이 하나)에서는 들어오는 엣지의 가장 오른쪽 차로를 차로 태그의 해석 없이 낸 값
    (rightmost_lane_offset — 폭/2 − 차로 반 개. 생성기의 정의를 부르지 않는다), **차수 3 이상**에서는 생성기가 지키는 차로(keep_lane_offset —
    직진 가능한 가장 오른쪽 차로, 그 노드에서 빠져나갈 수 없는 회전 전용 차로는 건너뛰지 않음, 두 가정의 바깥쪽).
    노드를 지난 뒤 lane_keep_after_m 까지 본다. 그 안에 다음 노드가 오면 가장 곧은 합법 출구로 같은 규칙을 이어 가고,
    곧은 출구가 없으면(T 자·끝) 거기서 멈춘다. 주행면의 끝(차수 1)에서는 0.5 m 앞에서 멈춘다(끝 단면은 경로에 수직이 아닐 수 있다).
    돌려주는 것: [{node, edge_in, edge_out, offset_m, pts, after_from}] — after_from = pts 에서 노드를 지난 뒤가 시작하는 번호."""
    routes = []
    step = 0.25
    for nid in sorted(nw.inc):
        for e_in, at_in in sorted(nw.inc[nid], key=lambda it: it[0].id):
            if not legal_in(e_in, nid):
                continue
            # 노드로 가는 방향: 노드가 to 쪽이면 forward. 차수 2 노드에서는 생성기의 정의(keep_lane_offset)를 쓰지 않고 가장 오른쪽 차로를
            # 독립된 식으로 낸다 (CONSULT-050 — 검사와 검사 대상을 같은 정의로 함께 바꾸지 않는다). 이어지는 길이 하나뿐이라 어느 차로의 차든 그 길로 간다.
            off0 = rightmost_lane_offset(e_in) if len(nw.inc[nid]) == 2 else keep_lane_offset(nw, e_in, not at_in)
            for e_out, at_out, ang in straight_exits(nw, e_in, nid):
                # 접근: 들어오는 엣지의 바깥 차로 (노드에서 멀어지는 방향의 왼쪽 = 노드로 가는 방향의 오른쪽)
                n_ap = max(1, int(min(e_in.L, LIMITS["lane_keep_approach_m"]) / step))
                d_ap = min(e_in.L, LIMITS["lane_keep_approach_m"])
                pts = []
                for k in range(n_ap, -1, -1):
                    c, u = _lane_frame(e_in, at_in, d_ap * k / n_ap)
                    pts.append((c[0] - u[0] * off0, c[1] - u[1] * off0))
                after_from = len(pts)
                o_prev, p0 = off0, pts[-1]
                d_in = e_in.end_dir(at_in)
                n_line = (-d_in[1], d_in[0])       # 진행 방향(-d_in)의 오른쪽
                e, at_a, left = e_out, at_out, LIMITS["lane_keep_after_m"]
                forks = ang < P["simple_joint_min_angle_deg"]
                seen = {e_in.id}
                while True:
                    # 받는 길의 가장 바깥 차로 (WD-054 전과 같은 값: 폭/2 − 차로 반 개). 노드에서 멀어지는 방향: 노드가 from 쪽이면 forward
                    off_e = min(o_prev, max(lane_offset(e, at_a, "rightmost"), 0.0 if e.lanes <= 1 else e.width * 0.5 - e.width / e.lanes * 0.5))
                    # 받는 길의 가장 안쪽 차로보다 안쪽(왼쪽)으로는 가지 않는다 (WD-054): 지키던 차로가 왼쪽의 직진 차로일 때(오른쪽이 회전 전용) 좁은
                    # 길에서 그 거리를 그대로 지키면 왼쪽 가장자리로 나간다 — "안쪽으로 옮기지 않는다" 는 바깥으로 옮기는 것을 막지 않는다
                    n_e, inner_e, _ = lane_layout(e, at_a)
                    lim_e = max(0.0, e.width * 0.5 - P["lane_model_width_m"] * 0.5)
                    off_in = max(-lim_e, min(lim_e, (inner_e + 0.5) * P["lane_model_width_m"]))   # 가장 안쪽 차로 한 개의 중심
                    far = e.b if at_a else e.a
                    reach = e.L - (0.5 if len(nw.inc[far]) <= 1 else 0.0)
                    length = min(left, max(0.0, reach))
                    n = max(1, int(length / step))
                    o = o_prev
                    for k in range(0 if e is not e_out else 1, n + 1):
                        c, u = _lane_frame(e, at_a, length * k / n)
                        den = u[0] * n_line[0] + u[1] * n_line[1]
                        t_line = ((p0[0] - c[0]) * n_line[0] + (p0[1] - c[1]) * n_line[1]) / den if forks and den > 0.2 else float("inf")
                        o = max(off_e, min(o_prev, t_line), off_in)
                        pt = (c[0] + u[0] * o, c[1] + u[1] * o)
                        # 나가는 길이 오른쪽으로 꺾이면 그 길의 첫 단면들은 지나온 자리(p0)보다 뒤에 놓인다: 뒤로 가는 점은 뺀다
                        if (pt[0] - p0[0]) * -n_line[1] + (pt[1] - p0[1]) * n_line[0] >= 0.0:
                            pts.append(pt)
                    left -= length
                    seen.add(e.id)
                    if left <= 1e-6 or length < e.L - 1e-6:
                        break
                    nxt = [x for x in straight_exits(nw, e, far) if x[0].id not in seen]
                    if not nxt:
                        break
                    d_e = e.end_dir(not at_a)
                    n_line = (-d_e[1], d_e[0])
                    o_prev, p0 = o, pts[-1]
                    e, at_a, forks = nxt[0][0], nxt[0][1], nxt[0][2] < P["simple_joint_min_angle_deg"]
                routes.append({"node": nid, "edge_in": e_in.id, "edge_out": e_out.id, "offset_m": round(off0, 3),
                               "angle_deg": round(ang, 1), "pts": pts, "after_from": after_from})
    return routes


def check_lane_keep(sf, nw):
    """차로 유지 검사: lane_keep_routes 의 경로마다 좌우 바퀴선(lane_keep_track_m)을 표본해 면 위에 있는지 본다.
    면 밖 표본이 하나라도 있는 경로를 off 에 적는다 — (노드, 들어오는 엣지, 나가는 엣지, 면 밖 표본 수, 처음 면 밖으로 나간 자리와
    노드를 지난 뒤의 거리). 국소 형태(case) 파일에는 쓰지 않는다 — 형태를 자른 곳 밖으로 나가는 경로가 있다."""
    # 출발 차로: 차수 2 노드는 생성기와 무관한 식, **차수 3 이상은 생성기의 정의(keep_lane_offset)로 출발한다** — 검사가 검사 대상의 정의를 쓴다.
    # 두 값이 다른 곳은 우회전 전용 차로가 따로 있는 다섯 방향뿐이다(WD-080 에서 생김). 나머지는 독립 식(폭/2 − 차로 반 개)으로 출발해도
    # 면 위에 남는 것을 test_road_surface.py 의 test_keep_lane_skips_turn_only_lanes_only_where_the_turn_exists 가 본다 (CONSULT-050 재심 F).
    half = LIMITS["lane_keep_track_m"] * 0.5
    ds = LIMITS["lane_keep_step_m"]
    routes = lane_keep_routes(nw)
    off = []
    samples = 0
    for rt in routes:
        pts = rt["pts"]
        dense, mark = [pts[0]], None
        carry = 0.0
        for i, (a, b) in enumerate(zip(pts, pts[1:])):
            if i + 1 == rt["after_from"]:
                mark = len(dense)
            seg = math.hypot(b[0] - a[0], b[1] - a[1])
            pos = ds - carry
            while pos <= seg:
                dense.append((a[0] + (b[0] - a[0]) * pos / seg, a[1] + (b[1] - a[1]) * pos / seg))
                pos += ds
            carry = (carry + seg) % ds if seg else carry
        misses, first = 0, None
        for k in range(1, len(dense) - 1):
            tx, ty = dense[k + 1][0] - dense[k - 1][0], dense[k + 1][1] - dense[k - 1][1]
            ln = math.hypot(tx, ty) or 1.0
            hit = False
            for side in (half, -half, -half - LIMITS["lane_keep_margin_m"]):   # 왼쪽 바퀴, 오른쪽 바퀴, 오른쪽 바퀴 밖 여유
                x, y = dense[k][0] - ty / ln * side, dense[k][1] + tx / ln * side
                samples += 1
                if sf.height(x, y) is None and not hit:
                    hit = True
                    misses += 1
                    if first is None:
                        first = (round(x, 2), round(y, 2), round((k - (mark or 0)) * ds, 1))
        if misses:
            off.append(collections.OrderedDict([("node", rt["node"]), ("edge_in", rt["edge_in"]), ("edge_out", rt["edge_out"]),
                                                ("offset_m", rt["offset_m"]), ("angle_deg", rt["angle_deg"]), ("misses", misses),
                                                ("off_m", round(misses * ds, 1)), ("first_xy_m", list(first[:2])),
                                                ("first_after_node_m", first[2])]))
    return collections.OrderedDict([("routes", len(routes)), ("samples", samples), ("routes_off", len(off)),
                                    ("nodes_off", len({o["node"] for o in off})), ("off", off)])


def _dev_stats(vals):
    if not vals:
        return collections.OrderedDict([("n", 0)])
    v = sorted(abs(x[0]) for x in vals)
    pick = lambda q_: v[min(len(v) - 1, int(math.ceil(q_ * len(v))) - 1)]
    worst = max(vals, key=lambda x: abs(x[0]))
    return collections.OrderedDict([("n", len(v)), ("p50_mm", round(pick(0.5), 1)), ("p95_mm", round(pick(0.95), 1)),
                                    ("max_mm", round(v[-1], 1)), ("max_at", worst[1])])


def check_dem(sf, nw):
    """삼각망 높이와 그래프(DEM) 중심선 높이의 차 (D-17). 문서의 군집 정보(through.edges, arms, internal_edges)로
    엣지를 고르고, 중심선을 0.25 m 간격으로 표본한다. 코어와 **모든 전이 구간**을 나눠 잰다:
     - through_core: 통과 도로의 중심선, 코어 안 (갈래는 노드~절단 단면, 흡수된 엣지는 전체). 합격 기준 20 mm.
     - cross_core: 통과 도로가 있는 군집에서 그 밖의 엣지가 코어 안에 있는 부분 (교차 도로 쪽 편차 — 보고용).
     - no_through_core: 통과 도로가 없는 군집의 코어 안 전체 엣지.
     - through_transition: 한쪽 끝이 군집의 절단 단면이고 그 군집에서 통과 도로인 갈래의 전이 (반대쪽은 일반 띠나 주행면 끝).
       종단 형상을 지키므로 단면 위에서는 0, 단면 사이에서 비틀린 사각형의 대각선만큼 어긋난다.
     - link_transition: **양쪽 끝이 모두 절단 단면**인 전이 (두 군집을 잇는 짧은 연결 — 일반 띠 없이 전이 하나).
       양 끝의 높이 조건을 서로 다른 군집이 정하므로 한쪽에서 통과 도로여도 반대쪽 군집의 면에 맞추느라 DEM 에서 벗어난다.
       links 에 연결마다 양 끝의 역할(through / cross)과 최대 편차를 적는다.
     - cross_transition: 그 밖의 전이 (교차 갈래 — 코어의 높이에서 띠의 높이로 가는 Hermite).
    형태 파일에서는 반대쪽 군집이 파일에 없으면 그 끝이 절단 단면인지 알 수 없어, 같은 구간이 through_transition(또는
    cross_transition)으로 분류된다 — 전체 면과 형태별 결과가 다른 이유다. 수치는 전체 면의 것을 쓴다.
    표본이 삼각형 위에 없으면 세지 않되 따로 센다: unsampled_endpoint(구간의 양 끝 — mm 반올림으로 경계 밖 1 mm 안에
    놓일 수 있다), unsampled_interior(구간 안쪽 — 0 이어야 한다)."""
    doc = sf.doc
    keys = ("through_core", "cross_core", "no_through_core", "through_transition", "link_transition", "cross_transition")
    out = {k: [] for k in keys}
    worst_group = {}
    unsampled = {"endpoint": 0, "interior": 0}
    v = doc["vertices_mm"]
    rim = [((v[3 * p[i]], v[3 * p[i] + 1]), (v[3 * p[i + 1]], v[3 * p[i + 1] + 1])) for p in doc["boundary_edges"].values() for i in range(0, len(p), 2)]
    missed_mm = []                                      # 못 읽은 끝마다 면의 경계까지의 거리

    def to_rim(x, y):
        best = float("inf")
        for (ax, ay), (bx, by) in rim:
            dx, dy = bx - ax, by - ay
            t = min(1.0, max(0.0, ((x - ax) * dx + (y - ay) * dy) / ((dx * dx + dy * dy) or 1.0)))
            best = min(best, math.hypot(x - ax - dx * t, y - ay - dy * t))
        return best

    def sample(e, s0, s1, key, gid=None):
        if s1 - s0 < 1e-6:
            return 0.0
        n = max(1, int((s1 - s0) / 0.25))
        worst = 0.0
        for k in range(n + 1):
            s_ = s0 + (s1 - s0) * k / n
            c = e.section(s_)[0]
            z = sf.height(c[0], c[1])
            if z is None:
                unsampled["endpoint" if k in (0, n) else "interior"] += 1
                if k in (0, n):
                    missed_mm.append(round(to_rim(c[0] * 1000.0, c[1] * 1000.0), 3))
                continue
            d = (z - c[2]) * 1000.0
            out[key].append((d, (e.id, round(s_, 2))))
            if abs(d) > abs(worst):
                worst = d
            if gid and abs(d) > abs(worst_group.get((gid, key), 0.0)):
                worst_group[(gid, key)] = round(d, 1)
        return worst

    cut_role = {}  # (엣지, 절단 진행거리 mm) → (군집 id, "through" | "cross")
    for g in doc["junction_groups"]:
        thr = set(g.get("through", {}).get("edges", ()))
        for a in g["arms"]:
            cut_role[(a["edge"], a["cut_station_mm"])] = (g["id"], "fold" if g["height_model"] == "fold" else
                                                          ("through" if a["edge"] in thr else "cross"))
    for g in doc["junction_groups"]:
        if g["height_model"] == "fold":
            continue
        thr = set(g.get("through", {}).get("edges", ()))
        cuts = {(a["edge"], a["node"]): a["cut_station_mm"] / 1000.0 for a in g["arms"]}
        seen = set()
        for nid in g["nodes"]:
            for e, at_a in nw.inc[nid]:
                key = "through_core" if e.id in thr else ("cross_core" if thr else "no_through_core")
                if e.id in g["internal_edges"]:
                    if e.id not in seen:
                        seen.add(e.id)
                        sample(e, 0.0, e.L, key, g["id"])
                elif (e.id, nid) in cuts:
                    sc = cuts[(e.id, nid)]
                    sample(e, 0.0 if at_a else sc, sc if at_a else e.L, key, g["id"])
    links = []
    for r in doc["regions"]:
        if r["kind"] != "transition":
            continue
        e = nw.edges[r["edge"]]
        st0, st1 = r["stations_mm"][0], r["stations_mm"][-1]
        ends = [cut_role.get((e.id, st0)), cut_role.get((e.id, st1))]
        ends = [x if x and x[1] != "fold" else None for x in ends]  # 단순 이음의 단면은 띠와 같은 높이다 (전이의 끝이 아니다)
        if ends[0] and ends[1]:
            worst = sample(e, st0 / 1000.0, st1 / 1000.0, "link_transition")
            links.append(collections.OrderedDict([("edge", e.id), ("from_mm", st0), ("to_mm", st1),
                                                  ("from_end", list(ends[0])), ("to_end", list(ends[1])), ("max_mm", round(worst, 1))]))
        elif any(x and x[1] == "through" for x in ends):
            sample(e, st0 / 1000.0, st1 / 1000.0, "through_transition")
        else:
            sample(e, st0 / 1000.0, st1 / 1000.0, "cross_transition")
    res = collections.OrderedDict((k, _dev_stats(out[k])) for k in keys)
    res["links"] = sorted(links, key=lambda x: (-abs(x["max_mm"]), x["edge"]))
    res["unsampled_endpoint"] = unsampled["endpoint"]
    res["unsampled_endpoint_mm"] = sorted(missed_mm)
    res["unsampled_interior"] = unsampled["interior"]
    per = collections.defaultdict(dict)
    for (gid, key), d in worst_group.items():
        per[gid][key] = d
    res["groups_with_through"] = sum(1 for g in doc["junction_groups"] if "through" in g)
    res["groups_without_through"] = sum(1 for g in doc["junction_groups"] if g["height_model"] != "fold" and "through" not in g)
    res["worst_cross_by_group_mm"] = collections.OrderedDict(sorted(
        ((gid, v.get("cross_core", v.get("no_through_core", 0.0))) for gid, v in per.items()),
        key=lambda kv: (-abs(kv[1]), kv[0]))[:8])
    return res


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
    res["dem"] = check_dem(sf, nw)
    # 차로 유지 (WD-050): 전체 면에서만. 국소 형태는 자른 곳 밖으로 나가는 경로가 있어 보지 않는다
    res["lane_keep"] = check_lane_keep(sf, nw) if doc["coverage"]["kind"] == "network" else None
    res["worst_at"] = worst_locations(sf)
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
    el = wh.get("edge_lines")
    if el:
        if el["misses"]:
            fails.append("엣지 중심선 바퀴선 접지 누락 %d" % el["misses"])
        if el["max_step_mm_per_5cm"] > LIMITS["wheel_step_mm"]:
            fails.append("엣지 중심선 바퀴선 5 cm 단차 %.1f mm" % el["max_step_mm_per_5cm"])
        if el["max_grade_change_per_1m"] > LIMITS["wheel_grade_change"]:
            fails.append("엣지 중심선 바퀴선 1 m 경사 변화 %.1f%%p" % (el["max_grade_change_per_1m"] * 100))
    dem = res.get("dem")
    if dem and dem["through_core"]["n"] and dem["through_core"]["max_mm"] > LIMITS["through_dem_dev_mm"]:
        fails.append("통과 도로 중심선 DEM 편차 %.1f mm > %.0f mm" % (dem["through_core"]["max_mm"], LIMITS["through_dem_dev_mm"]))
    if dem and dem["unsampled_interior"]:
        fails.append("DEM 대조에서 삼각형 위에 없는 중심선 표본 %d (구간 안쪽)" % dem["unsampled_interior"])
    lk = res.get("lane_keep")
    if lk and lk["routes_off"]:
        fails.append("바깥 차로를 그대로 가면 면 밖으로 나가는 직진 %d개 (노드 %d곳)" % (lk["routes_off"], lk["nodes_off"]))
    return fails, below_goal


# ── 개발용 증거 그림 (위에서 본 삼각망, 높이를 색으로). 게임 화면에 쓰지 않는다.

def to_svg(doc, nw, title="", size=1100.0, labels=True, window=None, overlay=()):
    """window = (중심 x m, 중심 y m, 반경 m) 를 주면 그 안에 중심이 드는 삼각형만 그린다 (전체 주행면의 한 곳을 볼 때).
    overlay = [(점들 m, 색, 굵기)] 는 그 위에 그리는 선 (차로 유지 경로 등 — 증거 그림용)."""
    sf = Surface(doc)
    show = list(range(len(sf.t)))
    if window:
        wx, wy, wr = window[0] * 1000.0, window[1] * 1000.0, window[2] * 1000.0
        show = [ti for ti, (a, b, c) in enumerate(sf.t)
                if math.hypot((sf.v[a][0] + sf.v[b][0] + sf.v[c][0]) / 3.0 - wx, (sf.v[a][1] + sf.v[b][1] + sf.v[c][1]) / 3.0 - wy) <= wr]
    used = sorted({i for ti in show for i in sf.t[ti]})
    xs, ys, zs = [sf.v[i][0] for i in used], [sf.v[i][1] for i in used], [sf.v[i][2] for i in used]
    x0, x1, y0, y1, z0, z1 = min(xs), max(xs), min(ys), max(ys), min(zs), max(zs)
    used = set(used)
    scale = size / max(x1 - x0, y1 - y0)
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
           '<text x="%.0f" y="36" font-size="11">높이 %.2f m (파랑) ~ %.2f m (빨강), ENU 위=북. 선 색: 남색=일반 띠, 보라=전이, 검정=교차로 내부. 굵은 검정=가장자리, 빨강=주행면 끝, 주황=형태를 자른 곳, 흰 점선=통과 도로 중심선. 삼각형 %d개</text>'
           % (pad, z0 / 1000.0, z1 / 1000.0, len(show))]
    for ti in show:
        a, b, c = sf.t[ti]
        zm = (sf.v[a][2] + sf.v[b][2] + sf.v[c][2]) / 3.0
        out.append('<polygon points="%s %s %s" fill="%s" stroke="%s" stroke-width="0.4"/>' % (px(sf.v[a]), px(sf.v[b]), px(sf.v[c]), color(zm), stroke[sf.kind[ti]]))
    for key, col in (("side", "#000000"), ("end", "#d00000"), ("open", "#ff9900")):
        arr = doc["boundary_edges"][key]
        for i in range(0, len(arr), 2):
            if arr[i] not in used or arr[i + 1] not in used:
                continue
            p, r = sf.v[arr[i]], sf.v[arr[i + 1]]
            out.append('<polyline points="%s %s" fill="none" stroke="%s" stroke-width="1.6"/>' % (px(p), px(r), col))
    for g in doc["junction_groups"]:
        # 통과 도로의 중심선 (군집 안과 그 둘레만 보이게 — 그림 범위 밖은 잘린다)
        inside = [nid for nid in g["nodes"] if x0 <= nw.pos[nid][0] * 1000 <= x1 and y0 <= nw.pos[nid][1] * 1000 <= y1]
        if not inside:
            continue
        for eid in g.get("through", {}).get("edges", ()):
            e = nw.edges[eid]
            out.append('<polyline points="%s" fill="none" stroke="#ffffff" stroke-width="1.2" stroke-dasharray="6 3" opacity="0.9"/>'
                       % " ".join(px((p[0] * 1000, p[1] * 1000)) for p in e.pts))
        if not labels:
            continue
        for nid in inside:
            p = nw.pos[nid]
            out.append('<circle cx="%s" cy="%s" r="3" fill="#ffffff" stroke="#000"/>' % tuple(px((p[0] * 1000, p[1] * 1000)).split(",")))
            out.append('<text x="%s" y="%s" font-size="9" dx="5" dy="-4">%s</text>' % (tuple(px((p[0] * 1000, p[1] * 1000)).split(",")) + (nid,)))
    # 만들지 않은 엣지 (제외 규칙): 중심선을 붉은 점선으로. 그림 범위 가까이에 있는 것만
    for x in nw.excluded:
        raw = next(e for e in nw.doc["edges"] if e["id"] == x["edge"])
        pts = [enu(p[0], p[1], p[3]) for p in raw["points"]]
        if any(x0 - 40000 <= p[0] * 1000 <= x1 + 40000 and y0 - 40000 <= p[1] * 1000 <= y1 + 40000 for p in pts):
            out.append('<polyline points="%s" fill="none" stroke="#d00000" stroke-width="2" stroke-dasharray="5 4"/>'
                       % " ".join(px((p[0] * 1000, p[1] * 1000)) for p in pts))
            out.append('<text x="%s" y="%s" font-size="10" fill="#d00000" dx="6">제외: %s (max_grade %.1f%%)</text>'
                       % (tuple(px((pts[0][0] * 1000, pts[0][1] * 1000)).split(",")) + (x["name"], x["max_grade"] * 100)))
    for pts, col, wd in overlay:
        out.append('<polyline points="%s" fill="none" stroke="%s" stroke-width="%s"/>' % (" ".join(px((p[0] * 1000, p[1] * 1000)) for p in pts), col, wd))
    out.append("</svg>")
    return "\n".join(out) + "\n"
