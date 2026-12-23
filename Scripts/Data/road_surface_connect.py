#!/usr/bin/env python3
"""
도로망 주행면의 연결 검증 (WD-045). 표준 라이브러리만. 네트워크 요청 없음.

 - 삼각형 인접 그래프(변을 공유하는 삼각형끼리 이웃)의 연결 성분: 주행면이 한 덩어리인가, 고립된 조각이 있는가.
 - 한 바퀴 후보 고리(test_road_network.loop_candidates — docs/ROAD_NETWORK_PLAN.md 2.1)가 면 위에서 끊김 없이 이어지는가:
   고리의 중심선과 좌우 바퀴선(±0.8 m)을 0.5 m 간격으로 표본해, 모든 표본이 삼각형 위에 있고 그 삼각형들이 같은 연결 성분인지.

고리의 엣지 순서는 loop_candidates 가 돌려주지 않으므로(길 이름·길이만), 같은 규칙(일방통행 준수, 같은 노드 두 번 없음,
유턴 없음)으로 그 길 이름 순서를 따르는 고리를 다시 찾아 길이가 같은 것을 고른다.
"""
import collections
import math

import road_surface as rs
import test_road_network as trn

STEP_M = 0.5
WHEEL_M = rs.LIMITS["wheel_track_m"] * 0.5


def components(sf):
    """삼각형 인접 그래프의 연결 성분. 돌려주는 것: (삼각형 → 성분 번호, 성분별 삼각형 수 [큰 것부터])."""
    owner = {}
    adj = collections.defaultdict(list)
    for ti, t in enumerate(sf.t):
        for k in range(3):
            key = (min(t[k], t[(k + 1) % 3]), max(t[k], t[(k + 1) % 3]))
            if key in owner:
                adj[ti].append(owner[key])
                adj[owner[key]].append(ti)
            else:
                owner[key] = ti
    comp = [-1] * len(sf.t)
    sizes = []
    for start in range(len(sf.t)):
        if comp[start] >= 0:
            continue
        cid = len(sizes)
        comp[start] = cid
        stack, n = [start], 0
        while stack:
            u = stack.pop()
            n += 1
            for w in adj[u]:
                if comp[w] < 0:
                    comp[w] = cid
                    stack.append(w)
        sizes.append(n)
    return comp, sizes


def component_report(sf):
    """연결 성분 요약과, 가장 큰 성분이 아닌 조각의 목록(어느 엣지·군집의 면인지)."""
    comp, sizes = components(sf)
    main = max(range(len(sizes)), key=lambda c: sizes[c]) if sizes else None
    stray = collections.defaultdict(set)
    for ti, c in enumerate(comp):
        if c != main:
            r = sf.doc["regions"][sf.doc["triangle_region"][ti]]
            stray[c].add(r.get("edge") or sf.doc["junction_groups"][r["group"]]["id"])
    return collections.OrderedDict([
        ("components", len(sizes)), ("largest_triangles", sizes[main] if sizes else 0),
        ("isolated", [{"triangles": sizes[c], "regions": sorted(v)} for c, v in sorted(stray.items())])])


