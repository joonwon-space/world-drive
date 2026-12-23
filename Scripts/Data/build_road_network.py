#!/usr/bin/env python3
"""
도로망 그래프 생성 (WD-031, 도로망 일반화 1단계 — 데이터).

  python3 -I Scripts/Data/build_road_network.py          # → Content/WorldData/Roads/santa_monica_network.json
  python3 -I Scripts/Data/build_road_network.py --check  # 파일을 쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은지만 본다

- 입력은 **캐시된 원본만** 쓴다: Data/Roads/ocean_ave_osm.json (OSM, ODbL) 과
  Data/Roads/usgs_3dep_elevation_cache.json (USGS 3DEP). 네트워크 요청을 하지 않는다 —
  시작할 때 소켓 연결·이름 조회를 막아, 실수로 요청 코드가 불려도 실패하게 한다.
- 고도 캐시에 없는 점이 하나라도 있는 구간은 만들지 않고 이유를 출력한다 (값을 지어내지 않는다).
- 기존 한 길 전용 출력(ocean_ave_roads.json, build_roads.py)은 건드리지 않는다. 실행 전후 해시를 비교해 확인한다.
- Google 3D Tiles 는 쓰지 않는다. 결과는 보이지 않는 주행면·경로 계산용이며 화면에 지도로 그리지 않는다.

스키마(worlddrive-road-network-v1)는 docs/ROAD_NETWORK_PLAN.md 3장.
"""
import hashlib
import json
import math
import os
import socket
import sys


def _no_network(*_a, **_k):
    raise RuntimeError("build_road_network.py 는 네트워크를 쓰지 않는다 (캐시된 원본만 사용)")


HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # 저장소에 __pycache__ 를 남기지 않는다
import build_roads as br  # noqa: E402  (한 길 전용 도구의 상수·함수를 그대로 써서 같은 샘플 점 = 같은 캐시 키를 얻는다)

# 요청 차단: 이 프로세스에서 이름 조회·연결을 할 수 없게 한다 (urllib 포함). import 뒤에 막는다 (ssl 이 socket 을 상속).
socket.socket.connect = _no_network  # type: ignore[method-assign]
socket.socket.connect_ex = _no_network  # type: ignore[method-assign]
socket.create_connection = _no_network  # type: ignore[assignment]
socket.getaddrinfo = _no_network  # type: ignore[assignment]

ROOT = br.ROOT
OUT = os.path.join(ROOT, "Content", "WorldData", "Roads", "santa_monica_network.json")
LEGACY_OUT = br.OUT
FORMAT = "worlddrive-road-network-v1"
SHOULDER_M = br.SHOULDER_M
MPH_TO_KPH = 1.609344
SUSPECT_GRADE = br.MAX_CROSS_GRADE  # 이보다 가파른 엣지는 DEM 오차 의심으로 표시만 한다 (제외하지 않음)
MIN_EDGE_M = 0.5  # 이보다 짧은 엣지는 만들지 않는다 (같은 노드 두 번 등)


def load_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


def is_oneway(t):
    return t.get("oneway") in ("yes", "1", "true", "-1")


def parse_maxspeed(v):
    """OSM maxspeed → (km/h, 출처). 없거나 못 읽으면 (None, "missing")."""
    if not v:
        return None, "missing"
    s = v.strip().lower()
    try:
        if s.endswith("mph"):
            return round(float(s[:-3].strip()) * MPH_TO_KPH, 1), "osm:maxspeed"
        return round(float(s.split()[0]), 1), "osm:maxspeed"
    except ValueError:
        return None, "unparsed:" + v


def local_xy(p, origin):
    """(경도, 위도) → origin 기준 국소 평면(동, 북 m). build_roads.dist_m 과 같은 근사."""
    c = math.cos(math.radians((p[1] + origin[1]) * 0.5))
    return ((p[0] - origin[0]) * 111320.0 * c, (p[1] - origin[1]) * 111320.0)


