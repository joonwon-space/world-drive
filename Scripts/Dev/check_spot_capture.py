#!/usr/bin/env python3
"""실제 지도 자리 지정 캡처(WD-053, WorldDrive.Capture.MapSpots)의 결과 폴더를 판정한다. 표준 라이브러리만.

    python3 -I Scripts/Dev/check_spot_capture.py <결과 폴더> [--log <로그 파일>] [--min-spots 20] [--lane-width-shots 18] [--require <파일> …]

결과 폴더 = PNG 가 있는 곳 (-WDCaptureDir). 로그는 기본으로 그 폴더의 capture.log (Windows 는 --log 로 -abslog 의 파일).
보는 것 (Mac·Windows 공통):
  - 로그의 "[캡처] 자리 NN <이름> | … | 파일 <추적>.png, <위>.png" 줄마다 두 PNG 가 있고 비어 있지 않다. 번호가 1 부터 빠짐없이 이어진다.
  - 자리 수가 --min-spots 이상이다. --require 로 준 파일(자리 사진 말고 덧붙인 장면)이 있고 비어 있지 않다.
  - 차로 폭 비교 장면 (WD-054): "[캡처] 차로 폭 NN <이름> <폭> m | … | 파일 cesium_lanew_NN_<폭>_top.png" 줄마다 그 PNG 가 있고 비어 있지 않다.
    그 수가 --lane-width-shots 이상이다 (기본 0 — 보지 않는다).
  - "자리 캡처 파일 N개 저장 확인" 줄이 있고, "자리 캡처를 멈춥니다" 줄이 없다.
  - "자리 캡처 끝: 타일셋 로드 시작 A회 (시작 때 B회)" 에서 A = B 다 (차를 옮기는 것만으로 타일셋을 다시 만들지 않았다).
첫 줄이 판정(OK: … / FAILED: …), 종료 코드 0 / 1. 그 아래에 자리마다 한 줄 요약(가장자리 거리 · 타일 대기 · 붙들어 둔 자리)을 적는다.
그림의 내용(차가 차도 위인가 보도·건물 위인가)은 판정하지 않는다 — 사람이나 다른 눈이 본다 (docs/management/SCREEN_REVIEW.md).
"""
import argparse
import os
import re
import sys

SPOT_RE = re.compile(r"\[캡처\] 자리 (\d+) (\S+) \| (.*?) \| 파일 (\S+\.png), (\S+\.png)")
LANEW_RE = re.compile(r"\[캡처\] 차로 폭 (\d+) (\S+) (\d\.\d) m \| (.*?) \| 파일 (\S+\.png)")
END_RE = re.compile(r"\[캡처\] 자리 캡처 끝: 타일셋 로드 시작 (\d+)회 \(시작 때 (\d+)회\)")


def read_log(path):
    """엔진 로그는 UTF-8(BOM 있을 수 있음) 또는 UTF-16 이다."""
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] in (b"\xff\xfe", b"\xfe\xff") or b"\x00" in data[:200]:
        return data.decode("utf-16", errors="replace")
    return data.decode("utf-8-sig", errors="replace")


