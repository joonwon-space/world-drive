#!/usr/bin/env python3
"""땅 생성기 검증 (WD-078). 네트워크를 쓰지 않는다. 약 50초.   python3 -I Scripts/Data/test_ground.py"""
import copy
import json
import os
import random
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_ground as bg  # noqa: E402
import ground_mesh as gm  # noqa: E402


def square_with_road():
    """20 × 20 m 안에 4 × 12 m 의 길. 변이 길어서 둘레의 점들이 들로네만으로는 변을 지키지 않는다."""
    road = [(8000, 4000), (12000, 4000), (12000, 16000), (8000, 16000)]
    rim = [(x, y) for x in range(0, 20001, 2000) for y in range(0, 20001, 2000) if not (6000 < x < 14000 and 2000 < y < 18000)]
    return road + rim + [(7500, 10000), (12500, 9000)], [(0, 1), (1, 2), (2, 3), (3, 0)]


class Mesh(unittest.TestCase):
    def test_delaunay_is_empty_circle_and_fills_hull(self):
        rng = random.Random(3)
        pts = [(x, y) for x in (0, 50000) for y in (0, 50000)] + list({(rng.randrange(1, 50) * 1000, rng.randrange(1, 50) * 1000) for _ in range(500)})   # 격자라 한 원 위의 점이 많다
        d = gm.Delaunay(pts)
        area = 0
        for t, v in enumerate(d.tri):
            self.assertGreater(gm.orient(*(d.p[i] for i in v)), 0)
            for k in range(3):
                n = d.nb[t][k]
                if n >= 0:
                    other = d.tri[n][d.nb[n].index(t)]
                    self.assertLessEqual(gm.in_circle(*(d.p[i] for i in v), d.p[other]), 0)
            if min(v) >= 3:
                area += gm.orient(*(d.p[i] for i in v))
        self.assertEqual(area, 2 * 50000 ** 2)

    def test_road_is_left_empty(self):
        pts, seam = square_with_road()
        d = gm.Delaunay(pts)
        self.assertTrue(any(d.edge(a + 3, b + 3) is None for a, b in seam), "고정선을 넣을 일이 있는 시험이어야 한다")
        for a, b in seam:
            d.constrain(a, b)
        tris = d.outside(seam)
        self.assertEqual(sum(gm.orient(*(pts[i] for i in t)) for t in tris), 2 * (20000 * 20000 - 4000 * 12000))
        edges = {(t[k], t[(k + 1) % 3]) for t in tris for k in range(3)}
        for a, b in seam:
            self.assertIn((b, a), edges)
            self.assertNotIn((a, b), edges)

    def test_constraint_through_point_is_refused(self):
        d = gm.Delaunay([(0, 0), (10, 0), (20, 0), (10, 10), (10, -10)])
        with self.assertRaises(ValueError):
            d.constrain(0, 2)

    def test_relax_keeps_a_plane_and_respects_bounds(self):
        pts, seam = square_with_road()
        d = gm.Delaunay(pts)
        for a, b in seam:
            d.constrain(a, b)
        tris, xy = d.outside(seam), [(x / 1000, y / 1000) for x, y in pts]
        links = [[] for _ in pts]
        for (a, b), w in gm.stiffness(xy, tris).items():
            links[a].append((b, w))
            links[b].append((a, w))
        plane = [0.1 * x - 0.05 * y for x, y in xy]
        free = [i for i, p in enumerate(xy) if i > 3 and 0 < p[0] < 20 and 0 < p[1] < 20]
        z = [0.0 if i in free else h for i, h in enumerate(plane)]
        gm.relax(z, free, links, [], [-1e9] * len(z), [1e9] * len(z), tol=1e-9)
        for a, b in zip(z, plane):
            self.assertAlmostEqual(a, b, delta=0.005)     # 직각 격자의 대각선 무게 0 을 0.01 로 올려 두어(stiffness) mm 단위로 다르다
        # 자료 행이 한 점을 5 m 로 당겨도 상자가 1 m 에서 막는다
        i = free[0]
        hi = [1e9] * len(z)
        hi[i] = 1.0
        gm.relax(z, free, links, [(5.0, 1000.0, [(i, 1.0)])], [-1e9] * len(z), hi, tol=1e-9)
        self.assertEqual(z[i], 1.0)

    def test_line_walk_finds_the_extremes(self):
        xy = [(0.0, 0.0), (10.0, 0.0), (10.0, 10.0), (0.0, 10.0), (5.0, 5.0)]
        z = [0.0, 0.0, 0.0, 0.0, 7.0]       # 가운데가 뾰족하다
        tin = gm.Tin(xy, [(0, 1, 4), (1, 2, 4), (2, 3, 4), (3, 0, 4)])
        cuts = tin.along((0.0, 4.0), (10.0, 6.0))
        top = max(sum(w[k] * z[tin.tris[t][k]] for k in range(3)) for t, a, b in cuts for w in (a, b))
        self.assertAlmostEqual(top, 7.0)

    def test_nearest_segment(self):
        rng = random.Random(5)
        segs = [((rng.random() * 900, rng.random() * 900), (rng.random() * 900, rng.random() * 900)) for _ in range(40)]
        find = gm.Segments(segs)
        for _ in range(200):
            p = (rng.random() * 1400 - 200, rng.random() * 1400 - 200)
            self.assertAlmostEqual(find.nearest(p, 1e5)[0], min(bg.bb.seg_dist(p, *s)[0] for s in segs))
        self.assertIsNone(find.nearest((5000.0, 5000.0), 100.0))


