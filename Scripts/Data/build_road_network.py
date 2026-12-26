#!/usr/bin/env python3
"""
도로망 그래프 생성 (WD-031 도로망 일반화 1단계 — 데이터, WD-042 다운타운 블록으로 확장).

  python3 -I Scripts/Data/build_road_network.py          # → Content/WorldData/Roads/santa_monica_network.json
  python3 -I Scripts/Data/build_road_network.py --check  # 파일을 쓰지 않고, 다시 만든 결과가 커밋된 파일과 같은지만 본다
  (원본 받기: --fetch-osm / --fetch-elevation --max-requests N, 둘 다 --dry-run 가능. 아래 USAGE)

- 기본 실행은 **캐시된 원본만** 쓴다: Data/Roads/ocean_ave_osm.json · santa_monica_downtown_osm.json (OSM, ODbL) 과
  Data/Roads/usgs_3dep_elevation_cache.json · usgs_3dep_elevation_cache_downtown.json (USGS 3DEP).
  네트워크 요청을 하지 않는다 — import 할 때 소켓 연결·이름 조회를 막아, 실수로 요청 코드가 불려도 실패하게 한다.
  받기 인자(--fetch-*)를 줬을 때만 그 프로세스에서 소켓을 되살리고, 서비스별 요청 수 상한을 코드로 강제한다.
- 넓힌 범위(WD-080, EXTENSION_CORNER_NODES)의 길은 Data/City 의 OSM, 고도는 USGS 3DEP 격자(Data/Elevation)에서 읽는다. 점 조회(EPQS)는 하지 않는다.
  **높이를 고르는 규칙이 둘이다**: 넓히기 전의 범위에 있던 엣지는 이웃 세 점의 평균(사람이 달려 본 주행면의 높이를 지킨다), 새 엣지는 거리 ±EVEN_M 의 평균.
  새 엣지의 기록에만 elevation_source·height_smoothing 을 적는다. 없으면 앞의 규칙이다.
- 고도 캐시에 없는 점이 하나라도 있는 구간은 만들지 않고 이유를 출력한다 (값을 지어내지 않는다).
- 기존 한 길 전용 출력(ocean_ave_roads.json, build_roads.py)은 건드리지 않는다. 실행 전후 해시를 비교해 확인한다.
- Google 3D Tiles 는 쓰지 않는다. 결과는 보이지 않는 주행면·경로 계산용이며 화면에 지도로 그리지 않는다.

스키마(worlddrive-road-network-v2)는 docs/ROAD_NETWORK_PLAN.md 3장.
"""
import hashlib
import json
import math
import os
import socket
import sys
import time
import urllib.parse
import urllib.request


def _no_network(*_a, **_k):
    raise RuntimeError("build_road_network.py 는 네트워크를 쓰지 않는다 (캐시된 원본만 사용)")


HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True  # 저장소에 __pycache__ 를 남기지 않는다
import build_roads as br  # noqa: E402  (한 길 전용 도구의 상수·함수를 그대로 써서 같은 샘플 점 = 같은 캐시 키를 얻는다)

# 받기 단계(--fetch-osm / --fetch-elevation)에서만 되살리는 원래 함수
_SOCKET_ORIG = (socket.socket.connect, socket.socket.connect_ex, socket.create_connection, socket.getaddrinfo)

# 요청 차단: 이 프로세스에서 이름 조회·연결을 할 수 없게 한다 (urllib 포함). import 뒤에 막는다 (ssl 이 socket 을 상속).
socket.socket.connect = _no_network  # type: ignore[method-assign]
socket.socket.connect_ex = _no_network  # type: ignore[method-assign]
socket.create_connection = _no_network  # type: ignore[assignment]
socket.getaddrinfo = _no_network  # type: ignore[assignment]

ROOT = br.ROOT
OUT = os.path.join(ROOT, "Content", "WorldData", "Roads", "santa_monica_network.json")
LEGACY_OUT = br.OUT
FORMAT = "worlddrive-road-network-v2"  # v1 → v2 이유: docs/ROAD_NETWORK_PLAN.md 3장
SHOULDER_M = br.SHOULDER_M
MPH_TO_KPH = 1.609344
SUSPECT_GRADE = br.MAX_CROSS_GRADE  # 이보다 가파른 엣지는 DEM 오차 의심으로 표시만 한다 (제외하지 않음)
MIN_EDGE_M = 0.5  # 이보다 짧은 엣지는 만들지 않는다 (같은 노드 두 번 등)
CONTROL_RADIUS_M = 30.0  # 신호·정지 표지 노드를 이 거리 안의 교차 노드에 붙인다

# ── 다운타운 블록 원본 (WD-042, CEO 승인 2026-12-23: Overpass 질의 1회 + USGS 고도 조회 약 1,200회)
NET_RAW = os.path.join(br.OUT_DIR, "santa_monica_downtown_osm.json")
NET_ELEV_CACHE = os.path.join(br.OUT_DIR, "usgs_3dep_elevation_cache_downtown.json")
QUERY_BBOX = (34.0100, -118.5030, 34.0220, -118.4890)  # S, W, N, E — Ocean Ave ~ 4th St, Colorado ~ Wilshire 와 여유
# 자동차가 다니는 등급만. service(골목·주차장 통로)·pedestrian(3rd St Promenade)·footway 등은 받지 않는다.
CAR_HIGHWAYS = ("motorway|motorway_link|trunk|trunk_link|primary|primary_link|secondary|secondary_link|"
                "tertiary|tertiary_link|residential|unclassified|living_street")
# 길(way)은 기하까지, 그 길 위의 신호·정지·양보 노드는 태그까지 (교차로 통계용). 한 번의 질의.
NET_QUERY = ('[out:json][timeout:90];way["highway"~"^(%s)$"](%.4f,%.4f,%.4f,%.4f)->.w;.w out body geom;'
             'node(w.w)["highway"~"^(traffic_signals|stop|give_way|mini_roundabout)$"];out body;') % ((CAR_HIGHWAYS,) + QUERY_BBOX)
