#!/usr/bin/env python3
"""
도로망 그래프(santa_monica_network.json) 검증 (WD-031). 표준 라이브러리만 쓴다. 네트워크 요청 없음.

  python3 -I Scripts/Data/test_road_network.py        # 시험 + 수치 보고
  python3 -I Scripts/Data/test_road_network.py -v

확인하는 것: 형식·출처, 다시 만들면 같은 바이트인지, 노드·엣지 참조, 노드에서 만나는 엣지 높이 차,
영길이·중복 구간, 좌표·높이 범위, 요약 수치 재계산, 연결성, 기존 한 길 도구(build_roads.py)가 여전히 같은 파일을 만드는지.
"""
import json
import math
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # 저장소에 __pycache__ 를 남기지 않는다
import build_road_network as net  # noqa: E402  (import 하면서 소켓 연결을 막는다)
import build_roads as br  # noqa: E402

NODE_HEIGHT_TOL_M = 1e-3
COORD_TOL_DEG = 1e-7


def load():
    with open(net.OUT, encoding="utf-8") as f:
        return json.load(f)


class RoadNetworkTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.doc = load()
        cls.nodes = {n["id"]: n for n in cls.doc["nodes"]}
        cls.edges = cls.doc["edges"]

    def test_format_and_attribution(self):
        self.assertEqual(self.doc["format"], net.FORMAT)
        self.assertTrue(any("OpenStreetMap" in a and "ODbL" in a for a in self.doc["attribution"]))
        self.assertTrue(any("USGS" in a or "Geological Survey" in a for a in self.doc["attribution"]))

    def test_sources_match_cached_inputs(self):
        self.assertEqual(self.doc["sources"]["osm"]["sha256"], net.sha256(br.RAW))
        self.assertEqual(self.doc["sources"]["elevation"]["sha256"], net.sha256(br.ELEV_CACHE))

    def test_rebuild_is_identical(self):
        with open(net.OUT, encoding="utf-8") as f:
            self.assertEqual(f.read(), net.dumps(net.build(verbose=False)), "다시 만든 결과가 커밋된 파일과 다르다")

    def test_no_missing_elevation(self):
        self.assertEqual(self.doc["summary"]["missing_elevation_points"], 0)
        self.assertEqual(self.doc["summary"]["excluded_edges"], [])

    def test_edge_endpoints_reference_nodes(self):
        for e in self.edges:
            for end, p in ((e["from"], e["points"][0]), (e["to"], e["points"][-1])):
                self.assertIn(end, self.nodes, e["id"])
                n = self.nodes[end]
                self.assertLessEqual(abs(n["lon"] - p[0]), COORD_TOL_DEG, e["id"])
                self.assertLessEqual(abs(n["lat"] - p[1]), COORD_TOL_DEG, e["id"])

    def test_heights_match_at_nodes(self):
        # 노드에서 만나는 엣지들의 중심선 끝 높이 차 (정표고·타원체고 모두)
        worst = 0.0
        for e in self.edges:
            for end, p in ((e["from"], e["points"][0]), (e["to"], e["points"][-1])):
                n = self.nodes[end]
                worst = max(worst, abs(n["height_m"] - p[2]), abs(n["ellipsoid_height_m"] - p[3]))
        self.assertLessEqual(worst, NODE_HEIGHT_TOL_M)

    def test_node_degree_matches_edges(self):
        deg = {k: 0 for k in self.nodes}
        for e in self.edges:
            deg[e["from"]] += 1
            deg[e["to"]] += 1
        for k, n in self.nodes.items():
            self.assertEqual(n["degree"], deg[k], k)
            self.assertGreater(deg[k], 0, "엣지 없는 노드 " + k)

    def test_no_zero_length_or_duplicate_points(self):
        for e in self.edges:
            self.assertGreaterEqual(len(e["points"]), 2, e["id"])
            self.assertGreaterEqual(e["length_m"], net.MIN_EDGE_M, e["id"])
            for p, q in zip(e["points"], e["points"][1:]):
                self.assertGreater(br.dist_m(p, q), 0.01, "연속 중복 점 " + e["id"])
            self.assertAlmostEqual(e["length_m"], sum(br.dist_m(p, q) for p, q in zip(e["points"], e["points"][1:])), delta=0.05)

    def test_no_duplicate_edges(self):
        seen = {}
        for e in self.edges:
            key = (e["osm_way_id"], frozenset((e["from"], e["to"])))
            if key in seen:
                self.assertGreater(abs(seen[key]["length_m"] - e["length_m"]), 1.0, "중복 엣지 %s %s" % (seen[key]["id"], e["id"]))
            seen[key] = e
        self.assertEqual(len({e["id"] for e in self.edges}), len(self.edges), "엣지 id 중복")

    def test_coordinates_in_range(self):
        d = net.load_json(br.RAW)
        lats = [g["lat"] for el in d["elements"] for g in el["geometry"]]
        lons = [g["lon"] for el in d["elements"] for g in el["geometry"]]
        for e in self.edges:
            for p in e["points"]:
                self.assertTrue(min(lons) - 1e-6 <= p[0] <= max(lons) + 1e-6, e["id"])
                self.assertTrue(min(lats) - 1e-6 <= p[1] <= max(lats) + 1e-6, e["id"])
                self.assertTrue(-10.0 <= p[2] <= 200.0, e["id"])  # 산타모니카 해안 지반고로 그럴듯한 범위
                self.assertAlmostEqual(p[3] - p[2], net.br.GEOID_HEIGHT_M, delta=0.002)

    def test_attributes(self):
        for e in self.edges:
            self.assertGreater(e["width_m"], 0.0, e["id"])
            self.assertGreaterEqual(e["lanes"], 1, e["id"])
            self.assertTrue(e["name"], e["id"])
            if e["maxspeed_kph"] is not None:
                self.assertTrue(15.0 <= e["maxspeed_kph"] <= 130.0, e["id"])
            if e["oneway"]:
                self.assertEqual(e["lanes_backward"], 0, e["id"])

    def test_summary_recomputes(self):
        s = net.summarize(self.doc["nodes"], self.edges)
        for k, v in s.items():
            self.assertEqual(self.doc["summary"][k], v, k)
        self.assertAlmostEqual(s["total_length_m"], sum(e["length_m"] for e in self.edges), delta=0.1)

    def test_connected(self):
        # 이 범위(캐시)에서는 고립 조각이 없어야 한다. 범위를 넓혀 깨지면 의도한 것인지 확인할 것.
        comps = net.components([n["id"] for n in self.doc["nodes"]], self.edges)
        self.assertEqual(len(comps), 1, "고립 조각 %d개: %s" % (len(comps) - 1, sorted(comps, key=len)[:-1]))

    def test_legacy_builder_unchanged(self):
        # 한 길 전용 도구(build_roads.py)가 임시 폴더에서 커밋된 ocean_ave_roads.json 과 같은 바이트를 만드는지.
        # 고도 캐시를 임시 사본으로 바꿔 원본 캐시를 다시 쓰지 않게 하고, 소켓은 이미 막혀 있다.
        tmp = tempfile.mkdtemp(prefix="wd031-")
        saved = (br.OUT, br.ELEV_CACHE)
        try:
            br.ELEV_CACHE = os.path.join(tmp, "cache.json")
            shutil.copyfile(saved[1], br.ELEV_CACHE)
            br.OUT = os.path.join(tmp, "ocean_ave_roads.json")
            import contextlib
            import io
            import warnings
            with contextlib.redirect_stdout(io.StringIO()), warnings.catch_warnings():
                warnings.simplefilter("ignore", ResourceWarning)  # build_roads.py 는 파일을 with 없이 연다 (기존 코드, 고치지 않음)
                br.build()
            self.assertEqual(net.sha256(br.OUT), net.sha256(saved[0]))
        finally:
            br.OUT, br.ELEV_CACHE = saved
            shutil.rmtree(tmp, ignore_errors=True)


