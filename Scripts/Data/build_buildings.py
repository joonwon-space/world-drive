#!/usr/bin/env python3
"""OSM 건물 외곽선 원본 → 게임이 읽는 건물 파일 (WD-076, 다운타운 전체는 WD-078).

네트워크를 쓰지 않는다. 표준 라이브러리만 쓴다. 범위는 인자로 받는다 — 견본 구간에 묶여 있지 않다.

  python3 -I Scripts/Data/build_buildings.py --name ocean_ave_sample --center-nodes 122738692 122923740 --radius 430
  python3 -I Scripts/Data/build_buildings.py --name downtown --bbox 34.0104 -118.5020 34.0190 -118.4880      # 남 서 북 동
  … --check   # 다시 만들어 커밋된 파일과 바이트가 같은지만 본다

실제인 것(데이터 그대로): 외곽선(직선 위의 군더더기 점만 --simplify 안에서 뺀다), height, 용도 태그, 층수 태그, 지은 해, 세대 수.
계산한 것: 주행면과 같은 원점의 ENU 좌표, 땅 높이(ele - height), 지붕 삼각형, 변마다 길까지의 거리와 맞닿은 이웃의 높이, 도로와 겹친 넓이·깊이.
어림한 것: 높이 태그가 없는 건물의 높이 — height_source 가 "levels"(층수 × 3.3 m) 또는 "assumed"(용도별 값). 개수를 stats 에 적는다.
외벽의 모습은 이 파일에 없다. 게임이 용도·높이·지은 해로 지어낸다.
도로 위로 나온 건물은 빼거나 옮기지 않는다. 변마다가 아니라 건물마다 road_overlap_m2 · road_depth_m 로 적고, 실행할 때 목록을 출력한다.
"""
import argparse
import hashlib
import json
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import road_surface as rs  # noqa: E402

RAW = os.path.join(rs.ROOT, "Data", "Buildings", "santa_monica_buildings_osm.json")
NETWORK = os.path.join(rs.ROOT, "Content", "WorldData", "Roads", "santa_monica_network.json")
OUT_DIR = os.path.join(rs.ROOT, "Content", "WorldData", "Buildings")
FORMAT = "worlddrive-buildings-v1"
ORIGIN_ORTHO_M = 19.34   # 원점의 표고 (NAVD88, GeoOrigin.cpp). OSM 의 ele(표고)를 원점 기준 높이로 바꾼다
LEVEL_M = 3.3
ASSUMED_M = {"house": 6.5, "residential": 7.0, "apartments": 10.0, "retail": 6.0, "commercial": 8.0, "hotel": 12.0, "kiosk": 3.0, "garage": 3.0, "roof": 4.0}
FRONT_MAX_M = 22.0       # 길에서 이 거리 안의, 길을 바라보는 변을 "길가" 로 본다


def number(text):
    """'17.3' · '45.2;32' · '12 m' → 값. 여러 값이면 가장 큰 것과 True."""
    values = [float(v) for v in re.findall(r"-?\d+(?:\.\d+)?", text or "")]
    return (max(values), len(values) > 1) if values else (None, False)


def area2(p):
    return sum(p[i][0] * p[(i + 1) % len(p)][1] - p[(i + 1) % len(p)][0] * p[i][1] for i in range(len(p)))


def inside(p, ring):
    x, y, hit = p[0], p[1], False
    j = len(ring) - 1
    for i in range(len(ring)):
        a, b = ring[i], ring[j]
        if (a[1] > y) != (b[1] > y) and x < (b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0]:
            hit = not hit
        j = i
    return hit


def seg_dist(p, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    n = dx * dx + dy * dy
    t = 0.0 if n == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / n))
    q = (a[0] + t * dx, a[1] + t * dy)
    return math.hypot(p[0] - q[0], p[1] - q[1]), q


def simplify(ring, tol):
    """거의 일직선 위의 점과 겹친 점만 뺀다. 남은 외곽선은 뺀 점에서 tol 을 넘게 벗어나지 않는다."""
    ring = [p for i, p in enumerate(ring) if math.dist(p, ring[i - 1]) > 1e-3]
    dropped = {}
    changed = True
    while changed and len(ring) > 4:
        changed = False
        for i in range(len(ring)):
            a, p, b = ring[i - 1], ring[i], ring[(i + 1) % len(ring)]
            gone = dropped.get((a, p), []) + [p] + dropped.get((p, b), [])
            if all(seg_dist(g, a, b)[0] <= tol for g in gone):
                dropped[(a, b)] = gone
                ring.pop(i)
                changed = True
                break
    return ring


