#!/usr/bin/env python3
"""땅 생성기 검증 (WD-078). 네트워크를 쓰지 않는다. 약 50초.   python3 -I Scripts/Data/test_ground.py"""
import copy
import json
import math
import os
import random
import struct
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import build_ground as bg  # noqa: E402
import elevation_grid as eg  # noqa: E402
import fetch_elevation_grid as fetch  # noqa: E402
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

    def test_overlay_bends_an_edge_onto_a_point_that_touches_it(self):
        """고정선에 2 mm 로 붙은 점에서 그 선을 건너가는 39 m 선을 통째로 버린 적이 있다 (WD-078 1c)."""
        pts = [(0, 0), (40000, 0), (40000, 40000), (0, 40000), (10000, 10002)]
        o = gm.Overlay(pts, [(0, 1), (1, 2), (2, 3), (3, 0), (0, 2)], [])
        o.line((10000, 10002), (39000, 1000))
        self.assertEqual(o.dropped, 0)
        self.assertIsNotNone(o.edge(3, 7))

    def test_sea_area(self):
        owned = {(0, 0), (1, 0), (0, 1), (1, 1)}
        line = [(0, 500), (700, 600), (1200, 0)]            # 칸들의 서쪽 변에서 남쪽 변까지
        want = abs(sum(p[0] * q[1] - q[0] * p[1] for p, q in zip([(0, 0)] + line, line + [(0, 0)])))
        self.assertEqual(bg.sea_area2(line, owned, 1000), want)
        self.assertEqual(bg.sea_area2(line[::-1], owned, 1000), want)


class Grid(unittest.TestCase):
    def test_tiff_to_our_file_and_back(self):
        """타일로 나뉜 작은 TIFF 를 만들어 끝까지 돌린다. 값 없음(±3e38)과 그 옆의 섞인 값도."""
        w, h, tile = 20, 18, 16
        z = [[11.0 + 0.25 * x - 0.5 * y for x in range(w)] for y in range(h)]
        z[3][5], z[3][6] = -3.4e38, 900.0
        tiles = [struct.pack("<256f", *(z[y][x] if y < h and x < w else 0.0 for y in range(ty, ty + 16) for x in range(tx, tx + 16))) for ty in (0, 16) for tx in (0, 16)]
        west, north, step = -118.5, 34.02, 1e-5
        tags = [(256, 4, (w,)), (257, 4, (h,)), (258, 3, (32,)), (259, 3, (1,)), (322, 3, (tile,)), (323, 3, (tile,)), (324, 4, None), (339, 3, (3,)), (33550, 12, (step, step, 0.0)), (33922, 12, (0.0, 0.0, 0.0, west, north, 0.0))]
        at = 8 + 2 + 12 * len(tags) + 4
        extra, head = b"", b""
        start = at + 16 + 24 + 48
        for tag, kind, v in tags:
            v = v or tuple(start + 1024 * k for k in range(4))
            raw = struct.pack("<%d%s" % (len(v), {3: "H", 4: "I", 12: "d"}[kind]), *v)
            if len(raw) > 4:
                extra, raw = extra + raw, struct.pack("<I", at + len(extra))
            head += struct.pack("<HHI", tag, kind, len(v)) + raw.ljust(4, b"\0")
        tif = b"II*\0" + struct.pack("<I", 8) + struct.pack("<H", len(tags)) + head + b"\0" * 4 + extra + b"".join(tiles)
        with tempfile.TemporaryDirectory() as folder:
            path = os.path.join(folder, "g.bin")
            with open(path, "wb") as f:
                f.write(eg.pack(tif, {}))
            g = eg.Grid(path)
        self.assertEqual((g.w, g.h, g.head["none_count"]), (w, h, 2))
        for x, y in ((0, 0), (12, 9), (17, 16)):
            lon, lat = west + (x + 0.5 + 0.5) * step, north - (y + 0.5) * step         # 두 칸의 가운데
            p = bg.rs.enu(lon, lat, bg.rs.ORIGIN_LLH[2])
            self.assertAlmostEqual(g.ortho(p), (z[y][x] + z[y][x + 1]) / 2, delta=0.02)
        self.assertIsNone(g.ortho(bg.rs.enu(west + 6.0 * step, north - 3.5 * step, bg.rs.ORIGIN_LLH[2])))
        out = bg.rs.enu(west - 30 * step, north - 9 * step, bg.rs.ORIGIN_LLH[2])
        self.assertIsNone(g.ortho(out))
        self.assertGreater(g.beyond(out), 20)
        self.assertLess(g.beyond(g.nearest(out)), 0.01)

    def test_fetch_does_nothing_unless_told(self):
        """파일이 이미 있으면 --send 를 주어도 요청 전에 끝난다."""
        old, fetch.urllib.request.urlopen, argv = fetch.urllib.request.urlopen, lambda *a, **k: self.fail("요청했다"), sys.argv
        try:
            for args in ([], ["--send"], ["--pack", "없는.tif"]):
                sys.argv = ["fetch"] + args
                self.assertRaises(SystemExit, fetch.main)
        finally:
            fetch.urllib.request.urlopen, sys.argv = old, argv


