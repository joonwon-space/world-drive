#!/usr/bin/env python3
"""
도로망 주행면 검증: 전체(Content/WorldData/Roads/santa_monica_surface.json, WD-045)와 국소 형태(Data/Roads/SurfaceCases/*.json, WD-044).
표준 라이브러리만. 네트워크 요청 없음. 결정적. 약 1분.

  python3 -I Scripts/Data/test_road_surface.py        # 시험 + 수치 보고
  python3 -I Scripts/Data/test_road_surface.py -v

확인하는 것 (자문 CONSULT-039 8.1): 다시 만들면 같은 바이트, 기존 산출물 SHA-256 불변, 스키마·참조, 그리고 전체 면과 형태마다
구멍 없음 · XY 겹침 없음 · 정점 공유(T 접합 0, 같은 위치 다른 번호 0) · 퇴화·뒤집힘 0 · 최소 내각 · 법선 변화 ·
종·횡 경사 · 전이 오버슈트 · 바퀴 궤적의 단차와 경사 변화. 기준 수치는 road_surface.LIMITS (자문 8절) — 전체 면에 제외 목록은 없다.
전체 면에는 더: 통과 도로 중심선의 DEM 편차(D-17, 20 mm), 제외한 엣지의 기록, 끝 경계 분류, 삼각형 인접 그래프의 연결(한 덩어리),
한 바퀴 후보 고리가 면 위에서 이어지는지, 생성 규칙이 legacy_role 을 보지 않는지, 도로망의 모든 군집을 따로 만들었을 때도 통과하는지,
넓은 길의 바깥 차로를 그대로 가도 면 밖으로 나가지 않는지(WD-050 — 차로 이음을 끄고 만든 면에서는 이 검사가 실패하는지도).
검사기 자체도 시험한다(삼각형을 빼거나 겹치거나 정점을 들면 실패로 잡는지).
v1(Ocean Ave 띠)과의 높이·폭 차이도 재서 기록된 값과 대조한다 (compare_surface_v1.py).
"""
import copy
import json
import math
import os
import shutil
import sys
import tempfile
import types
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import road_surface as rs  # noqa: E402  (import 하면서 소켓 연결을 막는다)
import build_road_surface as brs  # noqa: E402
import compare_surface_v1 as cmp_v1  # noqa: E402
import export_surface_routes as esr  # noqa: E402
import road_surface_connect as rc  # noqa: E402
import scan_report  # noqa: E402
import test_road_network as trn  # noqa: E402

# 도로망 그래프(WD-042, WD-080 에서 Lincoln Blvd 까지 넓힘)의 SHA-256. 주행면 작업은 그래프를 바꾸지 않는다.
NETWORK_SHA256 = "566d9360d577b46abc1ae7308a83646460e7358fcd1bba7467eac6322a81999e"
# v1 과의 높이 차 — 회귀 감시용 상한 (mm). 통과 기준이 아니라 "지금 이만큼 다르다" 의 기록이다 (docs/ROAD_NETWORK_PLAN.md 9.3).
# 일반 띠: 그래프와 v1 의 중심선 높이가 이미 최대 13 mm 다르고(자문 1.1) 표본점 사이에서 15.1 mm 까지 벌어진다 (WD-044 와 같다).
# 전이·교차로 내부: D-17 의 높이 모델은 통과 도로의 중심선을 그래프(DEM)에 맞추고(20 mm 안) 횡단 기울기를 준다 —
# v1 은 횡단이 수평이라 가장자리에서 (횡단 기울기 최대 1% — D-18) × (반폭) 만큼 다르고, 분리 차로의 반대쪽 차도에서 더 다르다.
# 그래서 WD-044(86 / 68 mm)보다 크다. 상한 3% 때는 285 / 288 (형태) · 304 / 308 (전체) 였다.
# WD-050 (차로 이음): 넓힌 띠 때문에 교차로의 절단 단면이 바깥으로 밀렸다(가장 큰 곳 3.16 m) — 형태의 교차로 내부 값이 120.3 → 122.9 mm 가 됐다
# (기록을 120.5 → 123.0 으로 올렸다. 나머지 셋은 그대로다: 지금 값 형태 15.2 / 140.4, 전체 15.2 / 140.4 / 161.4). docs/ROAD_NETWORK_PLAN.md 13.6.
V1_RECORDED_MAX_MM = {"cases": {"strip": 15.2, "transition": 142.5, "junction": 123.0},
                      "network": {"strip": 15.2, "transition": 142.5, "junction": 166.0}}
V1_STRIP_P95_MM = 5.0        # 일반 띠 높이 차의 95% 는 5 mm 안 (자문 7.2 기준을 분포로 본 것)
V1_CENTER_P50_MM = 5.0       # 전이·교차로 내부에서 Ocean Ave 중심선 높이 차의 중앙값 (전체 면)
# 가장자리 위치: 차로 이음(좁은 엣지를 넓은 쪽 폭으로 유지 — WD-050)과 v1 의 끝 1 m 겹침 때문에 다르다. 그 밖은 1 mm 안.
# WD-045 의 폭 전환에서는 최대가 차로 반 개(1.75 m)였다. 차로 이음은 넓은 폭을 30 m 유지하고 여러 엣지에 걸쳐 좁히므로 2.0 m 까지 나온다.
V1_EDGE_POSITION_MAX_MM = 2000.0
V1_EDGE_POSITION_P50_MM = 1.0
# 전이 구간의 DEM 편차 — 기록 (mm). 합격 기준이 아니다(D-17 의 기준은 코어 20 mm). WD-047 이 실제 주행으로 볼 구간이다.
# 횡단 기울기 상한 1% (D-18) 기준. 3% 때는 통과 29.2 · 교차 258 · 짧은 연결 145.4 / 93.4 였다.
# WD-050 (차로 이음): 교차 도로 쪽 전이 376.4 → 390.0 (Pico Blvd 서쪽 갈래 — 14 m 에서 7 m 로 줄어드는 곳이라 넓혔다: 가파른 내리막에서
# 넓어진 좌우 가장자리가 교차로 면의 높이에서 전이를 시작하고, 절단 단면도 0.4 m 밀렸다), 짧은 연결 e397524148 93.4 → 95.1, e397524145 44.4 → 36.0.
# 통과 도로의 전이는 11.3 그대로. 기록을 377.0 → 390.5, 94.0 → 95.5 로 올렸다 (합격 기준이 아니라 기록이다 — 13.6 에 적었다).
DEM_RECORDED_MAX_MM = {"through_transition": 11.5, "cross_transition": 390.5,
                       "links": {"e397524145_0_0": 45.0, "e397524148_0_0": 95.5}}
# 전체 면의 크기 (런타임 적재 비용 가늠용 기록 — 생성기가 바뀌면 함께 고친다)
NETWORK_COUNTS = {"vertices": 8692, "triangles": 10030, "junction_groups": 116}   # WD-080 수정 1차(새 길의 전이를 길게) 전: 8284 / 9622. WD-080(넓힘) 전: 6202 / 7175 / 77. WD-050 전: 6212 / 7228. WD-054: 정점·삼각형이 WD-054 전과 같다 (좌표까지 — 달라진 것은 lane_model · width_tapers 의 기록뿐)
# 차로 유지 검사(WD-050)가 차로 이음을 끄고 만든 면에서 잡아야 하는 곳: UE 통합 검증(WD-047)에서 바깥 차로를 그대로 가다가
# 면 밖으로 나간 폭 계단과 갈림. (노드, 넓은 엣지, 좁은 엣지). 5767398106 은 없다 — 그 좁은 엣지는 통째로 교차로 면 안이라
# 차로를 지키면 면 위에 남는다(UE 의 낙하는 노드에서 40 m 를 곧게 간 선이 굽은 길 밖으로 나간 것이다).
# 122906008 (Ocean Ave e13463299 through|right → Ocean Way): 차수 2 노드라 우회전할 곳이 없다 — 오른쪽 차로의 차도 Ocean Way 로 간다.
# WD-054 의 첫 구현은 그 차로를 '회전 전용' 이라고 지키는 차로에서 뺐다가(넓힘이 사라졌다) CONSULT-050 에서 되돌렸다.
UE_LANE_KEEP_FALLS = [("122906008", "e13463299_0_0", "e30603708_0_0"), ("4003135362", "e997222832_0_0", "e397524142_0_0"), ("4003221625", "e397532381_0_0", "e1005900909_0_0"),
                      ("4011057261", "e398340941_0_0", "e398340939_0_0"), ("4063040874", "e404024417_0_0", "e397489021_0_0"),
                      ("6338433125", "e397470298_0_0", "e1227466205_0_0"), ("4003135357", "e397524146_0_0", "e397524145_0_0"),
                      ("122666334", "e384964939_0_0", "e397524148_0_0"),     # 갈림: Ocean Ave → 분리 차도
                      ("122563590", "e384964939_0_0", "e13384988_0_0")]      # 갈림: Ocean Ave → 31° 로 갈라지는 좁은 길
LANE_KEEP_ROUTES = 289       # 합법적인 직진(들어오는 엣지 → 거의 직선으로 이어지는 나가는 엣지)의 수
LANE_KEEP_OFF_WITHOUT_RULE = 63   # WD-080(넓힘) 전 44. 차로 이음 없이 만든 면에서 면 밖으로 나가는 직진의 수 (기록). WD-054 전 45: 차로 수를 물려받은 조각으로 들어가는 직진 1


class Shared:
    nw = None
    an = None
    built = None
    network = None
    results = {}

    @classmethod
    def load(cls):
        if cls.nw is None:
            cls.nw = rs.Network()
            cls.an = rs.Analysis(cls.nw)
            cls.built = brs.build_all(cls.an)
            for name, title, doc, err in cls.built:
                if doc is not None:
                    cls.results[name] = rs.check_all(doc, cls.nw)
            cls.network = rs.build_network(cls.an)
            cls.results["network"] = rs.check_all(cls.network, cls.nw)
        return cls


class RoadSurfaceCasesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.s = Shared.load()

    def docs(self):
        """형태 일곱 개와 전체 면. 같은 형식이므로 같은 검사를 받는다."""
        for name, title, doc, err in self.s.built:
            self.assertIsNotNone(doc, "%s 생성 실패: %s" % (name, err))
            yield name, doc
        yield "network", self.s.network

    def test_six_shapes_generated(self):
        names = [name for name, doc in self.docs() if name != "network"]
        self.assertEqual(len(names), len(brs.CASES))
        # 자문이 지목한 노드가 모두 들어 있다
        seeds = {n for _, _, ss in brs.CASES for n in ss}
        for nid in ("122563590", "122666334", "122922097", "249535474", "1963997420"):
            self.assertIn(nid, seeds)

    def test_regenerate_same_bytes(self):
        for name, doc in self.docs():
            path = rs.SURFACE_OUT if name == "network" else os.path.join(rs.CASES_DIR, name + ".json")
            with open(path, "rb") as f:  # 바이트 비교 (줄바꿈 LF 포함)
                self.assertEqual(f.read(), rs.dumps(doc).encode("utf-8"), name + " 가 커밋된 파일과 다르다 (build_road_surface.py [--cases])")
        an2 = rs.Analysis(rs.Network())
        again = brs.build_all(an2)
        for (name, _, doc, _), (_, _, doc2, _) in zip(self.s.built, again):
            self.assertEqual(rs.dumps(doc), rs.dumps(doc2), name + " 가 실행마다 다르다")
        self.assertEqual(rs.dumps(self.s.network), rs.dumps(rs.build_network(an2)), "전체 면이 실행마다 다르다")
        committed = sorted(f for f in os.listdir(rs.CASES_DIR) if f.endswith(".json"))
        self.assertEqual(committed, sorted(name + ".json" for name, _, _ in brs.CASES))

    def test_existing_outputs_unchanged(self):
        for rel, sha in trn.LEGACY_SHA256.items():
            self.assertEqual(rs.net.sha256(os.path.join(rs.ROOT, rel)), sha, rel + " 가 바뀌었다")
        self.assertEqual(self.s.nw.sha256, NETWORK_SHA256, "도로망 그래프가 바뀌었다")

    def test_schema(self):
        for name, doc in self.docs():
            self.assertEqual(doc["format"], rs.FORMAT)
            self.assertTrue(any("OpenStreetMap" in a and "ODbL" in a for a in doc["attribution"]), name)
            self.assertTrue(any("Geological Survey" in a for a in doc["attribution"]), name)
            self.assertIn("ODbL", doc["license"])
            self.assertEqual(doc["network"]["sha256"], self.s.nw.sha256)
            cs = doc["coordinate_system"]
            self.assertEqual((cs["frame"], cs["units"], cs["axes"]), ("local_enu", "mm", ["east", "north", "up"]))
            self.assertEqual(tuple(cs["origin_llh"]), rs.ORIGIN_LLH)
            nv, nt = doc["vertex_count"], doc["triangle_count"]
            self.assertEqual(len(doc["vertices_mm"]), nv * 3)
            self.assertEqual(len(doc["triangles"]), nt * 3)
            self.assertEqual(len(doc["triangle_region"]), nt)
            self.assertTrue(all(isinstance(x, int) for x in doc["vertices_mm"]), name + ": 정수 mm 가 아닌 좌표")
            self.assertTrue(all(0 <= i < nv for i in doc["triangles"]))
            # 영역은 삼각형 번호를 빈틈없이 순서대로 나눈다
            pos = 0
            for ri, r in enumerate(doc["regions"]):
                self.assertEqual(r["tri_first"], pos, name)
                self.assertTrue(all(x == ri for x in doc["triangle_region"][pos:pos + r["tri_count"]]))
                pos += r["tri_count"]
                if r["kind"] == "junction":
                    self.assertTrue(0 <= r["group"] < len(doc["junction_groups"]))
                    continue
                self.assertIn(r["kind"], ("strip", "transition"))
                self.assertIn(r["edge"], self.s.nw.edges)
                st = r["stations_mm"]
                self.assertEqual(st, sorted(set(st)), name + ": 진행거리가 오름차순이 아니다")
                self.assertEqual((len(r["left"]), len(r["right"])), (len(st), len(st)))
                self.assertEqual(r["tri_count"], 2 * (len(st) - 1))
                # 단면의 좌우 정점이 그 진행거리의 띠 경계 위에 있다 (삼각형 → 엣지·진행거리 대응이 맞다)
                e = self.s.nw.edges[r["edge"]]
                for k, s_mm in enumerate(st):
                    _, l, rr = e.section(s_mm / 1000.0)
                    for vid, p in ((r["left"][k], l), (r["right"][k], rr)):
                        vx, vy = doc["vertices_mm"][vid * 3], doc["vertices_mm"][vid * 3 + 1]
                        self.assertLessEqual(abs(vx - p[0] * 1000.0) + abs(vy - p[1] * 1000.0), 3.0, name)
            self.assertEqual(pos, nt)
            for g in doc["junction_groups"]:
                for nid in g["nodes"]:
                    self.assertIn(nid, self.s.nw.nodes)
                for eid in g["internal_edges"]:
                    self.assertIn(eid, self.s.nw.edges)
                self.assertIn(g["height_model"], ("plane", "blend", "fold"))
                for pl in g["planes"]:
                    self.assertIn(pl["role"], ("plane", "through_tangent"))
                if "through" in g:  # 추가 필드 (WD-045)
                    th = g["through"]
                    self.assertGreaterEqual(len(th["edges"]), 2, name)
                    self.assertEqual(len(th["nodes"]), len(th["cross_grade"]))
                    self.assertTrue(set(th["nodes"]) <= set(g["nodes"]))
                    for eid in th["edges"] + th["other_edges"]:
                        self.assertIn(eid, self.s.nw.edges)
                    self.assertTrue(all(abs(k) <= rs.P["through_cross_slope_max"] + 1e-9 for k in th["cross_grade"]))
            self.assertEqual(doc["coverage"]["kind"], "network" if name == "network" else "case")
            self.assertEqual(doc["quality_summary"], rs.quality_summary(doc), name + ": 품질 요약이 다시 계산한 값과 다르다")

    def test_junction_cut_vertices_are_shared_with_ribbons(self):
        # 접합부 정점 공유: 교차로 면의 절단 단면 정점이 그 엣지 띠의 첫(또는 끝) 단면 정점과 같은 번호다
        for name, doc in self.docs():
            ends = {}
            for r in doc["regions"]:
                if r["kind"] != "junction":
                    for k in (0, -1):
                        ends.setdefault((r["edge"], r["stations_mm"][k]), set()).update((r["left"][k], r["right"][k]))
            shared = 0
            for g in doc["junction_groups"]:
                for arm in g["arms"]:
                    got = ends.get((arm["edge"], arm["cut_station_mm"]))
                    self.assertIsNotNone(got, "%s: 엣지 %s 의 띠가 절단 단면에서 시작하지 않는다" % (name, arm["edge"]))
                    self.assertEqual(got, {arm["left_vertex"], arm["right_vertex"]}, name)
                    shared += 1
            self.assertGreaterEqual(shared, 2, name)
            if name == "network":
                # 전체 면: 흡수되지 않은 엣지는 양 끝이 모두 군집의 절단 단면이거나 주행면의 끝이다 (열린 끝이 없다)
                arms = {(arm["edge"], arm["node"]) for g in doc["junction_groups"] for arm in g["arms"]}
                for e in self.s.nw.edges.values():
                    if e.id in self.s.an.absorbed:
                        continue
                    for nid in (e.a, e.b):
                        self.assertTrue((e.id, nid) in arms or len(self.s.nw.inc[nid]) == 1, "%s 의 %s 쪽 끝" % (e.id, nid))

    def test_topology(self):
        for name, doc in self.docs():
            for key, value in self.s.results[name]["topology"].items():
                self.assertEqual(value, 0, "%s: %s = %s" % (name, key, value))

    def test_no_overlap(self):
        for name, doc in self.docs():
            res = self.s.results[name]
            self.assertLessEqual(res["overlap"]["overlap_area_m2"], rs.LIMITS["overlap_area_m2"], name)
            self.assertEqual(res["double_covered_centroids"], 0, name)

    def test_no_holes_and_no_extra_surface(self):
        for name, doc in self.docs():
            cov = self.s.results[name]["coverage"]
            self.assertGreater(cov["samples_inside"], 1000, name)
            self.assertEqual(cov["holes"], 0, "%s: 구멍 %s" % (name, cov["first_hole_xy_m"]))
            self.assertEqual(cov["extras"], 0, name)

    def test_triangle_quality_and_normals(self):
        for name, doc in self.docs():
            qs = self.s.results[name]["quality"]
            self.assertGreaterEqual(qs["min_angle_deg"], rs.LIMITS["min_angle_reject_deg"], name)
            self.assertLessEqual(qs["max_normal_change_deg"], rs.LIMITS["normal_change_review_deg"], name)

    def test_slopes_and_transitions(self):
        for name, doc in self.docs():
            sl = self.s.results[name]["slopes"]
            for key in ("max_grade_strip", "max_grade_transition", "max_slope_junction"):
                self.assertLessEqual(sl[key], rs.LIMITS["max_grade"], "%s: %s" % (name, key))
            # 일반 띠는 횡단 경사 0. 단순 이음의 절단 단면에서 좌우 높이가 mm 반올림으로 1 mm 다를 수 있다 (폭 9 m 에 1 mm = 0.011%)
            self.assertLessEqual(sl["max_cross_slope_strip"], 0.0002, name + ": 일반 띠는 횡단 경사 0")
            for key in ("max_cross_slope_transition", "max_cross_slope_junction"):
                self.assertLessEqual(sl[key], rs.LIMITS["cross_slope_review"], "%s: %s" % (name, key))
            self.assertLessEqual(sl["max_overshoot_m"], rs.LIMITS["overshoot_m"], name)

    def test_wheel_tracks(self):
        for name, doc in self.docs():
            wh = self.s.results[name]["wheels"]
            self.assertGreaterEqual(wh["paths"], 2, name + ": 시험한 주행 경로가 너무 적다")
            self.assertEqual(wh["misses"], 0, name)
            self.assertLessEqual(wh["max_step_mm_per_5cm"], rs.LIMITS["wheel_step_mm"], name)
            self.assertLessEqual(wh["max_grade_change_per_1m"], rs.LIMITS["wheel_grade_change"], name)
            if name == "network":
                # 전체 면: 군집마다의 경로에 더해, 모든 엣지의 중심선 전 구간(일반 띠가 물려받은 DEM 꺾임 포함)도 같은 기준
                self.assertEqual(wh["paths"], 297)
                el = wh["edge_lines"]
                self.assertEqual(el["edges"], len(self.s.nw.edges))
                self.assertEqual(el["misses"], 0, el["first_miss_xy_m"])
                self.assertLessEqual(el["max_step_mm_per_5cm"], rs.LIMITS["wheel_step_mm"])
                self.assertLessEqual(el["max_grade_change_per_1m"], rs.LIMITS["wheel_grade_change"])
                self.assertEqual((wh["groups_over_grade_change"], el["edges_over_grade_change"]), ({}, {}))

    def test_wheel_paths_enter_from_every_section_and_end(self):
        # CONSULT-042 P1-1: 진입부는 노드가 군집에 속하는지가 아니라 면의 실제 단면(arms)과 군집 안의 주행면 끝에서 뽑는다.
        # 여기서 기대 집합을 따로 세어(그래프와 문서의 arms 만으로) 검사가 실제로 본 것과 대조한다.
        for name, doc in self.docs():
            wh = self.s.results[name]["wheels"]
            ports = pairs = 0
            expect_edges = set()
            for g in doc["junction_groups"]:
                internal = set(g["internal_edges"])
                ends = [nid for nid in g["nodes"] if len(self.s.nw.inc[nid]) == 1 and self.s.nw.inc[nid][0][0].id in internal]
                n = len(g["arms"]) + len(ends)
                ports += n
                pairs += n * (n - 1) // 2
                expect_edges.update(a["edge"] for a in g["arms"])
                expect_edges.update(self.s.nw.inc[nid][0][0].id for nid in ends)
            self.assertEqual(wh["ports"], ports, name)
            self.assertEqual(set(wh["port_edges"]), expect_edges, name)
            # 모든 쌍이 "검사함" 이거나 사유가 적힌 제외다 (조용히 빠지는 쌍이 없다)
            self.assertEqual(wh["paths"] + sum(wh["pairs_skipped"].values()), pairs, name)
            self.assertEqual(wh["paths_skipped_sharp_turn"], wh["pairs_skipped"]["sharp_turn"])
            for reason, rows in wh["skipped_pairs"].items():
                self.assertEqual(len(rows), wh["pairs_skipped"][reason])
        wh = self.s.results["network"]["wheels"]
        # 빠졌던 진입부: 양 끝 노드가 군집에 묶였지만 절단 단면이 있는 Moomat Ahiko 갈래, 흡수된 끝 엣지(Neilson Way 53.8 m, Broadway 12.5 m)
        by_id = {g["id"]: g for g in self.s.network["junction_groups"]}
        self.assertIn("e384961620_0_0", wh["port_edges"])
        self.assertIn("e1047867488_0_0", wh["port_edges"])
        self.assertEqual(wh["groups_ports_paths"]["g13418555783"], [4, 6])   # 예전에는 경로 1개
        self.assertEqual(wh["groups_ports_paths"]["g122563590"], [6, 13])    # 15쌍 가운데 급회전 2 제외
        self.assertEqual(wh["groups_ports_paths"]["g122738697"], [4, 6])
        dead_in = [nid for nid in by_id["g122738697"]["nodes"] if len(self.s.nw.inc[nid]) == 1]
        self.assertEqual(len(dead_in), 1)
        self.assertIn(self.s.nw.inc[dead_in[0]][0][0].id, wh["port_edges"])
        # 그래프로 이어지지 않아 뺀 쌍은 남쪽 갈림의 나란한 분리 차도 네 쌍뿐이다
        self.assertEqual(dict(wh["pairs_skipped"]), {"sharp_turn": 3, "unconnected": 4, "same_edge": 0})
        south = {a["edge"] for a in by_id["g4003135357"]["arms"]}
        for p1, p2 in wh["skipped_pairs"]["unconnected"]:
            self.assertTrue(p1.split("@")[0] in south and p2.split("@")[0] in south, (p1, p2))

    def test_real_ends_are_not_treated_as_cuts(self):
        # 형태 파일의 진행거리는 mm 반올림이라 실제 끝이 엣지 길이보다 1 mm 안쪽으로 적힐 수 있다 — 자른 끝으로 보면 안 된다
        seen_real = seen_cut = 0
        for name, doc in self.docs():
            for g in doc["junction_groups"]:
                for pt in rs.group_ports(self.s.nw, doc, g):
                    e = self.s.nw.edges[pt["edge"]]
                    at_real_end = min(abs(pt["s_far"]), abs(pt["s_far"] - e.L)) < 2e-3
                    if name == "network":
                        self.assertFalse(pt["inset_far"], "전체 면에는 자른 끝이 없다")
                    elif at_real_end:
                        self.assertFalse(pt["inset_far"], "%s: %s 의 실제 끝을 자른 끝으로 봤다" % (name, e.id))
                        seen_real += 1
                    seen_cut += 1 if pt["inset_far"] else 0
        self.assertGreater(seen_real, 0)
        self.assertGreater(seen_cut, 10)

    def test_through_road_follows_dem(self):
        # D-17: 통과 도로 중심선의 코어 안 높이는 그래프(DEM) 중심선에서 20 mm 안
        for name, doc in self.docs():
            dem = self.s.results[name]["dem"]
            if dem["through_core"]["n"]:
                self.assertLessEqual(dem["through_core"]["max_mm"], rs.LIMITS["through_dem_dev_mm"], name)
        dem = self.s.results["network"]["dem"]
        self.assertGreater(dem["through_core"]["n"], 2000)
        self.assertEqual((dem["groups_with_through"], dem["groups_without_through"]), (43, 1))
        # 전이 구간은 셋으로 나눠 모두 잰다 (CONSULT-042 P1-2). 합격 기준이 아니라 기록 — 커지면 알린다
        self.assertEqual(dem["unsampled_interior"], 0)
        # 못 읽은 끝은 모두 mm 반올림 때문이다: 자리마다 면의 경계에서 1 mm 안 (개수로 보면 진입부가 크게 비어도 지나간다 — CONSULT-078 P3-1)
        self.assertEqual(len(dem["unsampled_endpoint_mm"]), dem["unsampled_endpoint"])
        for mm in dem["unsampled_endpoint_mm"]:
            self.assertLessEqual(mm, 1.0)
        transitions = [r for r in self.s.network["regions"] if r["kind"] == "transition"]
        self.assertGreater(dem["through_transition"]["n"] + dem["link_transition"]["n"] + dem["cross_transition"]["n"],
                           sum((r["stations_mm"][-1] - r["stations_mm"][0]) / 250.0 for r in transitions) * 0.98)
        self.assertLessEqual(dem["through_transition"]["max_mm"], DEM_RECORDED_MAX_MM["through_transition"])
        self.assertLessEqual(dem["cross_transition"]["max_mm"], DEM_RECORDED_MAX_MM["cross_transition"])
        # 두 군집을 잇는 짧은 연결: 남쪽 분리 차도의 두 차도. 한쪽 군집에서는 통과 도로, 반대쪽에서는 교차 갈래다
        links = {l["edge"]: l for l in dem["links"]}
        self.assertEqual(set(links), set(DEM_RECORDED_MAX_MM["links"]))
        for eid, limit in DEM_RECORDED_MAX_MM["links"].items():
            self.assertLessEqual(abs(links[eid]["max_mm"]), limit, eid)
            self.assertEqual({links[eid]["from_end"][1], links[eid]["to_end"][1]}, {"through", "cross"})

    def test_verdict_passes(self):
        for name, doc in self.docs():
            fails, _ = rs.verdict(self.s.results[name])
            self.assertEqual(fails, [], name)