def join(ways):
    """관계의 조각 길들을 닫힌 고리로 잇는다. 닫히지 않는 것은 버리고 개수를 돌려준다."""
    rings, open_, bad = [], [list(w) for w in ways], 0
    while open_:
        cur = open_.pop()
        grown = True
        while cur[0] != cur[-1] and grown:
            grown = False
            for i, w in enumerate(open_):
                if w[0] == cur[-1]:
                    cur += open_.pop(i)[1:]
                elif w[-1] == cur[-1]:
                    cur += open_.pop(i)[::-1][1:]
                else:
                    continue
                grown = True
                break
        if cur[0] == cur[-1] and len(cur) >= 4:
            rings.append(cur[:-1])
        else:
            bad += 1
    return rings, bad


def triangulate(rings):
    """구멍 있는 다각형의 귀 자르기. rings[0] 반시계, 나머지 시계. 전체 점의 번호 (이어 붙인 순서) 로 돌려준다. 실패하면 None."""
    pts = [p for r in rings for p in r]
    base, loops = 0, []
    for r in rings:
        loops.append(list(range(base, base + len(r))))
        base += len(r)
    loop = loops[0]

    def orient(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])

    def cross(a, b, c, d):
        return orient(a, b, c) * orient(a, b, d) < 0 and orient(c, d, a) * orient(c, d, b) < 0

    for hole in sorted(loops[1:], key=lambda h: -max(pts[i][0] for i in h)):
        best = None
        everything = [(pts[loop[i]], pts[loop[i - 1]]) for i in range(len(loop))] + [(pts[h[i]], pts[h[i - 1]]) for h in loops[1:] for i in range(len(h))]
        for hi, h in enumerate(hole):
            for li, l in enumerate(loop):
                d = math.dist(pts[h], pts[l])
                if (best is None or d < best[0]) and not any(cross(pts[h], pts[l], a, b) for a, b in everything):
                    # 다리는 바깥 고리의 안쪽 각 안으로 나가야 한다
                    a, b, c = pts[loop[li - 1]], pts[l], pts[loop[(li + 1) % len(loop)]]
                    q = pts[h]
                    ok = (orient(a, b, q) > 0 and orient(b, c, q) > 0) if orient(a, b, c) > 0 else (orient(a, b, q) > 0 or orient(b, c, q) > 0)
                    if ok:
                        best = (d, hi, li)
        if best is None:
            return None
        _, hi, li = best
        loop = loop[:li + 1] + hole[hi:] + hole[:hi + 1] + loop[li:]
    tris = []
    while len(loop) > 3:
        ear = None
        for i in range(len(loop)):
            ia, ib, ic = loop[i - 1], loop[i], loop[(i + 1) % len(loop)]
            a, b, c = pts[ia], pts[ib], pts[ic]
            o = orient(a, b, c)
            if o <= 1e-9:
                if abs(o) <= 1e-9:
                    ear = (0.0, i, None)   # 일직선: 넓이 없이 뺀다
                    break
                continue
            if any(k not in (ia, ib, ic) and pts[k] not in (a, b, c) and orient(a, b, pts[k]) >= 0 and orient(b, c, pts[k]) >= 0 and orient(c, a, pts[k]) >= 0 for k in loop):
                continue
            quality = o / max(math.dist(a, b), math.dist(b, c), math.dist(c, a)) ** 2
            if ear is None or quality > ear[0]:
                ear = (quality, i, (ia, ib, ic))
        if ear is None:
            return None
        if ear[2]:
            tris.append(ear[2])
        loop.pop(ear[1])
    if orient(*(pts[i] for i in loop)) > 1e-9:
        tris.append(tuple(loop))
    return tris


