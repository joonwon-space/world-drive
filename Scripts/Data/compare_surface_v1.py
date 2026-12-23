#!/usr/bin/env python3
"""
v1 주행면(Ocean Ave 띠, ocean_ave_roads.json 을 런타임 RoadMesh::BuildRibbon 규칙으로 재현)과
새 주행면(국소 형태)의 높이·폭 비교 (WD-044, 자문 7.2). build_road_surface.py --compare-v1 이 부른다.

세 가지를 잰다.
 A. 중심선 표본 대조: v1 의 Ocean Ave(main) 표본점과 그래프 엣지(legacy_role=main)의 같은 경위도 점의 높이·폭.
 B. 일반 띠 기준선: 그래프의 Ocean Ave 엣지 전 구간을 "아무 교차로 처리 없이 띠로만" 깔았을 때 v1 면과의 차
    (0.5 m 간격, 중심·좌우 바퀴·좌우 가장자리 안쪽 0.2 m, 그리고 가장자리 위치).
 C. 새 주행면(여섯 형태가 덮는 Ocean Ave 구간)과 v1 면의 차. 면 종류(일반 띠/전이/교차로 내부)별.
v1 면의 높이는 main 띠만 본다(교차 도로 띠는 Ocean Ave 가장자리에서 1 m 만 겹친다). 좌표는 같은 지역 ENU.
v1 재현은 mm 로 반올림한다(오차 0.5 mm 이하). UE 안에서 트레이스한 값이 아니다 — 같은 식의 파이썬 재현이다.
"""
import json
import math
import os
import sys

import road_surface as rs

V1_PATH = os.path.join(rs.ROOT, "Content", "WorldData", "Roads", "ocean_ave_roads.json")
END_OVERLAP_M = 1.0  # ARoadSurfaceActor::EndOverlapM
STEP_M = 0.5
WHEEL_M = 0.8
EDGE_INSET_M = 0.2
GENERAL_LIMIT_MM = {"height": 5.0, "edge": 10.0}   # 자문 7.2: 일반 구간 높이 5 mm, 경계 위치 10 mm
JUNCTION_GOAL_MM = 20.0                              # 자문 7.2: 교차로 내부의 Ocean Ave 주행 차로 목표


def load_v1():
    with open(V1_PATH, encoding="utf-8") as f:
        return json.load(f)


def v1_surface(v1):
    """v1 런타임이 만드는 띠를 ENU mm 삼각형으로 재현. regions[0] = main, regions[1] = cross (Surface.kind 로 구분)."""
    verts, tris, treg, lines = [], [], [], []
    for road in v1["roads"]:
        pts = [rs.enu(p[0], p[1], p[3]) for p in road["points"]]
        half = road["width_m"] * 0.5 + rs.P["shoulder_m"]
        base = len(verts) // 3
        n = len(pts)
        for i in range(n):
            p0, p1 = pts[max(i - 1, 0)], pts[min(i + 1, n - 1)]
            tx, ty = p1[0] - p0[0], p1[1] - p0[1]
            ln = math.hypot(tx, ty)
            tx, ty = tx / ln, ty / ln
            cx, cy, cz = pts[i]
            if i == 0:
                cx, cy = cx - tx * END_OVERLAP_M, cy - ty * END_OVERLAP_M
            if i == n - 1:
                cx, cy = cx + tx * END_OVERLAP_M, cy + ty * END_OVERLAP_M
            # 오른쪽, 왼쪽 (지리적). 런타임의 R = Center - Left*Half 는 UE 의 Y(남쪽) 기준이라 지리적으로는 왼쪽이지만 면은 같다
            verts += [rs.q(cx + ty * half), rs.q(cy - tx * half), rs.q(cz), rs.q(cx - ty * half), rs.q(cy + tx * half), rs.q(cz)]
        reg = 0 if road.get("role", "main") == "main" else 1
        for i in range(n - 1):
            r0, l0, r1, l1 = base + i * 2, base + i * 2 + 1, base + i * 2 + 2, base + i * 2 + 3
            tris += [r0, r1, l1, r0, l1, l0]
            treg += [reg, reg]
        if reg == 0:
            lines.append((road, pts, half))
    doc = {"vertices_mm": verts, "triangles": tris, "triangle_region": treg, "regions": [{"kind": "strip"}, {"kind": "transition"}]}
    return rs.Surface(doc), lines