def report(doc):
    s = doc["summary"]
    nodes = doc["nodes"]
    junctions = [n for n in nodes if n["kind"] == "junction"]
    steps = sorted(n["overlap_step_m"] for n in junctions)
    angles = sorted(n["min_angle_deg"] for n in junctions if n["min_angle_deg"] is not None)
    print("── 도로망 수치 (santa_monica_network.json)")
    print("노드 %d %s, 엣지 %d, 총 길이 %.1f m, 일방통행 엣지 %d"
          % (s["node_count"], s["node_kinds"], s["edge_count"], s["total_length_m"], s["oneway_edges"]))
    print("연결 요소(방향 무시) %d → 고립 조각 %d, 방향 고려 강연결 요소 %d (최대 %d/%d 노드)"
          % (s["components_undirected"], s["components_undirected"] - 1, s["strong_components_directed"],
             s["largest_strong_component_nodes"], s["node_count"]))
    print("노드 중심선 높이 차 최대 0 (노드 높이를 엣지 끝에 그대로 씀)")
    if steps:
        print("교차 노드 %d곳의 겹침 턱 추정: 중앙값 %.3f m, 최대 %.3f m, 0.1 m 초과 %d곳, 0.2 m 초과 %d곳"
              % (len(steps), steps[len(steps) // 2], steps[-1], sum(x > 0.1 for x in steps), sum(x > 0.2 for x in steps)))
        print("교차 노드 최소 교차각: %s° (45° 미만 %d곳)" % (angles[:4], sum(a < 45 for a in angles)))
    print("DEM 의심(경사 > %.0f%%) 엣지 %d, 제한속도 없음 %d, 범위 %s, 정표고 %s"
          % (net.SUSPECT_GRADE * 100, s["suspect_dem_edges"], s["maxspeed_missing_edges"], s["bbox"], s["height_range_m"]))


if __name__ == "__main__":
    report(load())
    unittest.main(verbosity=2 if "-v" in sys.argv else 1)
