#!/usr/bin/env python3
"""달릴 수 있는 길을 넓히는 시험 (WD-080): 첫 묶음 Ocean → Wilshire → Lincoln → Santa Monica Blvd 를 기존 생성기로 만들어 본다.

  python3 -I Scripts/Data/experiment_first_loop.py <결과 폴더> [--even]

- **게임이 읽는 파일(Content/WorldData/Roads, Data/Roads)은 쓰지 않는다.** 결과 폴더에만 쓰고, 앞뒤 해시를 견준다.
- 기존 규칙(build_road_network · road_surface)을 고치지 않고 입력만 바꾼다: 다각형 하나(4th St ~ Lincoln, Santa Monica Blvd ~ Wilshire)를 범위에 더하고,
  길은 Data/City 의 OSM, 고도 캐시에 없는 점은 USGS 3DEP 격자(Data/Elevation)에서 읽는다. 네트워크 요청 없음.
- --even: 새 엣지의 높이만 거리 ±EVEN_M 의 평균으로 다시 고른다. 기존 규칙(이웃 세 점의 평균)은 점 사이의 거리를 보지 않아, OSM 의 점이 1 m 안팎으로 붙은 자리에
  격자에 없는 10% 경사가 생긴다. 그것이 실패의 까닭인지 견주는 판이다. 기존 엣지는 그대로 둔다.
- 넓히지 않고 돌리면 커밋된 파일과 같은 바이트가 나오는지 먼저 본다 (이 시험 틀이 결과를 바꾸지 않는다는 확인).
"""
import collections
import heapq
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import build_road_network as net  # noqa: E402  (소켓을 막는다)
import build_ground as bg  # noqa: E402
import city_osm  # noqa: E402
import elevation_grid as eg  # noqa: E402
import road_surface as rs  # noqa: E402
import road_surface_connect as rc  # noqa: E402
import scan_report  # noqa: E402

CORNERS = (122898681, 122925012, 122925016, 122898686)      # 4th/Wilshire, Lincoln/Wilshire, Lincoln/Santa Monica, 4th/Santa Monica
LOOP = ["Ocean Avenue", "Wilshire Boulevard", "Lincoln Boulevard", "Santa Monica Boulevard"]
EVEN_M = 10.0
KEEP = [net.OUT, rs.SURFACE_OUT, net.br.RAW, net.NET_RAW, net.br.ELEV_CACHE, net.NET_ELEV_CACHE]


class Heights(dict):
    """고도 캐시 + 없는 점은 격자. 있는 점의 값은 그대로라 기존 엣지의 높이가 바뀌지 않는다."""

    def __init__(self, cache, grid):
        super().__init__(cache)
        self.grid, self.used = grid, {}

    def _read(self, k):
        if k not in self.used:
            lon, lat = (float(c) for c in k.split(","))
            h = self.grid.ortho(rs.enu(lon, lat, rs.ORIGIN_LLH[2])[:2])
            self.used[k] = None if h is None else round(h, 3)
        return self.used[k]

    def __contains__(self, k):
        return super().__contains__(k) or self._read(k) is not None

    def __missing__(self, k):
        h = self._read(k)
        if h is None:
            raise KeyError(k)
        return h


def even(doc, heights, old):
    """새 엣지의 높이를 거리로 고르게. 양 끝은 원래 값 그대로다 (창을 끝까지의 거리로 줄인다)."""
    for e in doc["edges"]:
        if old.get(e["id"]) == e:
            continue
        p = e["points"]
        z = [heights[net.br.key_of(q[0], q[1])] for q in p]
        s = [0.0]
        for a, b in zip(p, p[1:]):
            s.append(s[-1] + net.br.dist_m(a, b))

        def at(d):
            i = next((i for i in range(1, len(s) - 1) if s[i] >= d), len(s) - 1)
            return z[i - 1] + (z[i] - z[i - 1]) * (d - s[i - 1]) / max(s[i] - s[i - 1], 1e-9)
        for i, q in enumerate(p):
            w = min(EVEN_M, s[i], s[-1] - s[i])
            h = sum(at(s[i] + w * k / 10.0) for k in range(-10, 11)) / 21.0 if w > 0 else z[i]
            q[2], q[3] = round(h, 3), round(h + net.br.GEOID_HEIGHT_M, 3)
        e["max_grade"] = round(max(abs(b[2] - a[2]) / max(net.br.dist_m(a, b), 0.1) for a, b in zip(p, p[1:])), 4)
        e["suspect_dem"] = e["max_grade"] > net.SUSPECT_GRADE


