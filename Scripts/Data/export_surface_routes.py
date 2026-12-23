#!/usr/bin/env python3
"""
새 주행면의 UE 통합 시험(WD-047)이 쓰는 경로 목록을 생성기에서 뽑는다.

  python3 -I Scripts/Data/export_surface_routes.py            # Data/Roads/SurfaceCases/Routes/santa_monica_routes.json 을 쓴다
  python3 -I Scripts/Data/export_surface_routes.py --check    # 쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은지 본다
  python3 -I Scripts/Data/export_surface_routes.py --out 파일  # 다른 곳에 쓴다 (실험용)

담는 것 (모두 원점 ENU 의 정수 mm, 주행면 파일과 같은 좌표계):
  - wheel_paths : 생성기의 바퀴선 검사(road_surface.check_wheels)가 보는 군집별 진입·진출 쌍의 경로 **전부**. 런타임이 같은 목록을
                  실제 충돌면에 쏴 보도록, 경로를 이루는 다리(엣지 구간)를 그대로 적는다 — 모깎기는 런타임 시험이 같은 식으로 다시 한다
                  (다시 만든 경로의 길이를 fillet_length_mm 와 대조한다).
  - generator_check : 그 검사가 낸 수치 (표본 수·누락·5 cm 높이 차·1 m 경사 변화). 런타임 결과가 이것과 모순되지 않는지 본다.
  - loops       : 한 바퀴 고리 후보 (test_road_network.loop_candidates, 일방통행 방향 준수). 엣지와 방향의 순서.
  - width_steps : 폭이 바뀌는 이음 전부 — 차수 2 이고 거의 직선(through_min_angle_deg 이상)인데 두 엣지의 폭이 다른 노드.
                  그래프에서 뽑는다(주행면이 그 자리를 넓혔는지와 무관하게 같은 목록). reason 에 주행면이 한 일을 적는다:
                  차로 이음으로 넓혔으면(WD-050) 그 사실, 넓히지 못했으면 width_tapers.skipped 의 까닭.
                  (WD-050 전에는 넓히지 못한 10곳만 실었다 — 지금은 넓히지 못한 곳이 없다.)
  - lane_keep / lane_keep_routes : 생성기의 차로 유지 검사(road_surface.check_lane_keep, WD-050)가 보는 경로 **전부**(지금 187개)와
                  그 검사의 조건·수치 (WD-052). 경로는 차 중심의 꺾은선(노드 앞 접근 + 노드 뒤 lane_keep_after_m)을 그대로 싣는다 —
                  런타임 시험은 이 선의 좌우 바퀴선과 바깥 여유를 **런타임의 위치 색인과 충돌면**에 쏜다(생성기의 면 조회를 쓰지 않는다).
                  after_from = 노드를 지난 뒤가 시작하는 점의 번호. kind: "fork" = 갈림(넓은 길에서 갈라져 나가는 좁은 차도 —
                  차수 3 이상 · 두 갈래 사이 각이 simple_joint_min_angle_deg 미만 · 나가는 길의 바깥 차로가 더 안쪽), 그 밖은 "through".
                  갈림은 실제 차량으로도 달린다(차로를 지키며 — 미리 합류하지 않는다).
  - excluded_entrances : 주행면을 만들지 않은 엣지(Seaside Terrace)의 입구 — 노드, 그 엣지로 들어가는 방향, 그 노드로 오는 엣지.
  - groups      : 군집마다 노드와 통과 도로의 엣지 (시험이 통과 방향·교차 방향을 가리는 데 쓴다).
  - edges       : 위 경로들이 쓰는 엣지의 중심선 (1 mm 안에서 일직선인 점은 뺐다).

캐시된 그래프와 생성 모듈만 쓴다. 네트워크 요청 없음. 표준 라이브러리만. 결과는 결정적이다 (다시 만들면 같은 바이트).
이 파일은 게임 기능이 아니라 자동화 시험의 입력이다. OSM 파생 데이터(ODbL).
"""
import collections
import hashlib
import json
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True
import road_surface as rs  # noqa: E402
import road_surface_connect as rc  # noqa: E402
import test_road_network as trn  # noqa: E402

