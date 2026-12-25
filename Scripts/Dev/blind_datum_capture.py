#!/usr/bin/env python3
"""수직 기준 비교 캡처(WD-066)·지도 세밀도 비교 캡처(WD-069 · WD-071)의 판 이름을 가린 사본을 만든다. 표준 라이브러리만.

    python3 -I Scripts/Dev/blind_datum_capture.py <캡처 폴더> <새 사본 폴더> --key <새 대응표.json> [--detail [--set fine|coarse]]

- 자리마다 따로 판 a·b·c·d 를 p·q·r·s 로 무작위로 바꾼다: blind_<자리>_<글자>_<시점>.png. 한 자리 안에서는 세 시점이 같은 글자를 쓴다.
- a2 (a 를 한 번 더, 추적만) 는 사본에 넣지 않는다 — 추적에만 있어 그 글자가 a2 인 것이, 그와 똑같은 사진이 a 인 것이 드러난다. 순서의 영향은 원본으로 본다.
- --detail (세밀도 비교): a-b 와 a-c 두 묶음을 <사본 폴더>/set1 · set2 에 따로 만든다 (어느 쪽이 어느 묶음인지도 무작위). 묶음마다 자리마다 글자 p·q 를 새로 섞고, 시점은 추적·운전자다. a2·b2 는 넣지 않는다.
  --set 은 값 묶음의 이름이다 (fine = 16,8,11 · coarse = 16,24,32. check_spot_capture.py 와 같다). 로그의 묶음과 다르면 거부하고, 묶음과 값은 대응표에만 적는다.
  coarse 의 a-c 묶음은 참고다 (criteria.md 5판: 결정은 a-b 로만 한다). 어느 묶음이 a-c 인지는 화면에 적지 않는다 — 대응표에 있다.
  지도 안내(WD-070)가 떠 있을 때 찍은 사진은 그 짝의 시점째로 뺀다 (<캡처 폴더>/capture.log 를 읽는다). 한 자리를 놓친 실행(사진이 없는 자리)은 그 짝을 빼고, 뺀 것을 글로 적는다.
  쓸 수 있는 자리가 5곳보다 적은 묶음은 TOO FEW SPOTS 로 알린다: 그 묶음의 기준 1 은 보류다 (criteria.md 3판).
  **한 사람에게 한 묶음만 준다**: 두 묶음에 똑같은 a 사진이 들어 있어, 둘 다 보면 어느 것이 a 인지 드러난다.
- PNG 는 그림에 필요한 청크만 남긴다 (글·시각·그 밖의 부가 정보와 파일 끝의 덧붙은 것을 버린다). 화소는 그대로다.
- 파일은 새 이름의 순서로 쓰고 시각을 모두 같게 한다. 로그는 옮기지 않는다.
- 대응표는 사본 폴더와 캡처 폴더 밖에만 쓴다. 화면에 대응을 출력하지 않는다. 검수자에게는 사본 폴더만 준다.
- 원본은 읽기만 한다. 사본 폴더나 대응표가 이미 있으면 거부한다. 한 장이라도 없거나 PNG 가 아니면 아무것도 남기지 않는다.
막지 못하는 것: 그림 자체의 단서(데칼, 구름의 움직임)와, 원본 폴더를 함께 가진 사람의 대조.
"""
import argparse
import json
import os
import random
import shutil
import struct
import sys
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from check_spot_capture import BLIND_SPOTS, DATUM_SPOTS, DATUM_VIEWS, DETAIL_SETS, check_detail, detail_file, pair_views  # noqa: E402

CASES = ("a", "b", "c", "d")
LETTERS = ("p", "q", "r", "s")
DETAIL_PAIRS = (("a", "b"), ("a", "c"))
KEEP = (b"IHDR", b"PLTE", b"tRNS", b"IDAT", b"IEND")
SIGNATURE = b"\x89PNG\r\n\x1a\n"
FIXED_TIME = 946684800   # 2000-01-01 UTC


class BlindError(Exception):
    pass


