#!/usr/bin/env python3
"""blind_datum_capture.py 의 시험.  python3 -I Scripts/Dev/test_blind_datum_capture.py"""
import contextlib
import io
import json
import os
import random
import shutil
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

    def write_detail(self, notice_at=(), skip=(), head=()):
        """세밀도 비교의 사진과 로그. notice_at 의 장은 지도 안내가 떠 있을 때 찍었다."""
        lines = list(head)
        for i, number in enumerate(csc.DETAIL_SPOTS):
            for key, view in csc.detail_steps(i):
                if (number, key, view) in skip:
                    continue
                name = csc.detail_file(number, key, view)
                self.write(name, png(name))
                if (number, key, view) in notice_at:
                    lines.append("지도 불러오기 안내: 시작")
                lines.append("[캡처] 세밀도 %02d x %s %s | 화면 오차 16.0 · 캐시 256 MB | 로드(자리) 3.2초 (100%%), 가장 긴 프레임 40.1 ms | 프레임 표본 120 · 중앙값 16.40 ms · 95%% 18.60 ms · 최대 43.50 ms | 타일 그림 288 · 올라옴 575 · 거침 0"
                             " · 끝 12 · 안 펼침 3 · 대기 0 · 깊이 18 · 자료 211 MB | 프로세스 3470 MB · VRAM 미확인 | 카메라 %s (1.00, 2.00, 3.00 / 0.000, 45.000, 0.000) | 파일 %s" % (number, key, view, view, name))
                if (number, key, view) in notice_at:
                    lines.append("지도 불러오기 안내: 들어옴 — 31.0초")
        self.write("capture.log", ("\n".join(lines) + "\n").encode())

    def run_detail(self, *more):
        text = io.StringIO()
        with contextlib.redirect_stdout(text):
            code = bdc.main([self.run_dir, self.out, "--key", self.key, "--detail", *more])
        return code, text.getvalue()

    def test_detail_capture(self):
        """세밀도 비교 (WD-069): a-b 와 a-c 두 묶음, 묶음마다 p·q 로 24장. a2·b2 는 넣지 않는다."""
        self.write_detail()
        code, text = self.run_detail()
        self.assertEqual(code, 0)
        self.assertIn("OK: 48", text)
        self.assertIn("ONLY ONE set", text)
        self.assertNotIn("LEFT OUT", text)
        with open(self.key, encoding="utf-8") as f:
            sets = json.load(f)["sets"]
        self.assertEqual(sorted(s["pair"] for s in sets.values()), ["a-b", "a-c"])
        for folder, one in sets.items():
            copies = self.read(os.path.join(self.out, folder))
            self.assertEqual(sorted(copies), sorted("blind_%02d_%s_%s.png" % (n, l, v) for n in csc.DETAIL_SPOTS for l in "pq" for v in csc.DETAIL_VIEWS))
            self.assertEqual({t for _, t in copies.values()}, {bdc.FIXED_TIME * 10 ** 9})
            for spot, cases in one["cases_by_letter"].items():
                self.assertEqual(sorted(cases.values()), one["pair"].split("-"))
                for letter, case in cases.items():
                    for view in csc.DETAIL_VIEWS:
                        source = csc.detail_file(int(spot), case, view)
                        self.assertEqual(copies["blind_%s_%s_%s.png" % (spot, letter, view)][0], bdc.strip_png(png(source), source))
                        self.assertNotIn(b"cesium_detail", copies["blind_%s_%s_%s.png" % (spot, letter, view)][0])

    def test_detail_value_set(self):
        """값 묶음 (WD-071): --set 이 로그와 다르면 아무것도 만들지 않는다. 묶음과 값은 대응표에만 적는다."""
        self.write_detail(head=["[캡처] 세밀도 비교: 묶음 coarse · 값 a=16.0 b=24.0 c=32.0 | 화면 2560x1440 · x"])
        code, text = self.run_detail("--set", "fine")
        self.assertEqual((code, os.path.exists(self.out), os.path.exists(self.key)), (1, False, False))
        self.assertIn("not of the value set fine", text)
        code, text = self.run_detail("--set", "coarse")
        self.assertEqual(code, 0)
        self.assertNotIn("24", text)
        self.assertIn("REFERENCE ONLY: the pair a-c", text)
        self.assertNotIn("set1 is", text)
        with open(self.key, encoding="utf-8") as f:
            key = json.load(f)
        self.assertEqual((key["value_set"], key["values"]), ("coarse", {"a": 16.0, "b": 24.0, "c": 32.0}))
        self.assertEqual(key["reference_pair"], "a-c")
        shutil.rmtree(self.out)
        os.remove(self.key)
        self.write_detail(head=["[캡처] 세밀도 비교: 묶음 coarse · 값 a=16.0 b=20.0 c=32.0 | 화면 2560x1440 · x"])
        self.assertEqual(self.run_detail()[0], 1)   # 묶음에 없는 값
        self.write_detail()   # 값 줄이 없는 로그는 묶음을 확인할 수 없다
        self.assertEqual(self.run_detail("--set", "fine")[0], 1)

    def test_detail_sets_and_letters_are_shuffled(self):
        self.write_detail()
        first, letters = set(), set()
        for seed in range(20):
            bdc.blind_detail(self.run_dir, self.out + str(seed), self.key + str(seed), random.Random(seed))
            with open(self.key + str(seed), encoding="utf-8") as f:
                sets = json.load(f)["sets"]
            first.add(sets["set1"]["pair"])
            letters |= {spot["p"] for spot in sets["set1"]["cases_by_letter"].values()}
            self.assertNotEqual(sets["set1"]["pair"], sets["set2"]["pair"])
        self.assertEqual((first, letters), ({"a-b", "a-c"}, set("abc")))

    def test_detail_leaves_out_notice_and_missing(self):
        """안내가 찍힌 사진은 그 짝의 시점째로, 찍지 못한 판은 그 짝만 뺀다."""
        self.write_detail(notice_at={(20, "a", "chase")}, skip={(19, "c", "chase"), (19, "c", "driver"), (26, "b", "driver")})
        code, text = self.run_detail()
        self.assertEqual(code, 0)
        with open(self.key, encoding="utf-8") as f:
            key = json.load(f)
        folder = {one["pair"]: name for name, one in key["sets"].items()}
        got = {pair: {n[6:8] + n[10:] for n in self.read(os.path.join(self.out, folder[pair]))} for pair in folder}
        full = {"%02d_%s.png" % (n, v) for n in csc.DETAIL_SPOTS for v in csc.DETAIL_VIEWS}
        self.assertEqual(got["a-b"], full - {"20_chase.png", "26_driver.png"})
        self.assertEqual(got["a-c"], full - {"20_chase.png", "19_chase.png", "19_driver.png"})
        self.assertEqual(text.count("LEFT OUT"), 5)
        self.assertIn("LEFT OUT: %s spot 20 chase (map notice on screen)" % folder["a-b"], text)

    def test_detail_too_few_spots(self):
        """한 묶음의 쓸 수 있는 자리가 다섯이면 조용하고, 넷이면 알린다."""
        gone = lambda *numbers: {(n, "c", v) for n in numbers for v in csc.DETAIL_VIEWS}   # noqa: E731
        self.write_detail(skip=gone(19))
        self.assertNotIn("TOO FEW SPOTS", self.run_detail()[1])
        self.out, self.key = self.out + "2", self.key + "2"
        self.write_detail(skip=gone(19, 26))
        code, text = self.run_detail()
        self.assertEqual((code, text.count("TOO FEW SPOTS")), (0, 1))
        self.assertIn("has 4 usable spots, 5 are needed", text)

    def test_detail_needs_the_log(self):
        self.write_detail()
        os.remove(os.path.join(self.run_dir, "capture.log"))
        self.assertEqual(self.run_detail()[0], 1)
        self.assertFalse(os.path.exists(self.out))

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