class Level(unittest.TestCase):
    """차도의 가로 맞춤 (CONSULT-076 재심 P2-1: 벽 아래의 표본이 Olympic Blvd 를 0.7 m 끌어내렸다)."""

    def test_samples_below_a_wall_do_not_pull_the_road_down(self):
        rows = [(-2.3, 2.0), (-1.4, 5.98), (-0.5, 5.99), (0.4, 6.01), (1.3, 6.02), (2.3, 6.04)]
        z, f = bg.level(rows, 6.0)
        self.assertAlmostEqual(z, 6.0, delta=0.02)
        self.assertAlmostEqual(f, 0.015, delta=0.01)
        z, f = bg.level([(o, h if o < 0 else h - 3.0) for o, h in rows[1:]], 3.0)      # 벽 아래의 길: 중심이 있는 쪽을 따른다
        self.assertAlmostEqual(z, 3.0, delta=0.05)

    def test_a_plain_slope_is_kept_up_to_the_limit(self):
        self.assertAlmostEqual(bg.level([(o, 1.0 + 0.03 * o) for o in range(-5, 6)], 1.0)[1], 0.03, delta=1e-6)
        self.assertEqual(bg.level([(o, 1.0 + 0.2 * o) for o in range(-5, 6)], 1.0, 1e9)[1], bg.ROAD_FALL_MAX)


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
        self.assertGreater(len(self.doc["coast"]), 100)
        for i in self.doc["coast"]:
            self.assertAlmostEqual(v[3 * i + 2], level(i), delta=100.0)
        for i in self.doc["sea_edge"]:
            self.assertAlmostEqual(v[3 * i + 2], level(i) - 1500, delta=100.0)
        # 물가에서 육지로 60 m 안쪽은 어디나 물보다 높다
        for i in range(len(v) // 3):
            d = self.inp.inland_of_coast((v[3 * i] / 1000.0, v[3 * i + 1] / 1000.0))
            if d > 60.0:
                self.assertGreater(v[3 * i + 2], level(i))

    def test_report_sees_ground_that_leaves_the_grid(self):
        """점 하나의 혹도, 넓게 조금 뜬 땅도 잡는다."""
        v, want = self.doc["vertices_mm"], (-300000, 700000)
        i = min(range(self.doc["seam_vertex_count"], len(v) // 3), key=lambda i: abs(v[3 * i] - want[0]) + abs(v[3 * i + 1] - want[1]))
        doc = copy.deepcopy(self.doc)
        doc["vertices_mm"][3 * i + 2] += 15000
        self.assertIn("혹", " ".join(bg.failures(bg.measure(doc, self.inp))))
        doc = copy.deepcopy(self.doc)
        for i in range(doc["seam_vertex_count"], len(v) // 3):
            doc["vertices_mm"][3 * i + 2] += 150
        self.assertIn("격자와 다르다", " ".join(bg.failures(bg.measure(doc, self.inp))))
        doc = copy.deepcopy(self.doc)           # Olympic Blvd 의 (694, 200) 둘레만 0.7 m 가라앉힌다
        for i in range(doc["seam_vertex_count"], len(v) // 3):
            if math.dist((v[3 * i], v[3 * i + 1]), (694000, 200000)) < 25000:
                doc["vertices_mm"][3 * i + 2] -= 700
        self.assertIn("중심선", " ".join(bg.failures(bg.measure(doc, self.inp))))

    def test_no_dent_in_the_inland_rim(self):
        owned = {tuple(t["tile"]) for t in self.doc["tiles"]}
        for x, y in {(x + dx, y + dy) for x, y in owned for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1))} - owned:
            self.assertLess(sum(n in owned for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))), 3)

    def test_ramps_are_level_across_and_clear_each_other(self):
        """PCH·Incline·Moomat 의 노면은 가로로 거의 평평하고, 부두 다리와 그 아래의 길 사이에는 통과 높이가 있다."""
        v = self.doc["vertices_mm"]
        tin = gm.Tin([(v[i] / 1000.0, v[i + 1] / 1000.0) for i in range(0, len(v), 3)], [tuple(t["triangles"][i:i + 3]) for t in self.doc["tiles"] for i in range(0, len(t["triangles"]), 3)])

        def z(p):
            at = tin.find(p)
            return at and sum(v[3 * i + 2] * w for i, w in zip(tin.tris[at[0]], at[1])) / 1000.0
        for ids in (bg.INCLINE, bg.MOOMAT[0], bg.MOOMAT[1], bg.PCH):
            dots, seen = bg.steps(self.inp.city.path(ids), 7.0), 0
            for i, (s, p) in enumerate(dots):
                n = bg.side(dots, i, 1)
                a, b = (z((p[0] + k * n[0], p[1] + k * n[1])) for k in (2, -2))
                if self.inp.seam.nearest(p, 20.0) or a is None or b is None or self.inp.grid.beyond(p):
                    continue
                seen += 1
                self.assertLess(abs(a - b), 0.45, (ids, p))
            self.assertGreater(seen, 5)
        b = self.doc["pier"]["bridge_mm"]
        over = gm.Segments([s for ids in bg.MOOMAT for s in zip(self.inp.city.path(ids), self.inp.city.path(ids)[1:])])
        crossed = [b[i + 2] / 1000.0 - z((b[i] / 1000.0, b[i + 1] / 1000.0)) for i in range(0, len(b), 3) if over.nearest((b[i] / 1000.0, b[i + 1] / 1000.0), 3.0)]
        self.assertGreater(len(crossed), 2)
        self.assertGreater(min(crossed), 4.5)

    def test_grid_file_is_the_downloaded_one(self):
        """점 조회(EPQS)로 따로 받아 둔 1,168점과 맞는다: 같은 수직 기준(NAVD88 m)이고 자리가 어긋나지 않았다."""
        d = fetch.verify()
        self.assertEqual(len(d), 1168)
        a = sorted(abs(x) for x in d)
        self.assertLess(abs(sum(d) / len(d)), 0.01)
        self.assertLess(a[len(a) // 2], 0.01)
        self.assertLess(a[int(len(a) * 0.95)], 0.03)
        self.assertEqual(self.inp.grid.head["tiff_sha256"], "b3b87d62f55659934f044c7c6b3f1801263ca943bba5847b6c018a1ebe5f38d2")

    def test_ground_without_data_is_marked(self):
        marked = self.doc["assumed_vertices"]
        v, listed = self.doc["vertices_mm"], {i for k in marked.values() for i in k}
        for i in range(self.doc["seam_vertex_count"], len(v) // 3):
            if self.inp.grid.beyond((v[3 * i] / 1000.0, v[3 * i + 1] / 1000.0)):
                self.assertTrue(i in listed or i in set(self.doc["coast"]))
                self.assertGreater(self.doc["support_m"][i], 0)
        self.assertEqual(set(self.doc["bridges_filled"]) & {30603240, 609004330}, {30603240, 609004330})     # I-10 을 넘는 Main St, 4th St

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
        self.assertLessEqual({"r20416817", "w422268412", "w440292199", "w440292216"}, {x["id"] for x in e["rejected_ground"]})     # 1단계에서 버린, 24 ~ 31 m 틀린 자료
        self.assertLessEqual(len(e["rejected_ground"]), 10)
        self.assertLessEqual(len(e["over_limit"]), 32)
        self.assertLess(len(e["data_differs"]), 90)
        by = {x["id"]: x for x in e["over_limit"]}
        self.assertEqual({k for k, x in by.items() if x["cause"] == "seam"}, {"w357144508"})       # Pacific Terrace 의 끝: 원본의 높이 차는 1.1 m 다
        for x in by.values():
            self.assertEqual(x["cause"] == "slope", x["grid_relief_mm"] > 3000)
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
