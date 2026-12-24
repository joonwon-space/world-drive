#!/usr/bin/env python3
"""blind_datum_capture.py 의 시험.  python3 -I Scripts/Dev/test_blind_datum_capture.py"""
import contextlib
import io
import json
import os
import random
import struct
import sys
import tempfile
import unittest
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import blind_datum_capture as bdc  # noqa: E402
import check_spot_capture as csc  # noqa: E402


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def png(tag):
    """1x1 그림. 화소 = 파일 이름에서 낸 값, 부가 정보에 판 이름을 넣어 둔다."""
    pixel = zlib.compress(b"\x00" + struct.pack(">I", zlib.crc32(tag.encode()))[:3])
    return (bdc.SIGNATURE + chunk(b"IHDR", struct.pack(">IIBBBBB", 1, 1, 8, 2, 0, 0, 0)) + chunk(b"tEXt", b"Title\x00" + tag.encode()) + chunk(b"tIME", b"\x07\xea\x0c\x18\x01\x02\x03")
            + chunk(b"IDAT", pixel) + chunk(b"IEND", b"") + tag.encode())


class BlindTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.run_dir, self.out, self.key = (os.path.join(tmp.name, n) for n in ("run", "blind", "key.json"))
        os.mkdir(self.run_dir)
        for i, (number, case) in enumerate((n, c) for n in csc.DATUM_SPOTS for c in csc.DATUM_STATES):
            for name in csc.datum_files(number, case):
                self.write(name, png(name))
                os.utime(os.path.join(self.run_dir, name), (1.7e9 + i, 1.7e9 + i))
        self.write("capture.log", b"secret")

    def write(self, name, data):
        with open(os.path.join(self.run_dir, name), "wb") as f:
            f.write(data)

    def read(self, folder):
        found = {}
        for name in os.listdir(folder):
            path = os.path.join(folder, name)
            with open(path, "rb") as f:
                found[name] = (f.read(), os.stat(path).st_mtime_ns)
        return found

    def test_blinded_copy(self):
        before = self.read(self.run_dir)
        self.assertEqual(bdc.blind(self.run_dir, self.out, self.key), 72)
        self.assertEqual(self.read(self.run_dir), before)   # 원본은 그대로
        copies = self.read(self.out)
        self.assertEqual(sorted(copies), sorted("blind_%02d_%s_%s.png" % (n, l, v) for n in csc.DATUM_SPOTS for l in "pqrs" for v in csc.DATUM_VIEWS))
        self.assertEqual({t for _, t in copies.values()}, {bdc.FIXED_TIME * 10 ** 9})
        for data, _ in copies.values():
            for word in (b"cesium_datum", b"tEXt", b"tIME"):
                self.assertNotIn(word, data)
        with open(self.key, encoding="utf-8") as f:
            key = json.load(f)["cases_by_letter"]
        self.assertEqual(sorted(key), ["%02d" % n for n in csc.DATUM_SPOTS])
        for spot, cases in key.items():
            self.assertEqual(sorted(cases.values()), list("abcd"))
            for letter, case in cases.items():
                for view in csc.DATUM_VIEWS:   # 대응표대로 되돌리면 그 원본의 화소다
                    source = "cesium_datum_%s_%s_%s.png" % (spot, case, view)
                    self.assertEqual(copies["blind_%s_%s_%s.png" % (spot, letter, view)][0], bdc.strip_png(before[source][0], source))

    def test_letters_are_shuffled_per_spot(self):
        seen = set()
        for seed in range(40):
            bdc.blind(self.run_dir, self.out + str(seed), self.key + str(seed), random.Random(seed))
            with open(self.key + str(seed), encoding="utf-8") as f:
                key = json.load(f)["cases_by_letter"]
            seen.add(tuple(tuple(spot.items()) for spot in key.values()))
            self.assertEqual({tuple(spot) for spot in key.values()}, {("p", "q", "r", "s")})
        self.assertEqual(len(seen), 40)
        self.assertTrue(any(len(set(one)) > 1 for one in seen))   # 자리마다 다르다
        self.assertEqual({spot[0][1] for one in seen for spot in one}, set("abcd"))

    def test_refusals_leave_nothing(self):
        def refuse(text, out=None, key=None):
            with self.assertRaisesRegex(bdc.BlindError, text):
                bdc.blind(self.run_dir, out or self.out, key or self.key)
            self.assertFalse(os.path.exists(self.out) or os.path.exists(self.key))
        refuse("outside the capture folder", out=os.path.join(self.run_dir, "blind"))
        refuse("outside the capture folder", key=os.path.join(self.run_dir, "key.json"))
        refuse("already exists", out=self.run_dir)
        broken = "cesium_datum_18_c_top.png"
        self.write(broken, png(broken)[:60])
        refuse("broken PNG: " + broken)
        os.remove(os.path.join(self.run_dir, broken))
        refuse("missing: " + broken)

    def test_detail_capture(self):
        """세밀도 비교 (WD-069): a·b 만 p·q 로, 24장. a2·b2 는 넣지 않는다."""
        for i, number in enumerate(csc.DETAIL_SPOTS):
            for key, view in csc.detail_steps(i):
                name = csc.detail_file(number, key, view)
                self.write(name, png(name))
        self.assertEqual(bdc.main([self.run_dir, self.out, "--key", self.key, "--detail"]), 0)
        copies = self.read(self.out)
        self.assertEqual(sorted(copies), sorted("blind_%02d_%s_%s.png" % (n, l, v) for n in csc.DETAIL_SPOTS for l in "pq" for v in csc.DETAIL_VIEWS))
        with open(self.key, encoding="utf-8") as f:
            key = json.load(f)["cases_by_letter"]
        for spot, cases in key.items():
            self.assertEqual(sorted(cases.values()), ["a", "b"])
            for letter, case in cases.items():
                for view in csc.DETAIL_VIEWS:
                    source = csc.detail_file(int(spot), case, view)
                    self.assertEqual(copies["blind_%s_%s_%s.png" % (spot, letter, view)][0], bdc.strip_png(png(source), source))

    def test_key_inside_the_copy_is_refused(self):
        with self.assertRaises(bdc.BlindError):
            bdc.blind(self.run_dir, self.out, os.path.join(self.out, "key.json"))
        self.assertFalse(os.path.exists(self.out))

    def test_output_does_not_tell_the_mapping(self):
        text = io.StringIO()
        with contextlib.redirect_stdout(text):
            self.assertEqual(bdc.main([self.run_dir, self.out, "--key", self.key]), 0)
            self.assertEqual(bdc.main([self.run_dir, self.out, "--key", self.key]), 1)
        self.assertIn("OK: 72", text.getvalue())
        self.assertNotIn("cesium_datum", text.getvalue())


if __name__ == "__main__":
    unittest.main()
