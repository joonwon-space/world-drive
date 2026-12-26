#!/usr/bin/env python3
"""
도로망 그래프(santa_monica_network.json) 검증 (WD-031, WD-042 다운타운 블록으로 확장). 표준 라이브러리만 쓴다. 네트워크 요청 없음.

  python3 -I Scripts/Data/test_road_network.py        # 시험 + 수치 보고
  python3 -I Scripts/Data/test_road_network.py -v

확인하는 것: 형식·출처, 다시 만들면 같은 바이트인지, 노드·엣지 참조, 노드에서 만나는 엣지 높이 차,
영길이·중복 구간, 좌표·높이 범위, 요약 수치 재계산, 연결성, 독립 고리 수, 방향(일방통행)을 지키며 Ocean Ave 에서
블록을 돌아 돌아오는 고리, 고도 캐시 누락·기존 캐시 불변(새 점은 별도 파일에 추가만), 기존 한 길 도구(build_roads.py)가
여전히 같은 파일을 만드는지. 실행하면 교차로 통계(2단계 교차로 패드 설계용)와 고리 후보도 출력한다.
"""
import collections
import json
import math
import os
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # 저장소에 __pycache__ 를 남기지 않는다
import build_road_network as net  # noqa: E402  (import 하면서 소켓 연결을 막는다)
import build_roads as br  # noqa: E402

NODE_HEIGHT_TOL_M = 1e-3
COORD_TOL_DEG = 1e-7
# 기존(WD-031) 원본·캐시·출력의 SHA-256. WD-042 는 이 파일들을 바꾸지 않는다 (새 고도 점은 별도 캐시 파일에 추가)
LEGACY_SHA256 = {
    "Content/WorldData/Roads/ocean_ave_roads.json": "768ab6b3b5cbde78acd58a5ff376092dd18c9d26c30c288d34a4a9ee0d4c5fdc",
    "Data/Roads/ocean_ave_osm.json": "bf4fdae96531cd54c378486b56afb6294bb8534076e250820c86f78b3c99f850",
    "Data/Roads/usgs_3dep_elevation_cache.json": "8e5d4a4cc2f81ffda8b5676743f79f4451f005d69b932353dda4bdf2d01e1108",
}
MIN_INDEPENDENT_LOOPS = 3
LOOP_MIN_M, LOOP_MAX_M = 900.0, 2600.0  # 고리 후보 길이 (한 바퀴 1~2 km 근처)
TURN_DEG = 45.0  # 이보다 크게 꺾이면 회전 1회
UTURN_DEG = 150.0  # 고리에서 이보다 크게 꺾는 것(유턴)은 허용하지 않는다


def load():
    with open(net.OUT, encoding="utf-8") as f:
        return json.load(f)


class RoadNetworkTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.doc = load()
        cls.nodes = {n["id"]: n for n in cls.doc["nodes"]}
        cls.edges = cls.doc["edges"]

    def test_format_and_attribution(self):
        self.assertEqual(self.doc["format"], net.FORMAT)
        self.assertTrue(any("OpenStreetMap" in a and "ODbL" in a for a in self.doc["attribution"]))
        self.assertTrue(any("USGS" in a or "Geological Survey" in a for a in self.doc["attribution"]))

    def test_sources_match_cached_inputs(self):
        files = {s_["file"]: s_["sha256"] for kind in ("osm", "elevation") for s_ in self.doc["sources"][kind]}
        for rel, sha in files.items():
            self.assertEqual(sha, net.sha256(os.path.join(net.ROOT, rel)), rel)

    def test_legacy_files_unchanged(self):
        for rel, sha in LEGACY_SHA256.items():
            self.assertEqual(net.sha256(os.path.join(net.ROOT, rel)), sha, rel + " 가 바뀌었다")

    def test_downtown_cache_only_adds_points(self):
        # 새 고도 점은 별도 파일에만 있고, 기존 캐시와 같은 형식이며 기존 점을 다시 묻지 않았다
        legacy = net.load_json(br.ELEV_CACHE)
        new = net.load_json(net.NET_ELEV_CACHE)
        self.assertFalse(set(legacy) & set(new), "기존 캐시에 있는 점을 다시 받았다")
        for k, v in new.items():
            lon, lat = k.split(",")
            self.assertEqual(k, br.key_of(float(lon), float(lat)))
            self.assertIsInstance(v, float)
            self.assertEqual(v, round(v, 3))
        with open(net.NET_ELEV_CACHE) as f:
            self.assertEqual(f.read(), json.dumps(new, indent=0, sort_keys=True), "기존 캐시와 같은 직렬화가 아니다")

    def test_every_point_has_elevation(self):
        cache = net.load_sources()[2]
        for e in self.edges:
            for p in e["points"]:
                self.assertIn(br.key_of(p[0], p[1]), cache, e["id"])

    def test_rebuild_is_identical(self):
        with open(net.OUT, encoding="utf-8") as f:
            self.assertEqual(f.read(), net.dumps(net.build(verbose=False)), "다시 만든 결과가 커밋된 파일과 다르다")

    def test_no_missing_elevation(self):
        self.assertEqual(self.doc["summary"]["missing_elevation_points"], 0)
        self.assertFalse([x for x in self.doc["summary"]["excluded_edges"] if "고도" in x["reason"]])

    def test_edge_endpoints_reference_nodes(self):
        for e in self.edges:
            for end, p in ((e["from"], e["points"][0]), (e["to"], e["points"][-1])):
                self.assertIn(end, self.nodes, e["id"])
                n = self.nodes[end]
                self.assertLessEqual(abs(n["lon"] - p[0]), COORD_TOL_DEG, e["id"])
                self.assertLessEqual(abs(n["lat"] - p[1]), COORD_TOL_DEG, e["id"])

    def test_heights_match_at_nodes(self):
        # 노드에서 만나는 엣지들의 중심선 끝 높이 차 (정표고·타원체고 모두)
        worst = 0.0
        for e in self.edges:
            for end, p in ((e["from"], e["points"][0]), (e["to"], e["points"][-1])):
                n = self.nodes[end]
                worst = max(worst, abs(n["height_m"] - p[2]), abs(n["ellipsoid_height_m"] - p[3]))
        self.assertLessEqual(worst, NODE_HEIGHT_TOL_M)

    def test_node_degree_matches_edges(self):
        deg = {k: 0 for k in self.nodes}
        for e in self.edges:
            deg[e["from"]] += 1
            deg[e["to"]] += 1
        for k, n in self.nodes.items():
            self.assertEqual(n["degree"], deg[k], k)
            self.assertGreater(deg[k], 0, "엣지 없는 노드 " + k)

    def test_no_zero_length_or_duplicate_points(self):
        for e in self.edges:
            self.assertGreaterEqual(len(e["points"]), 2, e["id"])
            self.assertGreaterEqual(e["length_m"], net.MIN_EDGE_M, e["id"])
            for p, q in zip(e["points"], e["points"][1:]):
                self.assertGreater(br.dist_m(p, q), 0.01, "연속 중복 점 " + e["id"])
            self.assertAlmostEqual(e["length_m"], sum(br.dist_m(p, q) for p, q in zip(e["points"], e["points"][1:])), delta=0.05)

    def test_no_duplicate_edges(self):
        seen = {}
        for e in self.edges:
            key = (e["osm_way_id"], frozenset((e["from"], e["to"])))
            if key in seen:
                self.assertGreater(abs(seen[key]["length_m"] - e["length_m"]), 1.0, "중복 엣지 %s %s" % (seen[key]["id"], e["id"]))
            seen[key] = e
        self.assertEqual(len({e["id"] for e in self.edges}), len(self.edges), "엣지 id 중복")

    def test_coordinates_in_range(self):
        els = [el for path in (br.RAW, net.NET_RAW) for el in net.load_json(path)["elements"] if "geometry" in el]
        lats = [g["lat"] for el in els for g in el["geometry"]]
        lons = [g["lon"] for el in els for g in el["geometry"]]
        for e in self.edges:
            for p in e["points"]:
                self.assertTrue(min(lons) - 1e-6 <= p[0] <= max(lons) + 1e-6, e["id"])
                self.assertTrue(min(lats) - 1e-6 <= p[1] <= max(lats) + 1e-6, e["id"])
                self.assertTrue(-10.0 <= p[2] <= 200.0, e["id"])  # 산타모니카 해안 지반고로 그럴듯한 범위
                self.assertAlmostEqual(p[3] - p[2], net.br.GEOID_HEIGHT_M, delta=0.002)

    def test_attributes(self):
        for e in self.edges:
            self.assertGreater(e["width_m"], 0.0, e["id"])
            self.assertGreaterEqual(e["lanes"], 1, e["id"])
            # 이름 없는 길은 연결로(*_link, 예: 고속도로·간선 램프)만 허용
            self.assertTrue(e["name"] or e["highway"].endswith("_link"), e["id"])
            if e["maxspeed_kph"] is not None:
                self.assertTrue(15.0 <= e["maxspeed_kph"] <= 130.0, e["id"])
            if e["oneway"]:
                self.assertEqual(e["lanes_backward"], 0, e["id"])

    def test_summary_recomputes(self):
        s = net.summarize(self.doc["nodes"], self.edges)
        for k, v in s.items():
            self.assertEqual(self.doc["summary"][k], v, k)
        self.assertAlmostEqual(s["total_length_m"], sum(e["length_m"] for e in self.edges), delta=0.1)

    def test_connected(self):
        # 이 범위(캐시)에서는 고립 조각이 없어야 한다. 범위를 넓혀 깨지면 의도한 것인지 확인할 것.
        comps = net.components([n["id"] for n in self.doc["nodes"]], self.edges)
        self.assertEqual(len(comps), 1, "고립 조각 %d개: %s" % (len(comps) - 1, sorted(comps, key=len)[:-1]))

    def test_independent_loops(self):
        self.assertGreaterEqual(self.doc["summary"]["cycle_rank"], MIN_INDEPENDENT_LOOPS)

    def test_directed_loop_from_ocean_ave(self):
        # 일방통행 방향을 지키며 Ocean Ave 에서 출발해 블록을 돌아 같은 곳으로 돌아오는 고리가 있어야 한다
        loops = loop_candidates(self.doc, limit=3)
        self.assertTrue(loops, "Ocean Ave 에서 출발해 돌아오는 방향 고리가 없다")
        for lp in loops:
            self.assertTrue(LOOP_MIN_M <= lp["length_m"] <= LOOP_MAX_M)
            names = set(lp["names"])
            self.assertIn(br.MAIN_NAME, names)
            self.assertGreaterEqual(len(names), 3)

    def test_distance_mean(self):
        """새 엣지의 높이: 점이 붙어 있어도 없는 경사를 만들지 않는다. 양 끝과 고른 비탈은 그대로다."""
        at = lambda m: (-118.49 + m / net.br.dist_m((-118.49, 34.02), (-118.48, 34.02)) * 0.01, 34.02)
        s = [0.0, 40.0, 41.3, 80.0]
        pts = [at(x) for x in s]
        slope = [10.0 + 0.02 * x for x in s]
        for a, b in zip(net.distance_mean(pts, slope), slope):
            self.assertAlmostEqual(a, b, delta=1e-6)
        three = [slope[0]] + [sum(slope[i - 1:i + 2]) / 3.0 for i in (1, 2)] + [slope[3]]
        self.assertGreater(abs(three[2] - three[1]) / 1.3, 0.09)       # 이웃 세 점의 평균은 2% 인 길에 9% 를 만든다
        bump = net.distance_mean(pts, [10.0, 10.0, 10.5, 10.5])        # 1.3 m 에 0.5 m 의 잡음은 20 m 에 펴진다
        self.assertEqual((bump[0], bump[3]), (10.0, 10.5))
        self.assertLess(abs(bump[2] - bump[1]) / 1.3, 0.03)
        self.assertEqual(net.distance_mean(pts[:2], [1.0, 2.0]), [1.0, 2.0])

    def test_guide_values_come_from_the_game(self):
        # 기록 열쇠의 셈은 게임의 안내 설정을 그대로 읽는다: 설정 파일이 헤더의 기본값을 이긴다
        import drill_record_keys as keys
        head = "double CheckpointAfterJunctionCm = 1.0;\ndouble CheckpointMinGapCm = 2.0;\ndouble TurnAngleDeg = 3.0;\ndouble OpenFinishGapCm = 4.0;"
        self.assertEqual(keys.guide_values(head, "[Other]\nTurnAngleDeg=9\n"), (1.0, 2.0, 3.0, 4.0))
        self.assertEqual(keys.guide_values(head, "[WorldDrive.Guidance]\nCheckpointMinGapM=20\n;TurnAngleDeg=9\n"), (1.0, 2000.0, 3.0, 4.0))
        self.assertEqual(keys.guide_values(), (1000.0, 2000.0, 45.0, 6000.0))

    def test_height_rules_by_edge(self):
        """새 엣지에만 거리 평균을 쓰고 그렇다고 적는다. 넓히기 전의 엣지에는 적지 않는다 (WD-080)."""
        legacy, raw, _ = net.load_sources()
        before = {"e%d_" % p["way"]["id"] for p in net.plan_pieces(legacy, raw, extend=False)[0]}
        new = [e for e in self.doc["edges"] if "height_smoothing" in e]
        self.assertEqual((len(new), len(self.doc["edges"])), (58, 187))
        for e in new:
            self.assertEqual(e["height_smoothing"], "distance_mean_10m")
            self.assertIn(e["elevation_source"], ("usgs_3dep_grid", "usgs_3dep_grid+epqs"))
        for e in self.doc["edges"]:
            if "height_smoothing" not in e:
                self.assertIn("e%d_" % e["osm_way_id"], before)
                self.assertNotIn("elevation_source", e)

    def test_drills_follow_the_map(self):
        """과제의 엣지 열이 이어지고, 일방통행과 OSM 의 회전 제한을 지킨다. 사람의 최고 기록이 걸린 열쇠가 바뀌지 않는다."""
        import city_osm
        import drill_record_keys as keys
        with open(os.path.join(keys.ROADS, "santa_monica_drills.json"), encoding="utf-8") as f:
            drills = json.load(f)
        with open(os.path.join(keys.ROADS, "santa_monica_surface.json"), encoding="utf-8") as f:
            surface = json.load(f)
        self.assertEqual(drills["network"]["sha256"], net.sha256(net.OUT))
        edges = {e["id"]: e for e in self.doc["edges"]}
        rules = []
        for _, tags, members in city_osm.City().restrictions:
            role = lambda x: [(k, ref) for k, ref, m in members if m == x]
            rules.append((tags.get("restriction", ""), {r for _, r in role("from")}, role("via"), {r for _, r in role("to")}))
        self.assertGreater(len(rules), 50)
        got, broken = {}, []
        for d in drills["drills"]:
            text, length, points = keys.key(d, surface, self.doc)           # 이어지지 않거나 일방통행을 거스르면 여기서 던진다
            got[d["id"]] = text + "|" + length
            # 열쇠에는 통과 지점을 1 m 로 반올림한 값이 들어간다. 반올림의 경계에서 5 mm 넘게 떨어져 있어야 컴퓨터마다 갈리지 않는다
            # (셈은 mm 정수에서 시작하는 배정밀도라 차이는 이보다 훨씬 작다. 지금 가장 가까운 것은 한 바퀴 B 의 960.490 m)
            self.assertGreater(min(abs(x % 1.0 - 0.5) for x in points), 0.005, d["id"])
            ways, nodes, n = [edges[i]["osm_way_id"] for i in d["edges"]], [], d["start_node"]
            for i in d["edges"]:
                n = edges[i]["to"] if edges[i]["from"] == n else edges[i]["from"]
                nodes.append(n)
            self.assertEqual(n == d["start_node"], d["kind"] == "loop")
            for kind, a, via, b in rules:
                for k in range(len(ways) if d["kind"] == "loop" else len(ways) - 1):
                    if ways[k] not in a:
                        continue
                    j = k + 1
                    if via[0][0] == "way":
                        while ways[j % len(ways)] in {r for _, r in via} and j < k + len(ways):
                            j += 1
                        if j == k + 1:
                            continue
                    elif str(via[0][1]) != nodes[k]:
                        continue
                    to = ways[j % len(ways)]
                    if kind.startswith("no_") and to != ways[k]:        # 같은 길로 곧게 이어지는 것은 유턴이 아니다
                        if to in b:
                            broken.append((d["id"], kind, nodes[k]))
                    elif kind.startswith("only_") and to not in b:
                        broken.append((d["id"], kind, nodes[k]))
        # 한 바퀴 B 의 Broadway → 4th St 좌회전은 OSM 에서 금지다(관계 7406196). WD-059 때부터 그랬고, 고치면 B 의 기록 열쇠가 바뀌므로 그대로 두고 적어 둔다
        self.assertEqual(broken, [("downtown.loop.b", "no_left_turn", "122738697")])
        self.assertEqual(got, {"downtown.loop.a": "downtown.loop.a#c8-f7c2028e|1480m", "downtown.loop.b": "downtown.loop.b#c11-2a7ebe0f|1970m",
                               "ocean.northbound": "ocean.northbound#c16-bba67993|2730m", "downtown.loop.lincoln": "downtown.loop.lincoln#c18-e652f514|2530m"})

    def test_legacy_builder_unchanged(self):
        # 한 길 전용 도구(build_roads.py)가 임시 폴더에서 커밋된 ocean_ave_roads.json 과 같은 바이트를 만드는지.
        # 고도 캐시를 임시 사본으로 바꿔 원본 캐시를 다시 쓰지 않게 하고, 소켓은 이미 막혀 있다.
        tmp = tempfile.mkdtemp(prefix="wd031-")
        saved = (br.OUT, br.ELEV_CACHE)
        try:
            br.ELEV_CACHE = os.path.join(tmp, "cache.json")
            shutil.copyfile(saved[1], br.ELEV_CACHE)
            br.OUT = os.path.join(tmp, "ocean_ave_roads.json")
            import contextlib
            import io
            import warnings
            with contextlib.redirect_stdout(io.StringIO()), warnings.catch_warnings():
                warnings.simplefilter("ignore", ResourceWarning)  # build_roads.py 는 파일을 with 없이 연다 (기존 코드, 고치지 않음)
                br.build()
            self.assertEqual(net.sha256(br.OUT), net.sha256(saved[0]))
        finally:
            br.OUT, br.ELEV_CACHE = saved
            shutil.rmtree(tmp, ignore_errors=True)