class NetworkSurfaceTest(unittest.TestCase):
    """전체 주행면에만 있는 성질 (WD-045)."""

    @classmethod
    def setUpClass(cls):
        cls.s = Shared.load()
        cls.doc = cls.s.network
        cls.conn = rc.check_connectivity(cls.doc, cls.s.nw)

    def test_counts(self):
        got = {"vertices": self.doc["vertex_count"], "triangles": self.doc["triangle_count"], "junction_groups": len(self.doc["junction_groups"])}
        self.assertEqual(got, NETWORK_COUNTS)
        self.assertEqual(self.s.an.problems, [], "전체 분석에서 찾은 문제")

    def test_every_edge_is_covered_or_excluded(self):
        raw = {e["id"]: e for e in self.s.nw.doc["edges"]}
        covered = {c["edge"] for c in self.doc["coverage"]["edges"]}
        excluded = {x["edge"] for x in self.doc["excluded_edges"]}
        self.assertEqual(covered | excluded, set(raw))
        self.assertEqual(covered & excluded, set())
        # 제외 규칙은 수치 하나다: 그래프가 잰 최대 종단 경사 > exclude_max_grade. 그 밖의 이유로 빠진 엣지는 없다
        self.assertEqual(excluded, {eid for eid, e in raw.items() if e["max_grade"] > rs.P["exclude_max_grade"]})
        for c in self.doc["coverage"]["edges"]:
            self.assertEqual((c["from_mm"], c["to_mm"]), (0, rs.q(self.s.nw.edges[c["edge"]].L)))
        for x in self.doc["excluded_edges"]:
            self.assertIn("max_grade", x["reason"])
            self.assertEqual(len(x["ends"]), 2)
            for end in x["ends"]:
                self.assertEqual(end["degree_after"], len(self.s.nw.inc.get(end["node"], ())))
                self.assertIn(end["becomes"], ("removed", "surface_end", "joint", "junction"))

    def test_boundary_classification(self):
        b = self.doc["boundary_edges"]
        self.assertEqual(b["open"], [], "전체 면에는 자른 끝이 없다")
        v = self.doc["vertices_mm"]
        ends = [((v[b["end"][i] * 3], v[b["end"][i] * 3 + 1]), (v[b["end"][i + 1] * 3], v[b["end"][i + 1] * 3 + 1])) for i in range(0, len(b["end"]), 2)]
        dead = [nid for nid in self.s.nw.inc if len(self.s.nw.inc[nid]) == 1]
        self.assertEqual(len(dead), 42)
        used = set()
        for nid in dead:
            # 차수 1 노드마다(군집에 흡수된 것도) 그 끝 단면 위에 end 변이 있다
            e, at_a = self.s.nw.inc[nid][0]
            _, l, r = e.section(0.0 if at_a else e.L)
            lq, rq = rs.qp(l), rs.qp(r)
            on = [k for k, (p, q_) in enumerate(ends) if rs.point_seg_dist2(p, lq, rq) <= 49 and rs.point_seg_dist2(q_, lq, rq) <= 49]
            self.assertTrue(on, "노드 %s 의 끝 단면에 end 변이 없다" % nid)
            used.update(on)
        self.assertEqual(len(used), len(ends), "어느 끝 노드에도 속하지 않는 end 변이 있다")

    def test_connected_and_loops_drivable(self):
        self.assertEqual(self.conn["components"], 1, "고립된 면 조각: %s" % self.conn["isolated"])
        self.assertEqual(self.conn["isolated"], [])
        loops = self.conn["loops"]
        # 계획 2.1 의 세 고리와 지시서가 든 고리(Ocean → Santa Monica Blvd → 4th St → Colorado Ave)가 들어 있다
        names = [tuple(lp["names"]) for lp in loops]
        for want in (("Ocean Avenue", "Wilshire Boulevard", "2nd Street", "Broadway"),
                     ("Ocean Avenue", "Arizona Avenue", "2nd Street", "Colorado Avenue"),
                     ("Ocean Avenue", "Santa Monica Boulevard", "4th Street", "Wilshire Boulevard"),
                     ("Ocean Avenue", "Santa Monica Boulevard", "4th Street", "Colorado Avenue")):
            self.assertIn(want, names)
        for lp in loops:
            self.assertTrue(lp["ok"], lp)
            self.assertEqual((lp["misses"], lp["components_touched"]), (0, 1), lp["names"])
            self.assertGreater(lp["samples"], 6000)
            self.assertLess(abs(lp["enu_length_m"] - lp["length_m"]), 3.0)

    def test_hole_is_kept_as_hole(self):
        # 분리 차로 사이의 섬: 메우지 않는다. 구멍이 있는 군집이 있고, 구멍·삐져나옴 표본은 0 (test_no_holes_and_no_extra_surface)
        holed = [g for g in self.doc["junction_groups"] if g.get("holes")]
        self.assertEqual(len(holed), 1)
        self.assertGreaterEqual(len(holed[0]["nodes"]), 2)

    def test_width_tapers_recorded(self):
        # 차로 이음(WD-050): 넓힌 조각의 기록이 실제 띠와 맞고, 규칙의 상한을 지킨다
        wt = self.doc["width_tapers"]
        nw = self.s.nw
        self.assertEqual(wt["applied"], nw.taper_doc())
        self.assertGreater(len(wt["applied"]), 40)
        self.assertEqual(wt["skipped"], [], "넓히지 못한 곳이 생겼다 (계단이 남는다)")
        pieces = [(c, p) for c in nw.taper_applied for p in c["pieces"]]
        self.assertEqual(len(wt["applied"]), len(pieces))
        hold, ratio = rs.P["width_hold_m"], rs.P["width_taper_ratio"]
        for c, p in pieces:
            e, wide = nw.edges[p["edge"]], nw.edges[c["edge_in"]]
            halves = e.halves if p["at_a"] else e.halves[::-1]
            for want, got in zip(p["halves"], halves):
                self.assertGreaterEqual(got + 1e-9, want, "%s: 띠가 조각의 요구보다 좁다" % e.id)
            # 상한: 넓은 엣지의 반폭을 넘지 않는다
            self.assertLessEqual(max(p["halves"]), wide.half + 1e-6, e.id)
            self.assertGreater(max(p["halves"]), e.half)
        for e in nw.edges.values():
            self.assertGreaterEqual(min(e.halves), e.half - 1e-9, "%s: 주행면을 줄였다" % e.id)
            # 좌우가 같다 (런타임이 좌우 정점의 중점을 중심선으로 쓴다): 띠의 가장자리가 중심선에서 같은 거리
            for c, l, r in zip(e.pts, e.left, e.right):
                self.assertAlmostEqual((l[0] + r[0]) * 0.5, c[0], places=9)
                self.assertAlmostEqual((l[1] + r[1]) * 0.5, c[1], places=9)
        # 길이의 상한: 한 조각이 넓히는 길이(그 엣지의 노드에서) ≤ 유지 거리 + 반폭 차 × 비 + 표본점 간격 두 번
        # (좁히기 시작과 끝을 표본점에 맞춘다). 사슬 전체의 길이도 같은 상한 안이다 — 조각의 길이는 그보다 짧다.
        spacing = nw.doc["sample_spacing_m"]
        for c in nw.taper_applied:
            reach = max((p["dist"][i] for p in c["pieces"] for i in range(len(p["halves"]))
                         if p["halves"][i] > nw.edges[p["edge"]].half + 1e-6), default=0.0)
            narrowest = min(nw.edges[p["edge"]].half for p in c["pieces"])
            self.assertLessEqual(reach, hold + (nw.edges[c["edge_in"]].half - narrowest) * ratio + 2 * spacing + 1e-6, c["node"])
        for f in wt["fills"]:
            self.assertEqual(len(f["polygon_mm"]), 3)
            self.assertIn(f["node"], nw.inc)
        # 차로 이음은 흡수·군집 결과를 바꾸지 않는다: 차로 이음 없이 분석한 것과 같다
        nw0 = rs.Network()
        nw0.taper_candidates = []
        an0 = rs.Analysis(nw0)
        self.assertEqual(an0.absorbed, self.s.an.absorbed)
        self.assertEqual({frozenset(m) for m in an0.members.values()}, {frozenset(m) for m in self.s.an.members.values()})
        # 절단 단면도 크게 밀리지 않는다 (넓힌 띠가 나란한 차도와 길게 겹치지 않는다)
        grown = {k: round(d - an0.cut[k], 2) for k, d in self.s.an.cut.items() if d > an0.cut[k] + rs.P["width_cut_growth_max_m"]}
        self.assertEqual(grown, {})

    def test_outer_lane_stays_on_surface(self):
        # WD-050: 넓은 길의 가장 바깥 차로를 그대로 가는 차(차 폭 1.9 m, 바깥 바퀴 밖 여유 0.3 m)가 노드를 지난 뒤 30 m 동안 면 위에 있다.
        # 모든 노드의 모든 합법적인 직진에서 (폭이 줄어드는 곳·차도가 갈라지는 곳이 여기에 다 들어 있다).
        lk = self.s.results["network"]["lane_keep"]
        self.assertEqual(lk["routes"], LANE_KEEP_ROUTES)
        self.assertGreater(lk["samples"], 200000)
        self.assertEqual(lk["off"], [], "바깥 차로를 그대로 가면 면 밖으로 나가는 곳")
        # 경로가 실제로 노드 뒤 30 m (또는 직진이 끝나는 곳)까지 간다
        routes = rs.lane_keep_routes(self.s.nw)
        self.assertEqual(len(routes), LANE_KEEP_ROUTES)
        long_enough = 0
        for rt in routes:
            after = rs._plen(rt["pts"][rt["after_from"] - 1:])
            self.assertGreater(after, 0.5, rt["node"])
            long_enough += 1 if after >= rs.LIMITS["lane_keep_after_m"] - 1.0 else 0
        self.assertGreater(long_enough, 150)

    def test_route_list_carries_the_lane_keep_routes(self):
        # WD-052: UE 시험의 경로 목록이 지금의 생성기에서 뽑은 것이고, 차로 유지 경로 전부와 갈림을 싣고 있다
        # (런타임 시험이 이 경로들의 바퀴선을 런타임의 색인·충돌면에 쏘고, 갈림은 실제 차량으로 달린다).
        text = esr.dumps(esr.build(self.s.nw, self.s.an, self.doc))
        with open(esr.OUT, "rb") as f:
            self.assertEqual(f.read(), text.encode("utf-8"), "경로 목록을 다시 만들 것: python3 -I Scripts/Data/export_surface_routes.py")
        doc = json.loads(text)
        lk, routes = doc["lane_keep"], doc["lane_keep_routes"]
        self.assertEqual(len(routes), LANE_KEEP_ROUTES)
        self.assertEqual(lk["generator_check"]["routes"], LANE_KEEP_ROUTES)
        self.assertEqual(lk["generator_check"]["routes_off"], 0)
        self.assertEqual((lk["track_m"], lk["margin_m"], lk["after_m"]),
                         (rs.LIMITS["lane_keep_track_m"], rs.LIMITS["lane_keep_margin_m"], rs.LIMITS["lane_keep_after_m"]))
        forks = [r for r in routes if r["kind"] == "fork"]
        # 갈림 = 쐐기 삼각형으로 메운 곳 (13.2 의 4): 수가 같고 노드도 같다
        fills = self.doc["width_tapers"]["fills"]
        self.assertEqual(len(forks), len(fills))
        self.assertEqual(sorted(r["node"] for r in forks), sorted(f["node"] for f in fills))
        self.assertEqual(len(forks), 4)
        for r in routes:
            self.assertGreaterEqual(r["after_from"], 2, r["node"])
            self.assertGreater(len(r["pts_mm"]) // 2, r["after_from"], r["node"])
            self.assertIn(r["edge_in"], doc["edges"])
            self.assertIn(r["edge_out"], doc["edges"])

    def test_lane_model_offsets(self):
        # 차로 모델 (WD-054, D-20): 방향별 차로 수와 회전 전용 차로로 낸 차로 자리. 기대값은 손으로 계산한 것이다 (차로 폭 3.5 m).
        # 게임의 RoadLaneModel 시험(WorldDrive.Road.LaneModel.*)이 같은 엣지·같은 값을 본다.
        E = self.s.nw.edges
        cases = [
            # (엣지, forward, pick, 기대 m, 까닭)
            ("e384964552_0_0", True, "default", 5.25, "6차로 f2/b4: 그 방향 2차로의 바깥 = 3.5 × 1.5"),
            ("e384964552_0_0", False, "default", 5.25, "b4 left|||right: 우회전 전용을 건너뛴 셋째 — 경계 가정 8.75, 한가운데 가정 (3 − 1.5) × 3.5 = 5.25 → 안쪽"),
            ("e384964552_0_0", False, "rightmost", 8.75, "넷째(12.25)는 충돌면의 차도(±10.5) 밖 → 10.5 − 1.75 로 자른다"),
            ("e404024417_0_0", True, "default", 8.75, "6차로 f3/b3 left||: 셋째 = 3.5 × 2.5"),
            ("e404024417_0_0", False, "default", 8.75, "b3, 회전 태그 없음"),
            ("e42562004_0_0", True, "default", 5.25, "4차로 f1/b3 의 한 차로: 경계 가정 1.75 는 한가운데 가정에서 반대 방향 차로 → 한가운데 가정의 그 방향 차로 (2 − 1 + 0.5) × 3.5 (D-20 보충 2)"),
            ("e42562004_0_0", True, "leftmost", 1.75, "Leftmost · Rightmost 는 경계 가정 그대로"),
            ("e397532370_0_0", False, "default", 3.5, "2nd St 3차로 f2/b1 의 1차로 방향: (1.5 − 1 + 0.5) × 3.5 (전에는 1.75)"),
            ("e397532370_0_0", True, "default", 3.5, "같은 길의 2차로 방향 left|: 경계 가정 5.25, 한가운데 가정 3.5 → 안쪽 그대로"),
            ("e662724291_0_0", True, "default", 5.25, "Ocean Ave 5차로 f2/b3 (한 바퀴 A 의 첫 엣지): 경계 가정 5.25 ≥ 받침 (2.5 − 2 + 0.5) × 3.5 = 3.5 → 그대로"),
            ("e42562004_0_0", False, "default", 5.25, "b3 의 셋째(8.75)는 차도(±7) 밖 → 7 − 1.75"),
            ("e256206049_0_0", True, "default", 1.75, "2차로, 방향 태그 없음: 대칭"),
            ("e256206049_0_0", False, "default", 1.75, "대칭"),
            ("e197410040_0_7", True, "default", 5.25, "4차로, 방향 태그 없음: 대칭 2/2 의 바깥"),
            ("e13463299_0_0", True, "default", -1.75, "일방 2차로 through|right: 왼쪽 직진 차로"),
            ("e13463299_0_0", True, "rightmost", 1.75, "일방 2차로의 오른쪽 차로"),
            ("e168953783_0_0", True, "default", 7.0, "물려받은 5차로 f3/b2: 셋째(8.75)는 차도(±8.75) 밖 → 8.75 − 1.75"),
            ("e168953783_0_0", False, "default", 5.25, "물려받은 b2 의 바깥"),
        ]
        for eid, fwd, pick, want, why in cases:
            self.assertAlmostEqual(rs.lane_offset(E[eid], fwd, pick), want, places=9, msg="%s %s %s: %s" % (eid, fwd, pick, why))
        # 차로 폭만 바꾼 값 (충돌면의 폭은 그대로): 3.0 m
        self.assertAlmostEqual(rs.lane_offset(E["e384964552_0_0"], True, lane_w=3.0), 4.5)
        self.assertAlmostEqual(rs.lane_offset(E["e384964552_0_0"], False, lane_w=3.0), 4.5)   # 두 가정의 안쪽: (3 − 1.5) × 3.0
        self.assertAlmostEqual(rs.lane_offset(E["e42562004_0_0"], True, lane_w=3.0), 4.5)    # 받침도 차로 폭을 따른다: 1.5 × 3.0
        # 기본 차로는 어느 방향에서도 WD-054 전의 식(한가운데 가정)보다 바깥이 아니다 — 근거 없이 바깥으로 옮기지 않는다
        for e in E.values():
            for fwd in (True, False):
                if e.oneway and not fwd:
                    continue
                n, _, turns = rs.lane_layout(e, fwd)
                k = next((len(turns) - 1 - i for i in range(len(turns) - 1, -1, -1) if rs.lane_allows_through(turns[i])), 0) if turns else 0
                old = 0.0 if e.lanes <= 1 else e.width * 0.5 - e.width / e.lanes * (k + 0.5)
                self.assertLessEqual(rs.lane_offset(e, fwd), old + 1e-9, e.id)
        self.assertAlmostEqual(rs.lane_offset(E["e404024417_0_0"], True, lane_w=3.2), 8.0)
        # 방향별 태그가 없는 엣지는 WD-054 전의 식(폭/2 − 차로 반 개)과 같다. 일방통행도 같다(회전 전용 차로가 없으면)
        for e in E.values():
            if e.lanes_f is None or e.oneway:
                old = 0.0 if e.lanes <= 1 else e.width * 0.5 - e.width / e.lanes * 0.5
                self.assertAlmostEqual(rs.lane_offset(e, True, "rightmost"), old, places=9, msg=e.id)
        # 차를 놓는 자리는 충돌면의 차도 안이고, 지키는 차로(차로 이음·검사)보다 바깥이 아니다
        for e in E.values():
            for fwd in (True, False):
                o = rs.lane_offset(e, fwd)
                self.assertLessEqual(abs(o), max(0.0, e.width * 0.5 - 1.75) + 1e-9, e.id)
                self.assertLessEqual(o, rs.keep_lane_offset(self.s.nw, e, fwd) + 1e-9, e.id)
                self.assertLessEqual(rs.lane_right_edge(self.s.nw, e, fwd), e.width * 0.5 + 1e-9, e.id)

    # D-20 보충 2 (WD-056) 로 기본 차로가 달라진 (엣지, 정방향인가): 모두 1.75 m → WD-054 전의 값(한가운데 가정의 자리). 길 이름 순
    LANE_RULE2_CHANGED = [
        ("2nd Street", "e397532370_0_0", 0, 1.75, 3.5), ("2nd Street", "e397532371_0_0", 0, 1.75, 3.5), ("2nd Street", "e398340939_0_0", 0, 1.75, 3.5),
        ("2nd Street", "e398340941_0_0", 0, 1.75, 5.25), ("4th Street", "e384315917_0_0", 1, 1.75, 3.5), ("4th Street", "e384809716_0_0", 0, 1.75, 3.5),
        ("4th Street", "e397532381_0_0", 0, 1.75, 5.25), ("4th Street", "e406474402_0_0", 0, 1.75, 3.5), ("4th Street", "e406474406_0_0", 0, 1.75, 3.5),
        ("4th Street", "e42562004_0_0", 1, 1.75, 5.25), ("4th Street", "e42562005_0_0", 1, 1.75, 3.5), ("5th Street", "e406474420_0_0", 0, 1.75, 3.5),
        ("5th Street", "e406474421_0_0", 1, 1.75, 5.25), ("7th Street", "e1122226491_0_0", 1, 1.75, 3.5), ("7th Street", "e1122226492_0_0", 0, 1.75, 3.5),
        ("Broadway", "e1441809246_0_0", 0, 1.75, 5.25), ("Broadway", "e508821159_49_0", 0, 1.75, 5.25), ("California Incline", "e1290364468_0_0", 1, 1.75, 3.5),
        ("Lincoln Boulevard", "e397487920_17_0", 0, 1.75, 3.5), ("Ocean Avenue", "e397470298_0_0", 0, 1.75, 5.25), ("Santa Monica Boulevard", "e406467535_0_0", 0, 1.75, 5.25),
        ("Santa Monica Boulevard", "e406467536_0_0", 0, 1.75, 5.25), ("Santa Monica Boulevard", "e406467538_0_0", 0, 1.75, 5.25), ("Santa Monica Boulevard", "e406467541_0_0", 0, 1.75, 5.25),
        ("Wilshire Boulevard", "e244373190_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e397489020_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e397489021_0_0", 1, 1.75, 5.25),
        ("Wilshire Boulevard", "e404024404_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e404024406_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e404024407_0_0", 0, 1.75, 5.25),
        ("Wilshire Boulevard", "e404024408_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e404024412_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e404024413_0_0", 1, 1.75, 5.25),
        ("Wilshire Boulevard", "e404024415_0_0", 1, 1.75, 7), ("Wilshire Boulevard", "e404024419_0_0", 1, 1.75, 5.25), ("Wilshire Boulevard", "e404024421_0_0", 1, 1.75, 5.25),
    ]

    @staticmethod
    def _through_from_right(e, fwd):
        _, _, turns = rs.lane_layout(e, fwd)
        return next((len(turns) - 1 - i for i in range(len(turns) - 1, -1, -1) if rs.lane_allows_through(turns[i])), 0) if turns else 0

    def test_default_lane_is_never_an_oncoming_lane(self):
        # D-20 보충 2 (WD-056): 기본 차로는 "어느 가정에서도 반대 방향 차로가 아닌 가장 안쪽 자리". (엣지, 방향) 전부에서 —
        #   ① 한가운데 가정의 그 방향 차로 [L/2 − M, L/2] 안  ② WD-054 전의 식(한가운데 가정의 자리)보다 바깥이 아님
        #   ③ WD-054 의 값(두 가정의 안쪽)보다 안쪽이 아님  ④ 양방향이면 음수(OSM 선의 왼쪽)가 아님 — TD-42 의 D
        nw, E = self.s.nw, self.s.nw.edges
        lw = rs.P["lane_model_width_m"]
        changed, seen = [], 0
        for e in E.values():
            for fwd in (True, False):
                if e.oneway and not fwd:
                    continue
                seen += 1
                n, inner, _ = rs.lane_layout(e, fwd)
                k = self._through_from_right(e, fwd)
                limit = max(0.0, e.width * 0.5 - lw * 0.5)
                clamp = lambda lanes: max(-limit, min(limit, lanes * lw))
                boundary, centered = inner + n - k - 0.5, e.lanes * 0.5 - k - 0.5
                wd054 = clamp(min(boundary, centered)) if e.lanes > 1 else 0.0
                old = 0.0 if e.lanes <= 1 else e.width * 0.5 - e.width / e.lanes * (k + 0.5)   # WD-054 전의 식
                o = rs.lane_offset(e, fwd)
                msg = "%s %s" % (e.id, fwd)
                if rs.lane_is_directional(e, fwd):
                    self.assertGreaterEqual(o, clamp(e.lanes * 0.5 - n + 0.5) - 1e-9, msg)   # ① 왼쪽 끝
                    self.assertLessEqual(o, (e.lanes * 0.5 - 0.5) * lw + 1e-9, msg)          # ① 오른쪽 끝
                    self.assertGreaterEqual(o, clamp(inner + 0.5) - 1e-9, msg)               # 경계 가정에서도 그 방향 차로
                    self.assertGreater(o, 0.0, msg)                                          # ④
                elif not e.oneway:
                    self.assertGreaterEqual(o, 0.0, msg)                                     # ④ 대칭 길 (한 차로는 0)
                    self.assertAlmostEqual(o, wd054, places=9, msg=msg)                      # 대칭·한 차로는 그대로
                else:
                    self.assertAlmostEqual(o, wd054, places=9, msg=msg)                      # 일방통행은 그대로
                self.assertLessEqual(o, old + 1e-9, msg)                                     # ②
                self.assertGreaterEqual(o, wd054 - 1e-9, msg)                                # ③
                if abs(o - wd054) > 1e-9:
                    changed.append((e.name, e.id, 1 if fwd else 0, round(wd054, 6), round(o, 6)))
                    self.assertAlmostEqual(o, old, places=9, msg=msg)   # 지금 데이터에서 달라진 방향은 모두 WD-054 전의 값으로 돌아간다
        self.assertEqual(seen, 348)
        changed.sort()
        print("── D-20 보충 2: 기본 차로가 달라진 (엣지, 방향) %d / %d" % (len(changed), seen))
        for row in changed:
            print("     %s %s %s방향: %.2f → %.2f m" % (row[0], row[1], "정" if row[2] else "역", row[3], row[4]))
        self.assertEqual(changed, self.LANE_RULE2_CHANGED)
        self.assertEqual(len(changed), 36)      # WD-080(넓힘) 전 20
        # 음수인 기본 차로는 일방통행뿐이다 (through|right 의 왼쪽 직진 차로)
        self.assertEqual([r["edge"] for r in rs.lane_table(nw) if r["default_m"] < 0.0], ["e13463299_0_0"])
        # 방향별 합이 전체보다 작은(가운데 공용 차로로 읽는) 엣지는 하나다: OSM 이 4차로에 forward 1 · backward 1 로 적었다 (Wilshire Blvd 30 m, WD-080).
        # 양옆 조각은 1 · 3 이라 잘못 적은 것으로 보이나 원본을 고치지 않는다. 그 식은 아래의 합성 시험이 본다
        self.assertEqual([e.id for e in E.values() if not e.oneway and e.lanes_f is not None and e.lanes_b is not None and e.lanes_f + e.lanes_b != e.lanes and e.lanes > 1], ["e404024418_0_0"])

    def test_default_lane_rule_on_synthetic_edges(self):
        # 같은 규칙을 합성 엣지로 (지금 데이터에 없는 꼴): 게임의 WorldDrive.Road.LaneModel.Rules 가 같은 값을 본다. 차로 폭 3.5 m
        def edge(lanes, f, b, turn_f=(), turn_b=()):
            return types.SimpleNamespace(id="e_test", lanes=lanes, width=lanes * 3.5, oneway=False, lanes_f=f, lanes_b=b, turn_f=list(turn_f), turn_b=list(turn_b))
        cases = [
            # (엣지, forward, 기대 m, 까닭)
            (edge(4, 1, 3), True, 5.25, "f1/b3 의 1차로: b 0.5 < 받침 1.5 = c"),
            (edge(4, 1, 3), False, 5.25, "b3: b 2.5, c 1.5 → 안쪽 1.5 (받침 −0.5 · 0.5 위)"),
            (edge(3, 2, 1), False, 3.5, "f2/b1 의 1차로: 받침 1.0 = c"),
            (edge(6, 2, 4), True, 5.25, "f2/b4 의 2차로: b 1.5 = 받침 1.5 (c 2.5)"),
            (edge(6, 2, 4, turn_f=["through", "right"]), True, 5.25, "f2 through|right (k = 1): b 0.5, c 1.5, 받침 1.5 → 1.5"),
            (edge(6, 1, 5), True, 8.75, "f1/b5: 받침 2.5 = c"),
            (edge(7, 2, 5), True, 7.0, "f2/b5: b 1.5 < 받침 2.0 (c 3.0) — 두 가정에 공통인 차로가 없어도 반대 방향 차로만 벗어난 가장 안쪽"),
            (edge(4, 3, 1, turn_f=["through", "right", "right"]), True, 1.75, "TD-42 D — f3/b1 through|right|right (k = 2): c −0.5 는 경계 가정에서 반대 방향 차로 → inner + 0.5"),
            (edge(6, 5, 1, turn_f=["through", "right", "right", "right", "right"]), True, 1.75, "TD-42 D — k = 4: c −1.5 → 0.5"),
            (edge(5, 2, 2), True, 7.0, "가운데 공용 1차로 f2/b2 (inner 0.5): b 2.0 = c"),
            (edge(5, 1, 3), True, 7.0, "공용 1 + f1/b3 (inner 0.5): b 1.0 < 받침 2.5 − 1 + 0.5 = 2.0 = c — 한가운데 가정의 공용 차로 [0.5, 1.5] 밖"),
            (edge(5, 1, 3), False, 7.0, "같은 길의 b3: b 3.0, c 2.0 → 안쪽 2.0 (받침 0.0 · 1.0 위)"),
            (edge(6, 3, 1, turn_f=["through", "right", "right"]), True, 5.25, "공용 2 + f3/b1 (inner 1.0) k = 2: c 0.5 는 경계 가정에서 공용 차로 [0, 1] 안 → inner + 0.5 = 1.5"),
            (edge(4, 3, 3, turn_f=["left", "", "right"]), True, 5.25, "어긋난 값(합 > 전체): 대칭 그대로"),
            (edge(4, None, None), True, 5.25, "방향 태그 없음: 대칭 그대로"),
            (edge(3, None, None), False, 3.5, "3차로 대칭(1.5 차로씩) 그대로"),
        ]
        for e, fwd, want, why in cases:
            self.assertAlmostEqual(rs.lane_offset(e, fwd), want, places=9, msg="%d차로 f%s/b%s %s: %s" % (e.lanes, e.lanes_f, e.lanes_b, fwd, why))
        # 모든 조합 (차로 2 ~ 8, 방향별 차로, 가운데 공용 차로, 직진 차로의 자리 k): 원칙 그대로인지
        count = 0
        for lanes in range(2, 9):
            for f in range(1, lanes):
                for b in range(1, lanes - f + 1):
                    for k in range(0, f):
                        turns = ["through"] * (f - k) + ["right"] * k
                        e = edge(lanes, f, b, turn_f=turns)
                        o = rs.lane_offset(e, True) / 3.5
                        inner = (lanes - f - b) * 0.5
                        bnd, cen = inner + f - k - 0.5, lanes * 0.5 - k - 0.5
                        msg = "%d차로 f%d/b%d k=%d" % (lanes, f, b, k)
                        count += 1
                        self.assertGreaterEqual(o, lanes * 0.5 - f + 0.5 - 1e-9, msg)   # 한가운데 가정: 그 방향 차로 (반대 방향·공용 차로가 아님)
                        self.assertLessEqual(o, lanes * 0.5 - 0.5 + 1e-9, msg)          # 한가운데 가정: 포장 안 (= 충돌면의 차도 안)
                        self.assertGreaterEqual(o, inner + 0.5 - 1e-9, msg)             # 경계 가정: 반대 방향·공용 차로가 아님 → 양수
                        self.assertGreaterEqual(o, min(bnd, cen) - 1e-9, msg)           # WD-054 의 값보다 안쪽이 아님
                        # 바깥으로 올린 것은 받침까지만: 그보다 안쪽인 자리는 어느 한 가정에서 반대 방향·공용 차로다
                        self.assertAlmostEqual(o, max(min(bnd, cen), lanes * 0.5 - f + 0.5, inner + 0.5), places=9, msg=msg)
                        # 한가운데 가정의 자리(WD-054 전의 식)보다 바깥인 것은 그 자리가 경계 가정에서 반대 방향·공용 차로일 때뿐이다
                        if o > cen + 1e-9:
                            self.assertLess(cen, inner + 0.5, msg)
                            self.assertAlmostEqual(o, inner + 0.5, places=9, msg=msg)
        self.assertEqual(count, 210)

    TURN_LANE_NOT_KEPT = [("e382195347_0_0", False), ("e406467527_0_0", False), ("e406467544_0_0", False), ("e406467545_0_0", False), ("e42851427_0_0", False)]

    def test_keep_lane_skips_turn_only_lanes_only_where_the_turn_exists(self):
        # 차로 이음의 유지 폭은 직진 가능한 차로만으로 (WD-054) — 다만 회전 전용 차로를 빼는 것은 **그 노드에 그 회전의 출구가 있을 때만** (CONSULT-050).
        nw, E = self.s.nw, self.s.nw.edges
        # e13463299 (일방 2차로 through|right) 가 닿는 노드 122906008 은 차수 2 다: 우회전할 곳이 없으므로 오른쪽 차로를 지킨다
        ocean = E["e13463299_0_0"]
        self.assertEqual(len(nw.inc[ocean.b]), 2)
        self.assertEqual(rs.turn_exit_sides(nw, ocean, True), set())
        self.assertEqual(rs.keep_lane_index(nw, ocean, True), 0)
        self.assertAlmostEqual(rs.keep_lane_offset(nw, ocean, True), 1.75)
        self.assertAlmostEqual(rs.lane_right_edge(nw, ocean, True), 3.5)
        self.assertAlmostEqual(rs.lane_offset(ocean, True), -1.75)                # 차를 놓는 자리는 왼쪽의 직진 차로 그대로
        # 그 이음(Ocean Ave → Ocean Way)의 넓힘이 있다 (+0.75 m — WD-050 과 같다)
        ways = [t for t in self.doc["width_tapers"]["applied"] if t["from_edge"] == "e13463299_0_0"]
        self.assertEqual([(t["edge"], t["max_extra_half_m"]) for t in ways], [("e30603708_0_0", 0.75)])
        # 우회전 출구가 있는 교차로의 right 전용 차로는 건너뛴다: e397470298 정방향 (4차로 f3 left|through|right, 닿는 노드의 차수 4)
        cross = E["e397470298_0_0"]
        self.assertIn(-1, rs.turn_exit_sides(nw, cross, True))
        self.assertEqual(rs.keep_lane_index(nw, cross, True), 1)
        self.assertAlmostEqual(rs.keep_lane_offset(nw, cross, True), 5.25)     # 경계 가정의 둘째 차로 5.25, 한가운데 가정 1.75 → 바깥쪽
        # e384964552 역방향 (b4 left|||right) 이 닿는 249535474 에는 나가는 우회전 길이 없다(램프는 들어오는 일방통행) — 오른쪽 차로를 지킨다
        colo = E["e384964552_0_0"]
        self.assertNotIn(-1, rs.turn_exit_sides(nw, colo, False))
        self.assertEqual(rs.keep_lane_index(nw, colo, False), 0)
        self.assertAlmostEqual(rs.keep_lane_offset(nw, colo, True), 8.75)       # f2: 경계 가정 5.25, 한가운데 가정 8.75
        self.assertAlmostEqual(rs.keep_lane_offset(nw, colo, False), 8.75)      # b4 의 넷째: 경계 가정 12.25 → 차도 안으로 8.75, 한가운데 가정 8.75
        # 지키는 차로의 자리가 WD-050 의 식(폭/2 − 차로 반 개)보다 안쪽인 곳 = 충돌면의 약속이 줄어든 곳. WD-080(넓힘) 전에는 없었다.
        # 지금은 우회전 전용 차로가 따로 있는 5차로 길 다섯 방향이다(7.0 → 5.25 m): 그 차로로 우회전하지 않고 곧장 건너면 길 밖의 땅으로 나간다.
        changed = [(e.id, fwd) for e in E.values() for fwd in (True, False) if not (e.oneway and not fwd)
                   and abs(rs.keep_lane_offset(nw, e, fwd) - rs.rightmost_lane_offset(e)) > 1e-9]
        changed.sort()
        self.assertEqual(changed, self.TURN_LANE_NOT_KEPT)
        # 그 다섯 방향을 뺀 모든 직진은 태그를 보지 않는 가장 오른쪽 차로로 가도 면 위에 남는다 (생성기의 정의를 쓰지 않는 검사 — CONSULT-050 재심 F)
        saved = rs.keep_lane_offset
        try:
            rs.keep_lane_offset = lambda nw_, e, fwd: rs.rightmost_lane_offset(e)
            off = rs.check_lane_keep(rs.Surface(self.doc), nw)["off"]
        finally:
            rs.keep_lane_offset = saved
        self.assertEqual(sorted(o["edge_in"] for o in off), [e for e, _ in self.TURN_LANE_NOT_KEPT])
        # 건너뛴 곳은 모두 그 회전의 출구가 있는 교차로다 (지금 10개 방향)
        skipped = [(e.id, fwd) for e in E.values() for fwd in (True, False) if not (e.oneway and not fwd) and rs.keep_lane_index(nw, e, fwd) > 0]
        for eid, fwd in skipped:
            self.assertTrue(rs.turn_exit_sides(nw, E[eid], fwd), eid)
            self.assertGreater(len(nw.inc[E[eid].b if fwd else E[eid].a]), 2, eid)
        self.assertEqual(len(skipped), 10)

    def test_lane_keep_check_uses_the_rightmost_lane_at_degree_two_nodes(self):
        # 검사의 출발 차로는 차수 2 노드에서 생성기의 정의와 무관한 식(폭/2 − 차로 반 개)이다 (CONSULT-050):
        # 생성기가 지키는 차로를 안쪽으로 바꿔 넓힘을 줄이면 이 검사가 잡는다
        nw = self.s.nw
        routes = rs.lane_keep_routes(nw)
        two = [rt for rt in routes if len(nw.inc[rt["node"]]) == 2]
        self.assertGreater(len(two), 40)
        for rt in two:
            self.assertAlmostEqual(rt["offset_m"], rs.rightmost_lane_offset(nw.edges[rt["edge_in"]]), places=3, msg=rt["node"])
        way = next(rt for rt in routes if (rt["node"], rt["edge_in"], rt["edge_out"]) == ("122906008", "e13463299_0_0", "e30603708_0_0"))
        self.assertAlmostEqual(way["offset_m"], 1.75)
        # 실제로 잡는가: 지키는 차로에서 회전 전용 차로를 무조건 빼던 첫 구현으로 면을 만들면 그 이음이 면 밖으로 나온다
        saved = rs.keep_lane_index
        try:
            rs.keep_lane_index = lambda nw_, e, fwd: next((len(t) - 1 - i for t in [rs.lane_layout(e, fwd)[2]] for i in range(len(t) - 1, -1, -1)
                                                           if rs.lane_allows_through(t[i])), 0)
            nw1 = rs.Network()
            doc1 = rs.build_network(rs.Analysis(nw1))
            self.assertFalse([t for t in doc1["width_tapers"]["applied"] if t["from_edge"] == "e13463299_0_0"])
        finally:
            rs.keep_lane_index = saved
        off = {(o["node"], o["edge_in"], o["edge_out"]) for o in rs.check_lane_keep(rs.Surface(doc1), nw1)["off"]}
        self.assertIn(("122906008", "e13463299_0_0", "e30603708_0_0"), off)

    def test_lane_table_exported(self):
        # 경로 목록의 lane_table: (엣지, 방향) 전부의 놓는 차로·지키는 차로 — 게임 시험이 RoadLaneModel 과 전부 대조한다
        table = rs.lane_table(self.s.nw)
        self.assertEqual(len(table), 348)
        self.assertEqual(len({(r["edge"], r["forward"]) for r in table}), 348)
        with open(esr.OUT, encoding="utf-8") as f:
            self.assertEqual(json.load(f)["lane_table"], [dict(r) for r in table])
        for r in table:
            self.assertLessEqual(r["default_m"], r["keep_m"] + 1e-9, r["edge"])

    def test_lanes_inherited_by_untagged_short_edges(self):
        # 차로 수 물려받기 (WD-054): lanes 태그가 없는 짧은 조각이 같은 이름의 태그 있는 이웃 사이에 있으면 그 차로 수를 쓴다.
        # 그래프 파일은 바꾸지 않고(SHA 는 test_network_unchanged 가 본다) 주행면 파일의 lane_model.overrides 에 적는다
        nw = self.s.nw
        self.assertEqual([dict(o) for o in nw.lane_overrides], [{
            "edge": "e168953783_0_0", "lanes": 5, "width_m": 17.5, "lanes_forward": 3, "lanes_backward": 2,
            "from_edge": "e197409446_0_0", "was_lanes": 2, "was_width_m": 7.0}])
        self.assertEqual(self.doc["lane_model"], {"lane_width_m": 3.5, "overrides": [dict(o) for o in nw.lane_overrides]})
        raw = {e["id"]: e for e in nw.doc["edges"]}
        for o in nw.lane_overrides:
            e, src = nw.edges[o["edge"]], raw[o["edge"]]
            self.assertEqual(src["lanes_source"], "estimate:highway")
            self.assertLess(src["length_m"], rs.P["lane_inherit_max_m"])
            self.assertEqual((e.lanes, e.width, e.half), (o["lanes"], o["width_m"], o["width_m"] * 0.5 + rs.P["shoulder_m"]))
            self.assertGreater(o["lanes"], o["was_lanes"], "물려받기는 줄이지 않는다")
            self.assertEqual(raw[o["from_edge"]]["name"], src["name"])
            self.assertEqual(raw[o["from_edge"]]["lanes_source"], "osm:lanes")
        # 그 밖의 엣지는 그래프의 값 그대로
        for e in nw.edges.values():
            if e.id not in {o["edge"] for o in nw.lane_overrides}:
                self.assertEqual((e.lanes, e.width), (raw[e.id]["lanes"], raw[e.id]["width_m"]), e.id)
        # 형태 파일에도 같은 항목이 있다 (런타임이 형태 표본을 읽을 때도 같은 차로 수를 쓴다)
        for name, _, doc, _ in self.s.built:
            self.assertEqual(doc["lane_model"], self.doc["lane_model"], name)

    def test_lane_keep_check_catches_the_width_steps(self):
        # 검사가 결함을 실제로 잡는가: 차로 이음을 끄고 만든 면(폭이 계단으로 바뀐다)에서는 UE 실측(WD-047)의 낙하 지점이 모두 나온다
        nw0 = rs.Network()
        nw0.taper_candidates = []
        doc0 = rs.build_network(rs.Analysis(nw0))
        self.assertEqual(doc0["width_tapers"]["applied"], [])
        lk = rs.check_lane_keep(rs.Surface(doc0), nw0)
        off = {(o["node"], o["edge_in"], o["edge_out"]) for o in lk["off"]}
        for want in UE_LANE_KEEP_FALLS:
            self.assertIn(want, off)
        self.assertEqual(lk["routes_off"], LANE_KEEP_OFF_WITHOUT_RULE)
        fails, _ = rs.verdict({**self.s.results["network"], "lane_keep": lk})
        self.assertTrue(any("바깥 차로" in f for f in fails), fails)
        # 반대로, 폭이 같은 길의 직진은 잡히지 않는다 (여유 1.8 m)
        same = [rt for rt in rs.lane_keep_routes(nw0)
                if abs(nw0.edges[rt["edge_in"]].width - nw0.edges[rt["edge_out"]].width) < 1e-9 and rt["angle_deg"] >= 175.0]
        self.assertGreater(len(same), 50)

    def test_new_roads_twist_gently(self):
        """새 길의 전이 (WD-080 수정 1차): 가로 기울기가 1 m 마다 0.125% 넘게 바뀌지 않는다. 고치기 전에는 e406467536 이 0.134% 였고
        UE 에서 법선 속도 18.9~20.2 cm/s 가 나왔다(목표 17.4). 옛 길에는 새 규칙이 하나도 닿지 않는다."""
        nw, an = Shared.nw, Shared.an
        new = {e.id for e in nw.edges.values() if e.even}
        self.assertEqual(len(new), 58)
        self.assertEqual({n: round(d * 1000) for n, d in nw.leveled.items()}, {"123138343": -24, "123680670": -35})
        self.assertEqual({c: (v[0].id, v[1].id) for c, v in an.carry.items()}, {
            "4002816358": ("e384317314_0_0", "e397487932_0_0"), "4085338818": ("e406467535_0_0", "e1165372380_0_0"),
            "4085338821": ("e406467527_0_0", "e406467551_0_0"), "4085338822": ("e406467541_0_0", "e406467551_0_0"),
            "4085338823": ("e406467544_0_0", "e406467528_0_0")})
        touched = [e.id for n in nw.leveled for e, _ in nw.inc[n]] + [e.id for v in an.carry.values() for e in v[:2]]
        self.assertLessEqual(set(touched), new)
        v = self.doc["vertices_mm"]
        rates = {}
        for r in self.doc["regions"]:
            if r["kind"] != "transition" or r["edge"] not in new:
                continue
            tilt = [(v[3 * a + 2] - v[3 * b + 2]) / math.hypot(v[3 * a] - v[3 * b], v[3 * a + 1] - v[3 * b + 1]) for a, b in zip(r["left"], r["right"])]
            st = r["stations_mm"]
            rates[r["edge"]] = max([rates.get(r["edge"], 0.0)] + [abs(t1 - t0) / (s1 - s0) * 1e5 for t0, t1, s0, s1 in zip(tilt, tilt[1:], st, st[1:])])
        self.assertGreater(len(rates), 30)
        # 두 교차로 사이가 12 m 뿐인 한 곳은 늘일 자리가 없다 (UE 실측 16.3 cm/s — 목표 안)
        self.assertLess(rates.pop("e1073985590_0_0"), 0.225)
        self.assertLess(max(rates.values()), 0.125, max(rates, key=rates.get))

    def test_leveling_has_a_limit(self):
        """노드를 상한보다 많이 옮겨야 하면 만들지 않는다 (CONSULT-078 재심 P3-A: DEM 검사는 옮긴 양을 보지 못한다)."""
        self.assertEqual(rs.EVEN_NODE_MAX_M, 0.05)
        saved = rs.EVEN_NODE_MAX_M
        try:
            rs.EVEN_NODE_MAX_M = 0.03      # 지금 가장 많이 옮기는 곳은 35 mm
            with self.assertRaisesRegex(rs.SurfaceError, "123680670"):
                rs.Network()
        finally:
            rs.EVEN_NODE_MAX_M = saved

    def test_generation_ignores_legacy_role(self):
        # 통과 도로·가중은 도로 등급·폭·각도로 정한다. legacy_role 을 모두 지운 그래프에서도 같은 삼각망이 나와야 한다
        tmp = tempfile.mkdtemp(prefix="wd045_")
        try:
            raw = json.loads(json.dumps(self.s.nw.doc))
            for e in raw["edges"]:
                e["legacy_role"] = "cross"
            path = os.path.join(tmp, "network.json")
            with open(path, "w", encoding="utf-8") as f:
                json.dump(raw, f)
            nw2 = rs.Network(path)
            doc2 = rs.build_network(rs.Analysis(nw2))
            for key in ("vertices_mm", "triangles", "triangle_region", "regions", "junction_groups", "boundary_edges"):
                self.assertEqual(doc2[key], self.doc[key], key + " 가 legacy_role 에 따라 달라진다")
        finally:
            shutil.rmtree(tmp, ignore_errors=True)

    def test_every_cluster_also_passes_alone(self):
        # 군집을 하나씩 국소 형태로 만들어도(자른 끝이 생긴다) 모두 기준을 통과한다 — WD-044 의 전체 훑기에서 5개가 실패했다
        rows = scan_report.collect(self.s.nw, self.s.an)
        self.assertEqual(len(rows), NETWORK_COUNTS["junction_groups"])
        failed = [(c, fails) for c, kind, n, tris, fails, below, res in rows if fails]
        self.assertEqual(failed, [])


class CheckerSelfTest(unittest.TestCase):
    """검사기가 결함을 실제로 잡는지 (통과만 하는 검사가 아닌지)."""

    @classmethod
    def setUpClass(cls):
        cls.s = Shared.load()
        cls.doc = next(doc for name, _, doc, _ in cls.s.built if name.startswith("case2"))

    def mutated(self):
        return copy.deepcopy(self.doc)

    def test_missing_triangle_is_a_hole(self):
        doc = self.mutated()
        # 교차로 내부에서 가장 큰 삼각형 하나를 뺀다
        r0 = doc["regions"][0]
        v, t = doc["vertices_mm"], doc["triangles"]

        def area(k):
            a, b, c = (t[k * 3 + j] for j in range(3))
            return abs((v[b * 3] - v[a * 3]) * (v[c * 3 + 1] - v[a * 3 + 1]) - (v[b * 3 + 1] - v[a * 3 + 1]) * (v[c * 3] - v[a * 3]))
        k = max(range(r0["tri_first"], r0["tri_first"] + r0["tri_count"]), key=area)
        del doc["triangles"][k * 3:k * 3 + 3]
        del doc["triangle_region"][k]
        sf = rs.Surface(doc)
        self.assertGreater(rs.check_coverage(sf, self.s.nw)["holes"], 0)
        self.assertGreater(rs.check_topology(sf)["boundary_list_mismatch"], 0)

    def test_duplicated_shifted_triangle_is_an_overlap(self):
        doc = self.mutated()
        nv = doc["vertex_count"]
        a, b, c = doc["triangles"][:3]
        for i in (a, b, c):
            x, y, z = doc["vertices_mm"][i * 3:i * 3 + 3]
            doc["vertices_mm"] += [x + 300, y + 300, z + 50]
        doc["triangles"] += [nv, nv + 1, nv + 2]
        doc["triangle_region"].append(doc["triangle_region"][0])
        sf = rs.Surface(doc)
        self.assertGreater(rs.check_overlap(sf)["overlap_area_m2"], 0.01)
        self.assertGreater(rs.check_double_cover(sf, self.s.nw), 0)

    def test_unshared_vertex_is_a_t_junction(self):
        doc = self.mutated()
        # 띠의 한 변 가운데에 정점을 하나 놓는다 (어느 삼각형도 쓰지 않는 정점이 변 위에 있음 = T 접합 조건)
        r = next(r for r in doc["regions"] if r["kind"] == "transition")
        i, j = r["left"][0], r["left"][1]
        vi, vj = doc["vertices_mm"][i * 3:i * 3 + 3], doc["vertices_mm"][j * 3:j * 3 + 3]
        doc["vertices_mm"] += [(vi[0] + vj[0]) // 2, (vi[1] + vj[1]) // 2, (vi[2] + vj[2]) // 2]
        self.assertGreater(rs.check_topology(rs.Surface(doc))["t_junctions"], 0)

    def test_raised_vertex_breaks_smoothness(self):
        doc = self.mutated()
        r = next(r for r in doc["regions"] if r["kind"] == "transition")
        for side in ("left", "right"):
            doc["vertices_mm"][r[side][len(r[side]) // 2] * 3 + 2] += 150  # 단면 하나를 15 cm 든다
        res = rs.check_all(doc, self.s.nw)
        fails, _ = rs.verdict(res)
        self.assertTrue(any("법선" in f or "바퀴선" in f for f in fails), fails)

    def test_flipped_triangle_is_detected(self):
        doc = self.mutated()
        doc["triangles"][0], doc["triangles"][1] = doc["triangles"][1], doc["triangles"][0]
        self.assertGreater(rs.check_topology(rs.Surface(doc))["degenerate_or_flipped"], 0)


class V1ComparisonTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.s = Shared.load()
        cls.res = cmp_v1.measure(cls.s.nw, cls.s.built, cls.s.network)

    def test_centerline_heights_already_differ(self):
        # 자문 1.1 을 직접 잰 값: v1 과 그래프의 Ocean Ave 중심선 높이는 이미 완전히 같지 않다
        a = self.res["A_centerline_samples"]
        self.assertEqual((a["v1_main_roads"], a["graph_main_edges"], a["v1_centerline_samples"]), (35, 42, 442))
        self.assertEqual((a["not_found_in_graph"], a["width_mismatch"], a["height_mismatch"]), (0, 0, 6))
        self.assertEqual(a["max_height_diff_mm"], 13.0)

    def test_new_surface_against_v1(self):
        allc = self.res["C_new_surface_cases"]["all_cases"]
        net = self.res["D_network_surface"]["by_kind"]
        self.assertGreater(allc["strip"]["height"]["n"], 500)
        self.assertGreater(self.res["D_network_surface"]["ocean_ave_covered_m"], 3300.0, "전체 면이 v1 의 Ocean Ave 를 덮지 않는다")
        self.assertLessEqual(allc["strip"]["height"]["p95_mm"], V1_STRIP_P95_MM)
        self.assertLessEqual(net["strip"]["center"]["p95_mm"], V1_STRIP_P95_MM)
        for kind, limit in V1_RECORDED_MAX_MM["cases"].items():
            self.assertLessEqual(allc[kind]["height"]["max_mm"], limit, kind + ": 형태의 v1 과의 높이 차가 기록보다 커졌다")
        for kind, limit in V1_RECORDED_MAX_MM["network"].items():
            worst = max(net[kind][lab]["max_mm"] for lab in ("center", "wheel", "edge_inside"))
            self.assertLessEqual(worst, limit, kind + ": 전체 면의 v1 과의 높이 차가 기록보다 커졌다")
        # 통과 도로의 중심선은 그래프(DEM)를 따르므로, Ocean Ave 중심선에서는 전이·교차로 내부도 대부분 v1 과 몇 mm 안이다
        for kind in ("transition", "junction"):
            self.assertLessEqual(net[kind]["center"]["p50_mm"], V1_CENTER_P50_MM, kind)
        # 가장자리 위치: 절반 넘게 1 mm 안. 최대는 차로 반 개(1.75 m) — 폭 전환 구간(좁은 엣지를 넓혀 맞춘 곳)과,
        # v1 이 띠 끝을 1 m 겹쳐 넓은 쪽이 1 m 더 나가 있는 이음점 앞뒤(EndOverlapM).
        for kind in ("strip", "transition"):
            self.assertLessEqual(net[kind]["edge"]["p50_mm"], V1_EDGE_POSITION_P50_MM, kind)
            self.assertLessEqual(net[kind]["edge"]["max_mm"], V1_EDGE_POSITION_MAX_MM, kind)


def summary_line(res):
    fails, below = rs.verdict(res)
    qs, sl, wh, dem = res["quality"], res["slopes"], res["wheels"], res["dem"]
    line1 = "%s%s" % ("통과" if not fails else "실패 — " + "; ".join(fails), ("  (목표 미달: " + "; ".join(below) + ")") if below else "")
    line2 = ("삼각형 %d (띠 %d·전이 %d·교차로 %d), 최소 내각 %.2f°, 법선 변화 %.2f° (띠 자체 %.2f°), 경사 띠 %.1f%%·전이 %.1f%%·교차로 %.1f%%, "
             "횡단 전이 %.1f%%·교차로 %.1f%%, 오버슈트 %.0f mm, 바퀴선 5 cm 높이 차 %.1f mm·경사 변화 %.1f%%p (진입부 %d, 경로 %d, 제외 %s), "
             "통과 도로 DEM 편차 최대 %s mm · 교차 도로 쪽 95%% %s mm·최대 %s mm"
             % (qs["triangles"], qs["triangles_strip"], qs["triangles_transition"], qs["triangles_junction"], qs["min_angle_deg"],
                qs["max_normal_change_deg"], qs["max_normal_change_strip_inherited_deg"], sl["max_grade_strip"] * 100,
                sl["max_grade_transition"] * 100, sl["max_grade_junction"] * 100, sl["max_cross_slope_transition"] * 100,
                sl["max_cross_slope_junction"] * 100, sl["max_overshoot_m"] * 1000, wh["max_step_mm_per_5cm"], wh["max_grade_change_per_1m"] * 100,
                wh["ports"], wh["paths"], json.dumps(dict(wh["pairs_skipped"])), dem["through_core"].get("max_mm", "-"),
                (dem["cross_core"] if dem["cross_core"]["n"] else dem["no_through_core"]).get("p95_mm", "-"),
                (dem["cross_core"] if dem["cross_core"]["n"] else dem["no_through_core"]).get("max_mm", "-")))
    return line1, line2


def report():
    s = Shared.load()
    print("── 전체 주행면 (기준: road_surface.LIMITS)")
    doc, res = s.network, s.results["network"]
    l1, l2 = summary_line(res)
    print("  %s: %s" % (doc["coverage"]["title"], l1))
    print("     " + l2)
    print("     크기: %s" % json.dumps(brs.surface_summary(doc, rs.dumps(doc)), ensure_ascii=False))
    print("     엣지 중심선 전 구간 바퀴선: %s" % json.dumps(res["wheels"]["edge_lines"], ensure_ascii=False))
    print("     DEM 편차: %s" % json.dumps(res["dem"], ensure_ascii=False))
    print("     최악 위치: %s · %s" % (json.dumps(res["worst_at"], ensure_ascii=False), json.dumps(res["slopes"]["worst_at"], ensure_ascii=False)))
    print("     바퀴 경로에서 뺀 쌍: %s" % json.dumps(res["wheels"]["skipped_pairs"], ensure_ascii=False))
    lk = res["lane_keep"]
    wt = doc["width_tapers"]
    print("     차로 유지(WD-050): 직진 %d개, 표본 %d, 면 밖으로 나가는 직진 %d개 · 차로 이음으로 넓힌 조각 %d개(엣지 %d개, 반폭 최대 +%.2f m), 쐐기 %d개, 넓히지 못한 곳 %d"
          % (lk["routes"], lk["samples"], lk["routes_off"], len(wt["applied"]), len({t["edge"] for t in wt["applied"]}),
             max([t["max_extra_half_m"] for t in wt["applied"]] or [0.0]), len(wt["fills"]), len(wt["skipped"])))
    conn = rc.check_connectivity(doc, s.nw)
    print("     연결: 성분 %d개, 고립된 조각 %s" % (conn["components"], conn["isolated"] or "없음"))
    for lp in conn["loops"]:
        print("     고리 %s (%.0f m): %s, 표본 %d, 누락 %d" % (" → ".join(lp["names"]), lp["length_m"], "이어짐" if lp["ok"] else "끊김", lp.get("samples", 0), lp.get("misses", -1)))
    print("── 형태별 기하 검증")
    for name, title, doc, err in s.built:
        if doc is None:
            print("  %s: 생성 실패 — %s" % (name, err))
            continue
        l1, l2 = summary_line(s.results[name])
        print("  %s: %s" % (title, l1))
        print("     " + l2)
    res = cmp_v1.measure(s.nw, s.built, s.network)
    print("── v1 대비 (Ocean Ave)")
    print("  중심선 표본: %s" % json.dumps(res["A_centerline_samples"], ensure_ascii=False))
    print("  띠만 깔았을 때(전 구간): 중심 %s, 가장자리 위치 %s" % (res["B_plain_strip_baseline"]["height_center"], res["B_plain_strip_baseline"]["edge_position"]))
    print("  새 주행면(여섯 형태가 덮는 구간): %s" % json.dumps(res["C_new_surface_cases"]["all_cases"], ensure_ascii=False))
    print("  새 주행면(전체, Ocean Ave %.0f m): %s" % (res["D_network_surface"]["ocean_ave_covered_m"], json.dumps(res["D_network_surface"]["by_kind"], ensure_ascii=False)))
    print("  전체에서 가장 큰 차: %s" % json.dumps(res["D_network_surface"]["worst_height_mm"], ensure_ascii=False))


if __name__ == "__main__":
    report()
    unittest.main(verbosity=2 if "-v" in sys.argv else 1)