def find_loop(doc, names, length_m):
    """길 이름 순서 names 를 따르는 방향 고리의 엣지 목록 [(엣지 dict, 뒤집혔는가)]. loop_candidates 와 같은 규칙."""
    adj = trn.directed_adj(doc)
    nodes = {n["id"]: n for n in doc["nodes"]}
    seq = list(names) + [names[0]]

    def oriented(e, rev):
        return list(reversed(e["points"])) if rev else e["points"]
    starts = sorted({e["from"] for e in doc["edges"] if e["name"] == names[0] and nodes[e["from"]]["kind"] == "junction"})
    best = None
    for s0 in starts:
        stack = [(s0, [], 0.0, None, frozenset([s0]), 0)]
        while stack:
            v, path, total, hin, seen, idx = stack.pop()
            for e, rev in adj[v]:
                if e["name"] == seq[idx]:
                    idx2 = idx
                elif idx + 1 < len(seq) and e["name"] == seq[idx + 1] and path:
                    idx2 = idx + 1
                else:
                    continue
                w = e["from"] if rev else e["to"]
                pts = oriented(e, rev)
                h0, h1 = trn.heading(pts[0], pts[1]), trn.heading(pts[-2], pts[-1])
                if hin is not None and trn.turn_deg(hin, h0) > trn.UTURN_DEG:
                    continue
                total2 = total + e["length_m"]
                if total2 > length_m + 0.5:
                    continue
                p2 = path + [(e, rev)]
                if w == s0:
                    first = oriented(p2[0][0], p2[0][1])
                    if (idx2 >= len(names) - 1 and abs(total2 - length_m) <= 0.11
                            and trn.turn_deg(h1, trn.heading(first[0], first[1])) <= trn.UTURN_DEG):
                        key = tuple(x["id"] for x, _ in p2)
                        if best is None or key < best[0]:
                            best = (key, p2)
                    continue
                if w not in seen:
                    stack.append((w, p2, total2, h1, seen | {w}, idx2))
    return best[1] if best else None


def check_loop(sf, nw, comp, path):
    """고리 하나: 중심선·좌우 바퀴선의 0.5 m 표본이 모두 면 위에 있고 같은 연결 성분인가."""
    pts = []
    for e, rev in path:
        edge = nw.edges.get(e["id"])
        if edge is None:
            return collections.OrderedDict([("ok", False), ("reason", "엣지 %s 가 주행면에 없다 (제외됨)" % e["id"])])
        seq = [p[:2] for p in (edge.pts[::-1] if rev else edge.pts)]
        pts += seq if not pts else seq[1:]
    samples = misses = 0
    first_miss = None
    comps = collections.Counter()
    kinds = collections.Counter()
    acc = 0.0
    dense = [pts[0]]
    for a, b in zip(pts, pts[1:]):
        seg = math.hypot(b[0] - a[0], b[1] - a[1])
        pos = STEP_M - acc
        while pos <= seg:
            dense.append((a[0] + (b[0] - a[0]) * pos / seg, a[1] + (b[1] - a[1]) * pos / seg))
            pos += STEP_M
        acc = (acc + seg) % STEP_M
    n = len(dense)
    for k in range(n):
        p0, p1 = dense[k - 1], dense[(k + 1) % n]  # 고리이므로 처음과 끝이 이어진다
        tx, ty = p1[0] - p0[0], p1[1] - p0[1]
        ln = math.hypot(tx, ty) or 1.0
        for off in (0.0, WHEEL_M, -WHEEL_M):
            x, y = dense[k][0] - ty / ln * off, dense[k][1] + tx / ln * off
            hits = sf.locate(x, y)
            samples += 1
            if not hits:
                misses += 1
                first_miss = first_miss or (round(x, 2), round(y, 2))
                continue
            comps[comp[hits[0][0]]] += 1
            kinds[rs.KIND_NAMES[sf.kind[hits[0][0]]]] += 1
    return collections.OrderedDict([
        ("ok", misses == 0 and len(comps) == 1), ("enu_length_m", round(rs._plen(pts), 1)), ("edges", len(path)),
        ("samples", samples), ("misses", misses), ("first_miss_xy_m", first_miss), ("components_touched", len(comps)),
        ("samples_by_kind", dict(sorted(kinds.items())))])


def check_connectivity(doc, nw, limit=8):
    """전체 주행면의 연결 검증 결과. 고리는 loop_candidates 의 처음 limit 개 (계획 2.1 의 세 고리 + 그 밖의 후보)."""
    sf = rs.Surface(doc)
    comp, _ = components(sf)
    res = component_report(sf)
    loops = []
    for lp in trn.loop_candidates(nw.doc, limit=limit):
        path = find_loop(nw.doc, lp["names"], lp["length_m"])
        row = collections.OrderedDict([("names", lp["names"]), ("length_m", lp["length_m"])])
        if path is None:
            row.update([("ok", False), ("reason", "고리의 엣지 순서를 다시 찾지 못했다")])
        else:
            row.update(check_loop(sf, nw, comp, path))
        loops.append(row)
    res["loops"] = loops
    return res
