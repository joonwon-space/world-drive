#!/usr/bin/env python3
"""길·물가·공원 생성기 검증 (WD-078 1b). 네트워크를 쓰지 않는다. 약 1분.   python3 -I Scripts/Data/test_streets.py"""
import copy
import json
import math
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_streets as bs  # noqa: E402


class Shapes(unittest.TestCase):
    def covered(self, prims, p):
        return any(q.has(p) for q in prims)

    def test_ribbon_has_its_width_and_no_gap_at_bends(self):
        for turn in (10, 45, 80, 120):
            t = math.radians(turn)
            path = [(0.0, 0.0), (50.0, 0.0), (50.0 + 50 * math.cos(t), 50 * math.sin(t))]
            prims = bs.ribbon(path, [4.0] * 3, [3.0] * 3, "road", 1)
            self.assertTrue(self.covered(prims, (25.0, 3.9)) and self.covered(prims, (25.0, -2.9)))
            self.assertFalse(self.covered(prims, (20.0, 4.1)) or self.covered(prims, (20.0, -3.1)))
            for k in range(36):                     # 꺾이는 점 둘레 2.8 m 는 비지 않는다
                a = k * math.pi / 18 + 0.01
                self.assertTrue(self.covered(prims, (50.0 + 2.8 * math.cos(a), 2.8 * math.sin(a))), (turn, k))

    def test_prim_with_hole(self):
        q = bs.Prim([(0, 0), (20, 0), (20, 20), (0, 20)], "park", holes=[[(5, 5), (15, 5), (15, 15), (5, 15)]])
        self.assertTrue(q.has((2.0, 2.0)))
        self.assertFalse(q.has((10.0, 10.0)))

    def test_simplify_keeps_corners(self):
        self.assertEqual(bs.simplify([(0, 0), (5, 0.05), (10, 0), (10, 10)]), [(0, 0), (10, 0), (10, 10)])

    def test_runs(self):
        self.assertEqual(bs.runs([1, 1, 0, 0, 1, 0, 1, 1]), [[0, 1], [4, 4], [6, 7]])


class Downtown(unittest.TestCase):
    """커밋된 파일. 만들 때의 값이 아니라 파일에서 다시 잰다."""

    @classmethod
    def setUpClass(cls):
        with open(bs.OUT, encoding="utf-8", newline="") as f:
            cls.text = f.read()
        cls.doc = json.loads(cls.text)
        with open(bs.bg.OUT, encoding="utf-8") as f:
            cls.ground = json.load(f)
        cls.inp = bs.bg.Inputs()
        cls.pts, cls.faces = bs.unpack(cls.doc, cls.ground)
        cls.tin = bs.gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in cls.pts], [t for _, t in cls.faces], 10.0)

    def kind(self, x, y):
        at = self.tin.find((x, y))
        return at and self.faces[at[0]][0]

    def test_passes(self):
        m = bs.measure(self.doc, self.ground, self.inp)
        self.assertEqual(bs.failures(m), [])
        self.assertLess(self.doc["border_pieces_dropped"], self.doc["border_pieces"] * 0.005)

    def test_broken_files_are_caught(self):
        def broken(change):
            doc = copy.deepcopy(self.doc)
            change(doc)
            return " ".join(bs.failures(bs.measure(doc, self.ground, self.inp)))

        def bad(doc):
            f = doc["tiles"][60]["faces"]["road"]
            i = next(i for i in f if i >= doc["ground_vertex_count"]) - doc["ground_vertex_count"]
            doc["extra_vertices_mm"][3 * i + 2] += 60                                   # 6 cm 뜬 점
            doc["tiles"][80]["faces"]["sidewalk"] += doc["tiles"][60]["faces"]["road"][3:6]      # 두 겹
        text = broken(bad)
        self.assertIn("뜨거나 묻힌 길", text)
        self.assertIn("edges_used_twice_same_way", text)
        self.assertIn("넓이의 합", text)

        def hole(doc):
            del doc["tiles"][60]["faces"]["road"][:3]
        self.assertIn("open_edges_inside", broken(hole))

    def test_known_places(self):
        way = self.inp.city.ways
        for w, want in ((1033720995, "road"), (23008980, "road"), (609004330, "road")):       # PCH, California Incline, 4th Street 다리
            p = way[w][1]
            k = len(p) // 2
            self.assertEqual(self.kind((p[k - 1][0] + p[k][0]) / 2, (p[k - 1][1] + p[k][1]) / 2), want)
        self.assertEqual(self.kind(-600.0, 200.0), "sand")
        self.assertEqual(self.kind(-3.0, 1190.0), "park")          # Reed Park
        self.assertIsNone(self.kind(-900.0, -200.0))               # 바다
        # 주행면 위에는 면이 없다
        v = self.inp.road_mm
        for t in self.inp.road_tris[::50]:
            self.assertIsNone(self.kind(*(sum(v[i][k] for i in t) / 3000.0 for k in (0, 1))))

    def test_omitted_ways_have_no_line(self):
        gone = {o[0] for o in self.doc["omitted_ways"]}
        self.assertTrue(set(bs.I10) <= gone)
        self.assertFalse(gone & {r["id"] for r in self.doc["roads"]})
        for o in self.doc["omitted_ways"]:
            self.assertGreater(len(o[4]), 5)

    def test_lines(self):
        roads = {r["id"]: r for r in self.doc["roads"]}
        self.assertEqual(len(roads), len(self.doc["roads"]))
        for r in roads.values():
            p = [r["points_mm"][i:i + 3] for i in range(0, len(r["points_mm"]), 3)]
            self.assertGreaterEqual(len(p), 2)
            for a, b in r["on_surface"]:
                self.assertTrue(0 <= a <= b < len(p))
        # 이음은 같은 자리를 가리킨다
        at = {}
        for r in roads.values():
            for i, n in r["joints"]:
                at.setdefault(n, set()).add(tuple(r["points_mm"][3 * i:3 * i + 2]))
        self.assertTrue(all(len(x) == 1 for x in at.values()))
        self.assertGreater(len(at), 500)
        for c in self.doc["controls"]:
            self.assertTrue(set(c[7]) <= set(roads))

    def test_objects_say_where_they_come_from(self):
        trees = [o for o in self.doc["objects"] if o[0] == "tree"]
        self.assertEqual({o[4] for o in trees}, {"osm", "osm_row", "invented"})
        self.assertEqual(sum(o[4] == "osm" for o in trees), 332)
        road = bs.gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in self.inp.road_mm], self.inp.road_tris)
        for o in trees:
            if o[4] == "invented":
                p = (o[1] / 1000.0, o[2] / 1000.0)
                self.assertIsNone(road.find(p))
                self.assertNotIn(self.kind(*p), ("road", "water", "sand", None))

    def test_attribution(self):
        self.assertIn("OpenStreetMap", self.doc["attribution"][0])
        self.assertTrue(self.doc["license"].startswith("ODbL-1.0"))
        with open(os.path.join(os.path.dirname(bs.OUT), "README.md"), encoding="utf-8") as f:
            self.assertIn("ODbL", f.read())

    def test_committed_file_is_reproducible(self):
        self.assertEqual(bs.generate()[0], self.text)


if __name__ == "__main__":
    unittest.main()