def v1_height(sf, x, y):
    zs = [z for ti, z in sf.locate(x, y) if sf.kind[ti] == 0]
    return max(zs) if zs else None


def stats(vals):
    if not vals:
        return {"n": 0}
    s = sorted(abs(v) for v in vals)
    pick = lambda p: s[min(len(s) - 1, int(math.ceil(p * len(s))) - 1)]
    return {"n": len(s), "mean_mm": round(sum(s) / len(s), 2), "p50_mm": round(pick(0.5), 2), "p95_mm": round(pick(0.95), 2),
            "p99_mm": round(pick(0.99), 2), "max_mm": round(s[-1], 2)}


def extent(height_fn, x, y, nx, ny, limit):
    """(x, y) 에서 (nx, ny) 방향으로 면이 이어지는 거리 (1 mm 이분법). 시작점이 면 밖이면 None."""
    if height_fn(x, y) is None:
        return None
    lo, hi = 0.0, limit
    if height_fn(x + nx * hi, y + ny * hi) is not None:
        return hi
    while hi - lo > 0.001:
        mid = (lo + hi) * 0.5
        if height_fn(x + nx * mid, y + ny * mid) is not None:
            lo = mid
        else:
            hi = mid
    return lo


def part_a(v1, nw):
    by_key = {}
    for e in nw.doc["edges"]:
        if e.get("legacy_role") != "main":
            continue
        for p in e["points"]:
            by_key.setdefault((e["osm_way_id"], round(p[0], 7), round(p[1], 7)), []).append((p[3], e["width_m"], e["id"]))
    roads = [r for r in v1["roads"] if r.get("role", "main") == "main"]
    n = missing = hmis = wmis = 0
    worst = (0.0, None)
    for r in roads:
        for p in r["points"]:
            n += 1
            hits = by_key.get((r["osm_way_id"], round(p[0], 7), round(p[1], 7)))
            if not hits:
                missing += 1
                continue
            dh = max(abs(h - p[3]) for h, _, _ in hits)
            if dh > 1e-9:
                hmis += 1
                if dh > worst[0]:
                    worst = (dh, (r["osm_way_id"], p[0], p[1], p[3], [h for h, _, _ in hits]))
            if any(abs(w - r["width_m"]) > 1e-9 for _, w, _ in hits):
                wmis += 1
    return {"v1_main_roads": len(roads), "graph_main_edges": sum(1 for e in nw.doc["edges"] if e.get("legacy_role") == "main"),
            "v1_centerline_samples": n, "not_found_in_graph": missing, "width_mismatch": wmis, "height_mismatch": hmis,
            "max_height_diff_mm": round(worst[0] * 1000.0, 1), "max_height_diff_at": worst[1]}


def part_b(v1sf, nw):
    dz = {"center": [], "wheel": [], "edge_inside": []}
    dedge = []
    outside = 0
    for e in nw.edges.values():
        if not e.main:
            continue
        k = 0
        while k * STEP_M <= e.L:
            s = k * STEP_M
            k += 1
            c, l, r = e.section(s)
            half = math.hypot(l[0] - r[0], l[1] - r[1]) * 0.5  # 폭 전환 구간에서는 엣지의 기본 반폭보다 넓다
            nx, ny = (l[0] - r[0]) / (2 * half), (l[1] - r[1]) / (2 * half)
            for name, off in (("center", 0.0), ("wheel", WHEEL_M), ("wheel", -WHEEL_M),
                              ("edge_inside", half - EDGE_INSET_M), ("edge_inside", -(half - EDGE_INSET_M))):
                z = v1_height(v1sf, c[0] + nx * off, c[1] + ny * off)
                if z is None:
                    outside += 1
                else:
                    dz[name].append((c[2] - z) * 1000.0)
            # 가장자리 위치: 새 띠의 반폭(e.half) 과 v1 면이 그 단면 방향으로 이어지는 거리의 차.
            # 교차로 부근(다른 main 띠와 겹치는 곳)은 v1 면이 더 이어지므로 반폭 + 2 m 를 넘으면 세지 않는다.
            for sign in (1.0, -1.0):
                ext = extent(lambda x, y: v1_height(v1sf, x, y), c[0], c[1], nx * sign, ny * sign, half + 2.0)
                if ext is not None and ext < half + 2.0:
                    dedge.append((ext - half) * 1000.0)
    return {"height_center": stats(dz["center"]), "height_wheel": stats(dz["wheel"]), "height_edge_inside": stats(dz["edge_inside"]),
            "edge_position": stats(dedge), "samples_outside_v1_main": outside}