def covered_ways(d):
    """build_roads.build 와 같은 규칙으로 '고도가 캐시돼 있을 수 있는 범위' 를 정한다.
    주 도로(범위 안 Ocean Avenue)는 전체, 교차 도로는 Ocean Ave 교차점에서 CROSS_CLIP_M 까지.
    반환: [(way, tags, role, 샘플 점 목록, 샘플 인덱스→노드 id)] 와 제외 목록."""
    S, W, N, E = br.BBOX
    elements = sorted(d["elements"], key=lambda e: e["id"])

    def is_main(e):
        return e.get("tags", {}).get("name") == br.MAIN_NAME and any(
            S <= g["lat"] <= N and W <= g["lon"] <= E for g in e["geometry"])

    main_nodes = {n for e in elements if is_main(e) for n in e["nodes"]}
    out, skipped = [], []
    for e in elements:
        t = e.get("tags", {})
        geom = [(g["lon"], g["lat"]) for g in e["geometry"]]
        role = "main" if is_main(e) else "cross"
        if t.get("bridge") or t.get("tunnel") or t.get("layer", "0") != "0":
            # 교량·터널·다른 층은 지반고(DEM)로 높이를 만들 수 없다. 이 데이터에는 없지만 규칙으로 둔다.
            skipped.append((e["id"], t.get("name"), "bridge/tunnel/layer — DEM 으로 높이를 만들 수 없음"))
            continue
        if role == "cross":
            junctions = [i for i, n in enumerate(e["nodes"]) if n in main_nodes]
            if not junctions:
                skipped.append((e["id"], t.get("name"), "주 도로와 만나지 않음 — 고도 캐시 없음"))
                continue
            geom = br.clip_around(geom, junctions, br.CROSS_CLIP_M)
        # 잘린 기하의 각 정점이 원래 OSM 노드인지 (7자리 키로 대조: 잘린 끝의 보간 계산이 부동소수 1ulp 다를 수 있음)
        vkey = {br.key_of(g["lon"], g["lat"]): n for g, n in zip(e["geometry"], e["nodes"])}
        pts = br.resample(geom)
        node_at = {}
        idx = 0
        for k, v in enumerate(geom):
            if k > 0:
                idx += max(1, int(math.ceil(br.dist_m(geom[k - 1], v) / br.SAMPLE_SPACING_M)))
            nid = vkey.get(br.key_of(*v))
            if nid is None:
                # 교차 도로를 150 m 에서 자른 끝: 실제 길의 끝이 아니라 데이터 범위의 끝
                nid = "clip:%d:%s" % (e["id"], "start" if k == 0 else "end")
            node_at[idx] = str(nid)
        assert idx == len(pts) - 1, "샘플 인덱스 계산이 build_roads.resample 과 다르다"
        out.append((e, t, role, pts, node_at))
    return out, skipped


