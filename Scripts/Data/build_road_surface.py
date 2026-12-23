#!/usr/bin/env python3
"""
도로망 주행면의 국소 시험 형태 생성 (WD-044). 전체 도로망 주행면은 만들지 않는다 (WD-045).

  python3 -I Scripts/Data/build_road_surface.py --cases             # 난제 형태를 Data/Roads/SurfaceCases/ 에 쓴다
  python3 -I Scripts/Data/build_road_surface.py --check             # 쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은지 본다
  python3 -I Scripts/Data/build_road_surface.py --junction <노드 id> [--out 파일]   # 임의 노드의 국소 주행면
  python3 -I Scripts/Data/build_road_surface.py --report [--svg 폴더]  # 형태별 기하 검증 수치 (+ 평면도 SVG)
  python3 -I Scripts/Data/build_road_surface.py --scan-all          # 도로망의 모든 군집에 같은 알고리즘을 돌려 본다 (참고 통계)
  python3 -I Scripts/Data/build_road_surface.py --compare-v1        # v1(Ocean Ave 띠)과 높이·폭 비교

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


def main():
    args = sys.argv[1:]
    nw = rs.Network()
    an = rs.Analysis(nw)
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
        return compare_surface_v1.run(nw, an, build_all(an))
    built = build_all(an)
    if "--cases" in args or "--check" in args:
        bad = 0
        os.makedirs(rs.CASES_DIR, exist_ok=True)
        for name, title, doc, err in built:
            path = os.path.join(rs.CASES_DIR, name + ".json")
            if doc is None:
                print("생성 실패 %s: %s" % (name, err))
                bad += 1
                continue
            text = rs.dumps(doc)
            if "--check" in args:
                same = os.path.exists(path) and open(path, encoding="utf-8").read() == text
                print("%s %s" % ("같음 " if same else "다름 ", os.path.relpath(path, rs.ROOT)))
                bad += 0 if same else 1
            else:
                with open(path, "w", encoding="utf-8") as f:
                    f.write(text)
                print("씀 %s (삼각형 %d, %d 바이트)" % (os.path.relpath(path, rs.ROOT), doc["triangle_count"], len(text.encode("utf-8"))))
        return 1 if bad else 0
    if "--report" in args:
        svg_dir = args[args.index("--svg") + 1] if "--svg" in args else None
        if svg_dir:
            os.makedirs(svg_dir, exist_ok=True)
        failed = 0
        for name, title, doc, err in built:
            print("== %s — %s" % (name, title))
            if doc is None:
                print("   생성 실패: %s" % err)
                failed += 1
                continue
            res = rs.check_all(doc, nw)
            fails, below = rs.verdict(res)
            for k, v in res.items():
                print("   %s: %s" % (k, json.dumps(v, ensure_ascii=False)))
            print("   군집: %s" % [(g["id"], g["height_model"], g["nodes"], g["internal_edges"]) for g in doc["junction_groups"]])
            print("   판정: %s%s" % ("통과" if not fails else "실패 — " + "; ".join(fails), ("  (목표 미달: " + "; ".join(below) + ")") if below else ""))
            failed += 1 if fails else 0
            if svg_dir:
                with open(os.path.join(svg_dir, name + ".svg"), "w", encoding="utf-8") as f:
                    f.write(rs.to_svg(doc, nw, title))
        return 1 if failed else 0
    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main())
