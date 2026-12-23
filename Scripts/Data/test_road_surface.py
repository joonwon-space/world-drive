#!/usr/bin/env python3
"""
도로망 주행면 국소 형태(Data/Roads/SurfaceCases/*.json) 검증 (WD-044). 표준 라이브러리만. 네트워크 요청 없음. 결정적.

  python3 -I Scripts/Data/test_road_surface.py        # 시험 + 형태별 수치 보고
  python3 -I Scripts/Data/test_road_surface.py -v

확인하는 것 (자문 CONSULT-039 8.1): 다시 만들면 같은 바이트, 기존 산출물 SHA-256 불변, 스키마·참조, 그리고 형태마다
구멍 없음 · XY 겹침 없음 · 정점 공유(T 접합 0, 같은 위치 다른 번호 0) · 퇴화·뒤집힘 0 · 최소 내각 · 법선 변화 ·
종·횡 경사 · 전이 오버슈트 · 바퀴 궤적의 단차와 경사 변화. 기준 수치는 road_surface.LIMITS (자문 8절).
검사기 자체도 시험한다(삼각형을 빼거나 겹치거나 정점을 들면 실패로 잡는지).
v1(Ocean Ave 띠)과의 높이·폭 차이도 재서 기록된 값과 대조한다 (compare_surface_v1.py).
"""
import copy
import json
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import road_surface as rs  # noqa: E402  (import 하면서 소켓 연결을 막는다)
import build_road_surface as brs  # noqa: E402
import compare_surface_v1 as cmp_v1  # noqa: E402
import test_road_network as trn  # noqa: E402

# 도로망 그래프(WD-042)의 SHA-256. 주행면 작업은 그래프를 바꾸지 않는다.
NETWORK_SHA256 = "fbd47acef0501fc264c982e018878915d686d29d48ddcb6725b4bca5e800e122"
# v1 과의 차이 — 회귀 감시용 상한 (mm). 일반 띠는 자문 7.2 의 기준(높이 5 mm)을 **넘는다**: 그래프와 v1 의 중심선 높이가
# 이미 최대 13 mm 다르고(자문 1.1), 표본점 사이에서 15.1 mm 까지 벌어진다. 전이·교차로 내부는 목표 20 mm 를 넘는다.
# 통과 기준이 아니라 "지금 이만큼 다르다" 의 기록이다. 줄이려면 설계 결정이 필요하다 (docs/ROAD_NETWORK_PLAN.md 8.6).
V1_RECORDED_MAX_MM = {"strip": 15.2, "transition": 86.0, "junction": 68.5}
V1_STRIP_P95_MM = 5.0        # 일반 띠 높이 차의 95% 는 5 mm 안 (자문 7.2 기준을 분포로 본 것)
V1_EDGE_POSITION_MM = 10.0   # 일반 띠·전이의 가장자리 위치 차 (자문 7.2) — 99% 분위로 본다 (이유는 시험 본문)


class Shared:
    nw = None
    an = None
    built = None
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
        return cls


class RoadSurfaceCasesTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.s = Shared.load()

    def docs(self):
        for name, title, doc, err in self.s.built:
            self.assertIsNotNone(doc, "%s 생성 실패: %s" % (name, err))
            yield name, doc

    def test_six_shapes_generated(self):
        names = [name for name, doc in self.docs()]
        self.assertEqual(len(names), len(brs.CASES))
        # 자문이 지목한 노드가 모두 들어 있다
        seeds = {n for _, _, ss in brs.CASES for n in ss}
        for nid in ("122563590", "122666334", "122922097", "249535474", "1963997420"):
            self.assertIn(nid, seeds)

    def test_regenerate_same_bytes(self):
        for name, doc in self.docs():
            path = os.path.join(rs.CASES_DIR, name + ".json")
            with open(path, encoding="utf-8") as f:
                self.assertEqual(f.read(), rs.dumps(doc), name + " 가 커밋된 파일과 다르다 (build_road_surface.py --cases)")
        again = brs.build_all(rs.Analysis(rs.Network()))
        for (name, _, doc, _), (_, _, doc2, _) in zip(self.s.built, again):
            self.assertEqual(rs.dumps(doc), rs.dumps(doc2), name + " 가 실행마다 다르다")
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
            self.assertEqual(sl["max_cross_slope_strip"], 0.0, name + ": 일반 띠는 횡단 경사 0")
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

    def test_verdict_passes(self):
        for name, doc in self.docs():
            fails, _ = rs.verdict(self.s.results[name])
            self.assertEqual(fails, [], name)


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
        k = doc["regions"][0]["tri_first"]  # 교차로 내부 삼각형 하나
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
        cls.res = cmp_v1.measure(cls.s.nw, cls.s.built)

    def test_centerline_heights_already_differ(self):
        # 자문 1.1 을 직접 잰 값: v1 과 그래프의 Ocean Ave 중심선 높이는 이미 완전히 같지 않다
        a = self.res["A_centerline_samples"]
        self.assertEqual((a["v1_main_roads"], a["graph_main_edges"], a["v1_centerline_samples"]), (35, 42, 442))
        self.assertEqual((a["not_found_in_graph"], a["width_mismatch"], a["height_mismatch"]), (0, 0, 6))
        self.assertEqual(a["max_height_diff_mm"], 13.0)

    def test_new_surface_against_v1(self):
        allc = self.res["C_new_surface_cases"]["all_cases"]
        self.assertGreater(allc["strip"]["height"]["n"], 500)
        self.assertLessEqual(allc["strip"]["height"]["p95_mm"], V1_STRIP_P95_MM)
        for kind, limit in V1_RECORDED_MAX_MM.items():
            self.assertLessEqual(allc[kind]["height"]["max_mm"], limit, kind + ": v1 과의 높이 차가 기록보다 커졌다")
        # 가장자리 위치: 99% 가 10 mm 안. 최대값은 폭이 바뀌는 이음점 앞뒤 1 m 에서 난다 — v1 은 띠 끝을 1 m 겹쳐
        # 넓은 쪽이 1 m 더 나가 있고(EndOverlapM), 새 면은 노드에서 폭이 바뀐다. 차로 반 개(1.75 m)까지가 그 차이다.
        for kind in ("strip", "transition"):
            self.assertLessEqual(allc[kind]["edge_position"]["p99_mm"], V1_EDGE_POSITION_MM, kind)
            self.assertLessEqual(allc[kind]["edge_position"]["max_mm"], 1760.0, kind)


def report():
    s = Shared.load()
    print("── 형태별 기하 검증 (기준: road_surface.LIMITS)")
    for name, title, doc, err in s.built:
        if doc is None:
            print("  %s: 생성 실패 — %s" % (name, err))
            continue
        res = s.results[name]
        fails, below = rs.verdict(res)
        qs, sl, wh = res["quality"], res["slopes"], res["wheels"]
        print("  %s: %s%s" % (title, "통과" if not fails else "실패 — " + "; ".join(fails), ("  (목표 미달: " + "; ".join(below) + ")") if below else ""))
        print("     삼각형 %d (띠 %d·전이 %d·교차로 %d), 최소 내각 %.2f°, 법선 변화 %.2f° (띠 자체 %.2f°), 경사 띠 %.1f%%·전이 %.1f%%·교차로 %.1f%%, "
              "횡단 전이 %.1f%%·교차로 %.1f%%, 바퀴선 단차 %.1f mm·경사 변화 %.1f%%p (경로 %d, 제외 %d)"
              % (qs["triangles"], qs["triangles_strip"], qs["triangles_transition"], qs["triangles_junction"], qs["min_angle_deg"],
                 qs["max_normal_change_deg"], qs["max_normal_change_strip_inherited_deg"], sl["max_grade_strip"] * 100,
                 sl["max_grade_transition"] * 100, sl["max_grade_junction"] * 100, sl["max_cross_slope_transition"] * 100,
                 sl["max_cross_slope_junction"] * 100, wh["max_step_mm_per_5cm"], wh["max_grade_change_per_1m"] * 100,
                 wh["paths"], wh["paths_skipped_sharp_turn"]))
    res = cmp_v1.measure(s.nw, s.built)
    print("── v1 대비 (Ocean Ave)")
    print("  중심선 표본: %s" % json.dumps(res["A_centerline_samples"], ensure_ascii=False))
    print("  띠만 깔았을 때(전 구간): 중심 %s, 가장자리 위치 %s" % (res["B_plain_strip_baseline"]["height_center"], res["B_plain_strip_baseline"]["edge_position"]))
    print("  새 주행면(여섯 형태가 덮는 구간): %s" % json.dumps(res["C_new_surface_cases"]["all_cases"], ensure_ascii=False))


if __name__ == "__main__":
    report()
    unittest.main(verbosity=2 if "-v" in sys.argv else 1)