def part_c(v1sf, v1lines, built):
    out = {}
    total = {k: {"height": [], "edge": []} for k in rs.KIND_NAMES}
    for name, title, doc, err in built:
        if doc is None:
            continue
        sf = rs.Surface(doc)
        per = {k: {"center": [], "wheel": [], "edge_inside": [], "edge": []} for k in rs.KIND_NAMES}
        worst = {k: (0.0, None) for k in rs.KIND_NAMES}
        covered_m = 0.0
        for road, pts, half in v1lines:
            cum = 0.0
            for a, b in zip(pts, pts[1:]):
                seg = math.hypot(b[0] - a[0], b[1] - a[1])
                tx, ty = (b[0] - a[0]) / seg, (b[1] - a[1]) / seg
                nx, ny = -ty, tx
                pos = (-cum) % STEP_M
                while pos < seg:
                    x, y = a[0] + tx * pos, a[1] + ty * pos
                    pos += STEP_M
                    hit = sf.locate(x, y)
                    if not hit:
                        continue
                    kind = rs.KIND_NAMES[sf.kind[hit[0][0]]]
                    covered_m += STEP_M
                    for label, off in (("center", 0.0), ("wheel", WHEEL_M), ("wheel", -WHEEL_M),
                                       ("edge_inside", half - EDGE_INSET_M), ("edge_inside", -(half - EDGE_INSET_M))):
                        px, py = x + nx * off, y + ny * off
                        zn, zo = sf.height(px, py), v1_height(v1sf, px, py)
                        if zn is None or zo is None:
                            continue
                        d = (zn - zo) * 1000.0
                        per[kind][label].append(d)
                        total[kind]["height"].append(d)
                        if abs(d) > abs(worst[kind][0]):
                            worst[kind] = (round(d, 1), (road["osm_way_id"], label, round(px, 2), round(py, 2)))
                    if kind != "junction":
                        for sign in (1.0, -1.0):
                            en = extent(sf.height, x, y, nx * sign, ny * sign, half + 2.0)
                            eo = extent(lambda u, v: v1_height(v1sf, u, v), x, y, nx * sign, ny * sign, half + 2.0)
                            if en is not None and eo is not None and en < half + 2.0 and eo < half + 2.0:
                                per[kind]["edge"].append((en - eo) * 1000.0)
                                total[kind]["edge"].append((en - eo) * 1000.0)
                cum += seg
        out[name] = {"ocean_ave_covered_m": round(covered_m, 1),
                     "by_kind": {k: {lab: stats(v) for lab, v in per[k].items() if v} for k in rs.KIND_NAMES if any(per[k].values())},
                     "worst_height_mm": {k: worst[k] for k in rs.KIND_NAMES if worst[k][1]}}
    out["all_cases"] = {k: {"height": stats(v["height"]), "edge_position": stats(v["edge"])} for k, v in total.items()}
    return out


def measure(nw, built, network_doc=None):
    v1 = load_v1()
    v1sf, v1lines = v1_surface(v1)
    res = {"A_centerline_samples": part_a(v1, nw), "B_plain_strip_baseline": part_b(v1sf, nw), "C_new_surface_cases": part_c(v1sf, v1lines, built)}
    if network_doc is not None:
        # D. 전체 주행면(WD-045)이 덮는 Ocean Ave 전 구간
        res["D_network_surface"] = part_c(v1sf, v1lines, [("network", "", network_doc, None)])["network"]
    return res


def run(nw, an, built, network_doc=None):
    res = measure(nw, built, network_doc)
    print(json.dumps(res, ensure_ascii=False, indent=1))
    return 0


if __name__ == "__main__":
    print("build_road_surface.py --compare-v1 로 실행한다")
    sys.exit(2)