def directed_adj(doc):
    adj = collections.defaultdict(list)
    for e in doc["edges"]:
        adj[e["from"]].append((e, False))
        if not e["oneway"]:
            adj[e["to"]].append((e, True))
    return adj


def heading(p, q):
    x, y = net.local_xy(q, p)
    return math.degrees(math.atan2(x, y))


def turn_deg(a_in, b_out):
    return abs((b_out - a_in + 180.0) % 360.0 - 180.0)


def loop_candidates(doc, limit=3):
    """일방통행 방향을 지키는 단순 고리(같은 노드 두 번 없음, 유턴 없음) 중 Ocean Ave 교차점에서 출발하고
    길이 LOOP_MIN_M~LOOP_MAX_M 인 것. 회전 수가 적고 지나는 길 조합이 다른 것부터 limit 개."""
    adj = directed_adj(doc)
    nodes = {n["id"]: n for n in doc["nodes"]}

    def oriented(e, rev):
        return list(reversed(e["points"])) if rev else e["points"]
    starts = sorted({e["from"] for e in doc["edges"] if e["name"] == br.MAIN_NAME and nodes[e["from"]]["kind"] == "junction"})
    found = {}
    for s0 in starts:
        stack = [(s0, [], 0.0, None, frozenset([s0]))]
        while stack:
            v, path, L, hin, seen = stack.pop()
            for e, rev in adj[v]:
                w = e["from"] if rev else e["to"]
                pts = oriented(e, rev)
                h0, h1 = heading(pts[0], pts[1]), heading(pts[-2], pts[-1])
                if hin is not None and turn_deg(hin, h0) > UTURN_DEG:
                    continue
                L2 = L + e["length_m"]
                if L2 > LOOP_MAX_M:
                    continue
                p2 = path + [(e, rev)]
                if w == s0:
                    first = oriented(p2[0][0], p2[0][1])
                    if L2 >= LOOP_MIN_M and turn_deg(h1, heading(first[0], first[1])) <= UTURN_DEG:
                        key = frozenset(id(x) for x, _ in p2)
                        found.setdefault(key, p2)
                    continue
                if w in seen:
                    continue
                stack.append((w, p2, L2, h1, seen | {w}))
    out = []
    for p2 in found.values():
        turns = 0
        names = []
        for (a, ra), (b, rb) in zip(p2, p2[1:] + p2[:1]):
            pa, pb = oriented(a, ra), oriented(b, rb)
            if turn_deg(heading(pa[-2], pa[-1]), heading(pb[0], pb[1])) > TURN_DEG:
                turns += 1
            if not names or names[-1] != a["name"]:
                names.append(a["name"])
        if names[0] == names[-1] and len(names) > 1:
            names.pop()
        out.append({"length_m": round(sum(e["length_m"] for e, _ in p2), 1), "turns": turns, "names": names,
                    "oneway_edges": sum(e["oneway"] for e, _ in p2), "edges": len(p2),
                    "street_set": frozenset(names)})
    out.sort(key=lambda x: (x["turns"], abs(x["length_m"] - 1500.0)))
    picked, sets = [], []
    for c in out:
        if c["street_set"] in sets:
            continue
        sets.append(c["street_set"])
        picked.append(c)
        if len(picked) >= limit:
            break
    return picked