OVERPASS_ENDPOINT = "https://overpass-api.de/api/interpreter"
EPQS_ENDPOINT = "https://epqs.nationalmap.gov/v1/json"
# 요청에는 이름·이메일·프로젝트 이름을 넣지 않는다 (일반적인 값).
# 처음엔 파이썬 기본값("Python-urllib/3.x")을 썼으나 overpass-api.de 가 HTTP 406 으로 거부했다 (2026-12-23, 시도 1).
FETCH_UA = "osm-road-graph-script/1.0"
OVERPASS_MAX_ATTEMPTS = 2  # 질의 1회 + (시간 초과·429·504 일 때만) 재시도 1회
EPQS_MIN_INTERVAL_S = 0.34  # 요청 시작 간격 하한 → 초당 3건 이하
EPQS_MAX_ATTEMPTS_PER_POINT = 3
EPQS_WORKERS = 6  # 동시에 기다리는 요청 수 (시작 간격 제한은 그대로)


def load_json(path):
    with open(path, encoding="utf-8") as f:
        return json.load(f)


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        h.update(f.read())
    return h.hexdigest()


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


# ── 범위(어느 way 의 어느 구간을 그래프에 넣는가)

# 다운타운 블록 사각형: 네 모서리 교차로(OSM 노드)를 바깥으로 BLOCK_MARGIN_M 넓힌 다각형.
# Ocean Ave/Colorado → Ocean Ave/Wilshire → 4th St/Wilshire → 4th St/Colorado (docs/ROAD_NETWORK_PLAN.md 확장 범위 A)
BLOCK_CORNER_NODES = (122922097, 6338433233, 122898681, 122898689)
BLOCK_MARGIN_M = 12.0  # 경계 도로(Ocean Ave·4th St·Colorado·Wilshire)를 통째로 넣고, 밖으로 나가는 길은 이만큼만 남긴다
# 넓힌 범위 (WD-080, 첫 묶음 Ocean → Wilshire → Lincoln → Santa Monica Blvd): 4th/Wilshire → Lincoln/Wilshire → Lincoln/Santa Monica → 4th/Santa Monica
EXTENSION_CORNER_NODES = (122898681, 122925012, 122925016, 122898686)
CITY_RAW = os.path.join(br.ROOT, "Data", "City", "santa_monica_city_osm.json")
CITY_GRID = os.path.join(br.ROOT, "Data", "Elevation", "santa_monica_3dep_cm.bin")
EVEN_M = 10.0          # 새 엣지의 높이를 고르는 거리의 반
SAME_END_M = 1.0       # 두 범위의 끝이 이만큼 안이면 같은 끝으로 본다 (앞 범위의 자리를 쓴다)
LEGACY_CROSS_CLIP_M = br.CROSS_CLIP_M


def is_oneway(t):
    # oneway=yes/1/true/-1. 회전교차로·고속도로 본선은 태그가 없어도 일방 (OSM 관례)
    return (t.get("oneway") in ("yes", "1", "true", "-1") or t.get("junction") in ("roundabout", "circular")
            or (t.get("highway") in ("motorway",) and t.get("oneway") != "no"))


def excluded_reason(t):
    """그래프에 넣지 않는 way 의 이유. 넣으면 None."""
    if t.get("bridge") or t.get("tunnel") or t.get("layer", "0") != "0":
        return "bridge/tunnel/layer — DEM(지반고)으로 높이를 만들 수 없음"
    if t.get("access") in ("no", "private") or t.get("motor_vehicle") in ("no", "private"):
        return "차량 통행 불가 (access/motor_vehicle)"
    if t.get("area") == "yes":
        return "area=yes"
    return None


def arc_lengths(geom):
    cum = [0.0]
    for a, b in zip(geom, geom[1:]):
        cum.append(cum[-1] + br.dist_m(a, b))
    return cum


def clip_interval(geom, cum, lo, hi):
    """경로 거리 [lo, hi] 구간의 (경도, 위도) 목록. build_roads.clip_around 와 **같은 계산**이라
    같은 구간이면 같은 점(= 같은 고도 캐시 키)이 나온다. 전체 구간이면 원래 기하를 그대로 쓴다."""
    if lo <= 0.0 and hi >= cum[-1]:
        return list(geom)

    def at(s):
        for i in range(len(geom) - 1):
            if cum[i] <= s <= cum[i + 1]:
                t = 0.0 if cum[i + 1] == cum[i] else (s - cum[i]) / (cum[i + 1] - cum[i])
                return (geom[i][0] + (geom[i + 1][0] - geom[i][0]) * t, geom[i][1] + (geom[i + 1][1] - geom[i][1]) * t)
        return geom[-1]
    inner = [g for g, c in zip(geom, cum) if lo < c < hi]
    return [at(lo)] + inner + [at(hi)]


def block_polygon(node_pos, corner_nodes=BLOCK_CORNER_NODES):
    """네 모서리 노드를 BLOCK_MARGIN_M 만큼 바깥으로 넓힌 다각형 [(경도, 위도)] (국소 평면에서 계산)."""
    corners = [node_pos[n] for n in corner_nodes]
    origin = (sum(c[0] for c in corners) / 4.0, sum(c[1] for c in corners) / 4.0)
    xy = [local_xy(c, origin) for c in corners]
    kx = 111320.0 * math.cos(math.radians(origin[1]))
    out = []
    for i, p in enumerate(xy):
        offs = []
        for u, v in ((xy[i - 1], p), (p, xy[(i + 1) % len(xy)])):
            dx, dy = v[0] - u[0], v[1] - u[1]
            L = math.hypot(dx, dy)
            nx, ny = dy / L, -dx / L
            mx, my = (u[0] + v[0]) * 0.5, (u[1] + v[1]) * 0.5
            if nx * mx + ny * my < 0:  # 중심에서 멀어지는 쪽이 바깥
                nx, ny = -nx, -ny
            offs.append((nx, ny))
        qx = p[0] + BLOCK_MARGIN_M * (offs[0][0] + offs[1][0])
        qy = p[1] + BLOCK_MARGIN_M * (offs[0][1] + offs[1][1])
        out.append((round(origin[0] + qx / kx, 7), round(origin[1] + qy / 111320.0, 7)))
    return out


