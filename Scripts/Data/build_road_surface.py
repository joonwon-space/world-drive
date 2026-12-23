#!/usr/bin/env python3
"""
도로망 주행면 생성: 전체(WD-045)와 국소 시험 형태(WD-044).

  python3 -I Scripts/Data/build_road_surface.py                     # 전체 주행면을 Content/WorldData/Roads/santa_monica_surface.json 에 쓴다
  python3 -I Scripts/Data/build_road_surface.py --cases             # 난제 형태를 Data/Roads/SurfaceCases/ 에 쓴다
  python3 -I Scripts/Data/build_road_surface.py --check             # 쓰지 않고, 다시 만든 결과(전체 + 형태)가 커밋된 파일과 같은지 본다
  python3 -I Scripts/Data/build_road_surface.py --junction <노드 id> [--out 파일]   # 임의 노드의 국소 주행면
  python3 -I Scripts/Data/build_road_surface.py --report [--svg 폴더]  # 전체·형태별 기하 검증 수치, 연결 검증 (+ 평면도 SVG)
  python3 -I Scripts/Data/build_road_surface.py --scan-all          # 도로망의 모든 군집을 따로 만들어 본다 (군집별 통계)
  python3 -I Scripts/Data/build_road_surface.py --compare-v1        # v1(Ocean Ave 띠)과 높이·폭 비교
  python3 -I Scripts/Data/build_road_surface.py --lane-keep [--file 주행면.json] [--svg 폴더 [--tag 이름] [--nodes a,b,…]]
                                                                    # 차로 유지 검사(WD-050): 바깥 차로를 그대로 가면 면 밖으로 나가는 직진.
                                                                    # --file 을 주면 그 파일을(예: 고치기 전의 주행면), 아니면 지금 만든 면을 본다.
                                                                    # --svg: 노드 둘레의 평면도에 경로를 겹쳐 그린다 (기본은 면 밖으로 나가는 노드 전부)

캐시된 그래프(santa_monica_network.json)만 읽는다. 네트워크 요청 없음. 표준 라이브러리만.
"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import road_surface as rs  # noqa: E402

# 자문(CONSULT-039) 9절의 여섯 형태. (파일 이름, 설명, 씨앗 노드)
CASES = [
    ("case1_cross_2nd_arizona", "① 블록 십자 교차로 (2nd St / Arizona Ave)", ["123244025"]),
    ("case2_tee_ocean_arizona", "② 폭이 다른 T 자 (Ocean Ave 17.5·14 m / Arizona Ave 7 m)", ["122923739"]),
    ("case3_sixway_ocean_pico", "③ 6갈래·18.3° (Ocean Ave / Pico Blvd / Neilson Way, 노드 122563590)", ["122563590"]),
    ("case4_skew_ocean_vicente", "④ 38.3° 비스듬한 분기 (Ocean Ave / Vicente Terrace, 노드 122666334)", ["122666334"]),
    ("case5a_cluster_colorado", "⑤-a 근접 군집 (Ocean Ave / Colorado Ave ↔ 램프 갈림 9.7 m)", ["122922097", "249535474"]),
    ("case5b_cluster_olympic", "⑤-b 근접 군집 (Ocean Ave / Olympic Dr 부근)", ["3260392217", "5997087198", "9956492667"]),
    ("case6_sharp_joint_ocean_way", "⑥ 급격한 차수 2 이음점 (Ocean Way 64.1°, 노드 1963997420)", ["1963997420"]),
]


def build_all(an):
    out = []
    for name, title, seeds in CASES:
        try:
            out.append((name, title, rs.build_case(an, seeds, name, title), None))
        except rs.SurfaceError as ex:
            out.append((name, title, None, str(ex)))
    return out


# WD-044 의 전체 훑기에서 실패했던 다섯 군집 (증거 그림용. 생성 코드는 이 목록을 보지 않는다)
FORMER_FAILURES = [
    ("fail1_seaside_terrace_excluded", "Ocean Ave / Seaside Terrace — 경사 27% 엣지 제외 (점선)", "122923742"),
    ("fail2_moomat_ahiko_hole", "Ocean Ave / Moomat Ahiko Way — 외곽 안의 구멍(섬)을 구멍으로 둔 삼각분할", "13418555783"),
    ("fail3_width_joint", "Ocean Ave 폭 17.5 → 14 m 이음 — 폭 전환", "4002638149"),
    ("fail4_4th_colorado", "4th St / Colorado Ave — 주행면 끝으로 가는 짧은 몸통", "122898689"),
    ("fail5_ocean_south_split", "Ocean Ave 남쪽 갈림 (차수 2 노드 셋)", "4003135357"),
]


def print_result(res, doc, indent="   "):
    fails, below = rs.verdict(res)
    for k, v in res.items():
        print("%s%s: %s" % (indent, k, json.dumps(v, ensure_ascii=False)))
    print("%s판정: %s%s" % (indent, "통과" if not fails else "실패 — " + "; ".join(fails), ("  (목표 미달: " + "; ".join(below) + ")") if below else ""))
    return fails


def surface_summary(doc, text):
    kinds = {}
    for g in doc["junction_groups"]:
        key = g["height_model"] + ("+through" if "through" in g else "")
        kinds[key] = kinds.get(key, 0) + 1
    return {"bytes": len(text.encode("utf-8")), "vertices": doc["vertex_count"], "triangles": doc["triangle_count"],
            "regions": len(doc["regions"]), "junction_groups": len(doc["junction_groups"]), "groups_by_model": dict(sorted(kinds.items())),
            "groups_with_holes": sum(1 for g in doc["junction_groups"] if g.get("holes")),
            "boundary_edges": {k: len(v) // 2 for k, v in doc["boundary_edges"].items()},
            "excluded_edges": [x["edge"] for x in doc["excluded_edges"]]}


def lane_keep(nw, an, args):
    """차로 유지 검사의 결과를 적고, --svg 가 있으면 노드 둘레의 평면도에 경로를 겹쳐 그린다 (자홍 = 면 밖으로 나감, 초록 = 면 위)."""
    import math
    if "--file" in args:
        with open(args[args.index("--file") + 1], encoding="utf-8") as f:
            doc = json.load(f)
    else:
        doc = rs.build_network(an)
    res = rs.check_lane_keep(rs.Surface(doc), nw)
    print(json.dumps({k: v for k, v in res.items() if k != "off"}, ensure_ascii=False))
    for o in res["off"]:
        print("  면 밖: %s" % json.dumps(o, ensure_ascii=False))
    if "--svg" in args:
        out = args[args.index("--svg") + 1]
        tag = args[args.index("--tag") + 1] if "--tag" in args else "lane_keep"
        nodes = args[args.index("--nodes") + 1].split(",") if "--nodes" in args else sorted({o["node"] for o in res["off"]})
        os.makedirs(out, exist_ok=True)
        bad = {(o["node"], o["edge_in"], o["edge_out"]) for o in res["off"]}
        routes = rs.lane_keep_routes(nw)
        for nid in nodes:
            x, y = nw.pos[nid][:2]
            overlay = []
            for rt in routes:
                # 그 노드를 지나거나 그 둘레 45 m 안에서 노드를 넘는 경로
                px, py = rt["pts"][rt["after_from"] - 1]
                if rt["node"] != nid and math.hypot(px - x, py - y) > 45.0:
                    continue
                off = (rt["node"], rt["edge_in"], rt["edge_out"]) in bad
                overlay.append((rt["pts"], "#ff00ff" if off else "#00c060", 2.4 if off else 1.0))
            n_off = sum(1 for o in res["off"] if o["node"] == nid)
            title = "노드 %s [%s] — 바깥 차로를 그대로 가는 경로: 자홍 = 면 밖으로 나감 (%d개), 초록 = 면 위" % (nid, tag, n_off)
            with open(os.path.join(out, "%s_%s.svg" % (nid, tag)), "w", encoding="utf-8") as f:
                f.write(rs.to_svg(doc, nw, title, size=1000.0, window=(x, y, 60.0), overlay=overlay))
        print("그림 %d장 → %s" % (len(nodes), out))
    return 1 if res["routes_off"] else 0


def main():
    args = sys.argv[1:]
    nw = rs.Network()
    an = rs.Analysis(nw)
    if not args or "--surface" in args:
        doc = rs.build_network(an)
        text = rs.dumps(doc)
        with open(rs.SURFACE_OUT, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("씀 %s" % os.path.relpath(rs.SURFACE_OUT, rs.ROOT))
        print(json.dumps(surface_summary(doc, text), ensure_ascii=False))
        print("제외한 엣지: %s" % json.dumps(doc["excluded_edges"], ensure_ascii=False))
        print("차로 이음으로 넓힌 조각 %d개 (직진 %d개), 쐐기 %d개, 넓히지 못한 곳: %s" % (
            len(nw.taper_doc()), len(nw.taper_applied), sum(len(v) for v in nw.fills.values()), json.dumps(nw.taper_skipped, ensure_ascii=False)))
        print("전체 분석에서 찾은 문제: %s" % (an.problems or "없음"))
        return 0
    if "--junction" in args:
        nid = args[args.index("--junction") + 1]
        doc = rs.build_case(an, [nid], "junction_" + nid.replace(":", "_"))
        text = rs.dumps(doc)
        if "--out" in args:
            with open(args[args.index("--out") + 1], "w", encoding="utf-8") as f:
                f.write(text)
        res = rs.check_all(doc, nw)
        print(json.dumps(res, ensure_ascii=False, indent=1))
        print("판정:", rs.verdict(res))
        return 0
    if "--scan-all" in args:
        import scan_report
        return scan_report.run(nw, an)
    if "--compare-v1" in args:
        import compare_surface_v1
        return compare_surface_v1.run(nw, an, build_all(an), rs.build_network(an))
    if "--lane-keep" in args:
        return lane_keep(nw, an, args)
    built = build_all(an)
    if "--cases" in args or "--check" in args:
        bad = 0
        os.makedirs(rs.CASES_DIR, exist_ok=True)
        if "--check" in args:
            text = rs.dumps(rs.build_network(an))
            same = os.path.exists(rs.SURFACE_OUT) and open(rs.SURFACE_OUT, "rb").read() == text.encode("utf-8")  # 바이트 비교 (줄바꿈 포함)
            print("%s %s" % ("같음 " if same else "다름 ", os.path.relpath(rs.SURFACE_OUT, rs.ROOT)))
            bad += 0 if same else 1
        for name, title, doc, err in built:
            path = os.path.join(rs.CASES_DIR, name + ".json")
            if doc is None:
                print("생성 실패 %s: %s" % (name, err))
                bad += 1
                continue
            text = rs.dumps(doc)
            if "--check" in args:
                same = os.path.exists(path) and open(path, "rb").read() == text.encode("utf-8")
                print("%s %s" % ("같음 " if same else "다름 ", os.path.relpath(path, rs.ROOT)))
                bad += 0 if same else 1
            else:
                with open(path, "w", encoding="utf-8", newline="\n") as f:
                    f.write(text)
                print("씀 %s (삼각형 %d, %d 바이트)" % (os.path.relpath(path, rs.ROOT), doc["triangle_count"], len(text.encode("utf-8"))))
        return 1 if bad else 0
    if "--report" in args:
        import road_surface_connect as rc
        svg_dir = args[args.index("--svg") + 1] if "--svg" in args else None
        if svg_dir:
            os.makedirs(svg_dir, exist_ok=True)
        failed = 0
        doc = rs.build_network(an)
        text = rs.dumps(doc)
        print("== 전체 주행면 — %s" % doc["coverage"]["title"])
        print("   요약: %s" % json.dumps(surface_summary(doc, text), ensure_ascii=False))
        print("   제외한 엣지: %s" % json.dumps(doc["excluded_edges"], ensure_ascii=False))
        print("   차로 이음으로 넓힌 조각 %d개 (직진 %d개), 쐐기 %d개, 넓히지 못한 곳: %s" % (
            len(nw.taper_doc()), len(nw.taper_applied), sum(len(v) for v in nw.fills.values()), json.dumps(nw.taper_skipped, ensure_ascii=False)))
        print("   노드를 공유하지 않는 엣지끼리의 겹침(가까운 끝의 군집에 넣음): %s" % sorted({(a, c) for a, _, c, _ in an.foreign if a < c}))
        failed += 1 if print_result(rs.check_all(doc, nw), doc) else 0
        conn = rc.check_connectivity(doc, nw)
        print("   연결: 성분 %d개, 고립된 조각 %s" % (conn["components"], conn["isolated"] or "없음"))
        for lp in conn["loops"]:
            print("   고리 %s: %s" % (" → ".join(lp["names"]), json.dumps({k: v for k, v in lp.items() if k != "names"}, ensure_ascii=False)))
            failed += 0 if lp["ok"] else 1
        failed += 0 if conn["components"] == 1 else 1
        if svg_dir:
            with open(os.path.join(svg_dir, "network_plan.svg"), "w", encoding="utf-8") as f:
                f.write(rs.to_svg(doc, nw, "산타모니카 도로망 전체 주행면 (WD-045)", size=4200.0, labels=False))
            for name, title, nid in FORMER_FAILURES:
                # 전체 주행면에서 그 군집 둘레 110 m 를 잘라 그린다 (따로 만든 형태가 아니라 실제 전체 면)
                with open(os.path.join(svg_dir, name + ".svg"), "w", encoding="utf-8") as f:
                    f.write(rs.to_svg(doc, nw, title + " [전체 주행면의 일부]", window=(nw.pos[nid][0], nw.pos[nid][1], 110.0)))
        for name, title, nid in FORMER_FAILURES:
            print("== (WD-044 실패 군집) %s — %s" % (name, title))
            failed += 1 if print_result(rs.check_all(rs.build_case(an, [nid], name, title), nw), None) else 0
        for name, title, doc, err in built:
            print("== %s — %s" % (name, title))
            if doc is None:
                print("   생성 실패: %s" % err)
                failed += 1
                continue
            fails = print_result(rs.check_all(doc, nw), doc)
            print("   군집: %s" % [(g["id"], g["height_model"], g.get("through", {}).get("edges"), g["nodes"], g["internal_edges"]) for g in doc["junction_groups"]])
            failed += 1 if fails else 0
            if svg_dir:
                with open(os.path.join(svg_dir, name + ".svg"), "w", encoding="utf-8") as f:
                    f.write(rs.to_svg(doc, nw, title))
        return 1 if failed else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