def strip_png(data, name):
    """그림에 필요한 청크만 남긴 PNG. 깨졌으면 BlindError."""
    if not data.startswith(SIGNATURE):
        raise BlindError("not a PNG: %s" % name)
    out, at, seen = [SIGNATURE], len(SIGNATURE), []
    while at + 12 <= len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        chunk = data[at:at + 12 + size]
        if len(chunk) != 12 + size or zlib.crc32(chunk[4:-4]) != struct.unpack(">I", chunk[-4:])[0]:
            break
        if kind in KEEP:
            out.append(chunk)
            seen.append(kind)
        elif not kind[0] & 0x20:
            raise BlindError("unknown critical PNG chunk %r: %s" % (kind, name))
        at += len(chunk)
        if kind == b"IEND":
            break
    if not seen or seen[0] != b"IHDR" or b"IDAT" not in seen or seen[-1] != b"IEND":
        raise BlindError("broken PNG: %s" % name)
    return b"".join(out)


def is_inside(path, folder):
    path, folder = os.path.realpath(path), os.path.realpath(folder)
    return path == folder or path.startswith(folder + os.sep)


def check_places(run_dir, out_dir, key_path):
    if not os.path.isdir(run_dir):
        raise BlindError("capture folder not found: %s" % run_dir)
    for path in (out_dir, key_path):
        if os.path.lexists(path):
            raise BlindError("already exists (not overwritten): %s" % path)
        if not os.path.isdir(os.path.dirname(os.path.abspath(path))):
            raise BlindError("parent folder not found: %s" % path)
        if is_inside(path, run_dir):
            raise BlindError("must be outside the capture folder: %s" % path)
    if is_inside(key_path, out_dir):
        raise BlindError("the key must be outside the blinded folder: %s" % key_path)


def letter_cases(number, cases, views, source_name, run_dir, rng, folder=""):
    """자리 하나의 판에 글자를 무작위로 붙인다. (글자 → 판, 사본 이름 → PNG)."""
    letters = list(LETTERS[:len(cases)])
    rng.shuffle(letters)
    spot, images = {}, {}
    for letter, case in sorted(zip(letters, cases)):
        spot[letter] = case
        for view in views:
            source = source_name(number, case, view)
            try:
                with open(os.path.join(run_dir, source), "rb") as f:
                    images[os.path.join(folder, "blind_%02d_%s_%s.png" % (number, letter, view))] = strip_png(f.read(), source)
            except OSError:
                raise BlindError("missing: %s" % source)
    return spot, images


def write_copy(run_dir, out_dir, key_path, images, key):
    os.mkdir(out_dir)
    try:
        for name in sorted(images):   # 만든 순서가 판을 말하지 않게
            path = os.path.join(out_dir, name)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "xb") as f:
                f.write(images[name])
        for name in sorted(images):
            os.utime(os.path.join(out_dir, name), (FIXED_TIME, FIXED_TIME))
        with open(key_path, "x", encoding="utf-8") as f:
            json.dump(dict({"capture": os.path.abspath(run_dir), "blinded": os.path.abspath(out_dir)}, **key), f, ensure_ascii=False, indent=2)
            f.write("\n")
    except OSError:
        shutil.rmtree(out_dir, ignore_errors=True)   # 방금 이 함수가 만든 폴더
        raise
    return len(images)


def blind(run_dir, out_dir, key_path, rng=None):
    """수직 기준 비교: 사본과 대응표를 만든다. 만든 파일 수를 돌려준다."""
    rng = rng or random.SystemRandom()
    check_places(run_dir, out_dir, key_path)
    mapping, images = {}, {}
    for number in DATUM_SPOTS:
        mapping["%02d" % number], more = letter_cases(number, CASES, DATUM_VIEWS, lambda n, c, v: "cesium_datum_%02d_%s_%s.png" % (n, c, v), run_dir, rng)
        images.update(more)
    return write_copy(run_dir, out_dir, key_path, images, {"cases_by_letter": mapping, "note": "a2 is not in the blinded folder"})