def inside_polygon(p, poly):
    x, y = p
    inside = False
    for (x1, y1), (x2, y2) in zip(poly, poly[1:] + poly[:1]):
        if (y1 > y) != (y2 > y) and x < x1 + (y - y1) * (x2 - x1) / (y2 - y1):
            inside = not inside
    return inside


def polygon_intervals(geom, cum, poly):
    """폴리라인이 다각형 안에 있는 경로 거리 구간들 [(lo, hi)]."""
    cuts = {0.0, cum[-1]}
    for i, (a, b) in enumerate(zip(geom, geom[1:])):
        for c, d in zip(poly, poly[1:] + poly[:1]):
            # 경위도 평면에서 선분 교차 (짧은 구간이라 선형 근사로 충분)
            rx, ry = b[0] - a[0], b[1] - a[1]
            sx, sy = d[0] - c[0], d[1] - c[1]
            den = rx * sy - ry * sx
            if den == 0:
                continue
            t = ((c[0] - a[0]) * sy - (c[1] - a[1]) * sx) / den
            u = ((c[0] - a[0]) * ry - (c[1] - a[1]) * rx) / den
            if 0.0 < t < 1.0 and 0.0 <= u <= 1.0:
                cuts.add(cum[i] + t * (cum[i + 1] - cum[i]))
    cuts = sorted(cuts)
    out = []
    for lo, hi in zip(cuts, cuts[1:]):
        if hi - lo <= 0:
            continue
        mid = clip_interval(geom, cum, (lo + hi) * 0.5, (lo + hi) * 0.5)[0]
        if inside_polygon(mid, poly):
            if out and abs(out[-1][1] - lo) < 1e-9:
                out[-1] = (out[-1][0], hi)
            else:
                out.append((lo, hi))
    return out


def merge_intervals(iv):
    out = []
    for lo, hi in sorted(iv):
        if out and lo <= out[-1][1]:
            out[-1] = (out[-1][0], max(out[-1][1], hi))
        else:
            out.append((lo, hi))
    return out


def extend_intervals(iv, more):
    """앞 범위의 구간 iv 에 넓힌 범위의 구간을 더한다. 끝이 거의 같으면 앞 범위의 끝을 그대로 쓴다 — 기존 엣지의 끝점이 소수 끝자리까지 남게."""
    for lo, hi in more:
        for a, b in iv:
            lo = a if abs(lo - a) < SAME_END_M else lo
            hi = b if abs(hi - b) < SAME_END_M else hi
        iv = merge_intervals(iv + [(lo, hi)])
    return iv


class Heights(dict):
    """고도 캐시. 없는 점은 USGS 격자에서 읽는다 (캐시에 있는 점의 값은 바뀌지 않는다)."""

    def __init__(self, cache):
        super().__init__(cache)
        self.grid, self.from_grid = None, {}

    def _read(self, k):
        if k not in self.from_grid:
            import elevation_grid as eg     # road_surface 가 이 모듈을 읽으므로 쓸 때 부른다
            self.grid = self.grid or eg.Grid(CITY_GRID)
            h = self.grid.ortho(eg.rs.enu(*(float(c) for c in k.split(",")), eg.rs.ORIGIN_LLH[2])[:2])
            self.from_grid[k] = None if h is None else round(h, 3)
        return self.from_grid[k]

    def __contains__(self, k):
        return super().__contains__(k) or self._read(k) is not None

    def __missing__(self, k):
        h = self._read(k)
        if h is None:
            raise KeyError(k)
        return h


def distance_mean(coords, raw):
    """거리 ±EVEN_M 의 평균. 이웃 세 점의 평균은 점 사이의 거리를 보지 않아, OSM 의 점이 1 m 안팎으로 붙은 자리에 없는 경사를 만든다 (2% 인 길에 10%, WD-080).
    창을 끝까지의 거리로 줄이므로 양 끝은 원래 값 그대로다."""
    s = arc_lengths(coords)

    def at(d):
        i = next((i for i in range(1, len(s) - 1) if s[i] >= d), len(s) - 1)
        return raw[i - 1] + (raw[i] - raw[i - 1]) * (d - s[i - 1]) / max(s[i] - s[i - 1], 1e-9)
    out = []
    for i, z in enumerate(raw):
        w = min(EVEN_M, s[i], s[-1] - s[i])
        out.append(sum(at(s[i] + w * k / 10.0) for k in range(-10, 11)) / 21.0 if w > 0.0 else z)
    return out


def add_city(net_raw):
    """넓힌 범위 안의 노드를 지나는 길과 그 안의 신호·정지 노드를 도시 원본에서 더한다. 앞 범위의 원본에 있는 것은 그대로 둔다."""
    city = load_json(CITY_RAW)
    have = {e["id"]: e for e in net_raw["elements"]}
    cars, stops = set(CAR_HIGHWAYS.split("|")), ("traffic_signals", "stop", "give_way", "mini_roundabout")
    ways = [e for e in city["elements"] if e["type"] == "way" and e.get("tags", {}).get("highway") in cars]
    for e in ways:
        old = have.get(e["id"])
        if old and (old["nodes"], old["geometry"], old["tags"]) != (e["nodes"], e["geometry"], e["tags"]):
            raise RuntimeError("way %d 가 두 원본에서 다르다 — 원본을 다시 맞춰야 한다" % e["id"])
    pos = {n: (g["lon"], g["lat"]) for e in ways for n, g in zip(e["nodes"], e["geometry"])}
    poly = block_polygon(pos, EXTENSION_CORNER_NODES)
    inside = {n for n, p in pos.items() if inside_polygon(p, poly)}
    more = [e for e in ways if e["id"] not in have and inside & set(e["nodes"])]
    more += [e for e in city["elements"] if e["type"] == "node" and e["id"] in inside and e["id"] not in have and e.get("tags", {}).get("highway") in stops]
    return dict(net_raw, elements=net_raw["elements"] + more), city


