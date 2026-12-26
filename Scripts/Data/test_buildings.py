#!/usr/bin/env python3
"""건물 파일 생성기 검증 (WD-076). 네트워크를 쓰지 않는다.   python3 -I Scripts/Data/test_buildings.py"""
import argparse
import json
import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import build_buildings as bb  # noqa: E402

SAMPLE = dict(bbox=None, center_nodes=["122738692", "122923740"], radius=430.0, simplify=0.10)


def make(**kw):
    text, report = bb.build(argparse.Namespace(**{**SAMPLE, **kw}))
    return text, json.loads(text), report


class Geometry(unittest.TestCase):
    def test_hole(self):
        outer = [(0, 0), (10, 0), (10, 10), (0, 10)]
        hole = [(4, 4), (4, 6), (6, 6), (6, 4)]
        tris = bb.triangulate([outer, hole])
        pts = outer + hole
        self.assertAlmostEqual(sum(bb.area2([pts[i] for i in t]) for t in tris) / 2, 96.0)

    def test_simplify_keeps_corners(self):
        ring = [(0, 0), (5, 0.02), (10, 0), (10, 10), (0, 10)]
        self.assertEqual(len(bb.simplify(ring, 0.1)), 4)
        self.assertEqual(len(bb.simplify(ring, 0.01)), 5)

    def test_overlap_area(self):
        self.assertAlmostEqual(abs(bb.area2(bb.clip([(0, 0), (2, 0), (2, 2), (0, 2)], [(1, -5), (9, -5), (1, 9)]))) / 2, 2.0, places=6)

    def test_numbers(self):
        self.assertEqual(bb.number("45.2;32"), (45.2, True))
        self.assertEqual(bb.number("17.3"), (17.3, False))
        self.assertEqual(bb.number(None), (None, False))


class Sample(unittest.TestCase):
    def test_committed_file_is_reproducible(self):
        text, _, _ = make()
        with open(os.path.join(bb.OUT_DIR, "ocean_ave_sample.json"), encoding="utf-8") as f:
            self.assertEqual(f.read(), text)

    def test_heights_and_outline_match_raw(self):
        _, data, _ = make()
        with open(bb.RAW, encoding="utf-8") as f:
            raw = {("w" if e["type"] == "way" else "r") + str(e["id"]): e for e in json.load(f)["elements"]}
        for b in data["buildings"]:
            e = raw[b["id"].split(".")[0]]
            if b["height_source"] == "osm":
                self.assertEqual(b["height_mm"], round(bb.number(e["tags"]["height"])[0] * 1000), b["id"])
            else:
                self.assertNotIn("height", e["tags"], b["id"])
            if e["type"] == "way":
                # 원본의 모든 점이 만든 외곽선에서 0.1 m 안에 있다
                r = b["rings_mm"][0]
                ring = [(r[i] / 1000, r[i + 1] / 1000) for i in range(0, len(r), 2)]
                for g in e["geometry"]:
                    p = bb.rs.enu(g["lon"], g["lat"], bb.rs.ORIGIN_LLH[2])[:2]
                    self.assertLess(min(bb.seg_dist(p, ring[i - 1], ring[i])[0] for i in range(len(ring))), 0.102, b["id"])

    def test_scope_is_an_argument(self):
        _, small, _ = make(radius=150.0)
        _, box, report = make(bbox=[34.0034, -118.5152, 34.0284, -118.4871])
        self.assertLess(small["stats"]["buildings"], 100)
        self.assertGreater(box["stats"]["buildings"], 2500)
        self.assertEqual(box["stats"]["roof_triangulation_failed"], 0)
        # 높이 태그에 값이 여럿이면 가장 큰 값을 쓰고, 그랬다는 것을 건물마다 남긴다
        multi = [b for b in box["buildings"] if "height_values" in b]
        self.assertEqual(len(multi), box["stats"]["height_multi_value_max"])
        self.assertIn("4.6;7.6;6.8", [b["height_values"] for b in multi])
        self.assertTrue(all(b["height_mm"] == round(max(float(v) for v in b["height_values"].split(";")) * 1000) for b in multi))
        # 도로 위로 나온 건물은 빼지 않고 파일에도 보고에도 남는다
        over = [b["id"] for b in box["buildings"] if b["road_overlap_m2"] > 0.04]
        self.assertEqual(len(over), box["stats"]["road_overlap_buildings"])
        self.assertEqual(sum("도로 위로 나온 건물" in r for r in report), len(over))


if __name__ == "__main__":
    unittest.main()
