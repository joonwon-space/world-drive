#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""주행 기록(drive.csv, WD-019) 요약. 사람이 운전한 뒤 폴더 하나만 돌려주면 무슨 일이 있었는지 한 쪽으로 본다.

  python3 Scripts/Dev/summarize_drive_log.py <drive.csv 또는 그 폴더> [--window 5]
      폴더를 주면 그 안의 drive.csv, drive-2.csv … 를 차례로 요약한다 (한 실행에서 월드가 다시 열리면 기록이 나뉜다).
  python3 Scripts/Dev/summarize_drive_log.py --self-test

내는 것: 주행 시간·거리·최고 속도, 프레임 시간(평균·최대·최소, 아주 짧은 프레임 수), 변속 횟수와 짧은 간격의 왕복 변속,
사건 목록, 표시(MARK)마다 앞뒤 N초의 속도·기어·rpm·입력.
값을 제안하지 않는다 — 있었던 일만 적는다. 표준 라이브러리만 쓴다.
"""
import argparse
import csv
import io
import os
import sys

COLUMNS = ["kind", "world_s", "real_s", "dt_s", "x_m", "y_m", "z_m", "yaw_deg", "speed_kmh", "gear", "rpm", "throttle",
           "brake", "steer", "handbrake", "wheels_contact", "input", "camera", "event", "text"]
# 이보다 짧은 프레임은 물리가 불안정해질 수 있다고 알려진 구간 (KNOWN_ISSUES KI-11: 극소 dt)
TINY_DT = 0.002
# 이 시간 안에 올렸다 내리면(또는 반대) 왕복 변속으로 센다 (KI-16)
HUNT_SECONDS = 3.0


def find_logs(path):
    """파일이면 그것 하나, 폴더면 drive.csv, drive-2.csv … 를 번호 순서로."""
    if not os.path.isdir(path):
        return [path]
    found = []
    for name in os.listdir(path):
        if name == "drive.csv":
            found.append((1, name))
        elif name.startswith("drive-") and name.endswith(".csv") and name[6:-4].isdigit():
            found.append((int(name[6:-4]), name))
    return [os.path.join(path, name) for _, name in sorted(found)]


def load(path):
    with io.open(path, encoding="utf-8", newline="") as f:
        rows = list(csv.reader(f))
    if not rows or rows[0] != COLUMNS:
        raise ValueError("주행 기록의 머리줄이 아닙니다: %s" % path)
    samples, events, bad = [], [], 0
    for r in rows[1:]:
        if len(r) != len(COLUMNS):
            bad += 1
            continue
        d = dict(zip(COLUMNS, r))
        try:
            d["world_s"] = float(d["world_s"])
            d["real_s"] = float(d["real_s"])
            if d["kind"] == "S":
                for k in ("dt_s", "x_m", "y_m", "z_m", "speed_kmh", "rpm", "throttle", "brake", "steer"):
                    d[k] = float(d[k])
                d["gear"] = int(d["gear"])
                d["wheels_contact"] = int(d["wheels_contact"])
                samples.append(d)
            elif d["kind"] == "E":
                events.append(d)
            else:
                bad += 1
        except ValueError:
            bad += 1
    return samples, events, bad


def clock(seconds):
    return "%02d:%04.1f" % (int(seconds // 60), seconds % 60)


# 차를 옮기거나 세우는 사건: 그 뒤의 단 변화(대개 1단으로 강제 복귀)는 주행 중의 변속이 아니다.
BREAK_EVENTS = ("RESET", "RECOVERY", "LAP_VOID", "ROUTE_RESTART", "DRILL", "PAUSE", "START")
# 사건 뒤 이 시간 동안의 단 변화는 세지 않는다: 강제로 넣은 1단이 기록의 기어 값에 나타나기까지 몇 프레임 걸린다
# (목표 단을 바꾸는 것과 현재 단 출력이 갱신되는 것이 따로다).
BREAK_GRACE_SECONDS = 1.0


def gear_shifts(samples, events=()):
    """전진 단 사이의 변속 묶음들. 중립 0 은 변속 중의 순간값이라 건너뛴다. 후진과 차를 옮기는 사건에서는 묶음을 끊는다
    (그 앞뒤를 이어 "변속" 으로 세지 않는다). [[(world_s, from, to), …], …]"""
    breaks = sorted(e["world_s"] for e in events if e["event"] in BREAK_EVENTS)
    runs, run, last, bi, quiet_until = [], [], None, 0, -1.0
    for s in samples:
        while bi < len(breaks) and breaks[bi] <= s["world_s"]:
            quiet_until = breaks[bi] + BREAK_GRACE_SECONDS
            bi += 1
            last = None
            if run:
                runs.append(run)
                run = []
        if s["world_s"] < quiet_until:
            last = None
            continue
        g = s["gear"]
        if g < 0:
            last = None
            if run:
                runs.append(run)
                run = []
            continue
        if g == 0:
            continue
        if last is not None and g != last:
            run.append((s["world_s"], last, g))
        last = g
    if run:
        runs.append(run)
    return runs


def hunting(runs):
    """한 묶음 안에서, 변속한 뒤 HUNT_SECONDS 안에 원래 단으로 되돌아온 횟수 (2→3→2→3 은 2회)."""
    n = 0
    for run in runs:
        for a, b in zip(run, run[1:]):
            if b[0] - a[0] <= HUNT_SECONDS and b[2] == a[1]:
                n += 1
    return n


def window_text(samples, t, before, after):
    w = [s for s in samples if t - before <= s["world_s"] <= t + after]
    if not w:
        return "    (이 구간의 프레임 줄이 없음)"
    pre = [s for s in w if s["world_s"] <= t] or w
    post = [s for s in w if s["world_s"] > t] or w
    # 기록의 처음·끝 가까이에서 누르면 앞뒤 시간이 모자란다 — 실제로 있는 만큼만 말한다.
    got_before = max(0.0, t - w[0]["world_s"])
    got_after = max(0.0, w[-1]["world_s"] - t)
    sp = [s["speed_kmh"] for s in w]
    gears = []
    for s in w:
        if s["gear"] != 0 and (not gears or gears[-1] != s["gear"]):
            gears.append(s["gear"])
    air = sum(1 for s in w if s["wheels_contact"] < 4)
    lines = [
        "    속도 km/h: %.1f초 전 %.0f → 표시 때 %.0f → %.1f초 뒤 %.0f (구간 최저 %.0f, 최고 %.0f)"
        % (got_before, pre[0]["speed_kmh"], pre[-1]["speed_kmh"], got_after, post[-1]["speed_kmh"], min(sp), max(sp)),
        "    기어 %s, rpm %.0f~%.0f" % ("→".join(str(g) for g in gears) or "-", min(s["rpm"] for s in w), max(s["rpm"] for s in w)),
        "    입력 평균: 액셀 %.2f, 브레이크 %.2f, 조향 %+.2f (최대 |조향| %.2f)%s"
        % (sum(s["throttle"] for s in w) / len(w), sum(s["brake"] for s in w) / len(w), sum(s["steer"] for s in w) / len(w),
           max(abs(s["steer"]) for s in w), ", 핸드브레이크 사용" if any(s["handbrake"] == "1" for s in w) else ""),
        "    위치 (%.0f, %.0f) m, 바퀴가 뜬 프레임 %d/%d" % (pre[-1]["x_m"], pre[-1]["y_m"], air, len(w)),
    ]
    return "\n".join(lines)


def lap_text(events):
    """한 바퀴 과제의 사건(LAP_START·LAP_VOID, WD-058) — 과제마다 한 줄. 없으면 빈 문자열 (예전 기록 — ARRIVED 만으로는 어느 과제인지 알 수 없다).
    과제는 START 의 drill= 과 그 뒤의 DRILL 사건으로 안다 (WD-059). 모르면 이름 없이 적는다."""
    drill, laps = "", {}   # 과제 → [시작, 그중 연습 바퀴, 무효] (처음 나온 순서)
    for e in events:
        if e["event"] == "START":
            named = [w[len("drill="):] for w in e["text"].split() if w.startswith("drill=")]
            drill = named[0] if named and named[0] != "none" else ""
        elif e["event"] == "DRILL":
            drill = e["text"].strip()
        elif e["event"] == "LAP_START":
            count = laps.setdefault(drill, [0, 0, 0])
            count[0] += 1
            count[1] += 1 if "rolling=1" in e["text"].split() else 0
        elif e["event"] == "LAP_VOID":
            laps.setdefault(drill, [0, 0, 0])[2] += 1
    return "\n".join("  한 바퀴%s: 시작 %d회 (정지 출발 %d, 달리며 시작한 연습 바퀴 %d — 기록 안 함), 무효 %d회"
                     % (" " + name if name else "", starts, starts - rolling, rolling, voids) for name, (starts, rolling, voids) in laps.items())


def summarize(samples, events, bad, window):
    out = []
    if not samples:
        return "프레임 줄이 없습니다 (기록이 시작되자마자 끝났습니다)."
    world = samples[-1]["world_s"] - samples[0]["world_s"]
    real = samples[-1]["real_s"] - samples[0]["real_s"]
    dist = sum(abs(s["speed_kmh"]) / 3.6 * s["dt_s"] for s in samples)
    dts = [s["dt_s"] for s in samples if s["dt_s"] > 0]
    # 일시정지 시간은 PAUSE·RESUME 사건의 실제 시각으로 센다 (월드 시간과 실제 시간의 차이에는 프레임 지연 등 다른 것도 섞인다).
    paused, pause_at = 0.0, None
    for e in events:
        if e["event"] == "PAUSE":
            pause_at = e["real_s"]
        elif e["event"] in ("RESUME", "END") and pause_at is not None:
            paused += e["real_s"] - pause_at  # 멈춘 채 끝냈으면 END 에서 닫는다
            pause_at = None
    start = [e for e in events if e["event"] == "START"]
    end = [e for e in events if e["event"] == "END"]
    if start and end:
        real = end[-1]["real_s"] - start[0]["real_s"]  # 멈춘 동안에는 프레임 줄이 없으므로 사건 시각으로 잰다
    out.append("주행 기록 요약%s" % (" — " + start[0]["text"] if start else ""))
    out.append("  시간: 주행(월드) %s, 실제 %s, 그중 일시정지 %s, 프레임 %d줄%s"
               % (clock(world), clock(real), clock(paused), len(samples), ", 읽지 못한 줄 %d" % bad if bad else ""))
    speeds = [s["speed_kmh"] for s in samples]
    out.append("  거리 약 %.0f m, 최고 속도 %.0f km/h%s, 평균 %.0f km/h"
               % (dist, max(speeds), " (후진 최고 %.0f km/h)" % -min(speeds) if min(speeds) < -1.0 else "",
                  dist / world * 3.6 if world > 0 else 0.0))
    if dts:
        avg = sum(dts) / len(dts)
        tiny = sum(1 for d in dts if d < TINY_DT)
        slow = sum(1 for d in dts if d > 1.0 / 20.0)
        out.append("  프레임 시간: 평균 %.1f ms (약 %.0f fps), 최대 %.1f ms, 최소 %.2f ms — 20 fps 아래 %d프레임, %.0f ms 미만 %d프레임"
                   % (avg * 1000, 1.0 / avg, max(dts) * 1000, min(dts) * 1000, slow, TINY_DT * 1000, tiny))
    runs = gear_shifts(samples, events)
    out.append("  변속 %d회 (그중 %.0f초 안에 되돌아온 왕복 %d회 — 리셋·복귀·후진 앞뒤는 세지 않음)"
               % (sum(len(r) for r in runs), HUNT_SECONDS, hunting(runs)))
    counts = {}
    for e in events:
        counts[e["event"]] = counts.get(e["event"], 0) + 1
    out.append("  사건: " + (", ".join("%s %d" % (k, counts[k]) for k in sorted(counts)) or "없음"))
    if lap_text(events):
        out.append(lap_text(events))
    if "END" not in counts:
        out.append("  ※ END 사건이 없습니다 — 게임이 정상 종료되지 않았을 수 있습니다(강제 종료·충돌).")
    notable = [e for e in events if e["event"] not in ("START", "END", "MARK")]
    if notable:
        out.append("")
        out.append("사건 순서")
        for e in notable:
            out.append("  %s  %s %s" % (clock(e["world_s"] - samples[0]["world_s"]), e["event"], e["text"]))
    marks = [e for e in events if e["event"] == "MARK"]
    out.append("")
    out.append("표시 %d개 (앞 %.0f초 ~ 뒤 %.0f초)" % (len(marks), window, window))
    for e in marks:
        out.append("  %s  %s" % (clock(e["world_s"] - samples[0]["world_s"]), e["text"]))
        out.append(window_text(samples, e["world_s"], window, window))
    return "\n".join(out)


def self_test():
    def s(t, speed, gear, thr=0.0, dt=1 / 60.0, contact=4):
        return {"kind": "S", "world_s": t, "real_s": t, "dt_s": dt, "x_m": t * 10, "y_m": 0.0, "z_m": 0.0, "yaw_deg": "0",
                "speed_kmh": speed, "gear": gear, "rpm": 1000 + speed * 30, "throttle": thr, "brake": 0.0, "steer": 0.1,
                "handbrake": "0", "wheels_contact": contact, "input": "Keyboard", "camera": "chase", "event": "", "text": ""}
    samples = []
    for i in range(1200):  # 20초, 60 fps. 300번째 프레임 하나만 아주 짧다.
        t = i / 60.0
        gear = 1 if t < 4 else 2 if t < 8 else 3 if t < 9 else 2 if t < 10 else 3
        samples.append(s(t, min(t * 5, 60), gear, thr=1.0, dt=0.001 if i == 300 else 1 / 60.0))
    events = [{"kind": "E", "world_s": 6.0, "real_s": 6.0, "event": "MARK", "text": "#1 speed=30 gear=2"},
              {"kind": "E", "world_s": 12.0, "real_s": 12.0, "event": "PAUSE", "text": ""}]
    ok = True

    def check(name, cond):
        nonlocal ok
        if not cond:
            ok = False
            print("FAIL: " + name)
    runs = gear_shifts(samples)
    check("변속 4회 (1→2→3→2→3)", [[(a, b) for _, a, b in r] for r in runs] == [[(1, 2), (2, 3), (3, 2), (2, 3)]])
    check("왕복 2회 (3→2, 2→3 이 각각 3초 안에 되돌아옴)", hunting(runs) == 2)
    # 리셋으로 3단 → 1단이 된 것은 변속이 아니다. 후진을 사이에 둔 2 → 1 도 잇지 않는다.
    def g(t, gear):
        return s(t, 30, gear)
    reset_case = [g(0, 2), g(1, 3), g(2, 3), g(2.1, 1), g(3, 2)]
    r = gear_shifts(reset_case, [{"event": "RESET", "world_s": 2.05}])
    check("리셋 앞뒤를 잇지 않는다", [[(a, b) for _, a, b in x] for x in r] == [[(2, 3)]] and hunting(r) == 0)
    # 리셋 사건 뒤 몇 프레임은 기어 값이 아직 3단이다가 1단이 된다 — 그것도 변속으로 세지 않는다.
    lag = [g(0, 2), g(1, 3), g(2.0, 3), g(2.06, 3), g(2.10, 1), g(3.2, 1), g(4, 2)]
    r2 = gear_shifts(lag, [{"event": "RESET", "world_s": 2.05}])
    check("리셋 뒤 늦게 나타난 1단은 변속이 아니다", [[(a, b) for _, a, b in x] for x in r2] == [[(2, 3)], [(1, 2)]])
    ended_paused = summarize(samples, [{"kind": "E", "world_s": 0.0, "real_s": 0.0, "event": "START", "text": "map=T"},
                                       {"kind": "E", "world_s": 20.0, "real_s": 20.0, "event": "PAUSE", "text": ""},
                                       {"kind": "E", "world_s": 20.0, "real_s": 50.0, "event": "END", "text": ""}], 0, 5.0)
    check("멈춘 채 끝낸 기록의 시간", "실제 00:50.0" in ended_paused and "일시정지 00:30.0" in ended_paused)
    check("사건이 없으면 3→1 도 변속", sum(len(x) for x in gear_shifts(reset_case)) == 3)
    rev = gear_shifts([g(0, 2), g(1, -1), g(2, 1), g(3, 2)])
    check("후진 앞뒤를 잇지 않는다", [[(a, b) for _, a, b in x] for x in rev] == [[(1, 2)]])
    early = summarize(samples, [{"kind": "E", "world_s": 1.0, "real_s": 1.0, "event": "MARK", "text": "#1"}], 0, 5.0)
    check("기록 처음 가까이의 표시는 실제 앞 시간을 말한다", "1.0초 전" in early and "5.0초 뒤" in early)
    paused = summarize(samples, [{"kind": "E", "world_s": 3.0, "real_s": 3.0, "event": "PAUSE", "text": ""},
                                 {"kind": "E", "world_s": 3.0, "real_s": 13.5, "event": "RESUME", "text": ""}], 0, 5.0)
    check("일시정지 시간은 사건의 실제 시각으로", "일시정지 00:10.5" in paused)
    back = summarize([s(0, -12, -1), s(1, -15, -1), s(2, 5, 1)], [], 0, 5.0)
    check("후진 최고 속도", "후진 최고 15 km/h" in back)
    text = summarize(samples, events, 0, 5.0)
    check("표시 1개", "표시 1개" in text)
    check("표시 구간 기어 1→2→3", "기어 1→2→3" in text)
    check("아주 짧은 프레임 1개", "2 ms 미만 1프레임" in text)
    check("END 없음 경고", "END 사건이 없습니다" in text)
    check("표시 구간의 실제 앞뒤 시간", "5.0초 전" in text and "5.0초 뒤" in text)
    check("사건 순서에 PAUSE", "PAUSE" in text.split("사건 순서")[1])
    lap = [{"kind": "E", "world_s": float(t), "real_s": float(t), "event": n, "text": x} for t, n, x in (
        (1, "LAP_START", "rolling=0 clock_start_m=0.01"), (5, "RECOVERY", "count=1"), (5, "LAP_VOID", "passed=1/8 to_start_m=1124"),
        (9, "LAP_START", "rolling=1 clock_start_m=0.40"), (10, "SOMETHING_NEW", "a=1"))]
    lap_out = summarize(samples, lap, 0, 5.0)
    check("한 바퀴 사건 한 줄", lap_out.count("한 바퀴: 시작 2회 (정지 출발 1, 달리며 시작한 연습 바퀴 1 — 기록 안 함), 무효 1회") == 1)
    def ev(t, name, x):
        return {"kind": "E", "world_s": float(t), "real_s": float(t), "event": name, "text": x}
    two = lap_text([ev(0, "START", "map=T source=real_map build=x drill=downtown.loop.a"), ev(1, "LAP_START", "rolling=0"), ev(2, "LAP_VOID", "passed=1/8"), ev(3, "LAP_START", "rolling=1"),
                    ev(4, "DRILL", "downtown.loop.b"), ev(5, "LAP_START", "rolling=0"), ev(6, "DRILL", "network.free"), ev(7, "DRILL", "downtown.loop.a"), ev(8, "LAP_START", "rolling=0")])
    check("과제마다 한 줄 (A 로 돌아오면 이어서 센다)", two.split("\n") == [
        "  한 바퀴 downtown.loop.a: 시작 3회 (정지 출발 2, 달리며 시작한 연습 바퀴 1 — 기록 안 함), 무효 1회",
        "  한 바퀴 downtown.loop.b: 시작 1회 (정지 출발 1, 달리며 시작한 연습 바퀴 0 — 기록 안 함), 무효 0회"])
    check("모르는 사건도 그대로 싣는다", "SOMETHING_NEW a=1" in lap_out.split("사건 순서")[1] and "LAP_VOID passed=1/8" in lap_out)
    check("한 바퀴 사건이 없으면 줄도 없다", "한 바퀴:" not in text)
    check("빈 기록", "프레임 줄이 없습니다" in summarize([], [], 0, 5.0))
    # 파일로 한 바퀴: 쓰고 읽어 같은 요약이 나오는지
    import tempfile
    d = tempfile.mkdtemp(prefix="wd-drive-log-selftest-")
    p = os.path.join(d, "drive.csv")
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(COLUMNS)
        for r in samples:
            w.writerow([r[c] for c in COLUMNS])
        for e in events:
            w.writerow(["E", e["world_s"], e["real_s"]] + [""] * 15 + [e["event"], e["text"]])
        f.write("깨진 줄\n")
    with io.open(os.path.join(d, "drive-2.csv"), "w", encoding="utf-8", newline="") as f:
        f.write(",".join(COLUMNS) + "\n")
    with io.open(os.path.join(d, "drive-10.csv"), "w", encoding="utf-8", newline="") as f:
        f.write(",".join(COLUMNS) + "\n")
    with io.open(os.path.join(d, "other.csv"), "w", encoding="utf-8", newline="") as f:
        f.write("x\n")
    check("폴더의 기록을 번호 순서로", [os.path.basename(x) for x in find_logs(d)] == ["drive.csv", "drive-2.csv", "drive-10.csv"])
    check("파일을 주면 그것만", find_logs(p) == [p])
    for extra in ("drive-2.csv", "drive-10.csv", "other.csv"):
        os.remove(os.path.join(d, extra))
    s2, e2, bad = load(p)
    check("파일에서 읽은 프레임 수", len(s2) == len(samples))
    check("파일에서 읽은 사건 수", len(e2) == 2)
    check("깨진 줄 1개", bad == 1)
    os.remove(p)
    os.rmdir(d)
    print("RESULT: " + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description="주행 기록(drive.csv) 요약")
    ap.add_argument("path", nargs="?")
    ap.add_argument("--window", type=float, default=5.0, help="표시 앞뒤로 볼 시간 (초)")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if not args.path:
        ap.error("drive.csv 또는 그 폴더를 주십시오")
    logs = find_logs(args.path)
    if not logs:
        print("실패: 주행 기록(drive.csv)이 없습니다: %s" % args.path)
        return 1
    rc = 0
    for i, log in enumerate(logs):
        if len(logs) > 1:
            print("%s[%d/%d] %s" % ("\n" if i else "", i + 1, len(logs), os.path.basename(log)))
        try:
            samples, events, bad = load(log)
        except (OSError, ValueError) as e:
            print("실패: %s" % e)
            rc = 1
            continue
        print(summarize(samples, events, bad, args.window))
    return rc


if __name__ == "__main__":
    sys.exit(main())