def load_sources():
    legacy = load_json(br.RAW)
    net_raw = load_json(NET_RAW)
    cache = dict(load_json(br.ELEV_CACHE))
    if os.path.exists(NET_ELEV_CACHE):
        for k, v in load_json(NET_ELEV_CACHE).items():
            if k in cache and abs(cache[k] - v) > 1e-9:
                raise RuntimeError("두 고도 캐시의 같은 점 값이 다르다: " + k)
            cache[k] = v
    return legacy, net_raw, Heights(cache)


def plan_pieces(legacy, net_raw, extend=True):
    """그래프에 넣을 way 구간(piece)들. 세 규칙의 합집합 (extend=False 면 ①②만 = 넓히기 전의 범위):
    ① 기존(WD-031) 범위: 범위 안 Ocean Avenue 전체 + 그와 만나는 교차 도로를 교차점에서 150 m 까지 (ocean_ave_osm.json 의 way 만)
    ② 다운타운 블록(WD-042): santa_monica_downtown_osm.json 의 way 중 블록 다각형 안에 드는 구간
    ③ 넓힌 범위(WD-080): santa_monica_city_osm.json 의 way 까지 더해 두 번째 다각형 안에 드는 구간
    같은 way 가 두 원본에 있으면 기하·노드가 같아야 한다 (다르면 멈춘다 — 섞어 쓰지 않는다)."""
    S, W, N, E = br.BBOX
    leg_ways = {e["id"]: e for e in legacy["elements"]}
    net_ways = {e["id"]: e for e in net_raw["elements"] if e["type"] == "way"}
    for i in set(leg_ways) & set(net_ways):
        a, b = leg_ways[i], net_ways[i]
        if a["nodes"] != b["nodes"] or a["geometry"] != b["geometry"]:
            raise RuntimeError("way %d 가 두 원본에서 다르다 — 원본을 다시 맞춰야 한다" % i)
    ways = dict(leg_ways)
    ways.update(net_ways)
    node_pos = {}
    for e in ways.values():
        for n, g in zip(e["nodes"], e["geometry"]):
            node_pos[n] = (g["lon"], g["lat"])
    poly = block_polygon(node_pos)
    poly2 = block_polygon(node_pos, EXTENSION_CORNER_NODES) if extend else None

    def is_main(e):
        return e.get("tags", {}).get("name") == br.MAIN_NAME and any(
            S <= g["lat"] <= N and W <= g["lon"] <= E for g in e["geometry"])

    main_nodes = {n for e in leg_ways.values() if is_main(e) for n in e["nodes"]}
    pieces, skipped = [], []
    for wid in sorted(ways):
        e = ways[wid]
        t = e.get("tags", {})
        geom = [(g["lon"], g["lat"]) for g in e["geometry"]]
        cum = arc_lengths(geom)
        iv, rule = [], set()
        if wid in leg_ways:
            if is_main(e):
                iv.append((0.0, cum[-1]))
                rule.add("main")
            else:
                junctions = [i for i, n in enumerate(e["nodes"]) if n in main_nodes]
                if junctions:  # build_roads.clip_around 와 같은 구간
                    iv.append((max(0.0, min(cum[j] for j in junctions) - LEGACY_CROSS_CLIP_M),
                               min(cum[-1], max(cum[j] for j in junctions) + LEGACY_CROSS_CLIP_M)))
                    rule.add("cross")
        if wid in net_ways:
            pv = polygon_intervals(geom, cum, poly)
            if pv:
                iv += pv
                rule.add("block")
            pv = polygon_intervals(geom, cum, poly2) if extend else []
            if pv:
                iv = extend_intervals(merge_intervals(iv), pv)
                rule.add("extension")
        if not iv:
            continue
        why = excluded_reason(t)
        if why:
            skipped.append((wid, t.get("name"), why))
            continue
        vkey = {br.key_of(g["lon"], g["lat"]): n for g, n in zip(e["geometry"], e["nodes"])}
        for lo, hi in merge_intervals(iv):
            sub = clip_interval(geom, cum, lo, hi)
            if len(sub) < 2 or hi - lo < MIN_EDGE_M:
                continue
            pts = br.resample(sub)
            node_at, idx = {}, 0
            for k, v in enumerate(sub):
                if k > 0:
                    idx += max(1, int(math.ceil(br.dist_m(sub[k - 1], v) / br.SAMPLE_SPACING_M)))
                nid = vkey.get(br.key_of(*v))
                if nid is None:
                    # 범위에서 자른 끝: 실제 길의 끝이 아니라 데이터 범위의 끝
                    nid = "clip:%d:%.1f" % (wid, lo if k == 0 else hi)
                node_at[idx] = str(nid)
            assert idx == len(pts) - 1, "샘플 인덱스 계산이 build_roads.resample 과 다르다"
            role = "main" if "main" in rule else ("cross" if "cross" in rule else ("block" if "block" in rule else "extension"))
            pieces.append({"way": e, "tags": t, "role": role, "lo": lo, "hi": hi, "pts": pts, "node_at": node_at})
    return pieces, skipped, (poly, poly2)


def plan_edges(pieces):
    """piece 를 그래프 노드(끝점·두 번 이상 쓰이는 노드)에서 나눈 엣지 후보. 고립 조각(가장 큰 연결 요소 밖)은 뺀다.
    반환: (엣지 후보 [(piece, a, b)], 제외 목록)."""
    usage = {}
    for p in pieces:
        for nid in p["node_at"].values():
            usage[nid] = usage.get(nid, 0) + 1
    graph_nodes = set()
    for p in pieces:
        graph_nodes.add(p["node_at"][0])
        graph_nodes.add(p["node_at"][len(p["pts"]) - 1])
        graph_nodes |= {n for n in p["node_at"].values() if usage[n] >= 2}
    cand = []
    for p in pieces:
        cuts = sorted(i for i, n in p["node_at"].items() if n in graph_nodes)
        cand += [(p, a, b) for a, b in zip(cuts, cuts[1:])]
    # 방향 무시 연결 요소 → 가장 큰 것만 남긴다 (범위 경계에 잘려 다른 길과 안 이어지는 조각은 주행면이 될 수 없다)
    parent = {}

    def find(x):
        while parent.setdefault(x, x) != x:
            parent[x] = parent[parent[x]]
            x = parent[x]
        return x
    for p, a, b in cand:
        parent[find(p["node_at"][a])] = find(p["node_at"][b])
    size = {}
    for p, a, b in cand:
        r = find(p["node_at"][a])
        size[r] = size.get(r, 0) + (b - a)  # 샘플 점 수 ≈ 길이 / 10 m
    keep_root = max(size, key=lambda r: (size[r], str(r))) if size else None
    kept, dropped = [], []
    for c in cand:
        if find(c[0]["node_at"][c[1]]) == keep_root:
            kept.append(c)
        else:
            dropped.append((c[0]["way"]["id"], c[0]["tags"].get("name"), "고립 조각 — 범위 경계에 잘려 다른 길과 이어지지 않음"))
    return kept, dropped