def check(run_dir, log_path, min_spots=20, required=(), lane_width_shots=0, lane_out=None):
    """(문제 목록, 자리 목록). 자리 = dict(number, name, detail, chase, top). required = 더 있어야 하는 파일 이름들.
    lane_width_shots = 차로 폭 비교 장면의 최소 수. lane_out(목록)을 주면 차로 폭 장면 dict(number, name, width, detail, top) 을 채운다."""
    problems, spots = [], []
    if not os.path.isdir(run_dir):
        return ["result folder not found: %s" % run_dir], spots
    if not os.path.isfile(log_path):
        return ["log not found: %s" % log_path], spots
    text = read_log(log_path)
    seen = set()
    lanes, lane_seen = [], set()
    saved = stopped = False
    ends = []
    for line in text.splitlines():
        if "자리 캡처를 멈춥니다" in line:
            stopped = True   # 시험의 오류 줄 — 자동화 제어기(LogAutomationController)가 적는다
        if "LogAutomationController" in line:
            continue   # 그 밖의 줄은 제어기가 한 번 더 적은 것이라 세지 않는다
        if "[캡처] 자리 캡처 파일" in line and "저장 확인" in line:
            saved = True
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = LANEW_RE.search(line)
        if m and (int(m.group(1)), m.group(3)) not in lane_seen:
            lane_seen.add((int(m.group(1)), m.group(3)))
            lanes.append({"number": int(m.group(1)), "name": m.group(2), "width": m.group(3), "detail": m.group(4), "top": m.group(5)})
        m = SPOT_RE.search(line)
        if m and int(m.group(1)) not in seen:
            seen.add(int(m.group(1)))
            spots.append({"number": int(m.group(1)), "name": m.group(2), "detail": m.group(3), "chase": m.group(4), "top": m.group(5)})
    spots.sort(key=lambda s: s["number"])
    if stopped:
        problems.append("the capture stopped early (log has '자리 캡처를 멈춥니다' — tileset reload, request-storm breaker, or the map went away)")
    if not spots:
        problems.append("no spot lines in the log ('[캡처] 자리 NN …'). Was -WDCaptureSpots given, on the real map with the network surface?")
    elif len(spots) < min_spots:
        problems.append("only %d spots (need at least %d)" % (len(spots), min_spots))
    numbers = [s["number"] for s in spots]
    if numbers and numbers != list(range(1, len(numbers) + 1)):
        problems.append("spot numbers are not 1..%d without gaps: %s" % (len(numbers), numbers))
    wanted = [(s["number"], f) for s in spots for f in (s["chase"], s["top"])]
    wanted += [(0, f) for f in required]
    wanted += [(s["number"], s["top"]) for s in lanes]
    if len(lanes) < lane_width_shots:
        problems.append("only %d lane-width shots ('[캡처] 차로 폭 NN …' lines; need at least %d)" % (len(lanes), lane_width_shots))
    for s in lanes:
        if s["top"] != "cesium_lanew_%02d_%s_top.png" % (s["number"], s["width"]):
            problems.append("lane-width shot file name does not match its line: %s" % s["top"])
    if lane_out is not None:
        lane_out.extend(lanes)
    names = [f for _, f in wanted]
    if len(set(names)) != len(names):
        problems.append("file names repeat")
    for number, name in wanted:
        path = os.path.join(run_dir, name)
        if os.path.basename(name) != name or not os.path.isfile(path) or os.path.getsize(path) <= 0:
            problems.append("missing or empty: %s%s" % (name, " (spot %02d)" % number if number else ""))
    if spots and not saved and not stopped:
        problems.append("no '자리 캡처 파일 … 저장 확인' line (the run did not reach the end)")
    if not ends:
        if spots and not stopped:
            problems.append("no '자리 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        problems.append("tileset load starts changed during the capture: %d -> %d (moving the car must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, spots


def summarize(spot):
    """자리 한 줄: 가장자리 거리 · 바깥 바퀴 밖 · 놓기 · 타일 대기."""
    keep = [part.strip() for part in spot["detail"].split("|")]
    picked = [p for p in keep if p.startswith(("가장자리까지", "바깥 바퀴 밖", "놓기", "타일 대기", "노드"))]
    flags = []
    if "다 들어오지 않음" in spot["detail"]:
        flags.append("TILES INCOMPLETE")
    if "붙들어 둠" in spot["detail"]:
        flags.append("PINNED (wheel off the surface on purpose)")
    if "물리 미안정" in spot["detail"]:
        flags.append("NOT SETTLED")
    return "  %02d %-22s %s%s" % (spot["number"], spot["name"], " | ".join(picked), "  <-- " + ", ".join(flags) if flags else "")


def main(argv=None):
    ap = argparse.ArgumentParser(description="Judge a map-spot capture folder (WD-053).")
    ap.add_argument("run_dir")
    ap.add_argument("--log", default=None, help="engine log (default: <run_dir>/capture.log)")
    ap.add_argument("--min-spots", type=int, default=20)
    ap.add_argument("--lane-width-shots", type=int, default=0, help="minimum number of lane-width comparison shots (WD-054)")
    ap.add_argument("--require", nargs="*", default=[], metavar="FILE", help="extra files that must exist in the folder (scenes shot besides the spots)")
    args = ap.parse_args(argv)
    log_path = args.log or os.path.join(args.run_dir, "capture.log")
    lanes = []
    problems, spots = check(args.run_dir, log_path, args.min_spots, tuple(args.require), args.lane_width_shots, lanes)
    out = sys.stdout
    try:
        out.reconfigure(encoding="utf-8", errors="replace")   # Windows 콘솔 코드 페이지에서도 한글 줄이 죽지 않게
    except (AttributeError, ValueError):
        pass
    if problems:
        out.write("FAILED: %s\n" % "; ".join(problems))
    else:
        out.write("OK: %d spots, %d PNG files%s%s, tileset load starts unchanged\n" % (len(spots), len(spots) * 2, " + %d lane-width shots" % len(lanes) if lanes else "",
                                                                                     " + %d extra" % len(args.require) if args.require else ""))
    for spot in spots:
        out.write(summarize(spot) + "\n")
    for lane in lanes:
        picked = [p.strip() for p in lane["detail"].split("|") if p.strip().startswith(("차로 ", "가장자리까지", "바깥 바퀴 밖"))]
        out.write("  %02d %-22s lane width %s m | %s\n" % (lane["number"], lane["name"], lane["width"], " | ".join(picked)))
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