def junction_stats(doc):
    """2단계(교차로 패드) 설계용 교차로·엣지 통계."""
    nodes, edges = doc["nodes"], doc["edges"]
    J = [n for n in nodes if n["kind"] == "junction"]
    deg = collections.Counter("5+" if n["degree"] >= 5 else str(n["degree"]) for n in J)
    bins = [(0, 30), (30, 45), (45, 60), (60, 75), (75, 181)]
    ang = collections.Counter(next("%d–%d°" % b if b[1] < 181 else "≥%d°" % b[0] for b in bins if b[0] <= n["min_angle_deg"] < b[1])
                              for n in J)
    nn = []
    for a in J:
        nn.append(min((br.dist_m((a["lon"], a["lat"]), (b["lon"], b["lat"])) for b in J if b is not a), default=float("inf")))
    total = sum(e["length_m"] for e in edges)
    lanes = collections.Counter()
    widths = collections.Counter()
    est = 0.0
    for e in edges:
        lanes[e["lanes"]] += e["length_m"]
        widths["%.1f" % e["width_m"]] += e["length_m"]
        if e["width_source"] != "osm:width":
            est += e["length_m"]
    tc = collections.Counter(str(n["traffic_control"]) for n in J)
    # 교차 노드에 붙지 않은 신호·정지 노드 (블록 다각형 안). 예: 3rd St Promenade 보행자 횡단 신호 — 교차로가 아닌 길 중간
    raw = net.load_json(net.NET_RAW)
    poly = [tuple(p) for p in doc["coverage_polygon"]]
    attached = {i for n in J for i in n["traffic_control_osm_nodes"]}
    loose = collections.Counter(el["tags"].get("highway") for el in raw["elements"] if el["type"] == "node"
                                and net.inside_polygon((el["lon"], el["lat"]), poly) and el["id"] not in attached)
    return {
        "junctions": len(J), "degree": dict(sorted(deg.items())), "min_angle": dict(ang),
        "nearest_junction_m": {"min": round(min(nn), 1), "under_15": sum(x < 15 for x in nn),
                               "under_30": sum(x < 30 for x in nn), "under_50": sum(x < 50 for x in nn),
                               "median": round(sorted(nn)[len(nn) // 2], 1)},
        "lanes_by_length_m": {k: round(v) for k, v in sorted(lanes.items())},
        "width_by_length_m": {k: round(v) for k, v in sorted(widths.items(), key=lambda x: float(x[0]))},
        "width_estimated_share": round(est / total, 3),
        "traffic_control": dict(sorted(tc.items())),
        "all_way_stop": sum(n.get("all_way_stop", False) for n in J),
        "controls_not_at_junction": dict(loose),
        "oneway_edges": "%d/%d" % (sum(e["oneway"] for e in edges), len(edges)),
        "oneway_length_share": round(sum(e["length_m"] for e in edges if e["oneway"]) / total, 3),
        "steep_edges": [(e["name"], e["id"], e["max_grade"]) for e in edges if e["max_grade"] > net.SUSPECT_GRADE],
        "skipped_ways": [(w["name"], w["osm_way_id"], w["reason"]) for w in doc["summary"]["skipped_ways"]],
        "overlap_step": sorted(n["overlap_step_m"] for n in J),
    }


def report(doc):
    s = doc["summary"]
    nodes = doc["nodes"]
    junctions = [n for n in nodes if n["kind"] == "junction"]
    steps = sorted(n["overlap_step_m"] for n in junctions)
    angles = sorted(n["min_angle_deg"] for n in junctions if n["min_angle_deg"] is not None)
    print("── 도로망 수치 (santa_monica_network.json)")
    print("노드 %d %s, 엣지 %d, 총 길이 %.1f m, 일방통행 엣지 %d"
          % (s["node_count"], s["node_kinds"], s["edge_count"], s["total_length_m"], s["oneway_edges"]))
    print("연결 요소(방향 무시) %d → 고립 조각 %d, 방향 고려 강연결 요소 %d (최대 %d/%d 노드)"
          % (s["components_undirected"], s["components_undirected"] - 1, s["strong_components_directed"],
             s["largest_strong_component_nodes"], s["node_count"]))
    print("노드 중심선 높이 차 최대 0 (노드 높이를 엣지 끝에 그대로 씀)")
    if steps:
        print("교차 노드 %d곳의 겹침 턱 추정: 중앙값 %.3f m, 최대 %.3f m, 0.1 m 초과 %d곳, 0.2 m 초과 %d곳"
              % (len(steps), steps[len(steps) // 2], steps[-1], sum(x > 0.1 for x in steps), sum(x > 0.2 for x in steps)))
        print("교차 노드 최소 교차각: %s° (45° 미만 %d곳)" % (angles[:4], sum(a < 45 for a in angles)))
    print("DEM 의심(경사 > %.0f%%) 엣지 %d, 제한속도 없음 %d, 범위 %s, 정표고 %s"
          % (net.SUSPECT_GRADE * 100, s["suspect_dem_edges"], s["maxspeed_missing_edges"], s["bbox"], s["height_range_m"]))
    print("독립 고리 수 %d" % s["cycle_rank"])
    st = junction_stats(doc)
    print("── 교차로 통계")
    for k, v in st.items():
        if k != "overlap_step":
            print("  %s: %s" % (k, v))
    print("── 고리 후보 (일방통행 방향 준수, Ocean Ave 교차점 출발)")
    for lp in loop_candidates(doc, limit=4):
        print("  %.0f m, 회전 %d, 일방 엣지 %d/%d: %s" % (lp["length_m"], lp["turns"], lp["oneway_edges"], lp["edges"],
                                                    " → ".join(lp["names"])))


if __name__ == "__main__":
    report(load())
    unittest.main(verbosity=2 if "-v" in sys.argv else 1)
