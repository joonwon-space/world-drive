"""OSM 의 길에서 자리·폭·종단을 셈한다. 땅(build_ground.py)과 길(build_streets.py)이 같은 폭을 쓰게 한 곳에 둔다 (WD-078 1c)."""
import math

import ground_mesh as gm

ARTERIAL = {"trunk", "trunk_link", "primary", "secondary", "secondary_link", "tertiary", "residential", "unclassified"}
MOTORWAY = {"motorway", "motorway_link"}
I10 = {22723789, 22728829, 43051027, 148252634}      # trunk 로 적힌 I-10 의 터널과 파인 길
INCLINE = [1290364467, 1317546300, 23008980]         # California Incline, 아래 → 위
LANE_M = 3.2
PARK_LANE_M = 2.2          # 길가 주차 한 줄. trunk 와 일방통행 연결로에는 없다
LANES_DEFAULT = {"trunk": 3, "trunk_link": 1, "primary": 4, "secondary": 2, "secondary_link": 1, "tertiary": 2, "residential": 2, "unclassified": 2}
SIDEWALK_HALF_M = 0.9
CURB_GAP_M = 0.3           # 보도 안쪽 끝과 차도 사이
WALL_GAP_M = 0.8
TREE_CLEAR_M = 0.6         # 실제 나무의 중심과 차도 끝 사이
ROW_STEP_M = 8.0           # tree_row 의 나무 간격 (어림)


def dist(a, b):
    dx, dy = a[0] - b[0], a[1] - b[1]
    return math.sqrt(dx * dx + dy * dy)


def steps(path, gap):
    """선을 따라 gap 마다의 (거리, 점). 양 끝을 포함한다."""
    total = sum(dist(a, b) for a, b in zip(path, path[1:]))
    n = max(1, round(total / gap))
    want, out, s, k = [total * i / n for i in range(n + 1)], [], 0.0, 0
    for a, b in zip(path, path[1:]):
        d = dist(a, b)
        while k <= n and (want[k] <= s + d or k == n and b is path[-1]):
            t = min(1.0, (want[k] - s) / d) if d else 0.0
            out.append((want[k], (a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t)))
            k += 1
        s += d
    return out


def side(dots, i, reach=2):
    """i 번째 점에서 진행 방향의 왼쪽 단위 벡터. 앞뒤 reach 개로 고르게."""
    a, b = dots[max(0, i - reach)][1], dots[min(len(dots) - 1, i + reach)][1]
    n = dist(a, b)
    return -(b[1] - a[1]) / n, (b[0] - a[0]) / n


def ray(p, n, a, b):
    """p 에서 방향 n 으로 선분 ab 까지의 거리."""
    dx, dy = b[0] - a[0], b[1] - a[1]
    den = n[0] * dy - n[1] * dx
    if abs(den) < 1e-9:
        return None
    k = ((a[0] - p[0]) * dy - (a[1] - p[1]) * dx) / den
    m = ((a[0] - p[0]) * n[1] - (a[1] - p[1]) * n[0]) / den
    return k if 0.0 <= m < 1.0 and k > 0.0 else None


def look(segs, q, n, reach):
    """q 에서 n 방향으로 가장 가까운 선까지 (직각으로 잰 거리)."""
    x, y = q[0] + n[0] * reach, q[1] + n[1] * reach
    best = None
    for i in segs.idx.near(min(q[0], x), min(q[1], y), max(q[0], x), max(q[1], y)):
        k = ray(q, n, *segs.segs[i])
        if k is not None and k < reach and (best is None or k < best):
            best = k
    return best


def clean(p):
    return [q for i, q in enumerate(p) if i == 0 or q != p[i - 1]]


def driven_ways(city):
    """땅 위의 차도 {way: (tags, 점)}. I-10 과 땅 아래의 길은 뺀다."""
    out = {}
    for w, (t, p, _) in sorted(city.ways.items()):
        if t.get("highway") in ARTERIAL and w not in I10 and t.get("area") != "yes" and t.get("tunnel") != "yes" and t.get("layer") != "-1":
            out[w] = (t, clean(p))
    return out


def side_looks(p, walks, walls):
    """길을 따라가며 좌우로 본 가장 가까운 보도의 중심과 건물 벽까지의 거리들: (점의 수, 왼쪽, 오른쪽)."""
    L, R = {"walk": [], "wall": []}, {"walk": [], "wall": []}
    dots = steps(p, min(8.0, sum(dist(a, b) for a, b in zip(p, p[1:])) / 4))
    for i in range(len(dots)):
        n = side(dots, i, 1)
        for out, s in ((L, 1.0), (R, -1.0)):
            for name, segs in (("walk", walks), ("wall", walls)):
                k = look(segs, dots[i][1], (n[0] * s, n[1] * s), 24.0)
                if k is not None and k > 2.0:
                    out[name].append(k)
    return len(dots), L, R


def pick(v, q=0.5):
    return sorted(v)[int(len(v) * q)] if v else None


def road_widths(city, walls):
    """차도마다의 폭 {way: {"left", "right"(차도 끝), "walk_left", …(보도 중심), "wall_left", …, "lanes", "lanes_used"}}. 어림이다."""
    ways = driven_ways(city)
    walks = gm.Segments([(a, b) for t, p, _ in city.ways.values() if t.get("footway") == "sidewalk" for a, b in zip(clean(p), clean(p)[1:])])
    planted = [q for n, (t, q) in sorted(city.nodes.items()) if t.get("natural") == "tree"]
    planted += [q for w, (t, p, _) in sorted(city.ways.items()) if t.get("natural") == "tree_row" for _, q in steps(p, ROW_STEP_M)]
    lines = [(w, a, b) for w, (t, p) in ways.items() for a, b in zip(p, p[1:])]
    nearest, trunks = gm.Segments([(a, b) for _, a, b in lines]), {}
    for q in planted:            # 실제 나무마다 가장 가까운 차도와 그 쪽
        got = nearest.nearest(q, 12.0)
        if got:
            w, a, b = lines[got[1]]
            key = w, "left" if gm.orient(a, b, q) > 0 else "right"
            trunks[key] = min(trunks.get(key, 1e9), got[0])
    out = {}
    for w, (t, p) in ways.items():
        count, L, R = side_looks(p, walks, walls)
        h, one = t["highway"], t.get("oneway") in ("yes", "1", "-1")
        lanes = int(t["lanes"]) if t.get("lanes", "").isdigit() else None
        n = lanes or (1 if one else LANES_DEFAULT[h])
        half = n * LANE_M / 2.0
        parked = 0.0 if h in ("trunk", "trunk_link", "secondary_link") or one and n == 1 and h != "residential" or t.get("expressway") == "yes" or w in INCLINE else PARK_LANE_M
        o = {"lanes": lanes, "lanes_used": n, "source": "assumed"}
        for name, seen in (("left", L), ("right", R)):
            walk = pick(seen["walk"]) if len(seen["walk"]) * 3 >= count else None
            wall = pick(seen["wall"], 0.1)
            d = half + parked
            if walk is not None:
                d = min(d, walk - SIDEWALK_HALF_M - CURB_GAP_M)
            if wall is not None:
                d = min(d, wall - WALL_GAP_M)
            if (w, name) in trunks:         # 실제 나무가 선 자리는 차도가 아니다. 다만 차로는 남긴다
                d = min(d, max(half, trunks[w, name] - TREE_CLEAR_M))
            o[name], o["walk_" + name], o["wall_" + name] = round(max(d, 2.7), 2), walk, wall
        out[w] = o
    return out
