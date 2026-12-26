#!/usr/bin/env python3
"""실제 지도 주행 캡처(WD-055, WorldDrive.Capture.MapDrive)의 결과 폴더를 판정한다. 표준 라이브러리만.

    python3 -I Scripts/Dev/check_drive_capture.py <결과 폴더> [--log <로그 파일>] [--drill downtown.loop.a] [--min-scenes 12] [--turns 4] [--min-lane-spots 3]

결과 폴더 = PNG 와 drive-frames.csv 가 있는 곳 (-WDCaptureDir). 로그는 기본으로 그 폴더의 capture.log (Windows 는 --log 로 -abslog 의 파일).
보는 것 (Mac·Windows 공통):
  - 주행 장면: 로그의 "[캡처] 주행 장면 NN <이름> | … | 파일 <이름>.png" 줄마다 그 PNG 가 있고 비어 있지 않다. 번호가 1 부터 빠짐없이 이어지고
    --min-scenes 이상이다.
  - 복귀 자리 장면: "[캡처] 자리 NN <이름> | … | 파일 <추적>.png, <위>.png" 줄마다 두 PNG 가 있고 --min-lane-spots 이상이다 (자리 캡처와 같은 줄 꼴).
  - 프레임 통계: "[캡처] 주행 프레임 | <구간> | 표본 N | 중앙값 … · 95% … · 최대 …" 줄이 전체 · 직선 · 회전 1 ~ --turns 에 하나씩 있고 표본이 0 보다 크다.
    무엇을 잰 것인지 적은 줄("주행 프레임 시간의 뜻")이 있다.
  - 프레임 표: drive-frames.csv 가 있고 머리줄이 맞고, 제외하지 않은 줄 수가 "전체" 의 표본 수와 같다.
  - 주행 결과: "[캡처] 주행 결과: 완주 1" 이다. "주행 캡처를 멈춥니다" · "운전자가 완주하지 못했습니다" · "자리 캡처를 멈춥니다" 줄이 없다.
  - "주행 캡처 파일 N개 저장 확인" 줄이 있다.
  - "주행 캡처 끝: 타일셋 로드 시작 A회 (시작 때 B회)" 에서 A = B 다 (차가 달리는 것만으로 타일셋을 다시 만들지 않았다).
  - 과제 (WD-059): 로그의 "[캡처] 주행 계획: 과제 <id> … 주행 장면 N장 + 복귀 자리 M곳" 과 "주행 계획 회전 K: …" 줄이 말하는 만큼 장면 · 복귀 자리 · 회전 통계가
    있다. 복귀 자리 수는 이 도구가 과제별로 정해 둔 값(EXPECTED_LANE_SPOTS — A 3곳, B 5곳, 열린 과제 1곳)과 같아야 한다. "주행 계획 메모" 줄은 알림(NOTE)으로 올린다. 열린 과제(OPEN_DRILL_SCENES, WD-062)는
    회전마다 세 장이 아니라 고르게 나눈 장면 12장이고 회전 통계가 없어야 한다. --drill 을 주면 달린 과제가 그것이어야 한다. 계획 줄이 없는 로그는 위의 최솟값으로만 본다.
첫 줄이 판정(OK: … / FAILED: …), 종료 코드 0 / 1. 그 아래에 구간별 프레임 통계, 주행 결과, 장면마다 한 줄을 적는다.
프레임 시간이 좋은지 나쁜지, 그림의 내용(차가 차로 안인가, 타일이 따라 들어오는가)은 판정하지 않는다 — 수치는 사람이 읽고, 그림은 다른 눈이 본다
(docs/management/SCREEN_REVIEW.md 8절). 게임의 도착 판정이 없었던 것(완주는 했는데 체크포인트를 놓침)은 실패로 보지 않고 알림으로 적는다.
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import check_spot_capture as csc  # noqa: E402

SCENE_RE = re.compile(r"\[캡처\] 주행 장면 (\d+) (\S+) \| (.*?) \| 파일 (\S+\.png)")
STAT_RE = re.compile(r"\[캡처\] 주행 프레임 \| ([^|]+?) \| 표본 (\d+) \| 중앙값 ([\d.]+) ms · 95% ([\d.]+) ms · 최대 ([\d.]+) ms · 평균 ([\d.]+) ms(.*)")
RESULT_RE = re.compile(r"\[캡처\] 주행 결과: 완주 (\d) \| (.*)")
END_RE = re.compile(r"\[캡처\] 주행 캡처 끝: 타일셋 로드 시작 (\d+)회 \(시작 때 (\d+)회\)")
PLAN_RE = re.compile(r"\[캡처\] 주행 계획: 과제 (\S+) .*주행 장면 (\d+)장 \+ 복귀 자리 (\d+)곳")
PLAN_TURN_RE = re.compile(r"\[캡처\] 주행 계획 회전 (\d+): .* 으로 (좌회전|우회전) ")
MEMO_RE = re.compile(r"\[캡처\] 주행 계획 메모: (.*)")
# 과제별 복귀 자리 수. 로그의 계획 줄은 게임이 스스로 센 것이라, 자리를 못 만들면 계획도 함께 줄어 어긋남이 드러나지 않는다 (CONSULT-054 5-1).
# 시험 WorldDrive.Functional.MapDrive.Plan · PlanB 가 고정한 수와 같다 — 과제의 길을 바꾸면 함께 고친다.
EXPECTED_LANE_SPOTS = {"downtown.loop.a": 3, "downtown.loop.b": 5, "ocean.northbound": 1}
# 열린 과제 (WD-062): 회전마다 세 장이 아니라 경로를 고르게 나눈 자리에서 찍는다 — 장면 수를 정해 두고, 회전 통계는 없다 (시험 WorldDrive.Functional.MapDrive.PlanOpen).
OPEN_DRILL_SCENES = {"ocean.northbound": 12}
CSV_NAME = "drive-frames.csv"
CSV_HEADER = "frame,real_s,frame_ms,world_dt_ms,segment,excluded,ref_progress_m,route_progress_m,speed_kmh,cross_track_cm,tile_progress,shot"


def read_csv(path):
    """(문제, 줄 수, 제외하지 않은 줄 수)."""
    if not os.path.isfile(path) or os.path.getsize(path) <= 0:
        return "missing or empty: %s" % CSV_NAME, 0, 0
    with open(path, "r", encoding="utf-8-sig", errors="replace") as f:
        lines = [line.rstrip("\r\n") for line in f if line.strip()]
    if not lines or lines[0] != CSV_HEADER:
        return "%s header is not the expected one" % CSV_NAME, 0, 0
    columns = CSV_HEADER.count(",") + 1
    excluded_at = CSV_HEADER.split(",").index("excluded")
    kept = 0
    for number, line in enumerate(lines[1:], start=2):
        parts = line.split(",")
        if len(parts) != columns:
            return "%s line %d has %d columns (expected %d)" % (CSV_NAME, number, len(parts), columns), len(lines) - 1, kept
        kept += 0 if parts[excluded_at] == "1" else 1
    return None, len(lines) - 1, kept


def check(run_dir, log_path, min_scenes=12, turns=4, min_lane_spots=3, drill=None):
    """(문제 목록, 알림 목록, 정보). 정보 = dict(scenes, spots, stats, result, plan)."""
    problems, notes = [], []
    info = {"scenes": [], "spots": [], "stats": {}, "result": None, "plan": None}
    if not os.path.isdir(run_dir):
        return ["result folder not found: %s" % run_dir], notes, info
    if not os.path.isfile(log_path):
        return ["log not found: %s" % log_path], notes, info
    text = csc.read_log(log_path)
    scenes, spots, stats = [], [], {}
    scene_seen, spot_seen = set(), set()
    saved = meaning = False
    stopped = []
    ends = []
    result = None
    plan, plan_turns = None, {}
    for line in text.splitlines():
        # 시험의 오류 줄 — 자동화 제어기(LogAutomationController)가 적는다
        for mark in ("주행 캡처를 멈춥니다", "운전자가 완주하지 못했습니다", "자리 캡처를 멈춥니다"):
            if mark in line and mark not in stopped:
                stopped.append(mark)
        if "LogAutomationController" in line:
            continue   # 그 밖의 줄은 제어기가 한 번 더 적은 것이라 세지 않는다
        if "[캡처] 주행 캡처 파일" in line and "저장 확인" in line:
            saved = True
        if "[캡처] 주행 프레임 시간의 뜻" in line:
            meaning = True
        m = PLAN_RE.search(line)
        if m:
            plan = {"drill": m.group(1), "scenes": int(m.group(2)), "spots": int(m.group(3))}
        m = MEMO_RE.search(line)
        if m:
            notes.append("plan memo: %s" % m.group(1).strip())
        m = PLAN_TURN_RE.search(line)
        if m:
            plan_turns[int(m.group(1))] = m.group(2)
        m = END_RE.search(line)
        if m:
            ends.append((int(m.group(1)), int(m.group(2))))
        m = RESULT_RE.search(line)
        if m:
            result = {"completed": m.group(1) == "1", "detail": m.group(2)}
        m = STAT_RE.search(line)
        if m:
            stats[m.group(1).strip()] = {"samples": int(m.group(2)), "median": float(m.group(3)), "p95": float(m.group(4)), "max": float(m.group(5)), "mean": float(m.group(6)),
                                         "partial": "완주하지 못한" in m.group(7)}
        m = SCENE_RE.search(line)
        if m and int(m.group(1)) not in scene_seen:
            scene_seen.add(int(m.group(1)))
            scenes.append({"number": int(m.group(1)), "name": m.group(2), "detail": m.group(3), "file": m.group(4)})
        m = csc.SPOT_RE.search(line)
        if m and int(m.group(1)) not in spot_seen:
            spot_seen.add(int(m.group(1)))
            spots.append({"number": int(m.group(1)), "name": m.group(2), "detail": m.group(3), "chase": m.group(4), "top": m.group(5)})
    scenes.sort(key=lambda s: s["number"])
    spots.sort(key=lambda s: s["number"])
    if plan:
        plan["turns"] = [plan_turns[k] for k in sorted(plan_turns)]
        open_scenes = OPEN_DRILL_SCENES.get(plan["drill"])
        turns = 0 if open_scenes else max(turns, len(plan_turns))
        if open_scenes:
            min_lane_spots = min(min_lane_spots, EXPECTED_LANE_SPOTS.get(plan["drill"], min_lane_spots))
    info.update(scenes=scenes, spots=spots, stats=stats, result=result, plan=plan)

    # 과제와 계획
    if drill and not plan:
        problems.append("no '주행 계획: 과제 …' line, so the drill (%s) cannot be confirmed" % drill)
    elif drill and plan["drill"] != drill:
        problems.append("the drill driven was %s, not %s" % (plan["drill"], drill))
    if plan and not stopped:
        if open_scenes:
            if len(scenes) != plan["scenes"] or len(scenes) != open_scenes or plan_turns:
                problems.append("%s must have %d evenly spaced scenes and no turns, but the plan says %d scenes and %d turns, and the log has %d scenes"
                                % (plan["drill"], open_scenes, plan["scenes"], len(plan_turns), len(scenes)))
        elif len(scenes) != plan["scenes"] or len(scenes) != 3 * len(plan_turns):
            problems.append("the plan says %d scenes and %d turns, but the log has %d scenes" % (plan["scenes"], len(plan_turns), len(scenes)))
        if len(spots) != plan["spots"]:
            problems.append("the plan says %d lane spots, but the log has %d" % (plan["spots"], len(spots)))
    if plan:
        expected = EXPECTED_LANE_SPOTS.get(plan["drill"])
        if expected is None:
            notes.append("no expected lane-spot count is set for %s (EXPECTED_LANE_SPOTS)" % plan["drill"])
        elif not stopped and len(spots) != expected:
            problems.append("%s must have %d lane spots, but the log has %d" % (plan["drill"], expected, len(spots)))

    if "주행 캡처를 멈춥니다" in stopped:
        problems.append("the capture stopped early (log has '주행 캡처를 멈춥니다' — tileset reload, request-storm breaker, the map went away, or the path could not be prepared)")
    if "운전자가 완주하지 못했습니다" in stopped:
        problems.append("the driver did not finish the loop (log has '운전자가 완주하지 못했습니다' — the line says where it stopped)")
    if "자리 캡처를 멈춥니다" in stopped:
        problems.append("the lane-spot scenes stopped early (log has '자리 캡처를 멈춥니다')")

    # 주행 장면
    if not scenes:
        problems.append("no drive scene lines in the log ('[캡처] 주행 장면 NN …'). Was -WDCaptureDrive given, on the real map with the network surface?")
    elif len(scenes) < min_scenes:
        problems.append("only %d drive scenes (need at least %d)" % (len(scenes), min_scenes))
    numbers = [s["number"] for s in scenes]
    if numbers and numbers != list(range(1, len(numbers) + 1)):
        problems.append("drive scene numbers are not 1..%d without gaps: %s" % (len(numbers), numbers))
    for s in scenes:
        if s["file"] != "cesium_drive_%02d_%s.png" % (s["number"], s["name"]):
            problems.append("drive scene file name does not match its line: %s" % s["file"])
        if "다 들어오지 않음" in s["detail"]:
            notes.append("scene %02d %s was shot with tiles still loading" % (s["number"], s["name"]))
    # 복귀 자리 장면
    if len(spots) < min_lane_spots:
        problems.append("only %d lane-spot lines ('[캡처] 자리 NN …'; need at least %d)" % (len(spots), min_lane_spots))
    spot_numbers = [s["number"] for s in spots]
    if spot_numbers and spot_numbers != list(range(1, len(spot_numbers) + 1)):
        problems.append("lane-spot numbers are not 1..%d without gaps: %s" % (len(spot_numbers), spot_numbers))
    wanted = [("scene %02d" % s["number"], s["file"]) for s in scenes]
    wanted += [("lane spot %02d" % s["number"], f) for s in spots for f in (s["chase"], s["top"])]
    names = [f for _, f in wanted]
    if len(set(names)) != len(names):
        problems.append("file names repeat")
    for label, name in wanted:
        path = os.path.join(run_dir, name)
        if os.path.basename(name) != name or not os.path.isfile(path) or os.path.getsize(path) <= 0:
            problems.append("missing or empty: %s (%s)" % (name, label))

    # 프레임 통계
    if not meaning and (scenes or stats):
        problems.append("no '주행 프레임 시간의 뜻' line (the log does not say what was measured)")
    labels = ["전체", "직선"] + ["회전 %d" % i for i in range(1, turns + 1)]
    for label in labels:
        if label not in stats:
            problems.append("no frame-time line for '%s' ('[캡처] 주행 프레임 | %s | 표본 …')" % (label, label))
        elif stats[label]["samples"] <= 0:
            problems.append("frame-time line for '%s' has no samples" % label)
        elif not stats[label]["median"] <= stats[label]["p95"] <= stats[label]["max"]:
            problems.append("frame-time line for '%s' is not ordered (median <= p95 <= max)" % label)
    # 프레임 표
    csv_problem, rows, kept = read_csv(os.path.join(run_dir, CSV_NAME))
    if csv_problem:
        problems.append(csv_problem)
    elif "전체" in stats and kept != stats["전체"]["samples"]:
        problems.append("%s has %d rows not excluded, but the log line for '전체' says %d samples" % (CSV_NAME, kept, stats["전체"]["samples"]))
    info["csv_rows"] = rows

    # 주행 결과
    if result is None:
        if not stopped:
            problems.append("no '주행 결과' line (the run did not reach the end of the drive)")
    elif not result["completed"]:
        if "운전자가 완주하지 못했습니다" not in stopped:
            problems.append("the drive result line says the loop was not finished (완주 0)")
    else:
        if "도착 0" in result["detail"]:
            notes.append("the driver reached the end of its path, but the game did not judge an arrival (see the result line — checkpoints)")
        m = re.search(r"100% 미만이던 프레임 (\d+) / (\d+)", result["detail"])
        if m and int(m.group(1)) > 0:
            notes.append("tiles were still loading in %s of %s frames while driving" % (m.group(1), m.group(2)))
    if (scenes or stats) and not saved and not stopped:
        problems.append("no '주행 캡처 파일 … 저장 확인' line (the run did not reach the end)")
    if not ends:
        if (scenes or stats) and not stopped:
            problems.append("no '주행 캡처 끝: 타일셋 로드 시작' line")
    elif ends[-1][0] != ends[-1][1]:
        problems.append("tileset load starts changed during the capture: %d -> %d (driving must not reload the tileset)" % (ends[-1][1], ends[-1][0]))
    return problems, notes, info


def main(argv=None):
    ap = argparse.ArgumentParser(description="Judge a map-drive capture folder (WD-055).")
    ap.add_argument("run_dir")
    ap.add_argument("--log", default=None, help="engine log (default: <run_dir>/capture.log)")
    ap.add_argument("--drill", default=None, help="drill id that must have been driven (e.g. downtown.loop.b)")
    ap.add_argument("--min-scenes", type=int, default=12)
    ap.add_argument("--turns", type=int, default=4, help="number of turns that must each have a frame-time line")
    ap.add_argument("--min-lane-spots", type=int, default=3)
    ap.add_argument("--require-lost-summary", action="store_true", help="fail when the log has no '받지 못한 타일' summary line (for new runs on the real map, WD-074)")
    args = ap.parse_args(argv)
    log_path = args.log or os.path.join(args.run_dir, "capture.log")
    problems, notes, info = check(args.run_dir, log_path, args.min_scenes, args.turns, args.min_lane_spots, args.drill)
    lost_problems, lost_report, lost_last = csc.lost_tiles(args.run_dir, log_path, args.require_lost_summary)
    problems += lost_problems + csc.drive_map_on_google(log_path)
    out = sys.stdout
    try:
        out.reconfigure(encoding="utf-8", errors="replace")   # Windows 콘솔 코드 페이지에서도 한글 줄이 죽지 않게
    except (AttributeError, ValueError):
        pass
    scenes, spots, stats = info["scenes"], info["spots"], info["stats"]
    if problems:
        out.write("FAILED: %s\n" % "; ".join(problems))
    else:
        out.write("OK: %d drive scenes + %d lane spots (%d PNG files), %d frame-time lines, %s with %d rows, tileset load starts unchanged\n"
                  % (len(scenes), len(spots), len(scenes) + len(spots) * 2, len(stats), CSV_NAME, info.get("csv_rows", 0)))
    if info["plan"]:
        out.write("drill: %s (%s)\n" % (info["plan"]["drill"], " · ".join(info["plan"]["turns"]) or "열린 과제 — 고르게 나눈 장면"))
    for line in lost_report:
        out.write(line + "\n")
    for note in notes:
        out.write("NOTE: %s\n" % note)
    if stats:
        out.write("frame time (ms) — what was measured is in the log line '주행 프레임 시간의 뜻'\n")
        for label, s in stats.items():
            out.write("  %-8s samples %6d | median %8.2f | p95 %8.2f | max %8.2f | mean %8.2f%s\n"
                      % (label, s["samples"], s["median"], s["p95"], s["max"], s["mean"], "  <-- PARTIAL (the drive was not finished)" if s["partial"] else ""))
    if info["result"]:
        out.write("drive: 완주 %d | %s\n" % (1 if info["result"]["completed"] else 0, info["result"]["detail"]))
    for scene in scenes:
        picked = [p.strip() for p in scene["detail"].split("|") if p.strip().startswith(("회전", "경로를", "속도", "타일", "기준 경로에서", "엣지", "교차로", "면 밖"))]
        out.write("  %02d %-16s %s\n" % (scene["number"], scene["name"], " | ".join(picked)))
    for spot in spots:
        out.write(csc.summarize(spot) + "\n")
    for line in lost_last:   # 래퍼의 결과 줄 바로 앞에 오게 맨 끝에
        out.write(line + "\n")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
