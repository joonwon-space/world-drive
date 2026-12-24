#!/usr/bin/env python3
"""수직 기준 비교 캡처(WD-066)·지도 세밀도 비교 캡처(WD-069)의 판 이름을 가린 사본을 만든다. 표준 라이브러리만.

    python3 -I Scripts/Dev/blind_datum_capture.py <캡처 폴더> <새 사본 폴더> --key <새 대응표.json> [--detail]

- 자리마다 따로 판 a·b·c·d 를 p·q·r·s 로 무작위로 바꾼다: blind_<자리>_<글자>_<시점>.png. 한 자리 안에서는 세 시점이 같은 글자를 쓴다.
- a2 (a 를 한 번 더, 추적만) 는 사본에 넣지 않는다 — 추적에만 있어 그 글자가 a2 인 것이, 그와 똑같은 사진이 a 인 것이 드러난다. 순서의 영향은 원본으로 본다.
- --detail (세밀도 비교): 판은 a·b 둘, 글자는 p·q, 시점은 추적·운전자 = 24장. a2·b2 는 넣지 않는다. 글자는 자리마다 새로 섞는다 — 찍은 순서나 앞 자리의 답이 다음 자리를 말하지 않는다.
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
from check_spot_capture import DATUM_SPOTS, DATUM_VIEWS, DETAIL_SPOTS, DETAIL_VIEWS  # noqa: E402

CASES = ("a", "b", "c", "d")
LETTERS = ("p", "q", "r", "s")
# 캡처 → (파일 머리, 자리, 판, 시점, 대응표의 메모)
CAPTURES = {
    "datum": ("cesium_datum", DATUM_SPOTS, CASES, DATUM_VIEWS, "a2 is not in the blinded folder"),
    "detail": ("cesium_detail", tuple(sorted(DETAIL_SPOTS)), ("a", "b"), DETAIL_VIEWS, "a2 and b2 are not in the blinded folder"),
}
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


def blind(run_dir, out_dir, key_path, rng=None, capture="datum"):
    """사본과 대응표를 만든다. 만든 파일 수를 돌려준다."""
    rng = rng or random.SystemRandom()
    prefix, spots, cases, views, note = CAPTURES[capture]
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
    mapping, images = {}, {}
    for number in spots:
        letters = list(LETTERS[:len(cases)])
        rng.shuffle(letters)
        spot = mapping["%02d" % number] = {}
        for letter, case in sorted(zip(letters, cases)):
            spot[letter] = case
            for view in views:
                source = "%s_%02d_%s_%s.png" % (prefix, number, case, view)
                try:
                    with open(os.path.join(run_dir, source), "rb") as f:
                        images["blind_%02d_%s_%s.png" % (number, letter, view)] = strip_png(f.read(), source)
                except OSError:
                    raise BlindError("missing: %s" % source)
    os.mkdir(out_dir)
    try:
        for name in sorted(images):   # 만든 순서가 판을 말하지 않게
            path = os.path.join(out_dir, name)
            with open(path, "xb") as f:
                f.write(images[name])
        for name in sorted(images):
            os.utime(os.path.join(out_dir, name), (FIXED_TIME, FIXED_TIME))
        with open(key_path, "x", encoding="utf-8") as f:
            json.dump({"capture": os.path.abspath(run_dir), "blinded": os.path.abspath(out_dir), "cases_by_letter": mapping,
                       "note": note}, f, ensure_ascii=False, indent=2)
            f.write("\n")
    except OSError:
        shutil.rmtree(out_dir, ignore_errors=True)   # 방금 이 함수가 만든 폴더
        raise
    return len(images)


def main(argv=None):
    ap = argparse.ArgumentParser(description="Make a blinded copy of a vertical datum comparison capture (WD-066).")
    ap.add_argument("run_dir")
    ap.add_argument("out_dir", help="new folder for the reviewer")
    ap.add_argument("--key", required=True, help="new JSON file, outside both folders")
    ap.add_argument("--detail", action="store_true", help="the capture is a map detail comparison (WD-069): cases a, b, views chase and driver")
    args = ap.parse_args(argv)
    try:
        count = blind(args.run_dir, args.out_dir, args.key, capture="detail" if args.detail else "datum")
    except (BlindError, OSError) as error:
        sys.stdout.write("FAILED: %s\n" % error)
        return 1
    sys.stdout.write("OK: %d blinded PNG files (repeats left out). Give the reviewer only the blinded folder; the key is separate.\n" % count)
    return 0


if __name__ == "__main__":
    sys.exit(main())