def needed_elevation_keys(cand):
    return sorted({br.key_of(lon, lat) for p, a, b in cand for lon, lat in p["pts"][a:b + 1]})


def traffic_controls(net_raw):
    """신호·정지·양보 노드: {OSM 노드 id: (highway 값, 태그, (경도, 위도))}. 이 노드들이 놓인 way 도 함께."""
    tagged = {e["id"]: e for e in net_raw["elements"] if e["type"] == "node"}
    on_way = {}
    for e in net_raw["elements"]:
        if e["type"] == "way":
            for n in e["nodes"]:
                if n in tagged:
                    on_way.setdefault(n, set()).add(e["id"])
    return tagged, on_way


def build(verbose=True):
    log = print if verbose else (lambda *a, **k: None)
    legacy, net_raw, cache = load_sources()
    # 넓히기 전의 범위에 있던 엣지: 길과 양 끝이 같은 것. 높이 규칙을 그대로 둔다
    before = {(p["way"]["id"], p["node_at"][a], p["node_at"][b]) for p, a, b in plan_edges(plan_pieces(legacy, net_raw, extend=False)[0])[0]}
    net_raw, city = add_city(net_raw)
    pieces, skipped, (poly, poly2) = plan_pieces(legacy, net_raw)
    cand, dropped = plan_edges(pieces)
    excluded = list(dropped)

    node_pos, node_h = {}, {}
    edges = []
    missing_total = 0
    for p, a, b in cand:
        e, t, role, pts, node_at = p["way"], p["tags"], p["role"], p["pts"], p["node_at"]
        seg = pts[a:b + 1]
        keys = [br.key_of(lon, lat) for lon, lat in seg]
        missing = [k for k in keys if k not in cache]
        if missing:
            missing_total += len(missing)
            excluded.append((e["id"], t.get("name"), "고도 캐시에 없는 점 %d개 — 만들지 않음" % len(missing)))
            continue
        # 연속 중복 점 제거 (OSM 에 같은 좌표 정점이 연달아 있을 때)
        clean = [(seg[0], keys[0])]
        for q, k in zip(seg[1:], keys[1:]):
            if k != clean[-1][1]:
                clean.append((q, k))
        raw = [cache[k] for _, k in clean]
        length = sum(br.dist_m(u[0], v[0]) for u, v in zip(clean, clean[1:]))
        na, nb = node_at[a], node_at[b]
        if length < MIN_EDGE_M or len(clean) < 2:
            excluded.append((e["id"], t.get("name"), "길이 %.2f m < %.1f m" % (length, MIN_EDGE_M)))
            continue
        for nid, (q, k) in ((na, clean[0]), (nb, clean[-1])):
            node_pos.setdefault(nid, q)
            h = cache[k]
            if nid in node_h and abs(node_h[nid] - h) > 1e-9:
                raise RuntimeError("노드 %s 의 고도가 way 마다 다르다" % nid)
            node_h[nid] = h
        # 3점 이동 평균 (DEM 격자 잡음 완화). 양 끝(노드)은 원래 값 → 노드에서 만나는 엣지 높이가 정확히 같다.
        sm = [raw[0]] + [(raw[i - 1] + raw[i] + raw[i + 1]) / 3.0 for i in range(1, len(raw) - 1)] + [raw[-1]]
        coords = [q for q, _ in clean]
        is_new = (e["id"], na, nb) not in before
        if is_new:
            sm = distance_mean(coords, raw)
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
            "id": "e%d_%d_%d" % (e["id"], int(p["lo"]), a),
            "from": na, "to": nb,
            "osm_way_id": e["id"],
            "name": t.get("name", ""),
            "highway": t.get("highway", ""),
            # 이 엣지가 어느 범위 규칙으로 들어왔는지: main = 기존 Ocean Ave, cross = 기존 교차 도로 150 m, block = 다운타운 블록, extension = 넓힌 범위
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
        if is_new:
            edges[-1]["elevation_source"] = "usgs_3dep_grid" if all(k in cache.from_grid for _, k in clean) else "usgs_3dep_grid+epqs"
            edges[-1]["height_smoothing"] = "distance_mean_%gm" % EVEN_M

    # 노드 속성
    inc = {}
    for ed in edges:
        inc.setdefault(ed["from"], []).append((ed, True))
        inc.setdefault(ed["to"], []).append((ed, False))
    raw_usage = {}
    all_ways = {e["id"]: e for e in legacy["elements"]}
    all_ways.update({e["id"]: e for e in net_raw["elements"] if e["type"] == "way"})
    for el in all_ways.values():
        for n in set(el["nodes"]):
            raw_usage[n] = raw_usage.get(n, 0) + 1
    net_nodes = {n for e in net_raw["elements"] if e["type"] == "way" for n in e["nodes"]}
    tagged, tagged_ways = traffic_controls(net_raw)
    # 신호·정지 표지는 교차 노드 자체에 있거나, 교차로로 들어오는 길 위 몇 m 앞에 있다 (OSM 관례).
    # 같은 way 위에 있고 CONTROL_RADIUS_M 안인 가장 가까운 교차 노드에 붙인다.
    node_ways = {}
    for ed in edges:
        for n in (ed["from"], ed["to"]):
            node_ways.setdefault(n, set()).add(ed["osm_way_id"])
    controls = {}
    for tid, el in sorted(tagged.items()):
        pt = (el["lon"], el["lat"])
        best = None
        for nid, ie in inc.items():
            if len(ie) < 3 or not (node_ways[nid] & tagged_ways.get(tid, set())):
                continue
            dd = br.dist_m(pt, node_pos[nid])
            if dd <= CONTROL_RADIUS_M and (best is None or dd < best[0]):
                best = (dd, nid)
        if best:
            controls.setdefault(best[1], []).append(el)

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
        if kind != "junction":
            tc = None
        elif nid in controls:
            vals = {c["tags"].get("highway") for c in controls[nid]}
            tc = next(v for v in ("traffic_signals", "stop", "give_way", "mini_roundabout") if v in vals)
        else:
            # 원본 질의(다운타운 bbox)가 이 노드의 길을 받았으면 "없음", 아니면 모름(null)
            tc = "none" if (osm_id in net_nodes) else None
        nodes.append({
            "id": nid, "osm_node_id": osm_id, "kind": kind, "degree": deg,
            # 원본(OSM 응답)에서 이 노드를 쓰는 way 수 (그래프에 없는 것 포함 — 범위 밖·제외된 길)
            "osm_way_count": raw_usage.get(osm_id, 0) if osm_id is not None else 1,
            "lon": round(lon, 7), "lat": round(lat, 7),
            "height_m": round(h, 3), "ellipsoid_height_m": round(h + br.GEOID_HEIGHT_M, 3),
            "junction_radius_m": round(radius, 2),
            "min_angle_deg": round(min_ang, 1) if min_ang is not None else None,
            "overlap_step_m": round(step, 3),
            # 교차로 통제 (junction 만): traffic_signals | stop | give_way | mini_roundabout | none | null(모름)
            "traffic_control": tc,
            "all_way_stop": any(c["tags"].get("stop") == "all" for c in controls.get(nid, [])) if tc == "stop" else False,
            "traffic_control_osm_nodes": sorted(c["id"] for c in controls.get(nid, [])),
        })

    summary = summarize(nodes, edges)
    summary["skipped_ways"] = [{"osm_way_id": a, "name": b, "reason": c} for a, b, c in skipped]
    summary["excluded_edges"] = [{"osm_way_id": a, "name": b, "reason": c} for a, b, c in excluded]
    summary["missing_elevation_points"] = missing_total
    doc = {
        "format": FORMAT,
        "attribution": [
            "Road geometry, lane counts, turn lanes, traffic controls and speed limits © OpenStreetMap contributors, ODbL 1.0, https://www.openstreetmap.org/copyright",
            "Elevation: U.S. Geological Survey 3DEP (Elevation Point Query Service, 3DEP elevation grid), public domain",
        ],
        "osm_base_timestamp": [legacy.get("osm3s", {}).get("timestamp_osm_base"),
                               net_raw.get("osm3s", {}).get("timestamp_osm_base"),
                               city.get("osm3s", {}).get("timestamp_osm_base")],
        "osm_fetch": [legacy.get("worlddrive_source"),
                      {k: v for k, v in (net_raw.get("worlddrive_source") or {}).items() if k != "notes"},
                      city.get("worlddrive_source")],
        "sources": {
            "osm": [{"file": "Data/Roads/ocean_ave_osm.json", "sha256": sha256(br.RAW)},
                    {"file": "Data/Roads/santa_monica_downtown_osm.json", "sha256": sha256(NET_RAW)},
                    {"file": "Data/City/santa_monica_city_osm.json", "sha256": sha256(CITY_RAW)}],
            "elevation": [{"file": "Data/Roads/usgs_3dep_elevation_cache.json", "sha256": sha256(br.ELEV_CACHE)},
                          {"file": "Data/Roads/usgs_3dep_elevation_cache_downtown.json",
                           "sha256": sha256(NET_ELEV_CACHE) if os.path.exists(NET_ELEV_CACHE) else None},
                          {"file": "Data/Elevation/santa_monica_3dep_cm.bin", "sha256": sha256(CITY_GRID)}],
        },
        "coverage_note": "① 범위(bbox %s) 안 Ocean Avenue 전체 + 그 교차점에서 %.0f m 까지의 교차 도로 (WD-031) "
                         "② 다운타운 블록: Ocean Ave·Colorado Ave·4th St·Wilshire Blvd 네 모서리 교차로를 %.0f m 넓힌 다각형 안의 "
                         "차량용 도로 (WD-042). ③ 넓힌 범위: Wilshire Blvd·Lincoln Blvd·Santa Monica Blvd·4th St 네 모서리 교차로의 같은 다각형 (WD-080). coverage_end 노드는 데이터 범위의 끝이지 실제 막다른 길이 아니다."
                         % (list(br.BBOX), LEGACY_CROSS_CLIP_M, BLOCK_MARGIN_M),
        "coverage_polygon": [[lon, lat] for lon, lat in poly],
        "coverage_polygon_extension": [[lon, lat] for lon, lat in poly2],
        "height_rules": {"default": "이웃 세 점의 평균 (넓히기 전의 범위에 있던 엣지. 고도는 EPQS 점 조회)",
                         "distance_mean_%gm" % EVEN_M: "거리 ±%g m 의 평균. 양 끝은 원래 값 (WD-080 의 새 엣지. height_smoothing 이 적혀 있다)" % EVEN_M},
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
        # 독립 고리 수 (순환 차수 = 엣지 − 노드 + 연결 요소). 방향 무시
        "cycle_rank": len(edges) - len(nodes) + len(und),
        "largest_component_nodes": max(len(c) for c in und),
        "strong_components_directed": len(scc),
        "largest_strong_component_nodes": max(len(c) for c in scc),
        "max_overlap_step_m_at_junctions": round(max(junction_steps, default=0.0), 3),
        "bbox": [round(min(p[1] for p in all_pts), 7), round(min(p[0] for p in all_pts), 7),
                 round(max(p[1] for p in all_pts), 7), round(max(p[0] for p in all_pts), 7)],
        "height_range_m": [round(min(p[2] for p in all_pts), 3), round(max(p[2] for p in all_pts), 3)],
    }


