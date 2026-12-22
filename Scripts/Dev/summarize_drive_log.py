#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""주행 기록(drive.csv, WD-019) 요약. 사람이 운전한 뒤 폴더 하나만 돌려주면 무슨 일이 있었는지 한 쪽으로 본다.

  python3 Scripts/Dev/summarize_drive_log.py <drive.csv 또는 그 폴더> [--window 5]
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


def load(path):
    if os.path.isdir(path):
        path = os.path.join(path, "drive.csv")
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


def gear_shifts(samples):
    """전진 단 사이의 변속 (중립 0 은 변속 중의 순간값이라 건너뛴다). [(world_s, from, to)]"""
    shifts, last = [], None
    for s in samples:
        g = s["gear"]
        if g < 1:
            continue
        if last is not None and g != last:
            shifts.append((s["world_s"], last, g))
        last = g
    return shifts


def hunting(shifts):
    """올렸다가 HUNT_SECONDS 안에 같은 단으로 되돌아온 횟수."""
    n = 0
    for a, b in zip(shifts, shifts[1:]):
        if b[0] - a[0] <= HUNT_SECONDS and b[2] == a[1]:
            n += 1
    return n


def window_text(samples, t, before, after):
    w = [s for s in samples if t - before <= s["world_s"] <= t + after]
    if not w:
        return "    (이 구간의 프레임 줄이 없음)"
    pre = [s for s in w if s["world_s"] <= t] or w
    post = [s for s in w if s["world_s"] > t] or w
    sp = [s["speed_kmh"] for s in w]
    gears = []
    for s in w:
        if s["gear"] != 0 and (not gears or gears[-1] != s["gear"]):
            gears.append(s["gear"])
    air = sum(1 for s in w if s["wheels_contact"] < 4)
    lines = [
        "    속도 km/h: %.0f초 전 %.0f → 표시 때 %.0f → %.0f초 뒤 %.0f (구간 최저 %.0f, 최고 %.0f)"
        % (before, pre[0]["speed_kmh"], pre[-1]["speed_kmh"], after, post[-1]["speed_kmh"], min(sp), max(sp)),
        "    기어 %s, rpm %.0f~%.0f" % ("→".join(str(g) for g in gears) or "-", min(s["rpm"] for s in w), max(s["rpm"] for s in w)),
        "    입력 평균: 액셀 %.2f, 브레이크 %.2f, 조향 %+.2f (최대 |조향| %.2f)%s"
        % (sum(s["throttle"] for s in w) / len(w), sum(s["brake"] for s in w) / len(w), sum(s["steer"] for s in w) / len(w),
           max(abs(s["steer"]) for s in w), ", 핸드브레이크 사용" if any(s["handbrake"] == "1" for s in w) else ""),
        "    위치 (%.0f, %.0f) m, 바퀴가 뜬 프레임 %d/%d" % (pre[-1]["x_m"], pre[-1]["y_m"], air, len(w)),
    ]
    return "\n".join(lines)


def summarize(samples, events, bad, window):
    out = []
    if not samples:
        return "프레임 줄이 없습니다 (기록이 시작되자마자 끝났습니다)."
    world = samples[-1]["world_s"] - samples[0]["world_s"]
    real = samples[-1]["real_s"] - samples[0]["real_s"]
    dist = sum(abs(s["speed_kmh"]) / 3.6 * s["dt_s"] for s in samples)
    dts = [s["dt_s"] for s in samples if s["dt_s"] > 0]
    out.append("주행 기록 요약")
    out.append("  시간: 주행 %s (실제 %s — 차이는 일시정지), 프레임 %d줄%s"
               % (clock(world), clock(real), len(samples), ", 읽지 못한 줄 %d" % bad if bad else ""))
    out.append("  거리 약 %.0f m, 최고 속도 %.0f km/h, 평균 %.0f km/h"
               % (dist, max(s["speed_kmh"] for s in samples), dist / world * 3.6 if world > 0 else 0.0))
    if dts:
        avg = sum(dts) / len(dts)
        tiny = sum(1 for d in dts if d < TINY_DT)
        slow = sum(1 for d in dts if d > 1.0 / 20.0)
        out.append("  프레임 시간: 평균 %.1f ms (약 %.0f fps), 최대 %.1f ms, 최소 %.2f ms — 20 fps 아래 %d프레임, %.0f ms 미만 %d프레임"
                   % (avg * 1000, 1.0 / avg, max(dts) * 1000, min(dts) * 1000, slow, TINY_DT * 1000, tiny))
    shifts = gear_shifts(samples)
    out.append("  변속 %d회 (그중 %.0f초 안에 되돌아온 왕복 %d회)" % (len(shifts), HUNT_SECONDS, hunting(shifts)))
    counts = {}
    for e in events:
        counts[e["event"]] = counts.get(e["event"], 0) + 1
    out.append("  사건: " + (", ".join("%s %d" % (k, counts[k]) for k in sorted(counts)) or "없음"))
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
    shifts = gear_shifts(samples)
    check("변속 4회 (1→2→3→2→3)", [(a, b) for _, a, b in shifts] == [(1, 2), (2, 3), (3, 2), (2, 3)])
    check("왕복 2회 (3→2, 2→3 이 각각 3초 안에 되돌아옴)", hunting(shifts) == 2)
    text = summarize(samples, events, 0, 5.0)
    check("표시 1개", "표시 1개" in text)
    check("표시 구간 기어 1→2→3", "기어 1→2→3" in text)
    check("아주 짧은 프레임 1개", "2 ms 미만 1프레임" in text)
    check("END 없음 경고", "END 사건이 없습니다" in text)
    check("사건 순서에 PAUSE", "PAUSE" in text.split("사건 순서")[1])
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
    s2, e2, bad = load(d)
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
    try:
        samples, events, bad = load(args.path)
    except (OSError, ValueError) as e:
        print("실패: %s" % e)
        return 1
    print(summarize(samples, events, bad, args.window))
    return 0


if __name__ == "__main__":
    sys.exit(main())