def build(verbose=True):
    log = print if verbose else (lambda *a, **k: None)
    d = load_json(br.RAW)
    cache = load_json(br.ELEV_CACHE)
    ways, skipped = covered_ways(d)

    # 그래프 노드: 덮인 way 끝점 + 두 곳 이상에서 쓰이는 노드(교차점·이음점)
    usage = {}
    for e, _, _, _, node_at in ways:
        for nid in node_at.values():
            usage[nid] = usage.get(nid, 0) + 1
    graph_nodes = set()
    for e, _, _, pts, node_at in ways:
        graph_nodes.add(node_at[0])
        graph_nodes.add(node_at[len(pts) - 1])
        graph_nodes |= {n for n in node_at.values() if usage[n] >= 2}

    node_pos, node_h = {}, {}
    edges, excluded = [], []
    missing_total = 0
    for e, t, role, pts, node_at in ways:
        cuts = sorted(i for i, n in node_at.items() if n in graph_nodes)
        for a, b in zip(cuts, cuts[1:]):
            seg = pts[a:b + 1]
            keys = [br.key_of(lon, lat) for lon, lat in seg]
            missing = [k for k in keys if k not in cache]
            if missing:
                missing_total += len(missing)
                excluded.append((e["id"], t.get("name"), "고도 캐시에 없는 점 %d개 — 만들지 않음" % len(missing)))
                continue
            # 연속 중복 점 제거 (OSM 에 같은 좌표 정점이 연달아 있을 때)
            clean = [(seg[0], keys[0])]
            for p, k in zip(seg[1:], keys[1:]):
                if k != clean[-1][1]:
                    clean.append((p, k))
            raw = [cache[k] for _, k in clean]
            length = sum(br.dist_m(p[0], q[0]) for p, q in zip(clean, clean[1:]))
            na, nb = node_at[a], node_at[b]
            if length < MIN_EDGE_M or len(clean) < 2:
                excluded.append((e["id"], t.get("name"), "길이 %.2f m < %.1f m" % (length, MIN_EDGE_M)))
                continue
            for nid, (p, k) in ((na, clean[0]), (nb, clean[-1])):
                node_pos.setdefault(nid, p)
                h = cache[k]
                if nid in node_h and abs(node_h[nid] - h) > 1e-9:
                    raise RuntimeError("노드 %s 의 고도가 way 마다 다르다" % nid)
                node_h[nid] = h
            # 3점 이동 평균 (DEM 격자 잡음 완화). 양 끝(노드)은 원래 값 → 노드에서 만나는 엣지 높이가 정확히 같다.
            sm = [raw[0]] + [(raw[i - 1] + raw[i] + raw[i + 1]) / 3.0 for i in range(1, len(raw) - 1)] + [raw[-1]]
            coords = [p for p, _ in clean]
            if t.get("oneway") == "-1":
                # 역방향 일방통행: 점 순서를 뒤집어 진행 방향 = 점 순서 (build_roads 와 같은 규칙)
                coords, sm, na, nb = list(reversed(coords)), list(reversed(sm)), nb, na
            lanes, lanes_src, width, width_src = br.width_of(t)

            def lane_count(key):
                return int(t[key]) if t.get(key, "").isdigit() else None

            oneway = is_oneway(t)
            if oneway:
                lf, lb, tf, tb = lanes, 0, t.get("turn:lanes"), None
            else:
                lf, lb = lane_count("lanes:forward"), lane_count("lanes:backward")
                tf, tb = t.get("turn:lanes:forward"), t.get("turn:lanes:backward")
            kph, kph_src = parse_maxspeed(t.get("maxspeed"))
            grade = max((abs(sm[i + 1] - sm[i]) / max(br.dist_m(coords[i], coords[i + 1]), 0.1)
                         for i in range(len(coords) - 1)), default=0.0)
            edges.append({
                "id": "e%d_%d" % (e["id"], a),
                "from": na, "to": nb,
                "osm_way_id": e["id"],
                "name": t.get("name", ""),
                "highway": t.get("highway", ""),
                # 이 엣지가 기존 한 길 데이터의 어느 쪽이었는지 (main = Ocean Ave, cross = 교차 도로). 참고용
                "legacy_role": role,
                "oneway": oneway,
                "lanes": lanes, "lanes_source": lanes_src,
                "width_m": round(width, 2), "width_source": width_src,
                "lanes_forward": lf, "lanes_backward": lb,
                "turn_lanes_forward": tf.split("|") if tf is not None else [],
                "turn_lanes_backward": tb.split("|") if tb is not None else [],
                "maxspeed_kph": kph, "maxspeed_source": kph_src,
                "bridge": False, "tunnel": False, "layer": 0,
                "length_m": round(length, 2),
                "max_grade": round(grade, 4),
                "suspect_dem": grade > SUSPECT_GRADE,
                # [경도, 위도, NAVD88 정표고 m, 타원체고 m] — worlddrive-roads-v1 과 같은 형식
                "points": [[round(lon, 7), round(lat, 7), round(h, 3), round(h + br.GEOID_HEIGHT_M, 3)]
                           for (lon, lat), h in zip(coords, sm)],
            })

    # 노드 속성
    inc = {}
    for ed in edges:
        inc.setdefault(ed["from"], []).append((ed, True))
        inc.setdefault(ed["to"], []).append((ed, False))
    raw_usage = {}
    for el in d["elements"]:
        for n in set(el["nodes"]):
            raw_usage[n] = raw_usage.get(n, 0) + 1

    def dir_from_node(ed, at_start, dist):
        """노드에서 엣지 안쪽으로 dist m 간 점의 (국소 평면 방향 단위벡터, 높이)."""
        pts = ed["points"] if at_start else list(reversed(ed["points"]))
        acc = 0.0
        for p, q in zip(pts, pts[1:]):
            s = br.dist_m(p, q)
            if acc + s >= dist and s > 0:
                f = (dist - acc) / s
                h = p[2] + (q[2] - p[2]) * f
                break
            acc += s
        else:
            q, h = pts[-1], pts[-1][2]
        x, y = local_xy(pts[1], pts[0])
        n = math.hypot(x, y) or 1.0
        return (x / n, y / n), h

    nodes = []
    for nid in sorted(inc, key=str):
        ie = inc[nid]
        osm_id = None if nid.startswith("clip:") else int(nid)
        deg = len(ie)
        if osm_id is None:
            kind = "coverage_end"  # 데이터 범위의 끝 (실제 길은 이어진다)
        elif deg >= 3:
            kind = "junction"
        elif deg == 2:
            kind = "joint"  # way 가 바뀌는 이음점 (태그가 달라지는 곳)
        else:
            kind = "open_end"  # 받아 둔 원본 안에서는 끝. 원본에 없는 길로 이어질 수 있다
        radius = max(ed["width_m"] * 0.5 + SHOULDER_M for ed, _ in ie)
        dirs = [dir_from_node(ed, st, 0.0)[0] for ed, st in ie]
        min_ang = None
        for i in range(len(dirs)):
            for j in range(i + 1, len(dirs)):
                c = max(-1.0, min(1.0, dirs[i][0] * dirs[j][0] + dirs[i][1] * dirs[j][1]))
                ang = math.degrees(math.acos(c))
                min_ang = ang if min_ang is None else min(min_ang, ang)
        # 띠 메시를 그냥 겹쳤을 때 생기는 턱 추정: 엣지 A 의 중심선 높이를, 다른 엣지 B 의 주행면 가장자리
        # (노드에서 B 반폭 + 갓길) 거리에서 잰 값과 노드 높이의 차. B 의 면은 횡단 경사 0 이라 노드 높이로 본다.
        step = 0.0
        if deg >= 2:
            for ea, sa in ie:
                for eb, sb in ie:
                    if ea is eb:
                        continue
                    _, h = dir_from_node(ea, sa, eb["width_m"] * 0.5 + SHOULDER_M)
                    step = max(step, abs(h - node_h[nid]))
        lon, lat = node_pos[nid]
        h = node_h[nid]
        nodes.append({
            "id": nid, "osm_node_id": osm_id, "kind": kind, "degree": deg,
            # 원본(OSM 응답)에서 이 노드를 쓰는 way 수와, 그중 그래프에 없는 것 (범위 밖으로 잘림)
            "osm_way_count": raw_usage.get(osm_id, 0) if osm_id is not None else 1,
            "lon": round(lon, 7), "lat": round(lat, 7),
            "height_m": round(h, 3), "ellipsoid_height_m": round(h + br.GEOID_HEIGHT_M, 3),
            "junction_radius_m": round(radius, 2),
            "min_angle_deg": round(min_ang, 1) if min_ang is not None else None,
            "overlap_step_m": round(step, 3),
        })

    summary = summarize(nodes, edges)
    summary["skipped_ways"] = [{"osm_way_id": a, "name": b, "reason": c} for a, b, c in skipped]
    summary["excluded_edges"] = [{"osm_way_id": a, "name": b, "reason": c} for a, b, c in excluded]
    summary["missing_elevation_points"] = missing_total
    doc = {
        "format": FORMAT,
        "attribution": [
            "Road geometry, lane counts, turn lanes and speed limits © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright",
            "Elevation: U.S. Geological Survey 3DEP (Elevation Point Query Service), public domain",
        ],
        "osm_base_timestamp": d.get("osm3s", {}).get("timestamp_osm_base"),
        "osm_fetch": d.get("worlddrive_source"),
        "sources": {
            "osm": {"file": "Data/Roads/ocean_ave_osm.json", "sha256": sha256(br.RAW)},
            "elevation": {"file": "Data/Roads/usgs_3dep_elevation_cache.json", "sha256": sha256(br.ELEV_CACHE)},
        },
        "coverage_note": "Ocean Avenue (bbox %s) 전체 + Ocean Ave 교차점에서 %.0f m 까지의 교차 도로. "
                         "고도가 캐시된 범위만. coverage_end 노드는 데이터 범위의 끝이지 실제 막다른 길이 아니다."
                         % (list(br.BBOX), br.CROSS_CLIP_M),
        "geoid_height_m": br.GEOID_HEIGHT_M,
        "geoid_note": "NOAA NGS GEOID18 at 1550 Ocean Ave, applied to the whole area (approximation)",
        "sample_spacing_m": br.SAMPLE_SPACING_M,
        "shoulder_m": SHOULDER_M,
        "summary": summary,
        "nodes": nodes,
        "edges": edges,
    }
    for s_ in skipped:
        log("way 제외:", *s_)
    for s_ in excluded:
        log("엣지 제외:", *s_)
    return doc