FORMAT = "worlddrive-surface-test-routes-v1"
OUT = os.path.join(rs.CASES_DIR, "Routes", "santa_monica_routes.json")
SIMPLIFY_MM = 1.0


def mm(p):
    return [int(round(p[0] * 1000.0)), int(round(p[1] * 1000.0))]


def simplify(pts, tol_m):
    """Douglas-Peucker. 끝점은 남긴다."""
    if len(pts) < 3:
        return list(pts)
    keep = [False] * len(pts)
    keep[0] = keep[-1] = True
    stack = [(0, len(pts) - 1)]
    while stack:
        a, b = stack.pop()
        worst, at = 0.0, None
        for k in range(a + 1, b):
            d = math.sqrt(rs.point_seg_dist2(pts[k], pts[a], pts[b]))
            if d > worst:
                worst, at = d, k
        if at is not None and worst > tol_m:
            keep[at] = True
            stack += [(a, at), (at, b)]
    return [p for p, k in zip(pts, keep) if k]


def heading_change_deg(pts):
    """경로의 처음 방향에서 끝 방향까지의 부호 있는 각 (왼쪽 = +, ENU 반시계)."""
    def d(a, b):
        return math.atan2(b[1] - a[1], b[0] - a[0])
    a0 = d(pts[0], pts[1])
    a1 = d(pts[-2], pts[-1])
    return math.degrees(math.atan2(math.sin(a1 - a0), math.cos(a1 - a0)))


def port_doc(pt):
    return collections.OrderedDict([("edge", pt["edge"]), ("node", pt["node"]), ("kind", pt["kind"])])


def path_legs(nw, g, p1, p2):
    """road_surface.wheel_paths 와 같은 다리 목록 (모깎기 전): [(엣지, s_from, s_to)]. 군집 안은 흡수된 엣지만 따라간다."""
    inner = set(g["nodes"])
    adj = collections.defaultdict(list)
    for eid in sorted(g["internal_edges"]):
        e = nw.edges[eid]
        adj[e.a].append((e, e.b))
        adj[e.b].append((e, e.a))
    prev = {p1["node"]: None}
    queue = [p1["node"]]
    while queue:
        u = queue.pop(0)
        for e, w in sorted(adj[u], key=lambda it: it[0].id):
            if w in inner and w not in prev and e.id not in (p1["edge"], p2["edge"]):
                prev[w] = (u, e)
                queue.append(w)
    if p2["node"] not in prev:
        return None
    chain = []
    u = p2["node"]
    while prev[u]:
        chain.append((prev[u][1], prev[u][0]))
        u = prev[u][0]
    chain.reverse()

    def far_of(pt):
        far = pt["s_far"]
        if pt["inset_far"]:
            far += -0.5 if pt["s_near"] < far else 0.5
            far = far if (far - pt["s_near"]) * (pt["s_far"] - pt["s_near"]) > 0 else pt["s_far"]
        return far
    legs = [(p1["edge"], far_of(p1), p1["s_near"])]
    for e, frm in chain:
        legs.append((e.id, 0.0 if frm == e.a else e.L, e.L if frm == e.a else 0.0))
    legs.append((p2["edge"], p2["s_near"], far_of(p2)))
    return legs