def extended(grid):
    """넓힌 도로망 문서. net 의 두 함수를 이 동안만 바꿔 끼운다."""
    legacy, raw, cache = net.load_sources()
    city = net.load_json(city_osm.RAW)
    cars = set(net.CAR_HIGHWAYS.split("|"))
    have = {e["id"] for e in raw["elements"]}
    more = [e for e in city["elements"] if e["id"] not in have and (
        e["type"] == "way" and e.get("tags", {}).get("highway") in cars or
        e["type"] == "node" and e.get("tags", {}).get("highway") in ("traffic_signals", "stop", "give_way", "mini_roundabout"))]
    # 새 다각형에 드는 길과 그 길에 닿는 길만 더한다 (더 넓히면 먼 곳의 기존 노드에 적힌 way 수·통제가 바뀐다)
    pos = {n: (g["lon"], g["lat"]) for e in raw["elements"] + more if e["type"] == "way" for n, g in zip(e["nodes"], e["geometry"])}
    net.BLOCK_CORNER_NODES, first = CORNERS, net.BLOCK_CORNER_NODES
    poly = net.block_polygon(pos)
    net.BLOCK_CORNER_NODES = first
    inside = set()
    for e in raw["elements"] + more:
        if e["type"] == "way":
            geom = [(g["lon"], g["lat"]) for g in e["geometry"]]
            if net.polygon_intervals(geom, net.arc_lengths(geom), poly):
                inside |= set(e["nodes"])
    more = [e for e in more if e["type"] == "way" and inside & set(e["nodes"]) or e["type"] == "node" and e["id"] in inside]
    raw = dict(raw, elements=raw["elements"] + more)
    heights = Heights(cache, grid)
    old = (net.load_sources, net.polygon_intervals)
    try:
        net.load_sources = lambda: (legacy, raw, heights)
        net.polygon_intervals = lambda g, c, p: old[1](g, c, p) + old[1](g, c, poly)
        doc = net.build(verbose=False)
    finally:
        net.load_sources, net.polygon_intervals = old
    doc["experiment"] = {"note": "WD-080 의 시험 자료. 게임이 읽지 않는다", "second_polygon": [list(p) for p in poly],
                         "elevation_points_from_grid": len(heights.used),
                         "sources": [{"file": os.path.relpath(f, rs.ROOT), "sha256": net.sha256(f)} for f in (city_osm.RAW, eg.PATH)]}
    return doc, heights


def restrictions():
    """OSM 의 회전 제한: [(관계 id, 태그, from way 들, via, to way 들)]."""
    out = []
    for i, t, members in city_osm.City().restrictions:
        pick = lambda role: [(k, r) for k, r, x in members if x == role]
        out.append((i, {k: v for k, v in t.items() if k != "type"}, {r for _, r in pick("from")}, pick("via"), {r for _, r in pick("to")}))
    return out