def components(node_ids, edges, directed=False):
    """연결 요소. directed=True 면 강하게 연결된 요소(일방통행 방향 존중, 양방향 엣지는 두 방향)."""
    adj = {n: [] for n in node_ids}
    radj = {n: [] for n in node_ids}
    for ed in edges:
        adj[ed["from"]].append(ed["to"])
        radj[ed["to"]].append(ed["from"])
        if not directed or not ed["oneway"]:
            adj[ed["to"]].append(ed["from"])
            radj[ed["from"]].append(ed["to"])
    # Kosaraju (반복형)
    order, seen = [], set()
    for s in node_ids:
        if s in seen:
            continue
        seen.add(s)
        stack = [(s, iter(adj[s]))]
        while stack:
            v, it = stack[-1]
            nxt = next((w for w in it if w not in seen), None)
            if nxt is None:
                order.append(v)
                stack.pop()
            else:
                seen.add(nxt)
                stack.append((nxt, iter(adj[nxt])))
    comp, comps = {}, []
    for s in reversed(order):
        if s in comp:
            continue
        cur, stack = [], [s]
        comp[s] = len(comps)
        while stack:
            v = stack.pop()
            cur.append(v)
            for w in radj[v]:
                if w not in comp:
                    comp[w] = len(comps)
                    stack.append(w)
        comps.append(cur)
    return comps