class Downtown(unittest.TestCase):
    """커밋된 파일. 만들 때의 값이 아니라 파일에서 다시 잰다."""

    @classmethod
    def setUpClass(cls):
        with open(bg.OUT, encoding="utf-8", newline="") as f:
            cls.text = f.read()
        cls.doc = json.loads(cls.text)
        cls.inp = bg.Inputs()

    def test_passes(self):
        m = bg.measure(self.doc, self.inp)
        self.assertEqual(bg.failures(m), [])
        self.assertEqual(m["buildings"], 2739)
        self.assertLessEqual(m["file_outline_error_mm"], 1.0)
        # WD-075 의 실제 차량이 지나간 꺾임(13.2°)을 넘지 않는다
        self.assertEqual(m["seam_kink_deg"]["over_13.2"], 0)
        # 길에서 250 m 안에는 땅이 끝나지 않는다
        owned = {tuple(t["tile"]) for t in self.doc["tiles"]}
        for a, _ in self.inp.seam.segs:
            for dx in (-249, 0, 249):
                for dy in (-249, 0, 249):
                    self.assertIn((int((a[0] + dx) // 200), int((a[1] + dy) // 200)), owned)

    def test_broken_files_are_caught(self):
        def broken(change):
            doc = copy.deepcopy(self.doc)
            change(doc)
            return " ".join(bg.failures(bg.measure(doc, self.inp)))

        def step(doc):
            doc["vertices_mm"][2] += 1                       # 이음의 한 점을 1 mm

        def hole(doc):
            del doc["tiles"][40]["triangles"][:3]

        def pit(doc):
            for i in range(doc["seam_vertex_count"], doc["vertex_count"]):
                x, y = doc["vertices_mm"][3 * i], doc["vertices_mm"][3 * i + 1]
                if 300000 < x < 500000 and 600000 < y < 800000:
                    doc["vertices_mm"][3 * i + 2] -= 4000
            doc["tiles"].append({"tile": [99, 99], "triangles": self.doc["tiles"][40]["triangles"][:3]})     # 겹친 면
        self.assertIn("seam_height_mismatch = 1", broken(step))
        self.assertIn("open_edges_inside", broken(hole))
        both = broken(pit)
        self.assertIn("예외 목록에 없는 3 m 초과 건물", both)
        self.assertIn("edges_used_twice_same_way", both)

    def test_exceptions_are_explained(self):
        e = self.doc["exceptions"]
        self.assertEqual({x["id"] for x in e["rejected_ground"]}, {"r20416817", "w336889636", "w422268412", "w440292199", "w440292216"})
        self.assertLessEqual(len(e["over_limit"]), 8)
        for x in e["rejected_ground"] + e["over_limit"]:
            self.assertGreater(len(x["why"]), 20)

    def test_attribution(self):
        self.assertIn("OpenStreetMap", self.doc["attribution"][0])
        self.assertIn("U.S. Geological Survey", self.doc["attribution"][1])
        self.assertTrue(self.doc["license"].startswith("ODbL-1.0"))
        with open(os.path.join(os.path.dirname(bg.OUT), "README.md"), encoding="utf-8") as f:
            readme = f.read()
        self.assertIn("ODbL", readme)
        self.assertIn("USGS", readme)

    def test_committed_file_is_reproducible(self):
        text, _ = bg.generate()
        self.assertEqual(text, self.text)


if __name__ == "__main__":
    unittest.main()