def ring(doc, names, rules):
    """길 이름을 차례로 지나 제자리로 오는 가장 짧은 길 [(엣지, 거꾸로인가)]. 일방통행과 노드를 지나는 회전 제한을 지킨다."""
    out = collections.defaultdict(list)
    for e in doc["edges"]:
        out[e["from"]].append((e, False))
        if not e["oneway"]:
            out[e["to"]].append((e, True))
    node_rules = collections.defaultdict(list)
    for i, t, a, via, b in rules:
        if len(via) == 1 and via[0][0] == "node":
            node_rules[str(via[0][1])].append((t.get("restriction", ""), a, b))

    def allowed(n, e, f):
        for kind, a, b in node_rules[n]:
            if e["osm_way_id"] in a and (kind.startswith("no_") and f["osm_way_id"] in b or kind.startswith("only_") and f["osm_way_id"] not in b):
                return False
        return True
    best = None
    for s in sorted(n for n in out if any(e["name"] == names[0] for e, _ in out[n])):
        heap, seen = [(0.0, 0, s, 0, ())], set()
        count = 0
        while heap:
            d, _, n, k, path = heapq.heappop(heap)
            if best and d >= best[0]:
                break
            if path and n == s and k == len(names) - 1 and allowed(n, path[-1][0], path[0][0]):
                best = (d, path)
                break
            key = (n, k, path[-1][0]["id"] if path else "")
            if key in seen:
                continue
            seen.add(key)
            for e, back in out[n]:
                if path and (e["id"] == path[-1][0]["id"] or not allowed(n, path[-1][0], e)):
                    continue
                for j in (k, k + 1):
                    if j < len(names) and e["name"] == names[j] and (j == k or path):
                        count += 1
                        heapq.heappush(heap, (d + e["length_m"], count, e["from"] if back else e["to"], j, path + ((e, back),)))
    return best