def clip(poly, tri):
    """다각형 ∩ 볼록 삼각형(반시계)."""
    out = list(poly)
    for i in range(3):
        a, b = tri[i], tri[(i + 1) % 3]
        src, out = out, []
        for k in range(len(src)):
            p, r = src[k - 1], src[k]
            dp = (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
            dr = (b[0] - a[0]) * (r[1] - a[1]) - (b[1] - a[1]) * (r[0] - a[0])
            if (dp >= 0) != (dr >= 0):
                t = dp / (dp - dr)
                out.append((p[0] + t * (r[0] - p[0]), p[1] + t * (r[1] - p[1])))
            if dr >= 0:
                out.append(r)
        if len(out) < 3:
            return []
    return out


def load_road():
    with open(rs.SURFACE_OUT, encoding="utf-8") as f:
        s = json.load(f)
    v = s["vertices_mm"]
    pts = [(v[i] / 1000.0, v[i + 1] / 1000.0, v[i + 2] / 1000.0) for i in range(0, len(v), 3)]
    t, side = s["triangles"], s["boundary_edges"]["side"]
    tris = [tuple(pts[t[i + k]][:2] for k in range(3)) for i in range(0, len(t), 3)]
    return pts, [q if area2(q) > 0 else q[::-1] for q in tris], [(pts[side[i]][:2], pts[side[i + 1]][:2]) for i in range(0, len(side), 2)]


def box(points):
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    return min(xs), min(ys), max(xs), max(ys)


def near(a, b, m):
    return a[0] - m < b[2] and b[0] - m < a[2] and a[1] - m < b[3] and b[1] - m < a[3]


def build(args):
    with open(RAW, encoding="utf-8") as f:
        raw_text = f.read()
    raw = json.loads(raw_text)
    stats = {"height_from_osm": 0, "height_multi_value_max": 0, "height_from_levels": 0, "height_assumed": 0, "unclosed_rings": 0, "roof_triangulation_failed": 0, "skipped_building_part": 0}
    todo = []
    for e in raw["elements"]:
        tags = e.get("tags", {})
        if "building" not in tags:
            stats["skipped_building_part"] += 1
            continue
        to = lambda g: tuple(round(c, 3) for c in rs.enu(g["lon"], g["lat"], rs.ORIGIN_LLH[2])[:2])
        if e["type"] == "way":
            outers, bad = join([[to(g) for g in e["geometry"]]])
            inners = []
        else:
            parts = {"outer": [], "inner": []}
            for m in e["members"]:
                if m.get("type") == "way" and m.get("geometry") and m.get("role") in parts:
                    parts[m["role"]].append([to(g) for g in m["geometry"]])
            outers, bad = join(parts["outer"])
            inners, bad2 = join(parts["inner"])
            bad += bad2
        stats["unclosed_rings"] += bad
        for k, outer in enumerate(outers):
            holes = [h for h in inners if inside(h[0], outer)]
            todo.append((("w" if e["type"] == "way" else "r") + str(e["id"]) + ("" if len(outers) == 1 else ".%d" % k), tags, outer, holes))

    # 범위
    if args.bbox:
        s, w, n, east = args.bbox
        a, b = rs.enu(w, s, rs.ORIGIN_LLH[2]), rs.enu(east, n, rs.ORIGIN_LLH[2])
        keep = lambda c: a[0] <= c[0] <= b[0] and a[1] <= c[1] <= b[1]
        scope = {"kind": "bbox", "bbox_swne": args.bbox}
    else:
        with open(NETWORK, encoding="utf-8") as f:
            nodes = {q["id"]: q for q in json.load(f)["nodes"]}
        missing = [i for i in args.center_nodes if i not in nodes]
        if missing:
            sys.exit("도로망에 없는 노드: " + ", ".join(missing))
        at = [rs.enu(nodes[i]["lon"], nodes[i]["lat"], rs.ORIGIN_LLH[2])[:2] for i in args.center_nodes]
        c0 = (sum(p[0] for p in at) / len(at), sum(p[1] for p in at) / len(at))
        keep = lambda c: math.dist(c, c0) <= args.radius
        scope = {"kind": "radius", "center_nodes": args.center_nodes, "radius_m": args.radius, "center_enu_m": [round(c0[0], 3), round(c0[1], 3)]}

    items = []
    for bid, tags, outer, holes in todo:
        c = (sum(p[0] for p in outer) / len(outer), sum(p[1] for p in outer) / len(outer))
        if not keep(c):
            continue
        rings = [simplify(outer, args.simplify)] + [simplify(h, args.simplify) for h in holes]
        rings = [r if (area2(r) > 0) == (i == 0) else r[::-1] for i, r in enumerate(rings)]
        height, multi = number(tags.get("height"))
        levels, _ = number(tags.get("building:levels"))
        kind = "parking" if tags.get("amenity") == "parking" else tags["building"]
        if height:
            source = "osm"
            stats["height_from_osm"] += 1
            stats["height_multi_value_max"] += 1 if multi else 0
        elif levels:
            height, source = levels * LEVEL_M + 1.0, "levels"
            stats["height_from_levels"] += 1
        else:
            height, source = ASSUMED_M.get(kind, 7.0), "assumed"
            stats["height_assumed"] += 1
        ele, _ = number(tags.get("ele"))
        year = re.match(r"(\d{4})", tags.get("start_date", ""))
        units, _ = number(tags.get("building:units"))
        tris = triangulate(rings)
        if tris is None:
            stats["roof_triangulation_failed"] += 1
            tris = []
        else:
            want = sum(area2(r) for r in rings) / 2.0
            flat = [p for r in rings for p in r]
            got = sum(area2([flat[i] for i in t]) for t in tris) / 2.0
            if abs(want - got) > max(0.05, 0.001 * want):
                stats["roof_triangulation_failed"] += 1
        items.append({"id": bid, "use": kind, "rings": rings, "tris": tris, "box": box(rings[0]), "height": height, "source": source,
                      "levels": int(levels) if levels else 0, "year": int(year.group(1)) if year else 0, "units": int(units) if units else 0,
                      "height_values": tags["height"] if height and multi else None,
                      "ground": ele - ORIGIN_ORTHO_M - height if ele is not None and source == "osm" and not multi else None})

    _, road_tris, road_sides = load_road()
    tri_boxes = [box(t) for t in road_tris]
    side_boxes = [box(s) for s in road_sides]
    within = lambda p, b: b["box"][0] <= p[0] <= b["box"][2] and b["box"][1] <= p[1] <= b["box"][3] and inside(p, b["rings"][0]) and not any(inside(p, h) for h in b["rings"][1:])
    overlaps, nested = [], []
    out = []
    for b in items:
        close = [o for o in items if o is not b and near(o["box"], b["box"], FRONT_MAX_M)]
        sides = [s for s, sb in zip(road_sides, side_boxes) if near(sb, b["box"], FRONT_MAX_M)]
        # 도로와의 겹침 (구멍은 무시: 도로가 안뜰을 지나는 일은 없다)
        over, depth = 0.0, 0.0
        for t, tb in zip(road_tris, tri_boxes):
            if near(tb, b["box"], 0.0):
                piece = clip(b["rings"][0], t)
                if piece:
                    a = abs(area2(piece)) / 2.0
                    if a > 1e-4:
                        over += a
                        depth = max([depth] + [min(seg_dist(p, *s)[0] for s in sides) for p in piece]) if sides else depth
        if over >= 0.05:
            overlaps.append((b, over, depth))
        edges = []
        for r in b["rings"]:
            for i in range(len(r)):
                p, q = r[i], r[(i + 1) % len(r)]
                length = math.dist(p, q)
                n = ((q[1] - p[1]) / length, -(q[0] - p[0]) / length)   # 바깥
                at = lambda f, d: (p[0] + (q[0] - p[0]) * f + n[0] * d, p[1] + (q[1] - p[1]) * f + n[1] * d)
                hits = [max([o["height"] for o in close if within(at(f, 0.6), o)] or [0.0]) for f in (0.15, 0.5, 0.85)]
                party = sorted(hits)[1]   # 셋 중 둘 이상이 이웃에 닿을 때만
                front = -1.0
                if party == 0.0 and sides:
                    mid = at(0.5, 0.0)
                    d, foot = min((seg_dist(mid, *s) for s in sides), key=lambda x: x[0])
                    if d <= FRONT_MAX_M and (d < 0.3 or ((foot[0] - mid[0]) * n[0] + (foot[1] - mid[1]) * n[1]) / d > 0.6):
                        blocked = any(within((mid[0] + (foot[0] - mid[0]) * f, mid[1] + (foot[1] - mid[1]) * f), o) for f in (0.1, 0.3, 0.5, 0.7, 0.9) for o in close + [b])
                        front = -1.0 if blocked and d > 1.0 else d
                edges += [round(front * 100) if front >= 0 else -1, round(party * 100)]
        c = (sum(p[0] for p in b["rings"][0]) / len(b["rings"][0]), sum(p[1] for p in b["rings"][0]) / len(b["rings"][0]))
        nested += [(b["id"], o["id"]) for o in close if within(c, o)]
        out.append({"id": b["id"], "use": b["use"], "height_mm": rs.q(b["height"]), "height_source": b["source"], **({"height_values": b["height_values"]} if b["height_values"] else {}), "levels": b["levels"], "year": b["year"], "units": b["units"],
                    "ground_mm": rs.q(b["ground"]) if b["ground"] is not None else None,
                    "road_overlap_m2": round(over, 2), "road_depth_m": round(depth, 2),
                    "rings_mm": [[rs.q(c) for p in r for c in p] for r in b["rings"]], "roof": [i for t in b["tris"] for i in t], "edges_cm": edges})
    stats.update({"buildings": len(out), "road_overlap_buildings": len(overlaps), "road_overlap_m2": round(sum(o[1] for o in overlaps), 2), "center_inside_other": len(nested)})
    overlaps.sort(key=lambda o: -o[1])
    report = ["건물 %d채 (범위 %s)" % (len(out), json.dumps(scope, ensure_ascii=False)), json.dumps(stats, ensure_ascii=False)]
    report += ["도로 위로 나온 건물: %s (%s, 높이 %.1f m) 겹친 넓이 %.2f m², 깊이 %.2f m, 자리 ENU (%.0f, %.0f)" % (b["id"], b["use"], b["height"], a, d, b["rings"][0][0][0], b["rings"][0][0][1]) for b, a, d in overlaps]
    report += ["다른 건물 안에 있는 건물: %s 가 %s 안" % pair for pair in nested]
    data = {"format": FORMAT, "attribution": ["Building footprints, heights and uses © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright"],
            "license": "ODbL-1.0 (OpenStreetMap 파생 데이터베이스)", "source": {"file": "Data/Buildings/santa_monica_buildings_osm.json", "sha256": hashlib.sha256(raw_text.encode()).hexdigest(), "osm_base": raw["osm3s"]["timestamp_osm_base"]},
            "coordinate_system": {"frame": "local_enu", "units": "mm", "origin_llh": list(rs.ORIGIN_LLH)}, "scope": scope, "simplify_tol_m": args.simplify,
            "edges_cm": "변마다 (길까지의 거리 또는 -1, 맞닿은 이웃의 높이 또는 0), 고리 순서대로", "stats": stats, "buildings": out}
    head = json.dumps({k: v for k, v in data.items() if k != "buildings"}, ensure_ascii=False, separators=(",", ":"))
    return head[:-1] + ',"buildings":[\n' + ",\n".join(json.dumps(b, ensure_ascii=False, separators=(",", ":")) for b in out) + "\n]}\n", report


def main():
    ap = argparse.ArgumentParser(description="OSM 건물 외곽선 → 게임용 건물 파일 (오프라인)")
    ap.add_argument("--name", required=True)
    where = ap.add_mutually_exclusive_group(required=True)
    where.add_argument("--bbox", nargs=4, type=float, metavar=("남", "서", "북", "동"))
    where.add_argument("--center-nodes", nargs="+", metavar="노드")
    ap.add_argument("--radius", type=float, default=400.0)
    ap.add_argument("--simplify", type=float, default=0.10, help="직선 위의 점을 뺄 때 허용하는 벗어남 (m)")
    ap.add_argument("--out-dir", default=OUT_DIR)
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    if not re.fullmatch(r"[A-Za-z0-9_-]+", args.name):
        ap.error("--name 은 영문·숫자·_·- 만")
    text, report = build(args)
    print("\n".join(report))
    path = os.path.join(args.out_dir, args.name + ".json")
    if args.check:
        with open(path, encoding="utf-8") as f:
            same = f.read() == text
        print("일치" if same else "다름: " + path)
        sys.exit(0 if same else 1)
    os.makedirs(args.out_dir, exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    print("저장:", path, len(text.encode()), "바이트")


if __name__ == "__main__":
    main()