def dumps(doc):
    return json.dumps(doc, ensure_ascii=False, indent=1) + "\n"


# ── 받기 단계 (명시적 인자로만 켠다. 인자가 없으면 이 함수들은 불리지 않고 소켓은 막힌 채다)

class RequestBudget:
    """서비스별 요청 수 상한을 코드로 강제한다. 보내기 **전에** 세고, 상한이면 보내지 않고 멈춘다."""

    def __init__(self, name, limit):
        self.name, self.limit, self.sent, self.failed, self.bytes = name, limit, 0, 0, 0
        self.hosts = set()

    def take(self, url):
        if self.sent >= self.limit:
            raise RuntimeError("%s 요청 상한 %d 회에 닿았다 — 더 보내지 않는다" % (self.name, self.limit))
        self.sent += 1
        self.hosts.add(urllib.parse.urlsplit(url).hostname)

    def report(self):
        return "%s: 요청 %d회 (실패 %d), 받은 %d 바이트, 호스트 %s" % (
            self.name, self.sent, self.failed, self.bytes, sorted(self.hosts))


def _allow_network():
    (socket.socket.connect, socket.socket.connect_ex, socket.create_connection, socket.getaddrinfo) = _SOCKET_ORIG


def _http(budget, url, data=None, timeout=120):
    budget.take(url)
    req = urllib.request.Request(url, data=data, headers={"User-Agent": FETCH_UA})
    with urllib.request.urlopen(req, timeout=timeout) as r:
        body = r.read()
    budget.bytes += len(body)
    return body