def faces(doc):
    """삼각형을 좌표로 (번호와 순서에 매이지 않게)."""
    v, t = doc["vertices_mm"], doc["triangles"]
    p = [tuple(v[i:i + 3]) for i in range(0, len(v), 3)]
    out = []
    for i in range(0, len(t), 3):
        a = [p[k] for k in t[i:i + 3]]
        k = a.index(min(a))
        out.append(tuple(a[k:] + a[:k]))
    return out


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    before = {f: net.sha256(f) for f in KEEP}
    say = lambda k, v: print("%s: %s" % (k, json.dumps(v, ensure_ascii=False)), flush=True)

    # 0) 시험 틀의 확인
    text = net.dumps(net.build(verbose=False))
    nw0 = rs.Network()
    an0 = rs.Analysis(nw0)
    sf0 = rs.build_network(an0)
    say("넓히지 않으면 커밋된 파일과 같은 바이트", {"도로망": text == open(net.OUT, encoding="utf-8").read(), "주행면": rs.dumps(sf0) == open(rs.SURFACE_OUT, encoding="utf-8").read()})

    # 1) 도로망
    grid = eg.Grid()
    doc, heights = extended(grid)
    if "--even" in sys.argv:
        even(doc, heights, {e["id"]: e for e in nw0.doc["edges"]})
    path = os.path.join(out, "network_first_loop.json")
    with open(path, "w", encoding="utf-8") as f:
        f.write(net.dumps(doc))
    say("도로망 요약", {k: v for k, v in doc["summary"].items() if k not in ("road_names", "skipped_ways", "excluded_edges")})
    say("뺀 길", doc["summary"]["skipped_ways"] + doc["summary"]["excluded_edges"])
    say("격자에서 읽은 고도 점", len(heights.used))
    d = sorted(abs(h - grid.ortho(rs.enu(*(float(c) for c in k.split(",")), rs.ORIGIN_LLH[2])[:2])) for k, h in heights.items()
               if grid.ortho(rs.enu(*(float(c) for c in k.split(",")), rs.ORIGIN_LLH[2])[:2]) is not None)
    say("기존 고도 캐시와 격자의 차 m", {"점": len(d), "중앙": round(d[len(d) // 2], 3), "95%": round(d[int(len(d) * 0.95)], 3), "최대": round(d[-1], 3)})
    old = {k: {x["id"]: json.dumps(x, ensure_ascii=False) for x in nw0.doc[k]} for k in ("nodes", "edges")}
    new = {k: {x["id"]: json.dumps(x, ensure_ascii=False) for x in doc[k]} for k in ("nodes", "edges")}
    for k in old:
        say("기존 도로망의 " + k, {"전체": len(old[k]), "같은 바이트": sum(new[k].get(i) == v for i, v in old[k].items()),
                             "내용이 바뀜": sorted(i for i, v in old[k].items() if i in new[k] and new[k][i] != v), "사라짐": sorted(i for i in old[k] if i not in new[k]), "더해짐": len(set(new[k]) - set(old[k]))})

    print("\n| 새 길 | 엣지 | 길이 m | 차로 | 폭 m | 차로 수의 출처 | 폭의 출처 | 최대 경사 % (엣지) | 최대 경사 % (20 m 로 잰 격자) |\n|---|---|---|---|---|---|---|---|---|")
    by = collections.defaultdict(list)
    for e in doc["edges"]:
        if old["edges"].get(e["id"]) != new["edges"][e["id"]]:
            by[e["name"]].append(e)
    for n, es in sorted(by.items()):
        steep = 0.0
        for e in es:
            dots = [q for _, q in bg.steps([rs.enu(p[0], p[1], rs.ORIGIN_LLH[2])[:2] for p in e["points"]], 2.0)]
            z = [grid.ortho(q) for q in dots]
            steep = max([steep] + [abs(z[i + 10] - z[i]) / math.dist(dots[i], dots[i + 10]) for i in range(len(z) - 10) if math.dist(dots[i], dots[i + 10]) > 15])
        span = lambda k: "%g~%g" % (min(e[k] for e in es), max(e[k] for e in es))
        print("| %s | %d | %.0f | %s | %s | %s | %s | %.1f | %.1f |" % (n, len(es), sum(e["length_m"] for e in es), span("lanes"), span("width_m"),
              ", ".join(sorted({e["lanes_source"] for e in es})), ", ".join(sorted({e["width_source"] for e in es})), 100 * max(e["max_grade"] for e in es), 100 * steep))
    print()

    # 2) 전체 주행면
    nw = rs.Network(path)
    an = rs.Analysis(nw)
    sf, whole = None, None
    try:
        sf = rs.build_network(an)
        with open(os.path.join(out, "surface_first_loop.json"), "w", encoding="utf-8") as f:
            f.write(rs.dumps(sf))
        whole = rs.check_all(sf, nw)
        say("전체 주행면", {"정점": sf["vertex_count"], "삼각형": sf["triangle_count"], "바이트": len(rs.dumps(sf).encode())})
        say("전체 판정 (실패, 목표 미달)", rs.verdict(whole))
        say("전체 검사", whole)
        say("전체 판정, 넓히기 전", rs.verdict(rs.check_all(sf0, nw0)))
    except rs.SurfaceError as ex:
        say("전체 주행면 생성 실패", str(ex))
    say("분석의 문제", an.problems)
    say("뺀 엣지", nw.excluded)
    say("차로 이음을 못 한 곳", {"전": len(nw0.taper_skipped), "후": nw.taper_skipped})
    say("차로 수를 물려받은 엣지", nw.lane_overrides)

    # 3) 교차로마다
    rows0 = {r[0]: r for r in scan_report.collect(nw0, an0)}
    group0 = {frozenset(an0.members[c]): c for c in an0.members}
    names = collections.defaultdict(set)
    for e in doc["edges"]:
        for n in (e["from"], e["to"]):
            names[n].add(e["name"] or e["highway"])
    kinds = {n["id"]: n for n in doc["nodes"]}
    print("\n| 군집 | 만나는 길 | 자리 (동, 북) | 새것인가 | 통제 | 차로 | 폭 m | 종단 경사 % | 교차로 면 경사 % | 횡단 경사 % | 최소 내각 ° | 결과 |\n|---|---|---|---|---|---|---|---|---|---|---|---|")
    changed = collections.Counter()
    for c, kind, n, tris, fails, below, res in scan_report.collect(nw, an):
        mem = an.members[c]
        was = group0.get(frozenset(mem))
        same = was and all(old["nodes"].get(m) == new["nodes"].get(m) for m in mem) and {e.id for m in mem for e, _ in nw.inc[m]} == {e.id for m in mem for e, _ in nw0.inc[m]} \
            and all(old["edges"].get(e.id) == new["edges"][e.id] for m in mem for e, _ in nw.inc[m])
        state = "그대로" if same else ("바뀜" if any(m in old["nodes"] for m in mem) else "새것")
        changed[state, "실패" if fails else "통과"] += 1
        if state == "그대로":
            if fails != rows0[was][4]:
                print("그대로인데 결과가 다르다", c, fails, rows0[was][4])
            continue
        es = {e.id: e for m in mem for e, _ in nw.inc[m]}.values()
        x, y = nw.pos[mem[0]][:2]
        sl = res and res["slopes"]
        print("| %s | %s | %.0f, %.0f | %s | %s | %s | %s | %s | %s | %s | %s | %s |" % (
            c, " × ".join(sorted(set().union(*(names[m] for m in mem)))) + ("" if len(names[c]) > 1 else " (이음)"), x, y, state,
            "/".join(sorted({kinds[m]["traffic_control"] or "모름" for m in mem if kinds[m]["kind"] == "junction"})) or "-",
            "/".join(str(e.lanes) for e in es), "/".join("%g" % e.width for e in es), "%.1f" % (100 * max(json.loads(new["edges"][e.id])["max_grade"] for e in es)),
            "%.1f" % (100 * sl["max_slope_junction"]) if sl else "-", "%.1f" % (100 * max(sl["max_cross_slope_transition"], sl["max_cross_slope_junction"])) if sl else "-",
            res["quality"]["min_angle_deg"] if res else "-", ("실패: " + "; ".join(fails)) if fails else "통과" + (" (목표 미달: %s)" % "; ".join(below) if below else "")))
    say("\n군집의 수", {"%s %s" % k: v for k, v in sorted(changed.items())})
    if not sf:
        return

    # 4) 기존 주행면이 남는가
    a, b = collections.Counter(faces(sf0)), collections.Counter(faces(sf))
    gone = list((a - b).elements())
    v0 = {tuple(sf0["vertices_mm"][i:i + 3]) for i in range(0, len(sf0["vertices_mm"]), 3)}
    v1 = {tuple(sf["vertices_mm"][i:i + 3]) for i in range(0, len(sf["vertices_mm"]), 3)}
    touched = collections.defaultdict(list)
    f0 = faces(sf0)
    lost = set(gone)
    for i, t in enumerate(f0):
        if t in lost:
            r = sf0["regions"][sf0["triangle_region"][i]]
            touched[r.get("edge") or "교차로 " + sf0["junction_groups"][r["group"]]["id"]].append(t)
    say("기존 삼각형", {"전체": len(f0), "좌표까지 같음": len(f0) - len(gone), "사라짐": len(gone), "기존 정점 가운데 남은 것": "%d / %d" % (len(v0 & v1), len(v0))})
    say("사라진 삼각형의 영역", {k: [len(v)] + [round(min(p[j] for t in v for p in t) / 1000) for j in (0, 1)] + [round(max(p[j] for t in v for p in t) / 1000) for j in (0, 1)] for k, v in sorted(touched.items())})
    keep = lambda s: [tuple(s["vertices_mm"][i:i + 3]) for i in range(0, len(s["vertices_mm"]), 3)]
    p0, p1 = keep(sf0), keep(sf)
    say("파일의 앞쪽 정점이 번호까지 같은 수", next((i for i, (x, y) in enumerate(zip(p0, p1)) if x != y), min(len(p0), len(p1))))

    # 새 면과 건물·땅
    fresh = [v for v in v1 - v0]
    gap = sorted((abs(v[2] / 1000.0 - z), round(v[0] / 1000), round(v[1] / 1000)) for v in fresh
                 for h in [grid.ortho((v[0] / 1000.0, v[1] / 1000.0))] if h is not None for z in [bg.orthometric((v[0] / 1000.0, v[1] / 1000.0), h)])
    say("새 정점과 격자의 높이 차 m", {"정점": len(gap), "중앙": round(gap[len(gap) // 2][0], 3), "95%": round(gap[int(len(gap) * 0.95)][0], 3), "큰 것부터 (차, 동, 북)": [[round(g[0], 2)] + list(g[1:]) for g in gap[:-6:-1]]})
    inp = bg.Inputs()
    hit = collections.defaultdict(int)
    surf = rs.Surface(sf)
    old_surf = rs.Surface(sf0)
    for b in inp.buildings:
        for ring_ in b["rings"]:
            for k in range(len(ring_)):
                for _, q in bg.steps([ring_[k - 1], ring_[k]], 1.0):
                    if surf.locate(q[0], q[1]) and not old_surf.locate(q[0], q[1]):
                        hit[b["id"]] += 1
    say("새 면에 외곽선이 걸리는 건물 (1 m 표본 수)", dict(hit))
    with open(os.path.join(out, "plan.svg"), "w", encoding="utf-8") as f:
        f.write(rs.to_svg(sf, nw, "첫 묶음 시험 (WD-080)", size=1600.0, labels=False, window=(-50.0, 700.0, 620.0)))
    a_, b_ = ({n["id"]: n for n in x["nodes"]} for x in (nw0.doc, doc))
    say("내용이 바뀐 기존 노드", {i: {k: [a_[i][k], b_[i][k]] for k in a_[i] if a_[i][k] != b_[i][k]} for i in a_ if i in b_ and a_[i] != b_[i]})

    # 기존 id 를 쓰는 파일
    ids = {i for k in old for i in old[k] if new[k].get(i) != old[k][i]}
    for f in ("Content/WorldData/Roads/santa_monica_drills.json", "Data/Roads/SurfaceCases/Routes/santa_monica_routes.json"):
        text = open(os.path.join(rs.ROOT, f), encoding="utf-8").read()
        say("바뀌거나 사라진 id 를 쓰는 곳 " + f, sorted(i for i in ids if '"%s"' % i in text))

    # 5) 고리
    rules = restrictions()
    comp, sizes = rc.components(rs.Surface(sf))
    say("연결된 덩어리의 삼각형 수", sizes)
    for label, order in (("적힌 순서", LOOP), ("거꾸로", LOOP[::-1])):
        got = ring(doc, order, rules)
        if not got:
            say("고리 " + label, None)
            continue
        res = rc.check_loop(rs.Surface(sf), nw, comp, got[1])
        say("고리 " + label, dict(res, length_m=round(got[0], 1), max_grade=max(e["max_grade"] for e, _ in got[1]), oneway_m=round(sum(e["length_m"] for e, _ in got[1] if e["oneway"]), 1),
                                 lanes=dict(sorted(collections.Counter(e["lanes"] for e, _ in got[1]).items())), new_m=round(sum(e["length_m"] for e, _ in got[1] if old["edges"].get(e["id"]) != new["edges"][e["id"]]), 1)))
        for (e, r), (f, s) in zip(got[1], got[1][1:] + got[1][:1]):
            if e["name"] != f["name"]:
                n = e["from"] if r else e["to"]
                near = [(i, t) for i, t, a, via, b in rules if ("node", int(n)) in via]
                say("  모퉁이 %s → %s" % (e["name"], f["name"]), {"노드": n, "통제": kinds[n]["traffic_control"], "들어오는 차로": [e["lanes"], e["turn_lanes_backward" if r else "turn_lanes_forward"]],
                                                              "이 회전의 way": [e["osm_way_id"], f["osm_way_id"]], "이 노드의 회전 제한": near})
    on = {e["osm_way_id"] for e, _ in got[1]} if got else set()
    say("고리의 길에 걸린 회전 제한", [(i, t, sorted(a), via, sorted(b)) for i, t, a, via, b in rules if a & on or b & on])
    say("쓰지 않은 원본의 해시가 그대로", before == {f: net.sha256(f) for f in KEEP})


if __name__ == "__main__":
    main()