def build(nw=None, an=None, doc=None):
    nw = nw or rs.Network()
    an = an or rs.Analysis(nw)
    doc = doc or rs.build_network(an)
    sf = rs.Surface(doc)
    used = set()
    wheel = []
    skipped = collections.OrderedDict([("sharp_turn", []), ("unconnected", []), ("same_edge", [])])
    for g in doc["junction_groups"]:
        paths, sk, ports = rs.wheel_paths(nw, doc, g)
        for k, v in sk.items():
            skipped[k] += [list(t) for t in v]
        by_tag = {"%s@%s" % (p["edge"], p["node"]): p for p in ports}
        for t1, t2, pts in paths:
            p1, p2 = by_tag[t1], by_tag[t2]
            legs = path_legs(nw, g, p1, p2)
            if legs is None:
                raise rs.SurfaceError("경로 %s → %s 의 다리를 다시 찾지 못했다" % (t1, t2))
            used.update(l[0] for l in legs)
            wheel.append(collections.OrderedDict([
                ("group", g["id"]), ("a", port_doc(p1)), ("b", port_doc(p2)),
                ("legs", [[l[0], int(round(l[1] * 1000.0)), int(round(l[2] * 1000.0))] for l in legs]),
                ("fillet_length_mm", int(round(rs._plen(pts) * 1000.0))),
                ("turn_deg", round(heading_change_deg(pts), 1))]))
    check = rs.check_wheels(sf, nw)
    gen = collections.OrderedDict((k, check[k]) for k in ("paths", "ports", "samples", "misses", "max_step_mm_per_5cm", "max_grade_change_per_1m"))
    gen["pairs_skipped"] = check["pairs_skipped"]
    gen["edge_lines"] = collections.OrderedDict((k, check["edge_lines"][k]) for k in ("edges", "samples", "misses", "max_step_mm_per_5cm", "max_grade_change_per_1m"))

    loops = []
    for lp in trn.loop_candidates(nw.doc, limit=8):
        path = rc.find_loop(nw.doc, lp["names"], lp["length_m"])
        if path is None or any(e["id"] not in nw.edges for e, _ in path):
            continue
        used.update(e["id"] for e, _ in path)
        loops.append(collections.OrderedDict([
            ("names", lp["names"]), ("length_m", lp["length_m"]), ("turns", lp["turns"]),
            ("oneway_edges", sum(1 for e, _ in path if e["oneway"])),
            ("steps", [[e["id"], 0 if rev else 1] for e, rev in path])]))

    steps = []
    widened = {(t["from_node"], t["from_edge"]) for t in doc["width_tapers"]["applied"]}
    skipped = {(t["node"], t["edge"]): t["reason"] for t in doc["width_tapers"]["skipped"]}
    for nid in sorted(nw.inc):
        arms = nw.inc[nid]
        if len(arms) != 2 or nw.joint_angle(nid) < rs.P["through_min_angle_deg"] or abs(arms[0][0].width - arms[1][0].width) < 1e-9:
            continue
        wide, narrow = sorted((arms[0][0], arms[1][0]), key=lambda e: -e.width)
        if (nid, wide.id) in widened:
            reason = "차로 이음으로 좁은 쪽을 넓혔다 (WD-050)"
        elif (nid, narrow.id) in skipped:
            reason = skipped[(nid, narrow.id)]
        else:
            reason = "넓은 쪽 → 좁은 쪽으로 달릴 수 없다 (일방통행) — 넓히지 않았다"
        used.update((narrow.id, wide.id))
        steps.append(collections.OrderedDict([
            ("node", nid), ("wide_edge", wide.id), ("wide_width_m", wide.width), ("narrow_edge", narrow.id), ("narrow_width_m", narrow.width),
            ("step_m", round(wide.width - narrow.width, 3)), ("reason", reason)]))

    # 차로 유지 경로 (WD-052): 생성기의 검사가 보는 경로 전부. 접근과 노드 뒤를 따로 솎아 노드의 점을 남긴다
    lk_check = rs.check_lane_keep(sf, nw)
    lane_keep = []
    for rt in rs.lane_keep_routes(nw):
        e_in, e_out = nw.edges[rt["edge_in"]], nw.edges[rt["edge_out"]]
        cut = rt["after_from"]
        head = simplify(rt["pts"][:cut], SIMPLIFY_MM / 1000.0)
        tail = simplify(rt["pts"][cut - 1:], SIMPLIFY_MM / 1000.0)
        fork = (len(nw.inc[rt["node"]]) > 2 and rt["angle_deg"] < rs.P["simple_joint_min_angle_deg"]
                and rs.keep_lane_offset(nw, e_out, e_out.a == rt["node"]) < rs.keep_lane_offset(nw, e_in, e_in.b == rt["node"]) - 1e-9)
        used.update((e_in.id, e_out.id))
        lane_keep.append(collections.OrderedDict([
            ("node", rt["node"]), ("edge_in", e_in.id), ("edge_out", e_out.id), ("kind", "fork" if fork else "through"),
            ("degree", len(nw.inc[rt["node"]])), ("angle_deg", rt["angle_deg"]), ("offset_m", rt["offset_m"]),
            ("in_width_m", e_in.width), ("out_width_m", e_out.width),
            ("after_from", len(head)), ("pts_mm", [c for q in head + tail[1:] for c in mm(q)])]))
    lane_keep_doc = collections.OrderedDict([
        ("track_m", rs.LIMITS["lane_keep_track_m"]), ("margin_m", rs.LIMITS["lane_keep_margin_m"]), ("step_m", rs.LIMITS["lane_keep_step_m"]),
        ("after_m", rs.LIMITS["lane_keep_after_m"]), ("approach_m", rs.LIMITS["lane_keep_approach_m"]),
        ("generator_check", collections.OrderedDict((k, lk_check[k]) for k in ("routes", "samples", "routes_off", "nodes_off"))),
        ("forks", sum(1 for r in lane_keep if r["kind"] == "fork")), ("wedge_fills", len(doc["width_tapers"]["fills"]))])

    # 주행면을 만들지 않은 엣지의 입구 (화면에는 길이 있지만 면이 없는 곳): 노드에서 그 엣지로 들어가는 방향과, 그 노드로 오는 엣지들
    entrances = []
    raw_edges = {e["id"]: e for e in nw.doc["edges"]}
    for x in doc["excluded_edges"]:
        e = raw_edges[x["edge"]]
        pts = [rs.enu(p[0], p[1], p[3]) for p in e["points"]]
        for end in x["ends"]:
            if end["becomes"] not in ("joint", "junction"):
                continue
            at_a = end["node"] == e["from"]
            p0, p1 = (pts[0], pts[1]) if at_a else (pts[-1], pts[-2])
            ln = math.hypot(p1[0] - p0[0], p1[1] - p0[1])
            approach = sorted(inc.id for inc, _ in nw.inc[end["node"]])
            used.update(approach)
            entrances.append(collections.OrderedDict([
                ("edge", x["edge"]), ("name", x["name"]), ("node", end["node"]), ("node_mm", mm(p0)),
                ("direction", [round((p1[0] - p0[0]) / ln, 6), round((p1[1] - p0[1]) / ln, 6)]), ("approach_edges", approach)]))

    edges = collections.OrderedDict()
    for eid in sorted(used):
        e = nw.edges[eid]
        pts = simplify([p[:2] for p in e.pts], SIMPLIFY_MM / 1000.0)
        edges[eid] = collections.OrderedDict([("from", e.a), ("to", e.b), ("length_mm", int(round(e.L * 1000.0))),
                                              ("points_mm", [c for p in pts for c in mm(p)])])
    with open(rs.SURFACE_OUT, "rb") as f:
        surface_sha = hashlib.sha256(f.read()).hexdigest()
    return collections.OrderedDict([
        ("format", FORMAT),
        ("attribution", doc["attribution"]), ("license", doc.get("license", "")),
        ("note", "자동화 시험의 입력 (WD-047). Scripts/Data/export_surface_routes.py 가 만든다 — 손으로 고치지 않는다."),
        ("surface", collections.OrderedDict([("file", os.path.relpath(rs.SURFACE_OUT, rs.ROOT).replace(os.sep, "/")), ("sha256", surface_sha)])),
        ("network_sha256", nw.sha256),
        ("fillet", collections.OrderedDict([("radius_m", rs.LIMITS["wheel_turn_radius_m"]), ("length_ratio", 0.45), ("curve_points", 25),
                                            ("line_step_m", 0.25), ("wheel_track_m", rs.LIMITS["wheel_track_m"])])),
        ("generator_check", gen),
        ("pairs_skipped", skipped),
        ("wheel_paths", wheel),
        ("loops", loops),
        ("width_steps", steps),
        ("lane_keep", lane_keep_doc),
        ("lane_keep_routes", lane_keep),
        # +CONSULT-050: (엣지, 방향)마다 놓는 차로(default_m)와 지키는 차로(keep_m) — 게임의 차로 모델(RoadLaneModel)과 전부 대조한다
        ("lane_table", rs.lane_table(nw)),
        ("excluded_entrances", entrances),
        ("groups", collections.OrderedDict((g["id"], collections.OrderedDict([("nodes", g["nodes"]), ("through_edges", g.get("through", {}).get("edges", []))]))
                                           for g in doc["junction_groups"])),
        ("edges", edges),
    ])