def summarize(nodes, edges):
    ids = [n["id"] for n in nodes]
    und = components(ids, edges)
    scc = components(ids, edges, directed=True)
    kinds = {}
    for n in nodes:
        kinds[n["kind"]] = kinds.get(n["kind"], 0) + 1
    names = sorted({e["name"] for e in edges})
    all_pts = [p for e in edges for p in e["points"]]
    junction_steps = [n["overlap_step_m"] for n in nodes if n["kind"] == "junction"]
    return {
        "node_count": len(nodes),
        "edge_count": len(edges),
        "node_kinds": dict(sorted(kinds.items())),
        "total_length_m": round(sum(e["length_m"] for e in edges), 1),
        "oneway_edges": sum(e["oneway"] for e in edges),
        "suspect_dem_edges": sum(e["suspect_dem"] for e in edges),
        "maxspeed_missing_edges": sum(e["maxspeed_kph"] is None for e in edges),
        "road_names": names,
        "components_undirected": len(und),
        "largest_component_nodes": max(len(c) for c in und),
        "strong_components_directed": len(scc),
        "largest_strong_component_nodes": max(len(c) for c in scc),
        "max_overlap_step_m_at_junctions": round(max(junction_steps, default=0.0), 3),
        "bbox": [round(min(p[1] for p in all_pts), 7), round(min(p[0] for p in all_pts), 7),
                 round(max(p[1] for p in all_pts), 7), round(max(p[0] for p in all_pts), 7)],
        "height_range_m": [round(min(p[2] for p in all_pts), 3), round(max(p[2] for p in all_pts), 3)],
    }


def full_geometry_gap(d, cache):
    """원본 way 전체(150 m 자르기 없이)를 쓰려면 더 필요한 고도 점 수와 길이 (확장 비용 추정용)."""
    need, total = set(), 0.0
    for e in d["elements"]:
        geom = [(g["lon"], g["lat"]) for g in e["geometry"]]
        total += sum(br.dist_m(a, b) for a, b in zip(geom, geom[1:]))
        need |= {br.key_of(*p) for p in br.resample(geom)}
    return round(total, 1), len(need - set(cache))


def dumps(doc):
    return json.dumps(doc, ensure_ascii=False, indent=1) + "\n"


def main():
    check = "--check" in sys.argv[1:]
    protected = [LEGACY_OUT, br.RAW, br.ELEV_CACHE]
    before = {p: sha256(p) for p in protected}
    doc = build()
    text = dumps(doc)
    if check:
        same = os.path.exists(OUT) and open(OUT, encoding="utf-8").read() == text
        print("커밋된 도로망과 같음" if same else "다름: 다시 만들어야 한다 → " + OUT)
    else:
        with open(OUT, "w", encoding="utf-8") as f:
            f.write(text)
        print("→", OUT)
    after = {p: sha256(p) for p in protected}
    for p in protected:
        print("불변 확인" if before[p] == after[p] else "변경됨!", os.path.relpath(p, ROOT), after[p][:16])
    if before != after:
        sys.exit("기존 파일이 바뀌었다")
    s = doc["summary"]
    print("노드 %d (%s), 엣지 %d, 총 %.1f m, 연결 요소 %d (최대 %d 노드), 방향 고려 강연결 요소 %d (최대 %d)"
          % (s["node_count"], s["node_kinds"], s["edge_count"], s["total_length_m"], s["components_undirected"],
             s["largest_component_nodes"], s["strong_components_directed"], s["largest_strong_component_nodes"]))
    print("교차 노드 겹침 턱 추정 최대 %.3f m, 고도 캐시 누락 %d점, DEM 의심 엣지 %d"
          % (s["max_overlap_step_m_at_junctions"], s["missing_elevation_points"], s["suspect_dem_edges"]))
    total, gap = full_geometry_gap(load_json(br.RAW), load_json(br.ELEV_CACHE))
    print("참고: 원본 way 전체 길이 %.1f m, 전체를 쓰려면 더 필요한 고도 점 %d개 (EPQS 요청 1점 1회)" % (total, gap))
    if check and not same:
        sys.exit(1)


if __name__ == "__main__":
    main()