def fetch_osm(dry_run, max_attempts=OVERPASS_MAX_ATTEMPTS, prior_notes=()):
    """Overpass 질의 1회(시간 초과·429·504 면 1회만 재시도) → NET_RAW. 받은 응답을 그대로 저장하고 출처를 붙인다."""
    print("Overpass 질의 예정: 1회 (실패 시 재시도 최대 %d회), 호스트 %s"
          % (max_attempts - 1, urllib.parse.urlsplit(OVERPASS_ENDPOINT).hostname))
    print("  질의:", NET_QUERY)
    if dry_run:
        return None
    budget = RequestBudget("Overpass", max_attempts)
    body = urllib.parse.urlencode({"data": NET_QUERY}).encode()
    notes = list(prior_notes)
    for attempt in range(1, max_attempts + 1):
        try:
            raw = _http(budget, OVERPASS_ENDPOINT, body, timeout=150)
            d = json.loads(raw)
            if not d.get("elements"):
                raise RuntimeError("응답에 elements 가 없다: %s" % str(d.get("remark"))[:200])
            break
        except Exception as e:  # noqa: BLE001
            budget.failed += 1
            code = getattr(e, "code", None)
            retryable = code in (429, 504) or isinstance(e, (TimeoutError, socket.timeout)) or "timed out" in str(e)
            notes.append("시도 %d 실패: %s" % (attempt, e))
            print(notes[-1], file=sys.stderr)
            if attempt >= max_attempts or not retryable:
                print(budget.report())
                sys.exit("Overpass 질의 실패 — 멈춘다 (재시도는 시간 초과·429·504 에만, 1회)")
            time.sleep(30)
    d["worlddrive_source"] = {
        "endpoint": OVERPASS_ENDPOINT, "query": NET_QUERY, "bbox_swne": list(QUERY_BBOX),
        "fetched_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "requests": budget.sent, "failed": budget.failed, "bytes": budget.bytes, "notes": notes,
    }
    with open(NET_RAW, "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False, indent=1)
        f.write("\n")
    ways = sum(1 for e in d["elements"] if e["type"] == "way")
    print("OSM way %d개, 노드 %d개 저장: %s" % (ways, len(d["elements"]) - ways, os.path.relpath(NET_RAW, ROOT)))
    print(budget.report())
    return budget


def fetch_elevation(keys, max_requests, dry_run):
    """빠진 고도 점만 USGS EPQS 에 묻는다 (점 하나 = 요청 하나). 상한(재시도 포함)을 넘을 계획이면 보내지 않는다.
    결과는 NET_ELEV_CACHE 에 기존 캐시와 같은 형식({"경도,위도": 정표고 m(소수 3자리)})으로 **추가만** 한다.
    응답이 느릴 때(2026-12-23: 요청당 수십 초, 504 가 섞임)를 위해 EPQS_WORKERS 개를 동시에 기다리되,
    요청 **시작** 간격은 전체에서 EPQS_MIN_INTERVAL_S 이상(초당 3건 이하)으로 묶는다."""
    import threading
    from concurrent.futures import ThreadPoolExecutor
    print("USGS EPQS 고도 조회 예정: %d점 = 요청 %d회 (재시도 포함 상한 %d), 호스트 %s"
          % (len(keys), len(keys), max_requests, urllib.parse.urlsplit(EPQS_ENDPOINT).hostname), flush=True)
    if len(keys) > max_requests:
        sys.exit("예정 요청 수가 상한을 넘는다 — 범위나 샘플 간격을 줄여야 한다. 보내지 않았다")
    if dry_run or not keys:
        return None
    cache = load_json(NET_ELEV_CACHE) if os.path.exists(NET_ELEV_CACHE) else {}
    budget = RequestBudget("USGS EPQS", max_requests)
    lock = threading.Lock()
    last = [0.0]
    stop = threading.Event()

    def save():
        with lock:
            snapshot = dict(cache)
        with open(NET_ELEV_CACHE, "w") as f:
            json.dump(snapshot, f, indent=0, sort_keys=True)  # 기존 캐시(build_roads.py)와 같은 형식

    def get(url):
        with lock:  # 시작 간격 + 상한 확인을 한 곳에서
            if stop.is_set():
                raise RuntimeError("중단됨")
            wait = last[0] + EPQS_MIN_INTERVAL_S - time.monotonic()
            if wait > 0:
                time.sleep(wait)
            last[0] = time.monotonic()
            budget.take(url)
        req = urllib.request.Request(url, headers={"User-Agent": FETCH_UA})
        with urllib.request.urlopen(req, timeout=90) as r:
            body = r.read()
        with lock:
            budget.bytes += len(body)
        return body

    def one(k):
        lon, lat = k.split(",")
        q = urllib.parse.urlencode({"x": lon, "y": lat, "units": "Meters", "wkid": 4326, "includeDate": "false"})
        for attempt in range(EPQS_MAX_ATTEMPTS_PER_POINT):
            if stop.is_set():
                return k, None
            try:
                v = float(json.loads(get(EPQS_ENDPOINT + "?" + q))["value"])
                if v > -1000:  # EPQS 는 자료가 없으면 -1000000 을 준다
                    return k, v
                with lock:
                    budget.failed += 1
            except RuntimeError as e:  # 상한
                stop.set()
                print("  멈춤:", e, file=sys.stderr, flush=True)
                return k, None
            except Exception as e:  # noqa: BLE001
                with lock:
                    budget.failed += 1
                print("  실패 %s (%d): %s" % (k, attempt + 1, e), file=sys.stderr, flush=True)
                time.sleep(3.0 * (attempt + 1))
        return k, None

    todo = [k for k in keys if k not in cache]
    failed_points = []
    ex = ThreadPoolExecutor(max_workers=EPQS_WORKERS)
    try:
        for i, (k, v) in enumerate(ex.map(one, todo), 1):
            if v is None:
                failed_points.append(k)
            else:
                with lock:
                    cache[k] = round(v, 3)
            if i % 25 == 0:
                save()
                print("  %d/%d (%s)" % (i, len(todo), budget.report()), flush=True)
            if i >= 30 and len(failed_points) > 0.3 * i:
                # 서비스가 대부분 실패하면(2026-12-23 오후 504 급증) 요청을 더 쓰지 않고 멈춘다. 나중에 남은 점만 다시
                print("  실패가 30%% 를 넘어 멈춘다 (%d/%d점 실패)" % (len(failed_points), i), flush=True)
                break
    finally:
        # 중단(Ctrl-C·상한·실패 급증) 때 대기 중인 점을 취소하고, 진행 중인 요청만 끝낸다 → 새 요청을 보내지 않는다
        stop.set()
        ex.shutdown(wait=True, cancel_futures=True)
        save()
        print(budget.report(), flush=True)
    if failed_points:
        print("고도를 받지 못한 점 %d개 — 그 점이 있는 엣지는 만들지 않는다: %s" % (len(failed_points), failed_points[:5]))
    return budget


USAGE = """사용법:
  build_road_network.py                      캐시만으로 도로망을 만든다 (네트워크 차단)
  build_road_network.py --check              다시 만든 결과가 커밋된 파일과 같은지만 본다 (네트워크 차단)
  build_road_network.py --fetch-osm [--dry-run]
                                             Overpass 질의 1회 → Data/Roads/santa_monica_downtown_osm.json
  build_road_network.py --fetch-elevation --max-requests N [--dry-run]
                                             빠진 고도 점만 USGS EPQS 에 묻는다 (재시도 포함 N 회 상한, 먼저 예정 수를 출력)
"""


def main():
    argv = sys.argv[1:]
    if "-h" in argv or "--help" in argv:
        print(USAGE)
        return
    dry = "--dry-run" in argv
    if "--fetch-osm" in argv:
        # 앞선 실행에서 이미 쓴 시도가 있으면 남은 횟수만 쓴다: --overpass-attempts N --note "앞선 시도 기록"
        n = int(argv[argv.index("--overpass-attempts") + 1]) if "--overpass-attempts" in argv else OVERPASS_MAX_ATTEMPTS
        notes = [argv[i + 1] for i, a in enumerate(argv) if a == "--note"]
        if not dry:
            _allow_network()
        fetch_osm(dry, min(n, OVERPASS_MAX_ATTEMPTS), notes)
        return
    protected = [LEGACY_OUT, br.RAW, br.ELEV_CACHE]
    before = {p: sha256(p) for p in protected}
    if "--fetch-elevation" in argv:
        if "--max-requests" not in argv:
            sys.exit("--fetch-elevation 에는 --max-requests N 이 필요하다")
        limit = int(argv[argv.index("--max-requests") + 1])
        legacy, net_raw, cache = load_sources()
        net_raw, _ = add_city(net_raw)
        pieces, _, _ = plan_pieces(legacy, net_raw)
        cand, dropped = plan_edges(pieces)
        need = needed_elevation_keys(cand)
        keys = [k for k in need if k not in cache]
        print("그래프에 필요한 고도 점 %d개 중 캐시에 있는 것 %d개, 빠진 것 %d개 (고립 조각 %d개는 묻지 않음)"
              % (len(need), len(need) - len(keys), len(keys), len(dropped)))
        if not dry and keys:
            _allow_network()
        fetch_elevation(keys, limit, dry)
        after = {p: sha256(p) for p in protected}
        if before != after:
            sys.exit("기존 파일이 바뀌었다")
        return
    check = "--check" in argv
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
    print("노드 %d (%s), 엣지 %d, 총 %.1f m, 연결 요소 %d (최대 %d 노드), 방향 고려 강연결 요소 %d (최대 %d), 독립 고리 %d"
          % (s["node_count"], s["node_kinds"], s["edge_count"], s["total_length_m"], s["components_undirected"],
             s["largest_component_nodes"], s["strong_components_directed"], s["largest_strong_component_nodes"],
             s["cycle_rank"]))
    print("교차 노드 겹침 턱 추정 최대 %.3f m, 고도 캐시 누락 %d점, DEM 의심 엣지 %d"
          % (s["max_overlap_step_m_at_junctions"], s["missing_elevation_points"], s["suspect_dem_edges"]))
    if check and not same:
        sys.exit(1)


if __name__ == "__main__":
    main()