def dumps(doc):
    """사람이 훑어볼 수 있게: 목록의 항목 하나가 한 줄."""
    out = ["{"]
    keys = list(doc.keys())
    for k in keys:
        v = doc[k]
        tail = "," if k != keys[-1] else ""
        if k in ("wheel_paths", "loops", "width_steps", "lane_keep_routes", "lane_table", "excluded_entrances"):
            out.append(' %s: [' % json.dumps(k))
            out += ["  %s%s" % (json.dumps(x, ensure_ascii=False, separators=(",", ":")), "," if i + 1 < len(v) else "") for i, x in enumerate(v)]
            out.append(" ]" + tail)
        elif k in ("edges", "groups"):
            out.append(' %s: {' % json.dumps(k))
            ids = list(v.keys())
            out += ["  %s:%s%s" % (json.dumps(i), json.dumps(v[i], ensure_ascii=False, separators=(",", ":")), "," if i != ids[-1] else "") for i in ids]
            out.append(" }" + tail)
        else:
            out.append(" %s: %s%s" % (json.dumps(k), json.dumps(v, ensure_ascii=False, separators=(",", ":")), tail))
    out.append("}")
    return "\n".join(out) + "\n"


def main():
    import argparse
    ap = argparse.ArgumentParser(description="새 주행면 통합 시험의 경로 목록을 생성기에서 뽑는다 (인자 없이 = 커밋되는 파일을 쓴다).")
    ap.add_argument("--check", action="store_true", help="쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은지 본다")
    ap.add_argument("--out", metavar="파일", help="다른 곳에 쓴다 (실험용)")
    opts = ap.parse_args()  # 모르는 인자는 거부한다. --help 는 여기서 끝난다 (아무것도 쓰지 않는다)
    text = dumps(build())
    json.loads(text)
    if opts.check:
        same = os.path.exists(OUT) and open(OUT, "rb").read() == text.encode("utf-8")
        print("%s %s" % ("같음 " if same else "다름 ", os.path.relpath(OUT, rs.ROOT)))
        return 0 if same else 1
    out = os.path.abspath(opts.out) if opts.out else OUT
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    doc = json.loads(text)
    print("씀 %s (%d 바이트): 바퀴선 경로 %d, 고리 %d, 폭 계단 %d, 차로 유지 경로 %d (갈림 %d), 엣지 %d" % (
        os.path.relpath(out, rs.ROOT), len(text.encode("utf-8")), len(doc["wheel_paths"]), len(doc["loops"]), len(doc["width_steps"]),
        len(doc["lane_keep_routes"]), doc["lane_keep"]["forks"], len(doc["edges"])))
    return 0


if __name__ == "__main__":
    sys.exit(main())