def blind_detail(run_dir, out_dir, key_path, rng=None, log_path=None, expected_set=None):
    """세밀도 비교: a-b, a-c 두 묶음. (만든 파일 수, 뺀 것의 목록, 묶음마다 쓸 수 있는 자리 수, 값 묶음의 이름)를 돌려준다."""
    rng = rng or random.SystemRandom()
    check_places(run_dir, out_dir, key_path)
    log_path = log_path or os.path.join(run_dir, "capture.log")
    if not os.path.isfile(log_path):
        raise BlindError("log not found (needed to leave out shots with the map notice): %s" % log_path)
    shots, _, info = check_detail(run_dir, log_path)[1:]
    if not shots:
        raise BlindError("no detail shots in the log: %s" % log_path)
    if (info["values"] or expected_set) and (info["values"] != DETAIL_SETS[info["set"]][0] or info["set"] != (expected_set or info["set"])):
        raise BlindError("the log is not of the value set %s: %s" % (expected_set or info["set"], log_path))
    pairs = list(DETAIL_PAIRS)
    rng.shuffle(pairs)
    sets, images, left_out, spots = {}, {}, [], {}
    for index, pair in enumerate(pairs):
        folder = "set%d" % (index + 1)
        mapping = {}
        usable, out = pair_views(shots, pair)
        left_out += ["%s spot %02d %s (%s)" % ((folder,) + item) for item in out]
        spots[folder] = len(usable)
        for number, views in usable.items():
            mapping["%02d" % number], more = letter_cases(number, pair, views, detail_file, run_dir, rng, folder)
            images.update(more)
        sets[folder] = {"pair": "%s-%s" % pair, "cases_by_letter": mapping}
    if not images:
        raise BlindError("nothing left to compare")
    return write_copy(run_dir, out_dir, key_path, images, {"value_set": info["set"], "values": info["values"], "sets": sets, "left_out": left_out, "usable_spots": spots, "reference_pair": "a-c" if info["set"] == "coarse" else None, "note": "a2 and b2 are not in the blinded folder; give each reviewer only one set"}), left_out, spots, info["set"]


def main(argv=None):
    ap = argparse.ArgumentParser(description="Make a blinded copy of a vertical datum comparison capture (WD-066).")
    ap.add_argument("run_dir")
    ap.add_argument("out_dir", help="new folder for the reviewer")
    ap.add_argument("--key", required=True, help="new JSON file, outside both folders")
    ap.add_argument("--detail", action="store_true", help="the capture is a map detail comparison (WD-069, WD-071): two sets, a-b and a-c, views chase and driver")
    ap.add_argument("--log", default=None, help="with --detail: engine log (default: <run_dir>/capture.log)")
    ap.add_argument("--set", choices=sorted(DETAIL_SETS), default=None, help="with --detail: the value set the log must have (fine = 16/8/11, coarse = 16/24/32)")
    args = ap.parse_args(argv)
    if args.set and not args.detail:
        ap.error("--set goes with --detail")
    try:
        if args.detail:
            count, left_out, spots, value_set = blind_detail(args.run_dir, args.out_dir, args.key, log_path=args.log, expected_set=args.set)
        else:
            count, left_out, spots = blind(args.run_dir, args.out_dir, args.key), [], {}
            value_set = None
    except (BlindError, OSError) as error:
        sys.stdout.write("FAILED: %s\n" % error)
        return 1
    sys.stdout.write("OK: %d blinded PNG files (repeats left out). Give the reviewer only the blinded folder; the key is separate.\n" % count)
    if args.detail:
        sys.stdout.write("Two sets: set1 and set2. Give each reviewer ONLY ONE set - the same picture is in both, so seeing both tells which one is a.\n")
    if value_set == "coarse":
        sys.stdout.write("REFERENCE ONLY: the pair a-c does not decide anything in this edition of the criteria (참고); only a-b does. The key says which set is which - do not tell the reviewers.\n")
    for item in left_out:
        sys.stdout.write("LEFT OUT: %s\n" % item)
    for folder, usable in sorted(spots.items()):
        if usable < BLIND_SPOTS:
            sys.stdout.write("TOO FEW SPOTS: %s has %d usable spots, %d are needed - criterion 1 is on hold for this set (보류)\n" % (folder, usable, BLIND_SPOTS))
    return 0


if __name__ == "__main__":
    sys.exit(main())
