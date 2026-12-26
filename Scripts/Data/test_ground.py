#!/usr/bin/env python3
"""땅 생성기 검증 (WD-078). 네트워크를 쓰지 않는다. 약 50초.   python3 -I Scripts/Data/test_ground.py"""
import copy
import json
import math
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


class Lines(unittest.TestCase):
    def test_overlay_keeps_old_edges_and_never_overlaps(self):
        rng = random.Random(1)
        pts = [(x, y) for x in range(0, 100001, 10000) for y in range(0, 100001, 10000)]
        d = gm.Delaunay(pts)
        edges = {tuple(sorted((t[k] - 3, t[(k + 1) % 3] - 3))) for t in d.tri if min(t) >= 3 for k in range(3)}
        o = gm.Overlay(pts, sorted(edges), [])
        for _ in range(150):
            o.line(*[(rng.randrange(100001), rng.randrange(100001)) for _ in (0, 1)])
        self.assertEqual(o.dropped, 0)
        area = 0
        for t, v in enumerate(o.tri):
            a = gm.orient(*(o.p[i] for i in v))
            self.assertGreater(a, 0)
            area += a if min(v) >= 3 else 0
            for n in o.nb[t]:
                self.assertTrue(n < 0 or t in o.nb[n])
        self.assertEqual(area, 2 * 100000 ** 2)
        self.assertTrue(all(o.edge(a, b) for a, b in o.fixed))

    def test_overlay_keeps_a_line_whose_end_touches_a_wall(self):
        """끝점 하나가 주행면 가장자리에 1 mm 로 붙은 100 m 선을 통째로 버린 적이 있다 (CONSULT-076 뒤에 찾음)."""
        pts = [(0, 0), (100000, 0), (100000, 100000), (0, 100000)]
        o = gm.Overlay(pts, [(0, 1), (1, 2), (2, 3), (3, 0)], [(0, 1)])
        o.line((50000, 1), (50000, 90000))
        self.assertLess(sum(math.dist(a, b) for a, b in o.lost), 400)
        self.assertEqual(o.dropped, len(o.lost))
        self.assertIn((50000, 90000), o.p)

    def test_overlay_does_not_split_walls(self):
        pts = [(0, 0), (10000, 0), (10000, 10000), (0, 10000)]
        o = gm.Overlay(pts, [(0, 1), (1, 2), (2, 3), (3, 0), (0, 2)], [(0, 2)])
        o.line((1000, 5000), (9000, 5000))
        self.assertEqual(o.dropped, 1)
        self.assertIsNotNone(o.edge(3, 5))

    def test_sea_area(self):
        owned = {(0, 0), (1, 0), (0, 1), (1, 1)}
        line = [(0, 500), (700, 600), (1200, 0)]            # 칸들의 서쪽 변에서 남쪽 변까지
        want = abs(sum(p[0] * q[1] - q[0] * p[1] for p, q in zip([(0, 0)] + line, line + [(0, 0)])))
        self.assertEqual(bg.sea_area2(line, owned, 1000), want)
        self.assertEqual(bg.sea_area2(line[::-1], owned, 1000), want)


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
        self.assertEqual((m["buildings"], m["buildings_on_pier"]), (2701, 38))
        self.assertLessEqual(m["file_outline_error_mm"], 1.0)
        # WD-075 의 실제 차량이 지나간 꺾임(13.2°)을 넘지 않는다
        self.assertEqual(m["seam_kink_deg"]["over_13.2"], 0)
        # 길에서 250 m 안에는 땅이 끝나지 않는다
        owned = {tuple(t["tile"]) for t in self.doc["tiles"]}
        for a, _ in self.inp.seam.segs:
            for dx in (-249, 0, 249):
                for dy in (-249, 0, 249):
                    self.assertIn((int((a[0] + dx) // 200), int((a[1] + dy) // 200)), owned)
        v = self.doc["vertices_mm"]
        rim = [(v[3 * i] / 1000.0, v[3 * i + 1] / 1000.0) for i in self.doc["sea_edge"]]
        self.assertGreater(min(self.inp.seam.nearest(p, 5000.0)[0] for p in rim), 250.0)

    def test_beach_goes_down_to_the_sea(self):
        v, up = self.doc["vertices_mm"], self.doc["sea"]["up_mm_at_origin"]
        level = lambda i: up - (v[3 * i] ** 2 + v[3 * i + 1] ** 2) / (2 * bg.EARTH_R_M * 1000)
        for i in self.doc["assumed_vertices"]["coast"]:
            self.assertAlmostEqual(v[3 * i + 2], level(i), delta=1.0)
        for i in self.doc["sea_edge"]:
            self.assertAlmostEqual(v[3 * i + 2], level(i) - 1500, delta=1.0)
        # 물가에서 육지로 60 m 안쪽은 어디나 물보다 높다
        for i in range(len(v) // 3):
            d = self.inp.inland_of_coast((v[3 * i] / 1000.0, v[3 * i + 1] / 1000.0))
            if d > 60.0:
                self.assertGreater(v[3 * i + 2], level(i))

    def test_report_sees_a_moved_pin(self):
        doc = copy.deepcopy(self.doc)
        i = doc["assumed_vertices"]["pch"][100]
        doc["vertices_mm"][3 * i + 2] += 15000
        self.assertIn("정해 둔 높이", " ".join(bg.failures(bg.measure(doc, self.inp))))

    def test_no_dent_in_the_inland_rim(self):
        owned = {tuple(t["tile"]) for t in self.doc["tiles"]}
        for x, y in {(x + dx, y + dy) for x, y in owned for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))} - owned:
            self.assertLess(sum(n in owned for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))), 3)

    def test_ramps_are_level_across_and_clear_each_other(self):
        """PCH·Incline·Moomat 의 띠는 가로로 평평하고, 부두 다리와 터널 입구 위에는 통과 높이가 있다."""
        v = self.doc["vertices_mm"]
        tin = gm.Tin([(v[i] / 1000.0, v[i + 1] / 1000.0) for i in range(0, len(v), 3)], [tuple(t["triangles"][i:i + 3]) for t in self.doc["tiles"] for i in range(0, len(t["triangles"]), 3)])

        def z(p):
            at = tin.find(p)
            return at and sum(v[3 * i + 2] * w for i, w in zip(tin.tris[at[0]], at[1])) / 1000.0
        for ids in (bg.INCLINE, bg.MOOMAT[0], bg.MOOMAT[1], bg.PCH):
            dots = bg.steps(self.inp.city.path(ids), 7.0)       # 생성기의 간격(10 m)과 달라 고정점 사이도 잰다
            heights = []
            for i, (s, p) in enumerate(dots):
                if self.inp.seam.nearest(p, 15.0) or z(p) is None:
                    continue
                n = bg.side(dots, i, 1)
                heights.append(z(p))
                self.assertLess(abs(z((p[0] + 3 * n[0], p[1] + 3 * n[1])) - z((p[0] - 3 * n[0], p[1] - 3 * n[1]))), 0.6, (ids, p))
            if ids is not bg.PCH:
                self.assertLess(max(a - b for a, b in zip(heights, heights[1:])), 0.15, "10 m 에 1.5 % 넘게 도로 내려가는 곳이 없다 (PCH 와 붙은 곳은 PCH 의 높이를 따라 조금 내려간다)")
        b = self.doc["pier"]["bridge_mm"]
        over = gm.Segments([s for ids in bg.MOOMAT for s in zip(self.inp.city.path(ids), self.inp.city.path(ids)[1:])])
        crossed = [b[i + 2] / 1000.0 - z((b[i] / 1000.0, b[i + 1] / 1000.0)) for i in range(0, len(b), 3) if over.nearest((b[i] / 1000.0, b[i + 1] / 1000.0), 3.0)]
        self.assertGreater(len(crossed), 2)
        self.assertGreater(min(crossed), 4.5)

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
        self.assertEqual({x["id"] for x in e["rejected_ground"]}, {"r20416817", "w422268412", "w440292199", "w440292216",
                                                                      "w422268427", "w440858122", "w440858126", "w742697981"})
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
