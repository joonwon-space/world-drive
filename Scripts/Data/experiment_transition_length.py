#!/usr/bin/env python3
"""
전이 길이 × 횡단 기울기 상한 실험 (WD-047, D-18 후속 — 측정만. 생성기의 기본값은 바꾸지 않는다).

  python3 -I Scripts/Data/experiment_transition_length.py --out <폴더>            # 변형 주행면·경로 목록을 만들고 기하 수치를 낸다
  python3 -I Scripts/Data/experiment_transition_length.py --out <폴더> --table    # (UE 실험을 돌린 뒤) 기하 + 주행 계측을 한 표로

"전이를 길게 하면 3% 의 DEM 충실도를 승차감 손해 없이 되찾는가" 에 답하려는 것이다.
변형 = transition_m 20 / 30 / 40 × through_cross_slope_max 1 / 2 / 3 %. 변형마다:
  <폴더>/t20_k1.json           전체 주행면 (형식은 그대로 — 게임이 읽는다)
  <폴더>/t20_k1.routes.json    그 주행면의 경로 목록 (export_surface_routes 와 같은 형식. 다리는 절단 단면에서 60 m 까지 — 변형끼리 같은 길이)
  <폴더>/geometry.json         변형별 기하 수치 (전체 면 + 표본 ③ · ⑤-b)
UE 쪽: WD_EXTRA_ARGS="-WDSurfaceDir=<폴더>" ./Scripts/mac-test.sh WDExperiment.Surface.TransitionRide → Saved/WD047/experiment-<변형>-60fps.csv
  (같은 차량·같은 속도·같은 경로로 ③ · ⑤-b 의 통과 도로 직진과 교차 도로에서 드나드는 회전·횡단을 잰다)
산출물은 커밋하지 않는다 (--out 은 Saved/ 아래나 임시 폴더). 네트워크 요청 없음. 표준 라이브러리만.
"""
import collections
import csv
import glob
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import road_surface as rs  # noqa: E402
import export_surface_routes as routes  # noqa: E402

TRANSITIONS = (20.0, 30.0, 40.0)
SLOPES = (0.01, 0.02, 0.03)
REACH_M = 60.0
CASES = collections.OrderedDict([
    ("case3", ("③ 6갈래 (Ocean Ave / Pico Blvd)", ["122563590"])),
    ("case5b", ("⑤-b 근접 군집 (Ocean Ave / Olympic Dr)", ["3260392217", "5997087198", "9956492667"])),
])


def name_of(t, k):
    return "t%d_k%d" % (int(t), int(round(k * 100)))


def geometry_of(doc, nw):
    """보고할 기하 수치만 추린다."""
    res = rs.check_all(doc, nw)
    fails, below = rs.verdict(res)
    dem = res["dem"]
    out = collections.OrderedDict([
        ("triangles", doc["triangle_count"]),
        ("verdict_fails", fails), ("verdict_below_goal", below),
        ("min_angle_deg", res["quality"]["min_angle_deg"]),
        ("max_normal_change_deg", res["quality"]["max_normal_change_deg"]),
        ("max_overshoot_mm", round(res["slopes"]["max_overshoot_m"] * 1000.0, 1)),
        ("max_cross_slope_transition", res["slopes"].get("max_cross_slope_transition")),
        ("max_cross_slope_junction", res["slopes"].get("max_cross_slope_junction")),
        ("wheel_step_mm_per_5cm", res["wheels"]["max_step_mm_per_5cm"]),
        ("wheel_grade_change_per_1m", res["wheels"]["max_grade_change_per_1m"]),
    ])
    for key in ("through_core", "through_transition", "link_transition", "cross_transition", "cross_core"):
        out[key + "_dem_mm"] = dem[key]
    return out


def build_variant(t, k, out_dir):
    saved = dict(rs.P)
    try:
        rs.P["transition_m"] = t
        rs.P["through_cross_slope_max"] = k
        nw = rs.Network()
        an = rs.Analysis(nw)
        doc = rs.build_network(an)
        text = rs.dumps(doc)
        name = name_of(t, k)
        path = os.path.join(out_dir, name + ".json")
        with open(path, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        geo = collections.OrderedDict([("network", geometry_of(doc, nw))])
        for case, (title, seeds) in CASES.items():
            try:
                geo[case] = geometry_of(rs.build_case(an, seeds, case, title), nw)
            except rs.SurfaceError as ex:
                geo[case] = {"error": str(ex)}
        # 경로 목록: 다리를 절단 단면에서 REACH_M 까지 (전이 길이와 무관하게 같은 길이)
        rs.P["stub_m"] = REACH_M - t
        rdoc = routes.build(nw, an, doc)
        rdoc["surface"] = collections.OrderedDict([("file", os.path.basename(path)), ("sha256", hashlib.sha256(text.encode("utf-8")).hexdigest())])
        with open(os.path.join(out_dir, name + ".routes.json"), "w", encoding="utf-8", newline="\n") as f:
            f.write(routes.dumps(rdoc))
        return name, geo
    finally:
        rs.P.clear()
        rs.P.update(saved)


def stat(d):
    """_dev_stats 의 결과에서 (중앙, 95%, 최대)."""
    if not isinstance(d, dict):
        return "-"
    return "%s / %s / %s" % (d.get("p50_mm"), d.get("p95_mm"), d.get("max_mm"))


def ride_rows(saved_dir, name):
    """UE 실험의 CSV 한 변형 → 과제 행들."""
    rows = []
    # 시험은 실행마다 새 하위 폴더에 쓴다 (Saved/WD047/<시각>-<PID>/) — 가장 나중 실행의 것을 쓴다
    found = sorted(glob.glob(os.path.join(saved_dir, "**", "experiment-%s-*.csv" % name), recursive=True), key=os.path.getmtime)
    for path in found[-1:]:
        with open(path, encoding="utf-8") as f:
            rows += [r for r in csv.DictReader(line for line in f if not line.startswith("#"))]
    return rows


def table(out_dir, saved_dir):
    with open(os.path.join(out_dir, "geometry.json"), encoding="utf-8") as f:
        geo = json.load(f, object_pairs_hook=collections.OrderedDict)
    lines = []
    lines.append("| 전이 길이 · 상한 | 법선 변화 (°) | 오버슈트 (mm) | 통과 갈래 전이 DEM 편차 (중앙 / 95% / 최대 mm) | 교차 도로 코어 DEM 편차 | 교차 갈래 전이 DEM 편차 | ③ 교차 도로 코어 최대 (mm) | ⑤-b 교차 도로 코어 최대 (mm) | 기하 판정 |")
    lines.append("|---|---|---|---|---|---|---|---|---|")
    for name, g in geo.items():
        n = g["network"]
        def worst(case):
            c = g.get(case, {}).get("cross_core_dem_mm")
            return c.get("max_mm") if isinstance(c, dict) else "-"
        lines.append("| %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
            name, n["max_normal_change_deg"], n["max_overshoot_mm"], stat(n["through_transition_dem_mm"]), stat(n["cross_core_dem_mm"]),
            stat(n["cross_transition_dem_mm"]), worst("case3"), worst("case5b"), "통과" if not n["verdict_fails"] else "실패: " + "; ".join(n["verdict_fails"])))
    lines.append("")
    lines.append("| 전이 길이 · 상한 | 과제 수 | 통과 도로 직진: 법선 속도 최대 (cm/s) ③ / ⑤-b | 직진: 법선 가속 100 ms 최대 (cm/s²) | 교차 도로 회전·횡단: 회전 구간 법선 속도 최대 (cm/s) | 회전·횡단: 법선 가속 100 ms 최대 | 회전·횡단: 직선 구간 법선 속도 최대 | 완주 / 복귀 |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for name in geo:
        rows = ride_rows(saved_dir, name)
        if not rows:
            lines.append("| %s | (UE 계측 없음) | | | | | | |" % name)
            continue
        def best(kind, part, col, group=None):
            vals = [float(r[col]) for r in rows if r["kind"] == kind and r["part"] == part and (group is None or r["group"] == group)]
            return max(vals) if vals else float("nan")
        groups = sorted({r["group"] for r in rows if r["kind"] == "exp_through"})
        jobs = [r for r in rows if r["part"] == "all" and r["kind"].startswith("exp_")]
        lines.append("| %s | %d | %s | %.0f | %.1f | %.0f | %.1f | %d / %d |" % (
            name, len(jobs), " / ".join("%.1f" % best("exp_through", "all", "normal_speed_max_cms", gid) for gid in groups),
            best("exp_through", "all", "normal_accel_100ms_max"), best("exp_cross", "turn", "normal_speed_max_cms"),
            best("exp_cross", "all", "normal_accel_100ms_max"), best("exp_cross", "straight", "normal_speed_max_cms"),
            sum(int(r["completed"]) for r in jobs), sum(int(r["recoveries"]) for r in jobs)))
    text = "\n".join(lines) + "\n"
    with open(os.path.join(out_dir, "table.md"), "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    sys.stdout.write(text)
    return 0


def main():
    args = sys.argv[1:]
    if "--out" not in args:
        print(__doc__)
        return 2
    out_dir = os.path.abspath(args[args.index("--out") + 1])
    if out_dir.startswith(os.path.join(rs.ROOT, "Content")) or out_dir.startswith(os.path.join(rs.ROOT, "Data")):
        print("실험 산출물을 Content/ · Data/ 아래에 쓰지 않는다 (커밋되는 폴더): %s" % out_dir)
        return 2
    os.makedirs(out_dir, exist_ok=True)
    if "--table" in args:
        saved = args[args.index("--saved") + 1] if "--saved" in args else os.path.join(rs.ROOT, "Saved", "WD047")
        return table(out_dir, saved)
    geo = collections.OrderedDict()
    for t in TRANSITIONS:
        for k in SLOPES:
            name, g = build_variant(t, k, out_dir)
            geo[name] = g
            n = g["network"]
            print("%s: 삼각형 %d, 법선 변화 %.3f°, 오버슈트 %.1f mm, 통과 갈래 전이 DEM %s, 교차 도로 코어 DEM %s, 판정 %s" % (
                name, n["triangles"], n["max_normal_change_deg"], n["max_overshoot_mm"], stat(n["through_transition_dem_mm"]), stat(n["cross_core_dem_mm"]),
                "통과" if not n["verdict_fails"] else "실패 — " + "; ".join(n["verdict_fails"])))
            sys.stdout.flush()
    with open(os.path.join(out_dir, "geometry.json"), "w", encoding="utf-8", newline="\n") as f:
        json.dump(geo, f, ensure_ascii=False, indent=1)
        f.write("\n")
    return 0


if __name__ == "__main__":
    sys.exit(main())
