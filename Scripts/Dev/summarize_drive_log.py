#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""주행 기록(drive.csv, WD-019) 요약. 사람이 운전한 뒤 폴더 하나만 돌려주면 무슨 일이 있었는지 한 쪽으로 본다.

  python3 Scripts/Dev/summarize_drive_log.py <drive.csv 또는 그 폴더> [--window 5] [--roads <santa_monica_network.json>] [--network]
      폴더를 주면 그 안의 drive.csv, drive-2.csv … 를 차례로 요약한다 (한 실행에서 월드가 다시 열리면 기록이 나뉜다).
  python3 Scripts/Dev/summarize_drive_log.py --self-test

내는 것: 주행 시간·거리·최고 속도, 프레임 시간(평균·최대·최소, 아주 짧은 프레임 수), 변속 횟수와 짧은 간격의 왕복 변속,
사건 목록, 표시(MARK)마다 앞뒤 N초의 속도·기어·rpm·입력.
다운타운 블록 도로망을 달린 기록이면 (WD-060) 길마다의 시간·거리·속도, 도로로 되돌려진 자리, 과제마다의 시도, 길을 벗어난 시간·멈춘 시간을
더하고 표시마다 길 이름을 붙인다. 길 이름은 기록에 없다 — 위치를 도로망 그래프(Content/WorldData/Roads/santa_monica_network.json, OSM ODbL)에
맞춰 낸다(글자만. 지도로 그리지 않는다). 그래프를 못 찾으면 길 이름이 필요한 것만 빠진다.
길에 막혀 움직이지 못한 것(STUCK, WD-065)은 어느 기록에서나 한 줄씩 적는다 (도로망이면 길 이름과 함께).
도로망 기록인지는 START 사건의 surface= 로, 그것이 없던 때의 기록은 source= 와 drill= 로 안다. 확실하지 않으면 내지 않고 까닭을 적는다 (--network 로 강제).
값을 제안하지 않는다 — 있었던 일만 적는다. 표준 라이브러리만 쓴다. 네트워크 요청 없음.
"""
import argparse
import csv
import io
import json
import math
import os
import re
import sys

COLUMNS = ["kind", "world_s", "real_s", "dt_s", "x_m", "y_m", "z_m", "yaw_deg", "speed_kmh", "gear", "rpm", "throttle",
           "brake", "steer", "handbrake", "wheels_contact", "input", "camera", "event", "text"]
# 이보다 짧은 프레임은 물리가 불안정해질 수 있다고 알려진 구간 (KNOWN_ISSUES KI-11: 극소 dt)
TINY_DT = 0.002
# 이 시간 안에 올렸다 내리면(또는 반대) 왕복 변속으로 센다 (KI-16)
HUNT_SECONDS = 3.0

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ROADS_FILE = os.path.join(ROOT, "Content", "WorldData", "Roads", "santa_monica_network.json")
DRILLS_NAME = "santa_monica_drills.json"   # 그래프와 같은 폴더. 과제 이름에만 쓴다
FREE_DRILL = "network.free"                # AWorldDriveGameMode::NetworkFreeDriveId
# 연습 코스·v1 의 과제 id. 도로망 과제는 이 이름으로 시작할 수 없다 (FRoadDrillFile::IsReservedDrillId)
OTHER_DRILL_PREFIXES = ("track.", "oceanave.")
SHOULDER_M = 1.0        # 주행면의 갓길 (road_surface.P["shoulder_m"])
ROAD_MARGIN_M = 1.0     # 차도+갓길에서 이만큼까지는 "길 위". 지금 주행면의 삼각형 중심이 모두 이 안에 든다 (굴곡·차로 이음에서 최대 1 m 남짓 넓다)
GRID_M = 25.0
STOPPED_KMH = 1.0


def find_logs(path):
    """파일이면 그것 하나, 폴더면 drive.csv, drive-2.csv … 를 번호 순서로."""
    if not os.path.isdir(path):
        return [path]
    found = []
    for name in os.listdir(path):
        if name == "drive.csv":
            found.append((1, name))
        elif name.startswith("drive-") and name.endswith(".csv") and name[6:-4].isdigit():
            found.append((int(name[6:-4]), name))
    return [os.path.join(path, name) for _, name in sorted(found)]


def load(path):
    with io.open(path, encoding="utf-8", newline="") as f:
        rows = list(csv.reader(f))
    if not rows or rows[0] != COLUMNS:
        raise ValueError("주행 기록의 머리줄이 아닙니다: %s" % path)
    samples, events, bad = [], [], 0
    for r in rows[1:]:
        if len(r) != len(COLUMNS):
            bad += 1
            continue
        d = dict(zip(COLUMNS, r))
        try:
            d["world_s"] = float(d["world_s"])
            d["real_s"] = float(d["real_s"])
            if d["kind"] == "S":
                for k in ("dt_s", "x_m", "y_m", "z_m", "yaw_deg", "speed_kmh", "rpm", "throttle", "brake", "steer"):
                    d[k] = float(d[k])
                    if not math.isfinite(d[k]):
                        raise ValueError(k)
                d["gear"] = int(d["gear"])
                d["wheels_contact"] = int(d["wheels_contact"])
                samples.append(d)
            elif d["kind"] == "E":
                events.append(d)
            else:
                bad += 1
        except ValueError:
            bad += 1
    return samples, events, bad


def clock(seconds):
    return "%02d:%04.1f" % (int(seconds // 60), seconds % 60)


# 차를 옮기거나 세우는 사건: 그 뒤의 단 변화(대개 1단으로 강제 복귀)는 주행 중의 변속이 아니다.
BREAK_EVENTS = ("RESET", "RECOVERY", "LAP_VOID", "ROUTE_RESTART", "DRILL", "PAUSE", "START")
# 사건 뒤 이 시간 동안의 단 변화는 세지 않는다: 강제로 넣은 1단이 기록의 기어 값에 나타나기까지 몇 프레임 걸린다
# (목표 단을 바꾸는 것과 현재 단 출력이 갱신되는 것이 따로다).
BREAK_GRACE_SECONDS = 1.0


def gear_shifts(samples, events=()):
    """전진 단 사이의 변속 묶음들. 중립 0 은 변속 중의 순간값이라 건너뛴다. 후진과 차를 옮기는 사건에서는 묶음을 끊는다
    (그 앞뒤를 이어 "변속" 으로 세지 않는다). [[(world_s, from, to), …], …]"""
    breaks = sorted(e["world_s"] for e in events if e["event"] in BREAK_EVENTS)
    runs, run, last, bi, quiet_until = [], [], None, 0, -1.0
    for s in samples:
        while bi < len(breaks) and breaks[bi] <= s["world_s"]:
            quiet_until = breaks[bi] + BREAK_GRACE_SECONDS
            bi += 1
            last = None
            if run:
                runs.append(run)
                run = []
        if s["world_s"] < quiet_until:
            last = None
            continue
        g = s["gear"]
        if g < 0:
            last = None
            if run:
                runs.append(run)
                run = []
            continue
        if g == 0:
            continue
        if last is not None and g != last:
            run.append((s["world_s"], last, g))
        last = g
    if run:
        runs.append(run)
    return runs


def hunting(runs):
    """한 묶음 안에서, 변속한 뒤 HUNT_SECONDS 안에 원래 단으로 되돌아온 횟수 (2→3→2→3 은 2회)."""
    n = 0
    for run in runs:
        for a, b in zip(run, run[1:]):
            if b[0] - a[0] <= HUNT_SECONDS and b[2] == a[1]:
                n += 1
    return n


def window_text(samples, t, before, after):
    w = [s for s in samples if t - before <= s["world_s"] <= t + after]
    if not w:
        return "    (이 구간의 프레임 줄이 없음)"
    pre = [s for s in w if s["world_s"] <= t] or w
    post = [s for s in w if s["world_s"] > t] or w
    # 기록의 처음·끝 가까이에서 누르면 앞뒤 시간이 모자란다 — 실제로 있는 만큼만 말한다.
    got_before = max(0.0, t - w[0]["world_s"])
    got_after = max(0.0, w[-1]["world_s"] - t)
    sp = [s["speed_kmh"] for s in w]
    gears = []
    for s in w:
        if s["gear"] != 0 and (not gears or gears[-1] != s["gear"]):
            gears.append(s["gear"])
    air = sum(1 for s in w if s["wheels_contact"] < 4)
    lines = [
        "    속도 km/h: %.1f초 전 %.0f → 표시 때 %.0f → %.1f초 뒤 %.0f (구간 최저 %.0f, 최고 %.0f)"
        % (got_before, pre[0]["speed_kmh"], pre[-1]["speed_kmh"], got_after, post[-1]["speed_kmh"], min(sp), max(sp)),
        "    기어 %s, rpm %.0f~%.0f" % ("→".join(str(g) for g in gears) or "-", min(s["rpm"] for s in w), max(s["rpm"] for s in w)),
        "    입력 평균: 액셀 %.2f, 브레이크 %.2f, 조향 %+.2f (최대 |조향| %.2f)%s"
        % (sum(s["throttle"] for s in w) / len(w), sum(s["brake"] for s in w) / len(w), sum(s["steer"] for s in w) / len(w),
           max(abs(s["steer"]) for s in w), ", 핸드브레이크 사용" if any(s["handbrake"] == "1" for s in w) else ""),
        "    위치 (%.0f, %.0f) m, 바퀴가 뜬 프레임 %d/%d" % (pre[-1]["x_m"], pre[-1]["y_m"], air, len(w)),
    ]
    return "\n".join(lines)


# ── 길 이름 (WD-060) ────────────────────────────────────────────────────────────────
def short_road_name(name):
    """게임 화면과 같은 짧은 이름 (RoadGuideText::ShortRoadName)."""
    name = (name or "").strip()
    if not name:
        return "이름 없는 길"
    for full, short in ((" Boulevard", " Blvd"), (" Avenue", " Ave"), (" Street", " St"), (" Drive", " Dr"), (" Terrace", " Ter"),
                        (" Place", " Pl"), (" Road", " Rd"), (" Court", " Ct"), (" Highway", " Hwy")):
        if name.endswith(full):
            return name[:-len(full)] + short
    return name


def make_projection(origin_llh):
    """(경도, 위도, 타원체고) → 기록의 (x_m, y_m). 원점 접평면의 ENU 에서 X = 동, Y = -북 (docs/ROAD_NETWORK_PLAN.md 8.2).
    도로망 주행면은 월드 원점에 놓이므로(AWorldDriveGameMode::StartCesiumWorld) 더할 값이 없다."""
    a, f = 6378137.0, 1.0 / 298.257223563
    e2 = f * (2.0 - f)

    def ecef(lon, lat, h):
        lam, phi = math.radians(lon), math.radians(lat)
        n = a / math.sqrt(1.0 - e2 * math.sin(phi) ** 2)
        return (n + h) * math.cos(phi) * math.cos(lam), (n + h) * math.cos(phi) * math.sin(lam), (n * (1.0 - e2) + h) * math.sin(phi)
    ox, oy, oz = ecef(*origin_llh)
    lam0, phi0 = math.radians(origin_llh[0]), math.radians(origin_llh[1])
    sl, cl, sp, cp = math.sin(lam0), math.cos(lam0), math.sin(phi0), math.cos(phi0)

    def project(lon, lat, h):
        x, y, z = ecef(lon, lat, h)
        dx, dy, dz = x - ox, y - oy, z - oz
        return -sl * dx + cl * dy, -(-sp * cl * dx - sp * sl * dy + cp * dz)
    return project


# 지오레퍼런스 원점 (Source/WorldDriveWorld/Private/GeoOrigin.cpp, Scripts/Data/road_surface.py 의 ORIGIN_LLH 와 같은 값)
to_local = make_projection((-118.495715430707, 34.012023653627, -16.4))


class Roads:
    """도로망 그래프에서 위치 → 길 이름. 좌표는 기록과 같은 m (X 동, Y 남)."""

    def __init__(self, graph):
        if graph.get("format") != "worlddrive-road-network-v2":
            raise ValueError("도로망 그래프의 형식이 아닙니다")
        nodes = {n["id"]: n for n in graph["nodes"]}
        self.segments, self.grid, self.crossings = [], {}, {}
        names_at = {}
        for e in graph["edges"]:
            if e["max_grade"] > 0.2:   # 주행면을 만들지 않은 길 (road_surface.P["exclude_max_grade"])
                continue
            name = short_road_name(e["name"])
            half = e["width_m"] * 0.5 + SHOULDER_M
            pts = [to_local(p[0], p[1], p[3]) for p in e["points"]]
            for end in ("from", "to"):
                if e["name"].strip():
                    names_at.setdefault(e[end], set()).add(name)
            for i, (a, b) in enumerate(zip(pts, pts[1:])):
                if a == b:
                    continue
                # 길이 거기서 끝나면(이어지는 길 없음) 그 너머는 길 밖이다
                open_a = i == 0 and nodes[e["from"]]["degree"] == 1
                open_b = i == len(pts) - 2 and nodes[e["to"]]["degree"] == 1
                k = len(self.segments)
                self.segments.append((a[0], a[1], b[0], b[1], half, name, open_a, open_b))
                r = half + ROAD_MARGIN_M
                for gx in range(int((min(a[0], b[0]) - r) // GRID_M), int((max(a[0], b[0]) + r) // GRID_M) + 1):
                    for gy in range(int((min(a[1], b[1]) - r) // GRID_M), int((max(a[1], b[1]) + r) // GRID_M) + 1):
                        self.grid.setdefault((gx, gy), []).append(k)
        for node, names in names_at.items():
            n = nodes[node]
            at = to_local(n["lon"], n["lat"], n["ellipsoid_height_m"])
            for name in names:
                if len(names) > 1:
                    self.crossings.setdefault(name, []).append((at, "·".join(sorted(names - {name}))))
        if not self.segments:
            raise ValueError("도로망 그래프에 길이 없습니다")

    @staticmethod
    def _gap(seg, x, y):
        """(길 가장자리에서 밖으로 나간 거리 m — 안쪽이면 음수, 중심선 방향)."""
        ax, ay, bx, by, half, _, open_a, open_b = seg
        dx, dy = bx - ax, by - ay
        length = math.hypot(dx, dy)
        along = ((x - ax) * dx + (y - ay) * dy) / length
        beyond = max(-along if open_a else 0.0, along - length if open_b else 0.0)
        c = max(0.0, min(length, along)) / length
        d = math.hypot(x - ax - c * dx, y - ay - c * dy)
        return max(d - half, beyond), (dx / length, dy / length)

    def locate(self, x, y, yaw_deg, previous=None):
        """길 이름. 없으면 None. 교차로에서는 지금까지 달리던 길(previous)의 폭을 벗어날 때까지 그 이름을 지킨다."""
        near = []
        hx, hy = math.cos(math.radians(yaw_deg)), math.sin(math.radians(yaw_deg))
        for k in self.grid.get((int(x // GRID_M), int(y // GRID_M)), ()):
            gap, (dx, dy) = self._gap(self.segments[k], x, y)
            if gap <= ROAD_MARGIN_M:
                near.append((gap, abs(hx * dy - hy * dx) + 0.5 * (1.0 + gap / self.segments[k][4]), self.segments[k][5]))
        near = [n for n in near if n[0] <= 0.0] or near
        if any(n[2] == previous for n in near):
            return previous
        return min(near, key=lambda n: n[1])[2] if near else None

    def describe(self, x, y, yaw_deg=0.0, name=None):
        """"Wilshire Blvd, 4th St 교차로에서 35 m". 길 밖이면 가장 가까운 길과 벗어난 거리도."""
        name = name or self.locate(x, y, yaw_deg)
        outside = 0.0
        if name is None:
            outside, name = min((self._gap(s, x, y)[0], s[5]) for s in self.segments)
        cross = [(math.hypot(x - at[0], y - at[1]), other) for at, other in self.crossings.get(name, ())]
        text = name
        if cross:
            d, other = min(cross)
            text += ", %s 교차로에서 %.0f m" % (other, d)
        return text + (" (길 가장자리에서 %.0f m 밖)" % outside if outside > ROAD_MARGIN_M else "")


def load_roads(path):
    """그래프를 읽는다. 못 읽으면 None (길 이름이 필요한 절만 빠진다)."""
    try:
        with io.open(path, encoding="utf-8") as f:
            return Roads(json.load(f))
    except (OSError, ValueError, KeyError, TypeError, AttributeError, IndexError):
        return None


def load_drill_names(roads_path):
    names = {FREE_DRILL: "자유 주행"}
    try:
        with io.open(os.path.join(os.path.dirname(roads_path), DRILLS_NAME), encoding="utf-8") as f:
            names.update((d["id"], d["name"]) for d in json.load(f)["drills"])
    except (OSError, ValueError, KeyError, TypeError):
        pass
    return names


def start_fields(events):
    """START 사건의 이름=값 들. (빌드 표시에는 빈칸이 들어갈 수 있다 — 이름=값 이 아닌 낱말은 버린다.)"""
    for e in events:
        if e["event"] == "START":
            return dict(w.split("=", 1) for w in e["text"].split() if "=" in w)
    return {}


def network_drive(events):
    """(도로망 기록인가, 확실하지 않을 때의 까닭). surface= 가 있으면 그것으로 (WD-065). 없으면: 도로망과 v1 은 둘 다 source=real_map 이라 과제 id 로 가른다."""
    start = start_fields(events)
    if "surface" in start:
        if start["surface"] == "none" and start.get("source") == "real_map":
            return False, "실제 지도인데 주행면이 없었다고 적혀 있습니다 (surface=none — 주행면을 만들지 못했거나 기록이 먼저 시작됨)"
        return start["surface"] == "network", ""
    source, drill = start.get("source"), start.get("drill")
    if source == "real_map":
        if drill and drill != "none":
            return not drill.startswith(OTHER_DRILL_PREFIXES), ""
        return False, "실제 지도 기록이지만 과제 표시가 없어 다운타운 블록인지 예전 한 길(v1)인지 알 수 없습니다. 다운타운 블록이 맞으면 --network 를 붙이십시오"
    if source is None and start:
        return False, "예전 형식의 기록이라 어느 지도를 달렸는지 표시가 없습니다"
    return False, ""


# 차를 다른 자리로 옮기는 사건: 그 앞뒤의 길 이름을 잇지 않는다
MOVE_EVENTS = ("RECOVERY", "RESET", "DRILL", "ROUTE_RESTART")


def match_roads(samples, events, roads):
    """프레임마다의 길 이름 (길 밖이면 None)."""
    moves = sorted(e["world_s"] for e in events if e["event"] in MOVE_EVENTS)
    out, previous, mi = [], None, 0
    for s in samples:
        while mi < len(moves) and moves[mi] <= s["world_s"]:
            previous, mi = None, mi + 1
        previous = roads.locate(s["x_m"], s["y_m"], s["yaw_deg"], previous)
        out.append(previous)
    return out


def duration(seconds):
    seconds = int(round(seconds))
    return "%d분 %02d초" % (seconds // 60, seconds % 60) if seconds >= 60 else "%d초" % seconds


def distance(m):
    return "%.1f km" % (m / 1000.0) if m >= 1000.0 else "%.0f m" % m


def travelled(s):
    return abs(s["speed_kmh"]) / 3.6 * s["dt_s"]


def road_text(samples, streets):
    """길마다 한 줄 + 지나간 순서."""
    stats, visits = {}, []
    for s, name in zip(samples, streets):
        name = name or "길 밖"
        st = stats.setdefault(name, [0.0, 0.0, 0.0])
        st[0] += s["dt_s"]
        st[1] += travelled(s)
        st[2] = max(st[2], abs(s["speed_kmh"]))
        if not visits or visits[-1][0] != name:
            visits.append([name, 0.0])
        visits[-1][1] += s["dt_s"]
    out = ["", "달린 길"]
    for name, (t, d, top) in sorted(stats.items(), key=lambda kv: (kv[0] == "길 밖", -kv[1][0])):
        out.append("  %s: %s, %s, 평균 %.0f km/h, 최고 %.0f km/h" % (name, duration(t), distance(d), d / t * 3.6 if t > 0 else 0.0, top))
    order = []
    for name, t in visits:   # 교차로 모퉁이를 스친 1초 미만은 뺀다
        if t >= 1.0 and name != "길 밖" and (not order or order[-1] != name):
            order.append(name)
    if len(order) > 1:
        out.append("  지나간 순서: " + " → ".join(order[:20]) + (" → … (모두 %d번 바뀜)" % (len(order) - 1) if len(order) > 20 else ""))
    off = [t for name, t in visits if name == "길 밖"]
    out.append("  길을 벗어나 있던 시간: " + ("%.1f초 (%d번)" % (sum(off), len(off)) if off else "없음"))
    return out


def stopped_text(samples):
    total = before = 0.0
    moved = False
    for s in samples:
        if abs(s["speed_kmh"]) >= STOPPED_KMH:
            moved = True
            continue
        total += s["dt_s"]
        before += 0.0 if moved else s["dt_s"]
    return "  멈춰 있던 시간: %s%s — 일시정지는 세지 않음" % (duration(total), " (그중 처음 출발하기 전 %s)" % duration(before) if before >= 0.5 else "")


def place_text(s, roads, name=None):
    at = "[x %.0f, y %.0f]" % (s["x_m"], s["y_m"])
    return "%s %s" % (roads.describe(s["x_m"], s["y_m"], s["yaw_deg"], name), at) if roads else at


def recovery_text(samples, events, roads):
    """도로로 되돌려진 자리. 같은 프레임의 RESET·RECOVERY 는 한 번이다 (R 을 누르면 RESET 뒤에 RECOVERY 가 남는다)."""
    spots = []
    for e in events:
        if e["event"] == "RESET":
            spots.append([e["world_s"], True, False])
        elif e["event"] == "RECOVERY":
            if spots and spots[-1][1] and not spots[-1][2] and abs(e["world_s"] - spots[-1][0]) < 0.05:
                spots[-1][2] = True
            else:
                spots.append([e["world_s"], False, True])
    out = ["", "차가 도로로 되돌려진 자리: " + ("%d번" % len(spots) if spots else "없음")]
    for i, (t, pressed, moved) in enumerate(spots):
        # 사건과 같은 프레임의 줄은 이미 옮겨진 뒤다 — 그 앞의 줄이 되돌려지기 직전이다
        before = [s for s in samples if s["world_s"] < t - 1e-6]
        after = next((s for s in samples if s["world_s"] >= t + 0.5), None)
        what = ("R 을 누름" if moved else "R 을 눌렀지만 되돌린 기록이 없음") if pressed else "저절로 되돌려짐"
        line = "  %d) %s  %s" % (i + 1, clock(max(0.0, t - samples[0]["world_s"])), what)
        if before:
            line += " — %s, 직전 속도 %.0f km/h" % (place_text(before[-1], roads), before[-1]["speed_kmh"])
        if moved and after and roads:
            name = roads.locate(after["x_m"], after["y_m"], after["yaw_deg"])
            line += " → %s에 놓임" % (name + " " if name else "길 밖")
        out.append(line)
    return out


def stuck_text(samples, events, roads):
    """페달을 밟은 채 움직이지 못한 자리 (STUCK, WD-065). 없으면 빈 목록."""
    spots = [e for e in events if e["event"] == "STUCK"]
    if not spots:
        return []
    out = ["", "막혀서 움직이지 못한 자리: %d번 (페달을 밟은 채 몇 초 동안 서 있었다 — 화면에 안내가 떴다)" % len(spots)]
    for i, e in enumerate(spots):
        f = dict(w.split("=", 1) for w in e["text"].split() if "=" in w)
        facts = []
        if "wheels" in f:
            facts.append("바퀴 %s개 접지" % f["wheels"])
        if "gear" in f:
            facts.append("기어 %s" % f["gear"])
        if "above_m" in f:
            facts.append("차 원점이 노면 위 %s m" % f["above_m"])
        if "pitch" in f and "roll" in f:
            facts.append("앞뒤 기울기 %s° · 옆 기울기 %s°" % (f["pitch"], f["roll"]))
        if "touch" in f:
            facts.append("차에 닿아 있던 것 " + ("주행면 말고는 없음" if f["touch"] == "none" else f["touch"].replace("|", ", ")))
        before = [s for s in samples if s["world_s"] <= e["world_s"]] or samples
        out.append("  %d) %s  %s%s" % (i + 1, clock(max(0.0, e["world_s"] - samples[0]["world_s"])), place_text(before[-1], roads), " — " + ", ".join(facts) if facts else ""))
    return out


# ARRIVED 의 excluded= (FDriveRouteRecordBook::ExclusionTag, WD-062). missed 는 개수와 함께 따로 적는다
EXCLUDED_TEXT = {"rolling": "달리며 시작한 바퀴 (기록 안 함)", "start": "출발선 밖에서 시계가 시작됨 (기록 안 함)", "moved": "차가 앞쪽으로 옮겨짐 (기록 안 함)",
                 "offroad": "도로 밖으로 달림 (기록 안 함)"}


def drill_text(samples, events, names):
    """과제마다: 보낸 시간·거리와 시도 하나에 한 줄 (출발 → 도착 / 무효 / 그만둠)."""
    t0, drill = samples[0]["world_s"], start_fields(events).get("drill", "none")
    spans, attempts, current, missed = [(-1e9, drill)], {}, None, 0

    def close(how):
        nonlocal current
        if current is not None:
            current[2] = how
        current = None
    for e in events:
        kind, fields = e["event"], dict(w.split("=", 1) for w in e["text"].split() if "=" in w)
        at = clock(max(0.0, e["world_s"] - t0))
        if kind == "DRILL":
            close("%s 다른 과제로 바꿈" % at)
            drill = e["text"].strip()
            spans.append((e["world_s"], drill))
        elif kind == "ROUTE_RESTART":
            close("%s 다시 시작함" % at)
        elif kind == "END":
            close("%s 달리는 중에 기록이 끝남" % at)
        elif kind == "LAP_START":
            close("%s 새 바퀴 시작" % at)
            current = [at, "연습 바퀴 (달리며 시작 — 기록 안 함)" if fields.get("rolling") == "1" else "정지 출발", "결과 기록 없음"]
            attempts.setdefault(drill, []).append(current)
            missed = 0
        elif kind == "RUN_START":   # 열린 과제 (WD-062): 바퀴가 아니라 출발에서 도착까지. 복귀해도 이어진다
            close("%s 다시 출발" % at)
            current = [at, "정지 출발" if float(fields.get("clock_start_m", 0) or 0) <= 3.0 else "출발선 밖에서 시작 (기록 안 함)", "결과 기록 없음"]
            attempts.setdefault(drill, []).append(current)
            missed = 0
        elif kind == "CHECKPOINT_MISSED":
            missed = int(fields.get("missed", missed + 1))
        elif kind in ("LAP_VOID", "ARRIVED"):
            if kind == "LAP_VOID":
                how = "%s 무효 (체크포인트 %s 통과 뒤, 차가 도로로 되돌려짐)" % (at, fields.get("passed", "?"))
            else:
                try:
                    how = "%s 도착 — %s초 (평균 %s km/h)" % (at, "%d분 %04.1f" % divmod(float(fields["seconds"]), 60.0), fields.get("avg_kmh", "?"))
                except (KeyError, ValueError):
                    how = "%s 도착 — 시간 기록 없음" % at
                why = EXCLUDED_TEXT.get(fields.get("excluded", ""), "기록에서 빠짐: %s" % fields["excluded"] if "excluded" in fields else "")
                if fields.get("excluded") == "missed" or (missed and "excluded" not in fields):   # 뒤쪽은 excluded= 가 없던 때의 기록
                    why = "체크포인트 %s를 지나지 않음 (기록 안 함)" % ("%d개" % missed if missed else "일부")
                if fields.get("excluded") in ("missed", "moved", "offroad"):   # 전체 길이로 낸 평균이라 부풀려진다
                    how = re.sub(r" \(평균 [^)]*\)", "", how)
                if why:
                    how += ", " + why
            if current is None:   # LAP_START 가 없던 때의 기록 (WD-058 이전)
                current = ["?", "출발 기록 없음", ""]
                attempts.setdefault(drill, []).append(current)
            close(how)
    used, si = {}, 0
    for s in samples:
        while si + 1 < len(spans) and spans[si + 1][0] <= s["world_s"]:
            si += 1
        u = used.setdefault(spans[si][1], [0.0, 0.0])
        u[0] += s["dt_s"]
        u[1] += travelled(s)
    out = ["", "과제"]
    for d, (t, m) in used.items():
        out.append("  %s: %s, %s%s" % (names.get(d, "과제 표시 없음" if d == "none" else d), duration(t), distance(m),
                                      "" if d in (FREE_DRILL, "none") or d in attempts else " — 출발하지 않음"))
        out += ["    %s 출발, %s → %s" % tuple(a) for a in attempts.get(d, ())]
    return out


def network_text(samples, events, roads, names):
    """도로망 기록의 절 (문자열). roads 가 None 이면 길별 절만 뺀다."""
    if roads:
        out = road_text(samples, match_roads(samples, events, roads))
    else:
        out = ["", "달린 길: 길 이름 자료(santa_monica_network.json)를 찾지 못해 건너뜁니다"]
    out.append(stopped_text(samples))
    out += stuck_text(samples, events, roads)
    out += recovery_text(samples, events, roads)
    out += drill_text(samples, events, names)
    if roads:
        out.append("")
        out.append("(길 이름: © OpenStreetMap contributors, ODbL. 기록된 위치를 도로망에 맞춰 낸 것입니다)")
    return "\n".join(out)


def mark_road_text(samples, events, t, before, after, roads):
    """표시 구간의 길과, 그 사이에 있었던 되돌려짐."""
    lines = []
    w = [s for s in samples if t - before <= s["world_s"] <= t + after]
    if roads and w:
        order = []
        for name in match_roads(w, events, roads):
            name = name or "길 밖"
            if not order or order[-1] != name:
                order.append(name)
        at = [s for s in w if s["world_s"] <= t] or w
        lines.append("    자리: %s" % place_text(at[-1], roads))
        if len(order) > 1:
            lines.append("    이 구간에 지난 길: %s" % " → ".join(order))
    for e in events:
        if e["event"] == "RECOVERY" and t - before <= e["world_s"] <= t + after:
            lines.append("    표시 %.1f초 %s 차가 도로로 되돌려졌습니다" % (abs(e["world_s"] - t), "앞에" if e["world_s"] <= t else "뒤에"))
    return "\n".join(lines)


def lap_text(events):
    """한 바퀴 과제의 사건(LAP_START·LAP_VOID, WD-058) — 과제마다 한 줄. 없으면 빈 문자열 (예전 기록 — ARRIVED 만으로는 어느 과제인지 알 수 없다).
    과제는 START 의 drill= 과 그 뒤의 DRILL 사건으로 안다 (WD-059). 모르면 이름 없이 적는다."""
    drill, laps = "", {}   # 과제 → [시작, 그중 연습 바퀴, 무효] (처음 나온 순서)
    for e in events:
        if e["event"] == "START":
            named = [w[len("drill="):] for w in e["text"].split() if w.startswith("drill=")]
            drill = named[0] if named and named[0] != "none" else ""
        elif e["event"] == "DRILL":
            drill = e["text"].strip()
        elif e["event"] == "LAP_START":
            count = laps.setdefault(drill, [0, 0, 0])
            count[0] += 1
            count[1] += 1 if "rolling=1" in e["text"].split() else 0
        elif e["event"] == "LAP_VOID":
            laps.setdefault(drill, [0, 0, 0])[2] += 1
    return "\n".join("  한 바퀴%s: 시작 %d회 (정지 출발 %d, 달리며 시작한 연습 바퀴 %d — 기록 안 함), 무효 %d회"
                     % (" " + name if name else "", starts, starts - rolling, rolling, voids) for name, (starts, rolling, voids) in laps.items())


def summarize(samples, events, bad, window, roads_path=ROADS_FILE, force_network=False):
    out = []
    if not samples:
        return "프레임 줄이 없습니다 (기록이 시작되자마자 끝났습니다)."
    world = samples[-1]["world_s"] - samples[0]["world_s"]
    real = samples[-1]["real_s"] - samples[0]["real_s"]
    dist = sum(abs(s["speed_kmh"]) / 3.6 * s["dt_s"] for s in samples)
    dts = [s["dt_s"] for s in samples if s["dt_s"] > 0]
    # 일시정지 시간은 PAUSE·RESUME 사건의 실제 시각으로 센다 (월드 시간과 실제 시간의 차이에는 프레임 지연 등 다른 것도 섞인다).
    # 전체 지도를 연 것은 PAUSE 의 text 가 map 이다 (WD-077. 그 전의 기록에는 지도가 없다).
    paused, pause_at, on_map, map_opens, map_s = 0.0, None, False, 0, 0.0
    for e in events:
        if e["event"] == "PAUSE":
            pause_at = e["real_s"]
            on_map = e["text"].strip() == "map"
            map_opens += on_map
        elif e["event"] in ("RESUME", "END") and pause_at is not None:
            paused += e["real_s"] - pause_at  # 멈춘 채 끝냈으면 END 에서 닫는다
            map_s += e["real_s"] - pause_at if on_map else 0.0
            pause_at = None
    start = [e for e in events if e["event"] == "START"]
    end = [e for e in events if e["event"] == "END"]
    if start and end:
        real = end[-1]["real_s"] - start[0]["real_s"]  # 멈춘 동안에는 프레임 줄이 없으므로 사건 시각으로 잰다
    out.append("주행 기록 요약%s" % (" — " + start[0]["text"] if start else ""))
    out.append("  시간: 주행(월드) %s, 실제 %s, 그중 일시정지 %s%s, 프레임 %d줄%s"
               % (clock(world), clock(real), clock(paused), " (전체 지도 %d회 %s)" % (map_opens, clock(map_s)) if map_opens else "", len(samples), ", 읽지 못한 줄 %d" % bad if bad else ""))
    speeds = [s["speed_kmh"] for s in samples]
    out.append("  거리 약 %.0f m, 최고 속도 %.0f km/h%s, 평균 %.0f km/h"
               % (dist, max(speeds), " (후진 최고 %.0f km/h)" % -min(speeds) if min(speeds) < -1.0 else "",
                  dist / world * 3.6 if world > 0 else 0.0))
    if dts:
        avg = sum(dts) / len(dts)
        tiny = sum(1 for d in dts if d < TINY_DT)
        slow = sum(1 for d in dts if d > 1.0 / 20.0)
        out.append("  프레임 시간: 평균 %.1f ms (약 %.0f fps), 최대 %.1f ms, 최소 %.2f ms — 20 fps 아래 %d프레임, %.0f ms 미만 %d프레임"
                   % (avg * 1000, 1.0 / avg, max(dts) * 1000, min(dts) * 1000, slow, TINY_DT * 1000, tiny))
    runs = gear_shifts(samples, events)
    out.append("  변속 %d회 (그중 %.0f초 안에 되돌아온 왕복 %d회 — 리셋·복귀·후진 앞뒤는 세지 않음)"
               % (sum(len(r) for r in runs), HUNT_SECONDS, hunting(runs)))
    counts = {}
    for e in events:
        counts[e["event"]] = counts.get(e["event"], 0) + 1
    out.append("  사건: " + (", ".join("%s %d" % (k, counts[k]) for k in sorted(counts)) or "없음"))
    network, unsure = (True, "") if force_network else network_drive(events)
    roads = load_roads(roads_path) if network else None
    if lap_text(events) and not network:   # 도로망 기록은 아래 "과제" 에 시도마다 적는다
        out.append(lap_text(events))
    if "END" not in counts:
        out.append("  ※ END 사건이 없습니다 — 게임이 정상 종료되지 않았을 수 있습니다(강제 종료·충돌).")
    if network:
        out.append(network_text(samples, events, roads, load_drill_names(roads_path)))
    elif unsure:
        out.append("  (길별 요약은 내지 않습니다: %s)" % unsure)
    if not network:
        out += stuck_text(samples, events, None)
    notable = [e for e in events if e["event"] not in ("START", "END", "MARK")]
    if notable:
        out.append("")
        out.append("사건 순서")
        for e in notable:
            out.append("  %s  %s %s" % (clock(e["world_s"] - samples[0]["world_s"]), e["event"], e["text"]))
    marks = [e for e in events if e["event"] == "MARK"]
    out.append("")
    out.append("표시 %d개 (앞 %.0f초 ~ 뒤 %.0f초)" % (len(marks), window, window))
    for e in marks:
        out.append("  %s  %s" % (clock(e["world_s"] - samples[0]["world_s"]), e["text"]))
        where = mark_road_text(samples, events, e["world_s"], window, window, roads) if network else ""
        if where:
            out.append(where)
        out.append(window_text(samples, e["world_s"], window, window))
    return "\n".join(out)


def fake_network_drive(graph, drills, open_run=False):
    """합성 기록 (사람이 달린 것이 아니다): 정의 파일의 한 바퀴 A 를 가운데 선의 오른쪽 3 m 로 36 km/h 에 돈다 — 표시 하나, 완주.
    이어 무효가 되는 바퀴(길 밖으로 떨어져 복귀), 연습 바퀴 도중의 과제 B 전환, B 에서 멈춤, R.
    open_run: 열린 과제(WD-062)를 두 번 — 도중에 복귀하고도 이어서 도착, 체크포인트 하나를 놓치고 도착."""
    edges = {e["id"]: e for e in graph["edges"]}

    def path(drill):
        node, pts = drill["start_node"], []
        for eid in drill["edges"]:
            e = edges[eid]
            line = [to_local(p[0], p[1], p[3]) for p in e["points"]]
            if e["from"] != node:
                line.reverse()
            node = e["to"] if e["from"] == node else e["from"]
            pts += line[1:] if pts else line
        return pts

    def walk(pts, step, limit=1e9):
        done = 0.0
        for a, b in zip(pts, pts[1:]):
            length = math.hypot(b[0] - a[0], b[1] - a[1])
            ux, uy = ((b[0] - a[0]) / length, (b[1] - a[1]) / length) if length else (1.0, 0.0)
            for i in range(int(length // step)):
                if done >= limit:
                    return
                done += step
                # X 동, Y 남에서 진행 방향의 오른쪽은 (-uy, ux)
                yield a[0] + ux * step * i - uy * 3.0, a[1] + uy * step * i + ux * 3.0, math.degrees(math.atan2(uy, ux))
    samples, events, clock_s = [], [], [0.0]

    def put(x, y, yaw, speed):
        t = clock_s[0]
        samples.append({"kind": "S", "world_s": t, "real_s": t, "dt_s": 0.1, "x_m": x, "y_m": y, "z_m": 0.0, "yaw_deg": yaw, "speed_kmh": speed, "gear": 2,
                        "rpm": 2000.0, "throttle": 0.3, "brake": 0.0, "steer": 0.0, "handbrake": "0", "wheels_contact": 4, "input": "Keyboard",
                        "camera": "chase", "event": "", "text": ""})
        clock_s[0] += 0.1

    def event(name, text=""):   # 사건은 그 프레임의 줄보다 먼저, 같은 시각으로 남는다
        events.append({"kind": "E", "world_s": clock_s[0], "real_s": clock_s[0], "event": name, "text": text})
    if open_run:
        run = path(drills["drills"][2])
        event("START", "map=TestTrack source=real_map build=abc123 win64 2026-12-24 drill=ocean.northbound")
        for attempt in range(2):
            event("RUN_START", "clock_start_m=0.02")
            for i, p in enumerate(walk(run, 1.0)):
                if i == 900:
                    event(*(("RECOVERY", "count=1") if attempt == 0 else ("CHECKPOINT_MISSED", "missed=1 passed=5/17")))
                put(*p, 36.0)
            event("ARRIVED", "seconds=275.0 avg_kmh=36" + (" excluded=missed" if attempt else ""))
            event("ROUTE_RESTART")
        event("RUN_START", "clock_start_m=0.02")
        event("DRILL", "network.free")
        put(*p, 0.0)
        event("END", "samples=%d" % len(samples))
        return samples, events
    loop_a, loop_b = (path(d) for d in drills["drills"][:2])
    event("START", "map=TestTrack source=real_map build=abc123 win64 2026-12-24 drill=downtown.loop.a")
    first = next(walk(loop_a, 1.0))
    for _ in range(50):
        put(*first, 0.0)
    event("LAP_START", "rolling=0 clock_start_m=0.01")
    for i, p in enumerate(walk(loop_a, 1.0)):
        if i == 700:
            event("MARK", "#1 speed=36 gear=2")
        put(*p, 36.0)
    event("ARRIVED", "seconds=148.4 avg_kmh=36")
    event("ROUTE_RESTART")
    for _ in range(20):
        put(*first, 0.0)
    event("LAP_START", "rolling=0 clock_start_m=0.01")
    for p in walk(loop_a, 1.0, 100):
        put(*p, 36.0)
    x, y, yaw = p
    for i in range(30):   # 길의 오른쪽으로 벗어난다
        put(x - math.sin(math.radians(yaw)) * i, y + math.cos(math.radians(yaw)) * i, yaw, 25.0)
    event("RECOVERY", "count=1")
    event("LAP_VOID", "passed=0/9 to_start_m=1384")
    for _ in range(10):
        put(x, y, yaw, 0.0)
    event("LAP_START", "rolling=1 clock_start_m=0.40")
    for p in walk(loop_a, 1.0, 50):
        put(*p, 36.0)
    event("DRILL", "downtown.loop.b")
    for p in walk(loop_b, 1.0, 150):
        put(*p, 36.0)
    for _ in range(40):
        put(*p, 0.0)
    event("RESET")
    event("RECOVERY", "count=2")
    for _ in range(10):
        put(*p, 0.0)
    event("END", "samples=%d" % len(samples))
    return samples, events


def network_self_test(check):
    def read(name):
        with io.open(os.path.join(os.path.dirname(ROADS_FILE), name), encoding="utf-8") as f:
            return json.load(f)
    graph, surface = read(os.path.basename(ROADS_FILE)), read("santa_monica_surface.json")
    roads = load_roads(ROADS_FILE)
    check("도로망 그래프를 읽는다", roads is not None)
    # 게임이 쓰는 주행면과 대조: 모든 삼각형의 중심이 "길 위" 이고, 띠의 이름이 그 엣지의 이름이다 (좌표 변환·부호·여유가 틀리면 어긋난다)
    v, tri = surface["vertices_mm"], surface["triangles"]
    names = {e["id"]: short_road_name(e["name"]) for e in graph["edges"]}
    outside = wrong = strips = 0
    for r in surface["regions"]:
        for k in range(r["tri_first"], r["tri_first"] + r["tri_count"]):
            ids = tri[3 * k:3 * k + 3]
            x, y = sum(v[3 * i] for i in ids) / 3000.0, -sum(v[3 * i + 1] for i in ids) / 3000.0
            yaw = 0.0
            if "edge" in r:
                a, b = r["right"][0], r["right"][-1]
                yaw = math.degrees(math.atan2(-(v[3 * b + 1] - v[3 * a + 1]), v[3 * b] - v[3 * a]))
            name = roads.locate(x, y, yaw)
            outside += name is None
            if "edge" in r:
                strips += 1
                wrong += name != names[r["edge"]]
    check("주행면의 모든 삼각형이 길 위 (밖 %d)" % outside, outside == 0)
    check("띠의 길 이름이 엣지와 같다 (%d개 중 다름 %d)" % (strips, wrong), strips > 1000 and wrong <= strips * 0.01)
    check("멀리 있으면 길 밖", roads.locate(-3000.0, 3000.0, 0.0) is None)
    check("길 이름 줄임", [short_road_name(n) for n in ("Wilshire Boulevard", "4th Street", "Broadway", " ")] == ["Wilshire Blvd", "4th St", "Broadway", "이름 없는 길"])

    samples, events = fake_network_drive(graph, read(DRILLS_NAME))
    text = summarize(samples, events, 0, 5.0)
    lap = [s for s in samples if 5.0 <= s["world_s"] < 150.0]
    order = []
    for name in match_roads(lap, [], roads):
        if not order or order[-1] != name:
            order.append(name)
    check("한 바퀴 A 의 길 순서가 깜박이지 않는다: %s" % order, order == ["Ocean Ave", "Wilshire Blvd", "2nd St", "Broadway", "Ocean Ave"])
    check("길마다 한 줄", all("  %s: " % n in text for n in ("Ocean Ave", "Wilshire Blvd", "2nd St", "Broadway")))
    check("길을 벗어난 시간", "길을 벗어나 있던 시간: " in text and "(1번)" in text)
    check("멈춘 시간과 출발 전", "그중 처음 출발하기 전 5초" in text)
    back = text.split("되돌려진 자리: 2번")[1].split("\n과제")[0]
    check("저절로 복귀와 R 을 가른다", back.count("저절로 되돌려짐 — ") == 1 and back.count("R 을 누름 — ") == 1 and "m 밖)" in back)
    check("복귀 직전 속도·교차 길·놓인 길", "직전 속도 25 km/h" in back and "교차로에서" in back and "→ Ocean Ave 에 놓임" in back)
    task = text.split("\n과제\n")[1]
    check("A 의 시도 셋", "정지 출발 → " in task and "도착 — 2분 28.4초 (평균 36 km/h)" in task and "무효 (체크포인트 0/9" in task
          and "연습 바퀴 (달리며 시작 — 기록 안 함) → " in task and "다른 과제로 바꿈" in task)
    check("B 는 출발한 바퀴 없음", "다운타운 한 바퀴 B: " in task and "출발하지 않음" in task)
    check("표시의 길 이름", "    자리: " in text.split("표시 1개")[1])
    check("예전 한 바퀴 줄과 겹치지 않는다", "한 바퀴 downtown.loop.a: 시작" not in text)
    check("길 이름의 출처", "OpenStreetMap" in text)

    open_samples, open_events = fake_network_drive(graph, read(DRILLS_NAME), open_run=True)
    open_text = summarize(open_samples, open_events, 0, 5.0)
    open_task = open_text.split("\n과제\n")[1]
    check("열린 과제의 이름과 시도 셋", "  Ocean Ave 끝까지: " in open_task and open_task.count("정지 출발 → ") == 3 and open_task.count("도착 — 4분 35.0초") == 2
          and open_task.count("(평균 36 km/h)") == 1)   # 제외된 주행의 평균 속도는 적지 않는다
    check("열린 과제: 복귀가 있어도 도착으로 이어진다 (무효라고 하지 않는다)", "무효" not in open_text and "되돌려진 자리: 1번" in open_text)
    check("열린 과제: 놓친 체크포인트는 그 시도에만", open_task.count("체크포인트 1개를 지나지 않음 (기록 안 함)") == 1)
    def excluded(tag):   # 까닭 표시만 바꿔 본다. None = 표시가 없던 때의 기록
        changed = [dict(e, text="seconds=275.0 avg_kmh=36" + (" excluded=" + tag if tag else "")) if e["event"] == "ARRIVED" else e for e in open_events]
        return summarize(open_samples, changed, 0, 5.0).split("\n과제\n")[1]
    check("옛 기록(excluded 없음)도 놓친 것을 말한다", excluded(None).count("체크포인트 1개를 지나지 않음 (기록 안 함)") == 1 and excluded(None).count("(평균 36 km/h)") == 2)
    check("앞쪽으로 옮겨진 주행", excluded("moved").count("차가 앞쪽으로 옮겨짐 (기록 안 함)") == 2 and "평균" not in excluded("moved"))
    check("출발선 밖·연습 바퀴·모르는 까닭", "출발선 밖에서 시계가 시작됨" in excluded("start") and "달리며 시작한 바퀴" in excluded("rolling") and "기록에서 빠짐: later" in excluded("later"))
    check("열린 과제: 도중에 바꾼 시도", "다른 과제로 바꿈" in open_task and "한 바퀴" not in open_text.split("\n과제\n")[1])
    check("열린 과제: 길은 Ocean Ave 하나", "  Ocean Ave: " in open_text and "  Broadway: " not in open_text)

    blind = summarize(samples, events, 0, 5.0, os.path.join(ROOT, "없는 폴더", "없음.json"))
    check("도로망 파일이 없으면 길별 절만 빠진다", "찾지 못해 건너뜁니다" in blind and "Ocean Ave" not in blind and "\n과제\n" in blind
          and "되돌려진 자리: 2번" in blind and "멈춰 있던 시간" in blind)

    def starting(text_of_start):
        return summarize(samples, [dict(events[0], text=text_of_start)] + events[1:], 0, 5.0)
    for label, start in (("연습 코스", "map=TestTrack source=offline_test_track build=x drill=track.sprint"), ("v1", "map=TestTrack source=real_map build=x drill=oceanave.north")):
        other = starting(start)
        check("%s 기록에는 길별 절이 없다" % label, "달린 길" not in other and "길별 요약" not in other and "자리: " not in other)
    check("과제 표시가 없는 실제 지도: 까닭을 적는다", "예전 한 길(v1)인지 알 수 없습니다" in starting("map=TestTrack source=real_map build=x drill=none"))
    check("--network 로 강제", "달린 길" in summarize(samples, [dict(events[0], text="map=TestTrack")] + events[1:], 0, 5.0, force_network=True))
    # surface= (WD-065) 가 있으면 과제와 상관없이 그것으로 가른다
    check("surface=network: 과제가 없어도 도로망", "달린 길" in starting("map=TestTrack source=real_map build=x drill=none surface=network"))
    for label, start in (("v1", "source=real_map build=x drill=downtown.loop.a surface=v1"), ("없음", "source=offline_test_track build=x drill=track.sprint surface=none")):
        other = starting("map=TestTrack " + start)
        check("surface=%s: 길별 절도 까닭도 없다" % label, "달린 길" not in other and "길별 요약" not in other)
    # 막힘 (WD-065): 한 바퀴 A 를 달리던 60초 지점
    stuck = {"kind": "E", "world_s": 60.0, "real_s": 60.0, "event": "STUCK", "text": "wheels=4 gear=1 z_m=-1.62 above_m=0.35 pitch=1 roll=0 touch=TestTrackActor.Ground|Actor.X"}
    jammed = summarize(samples, events + [stuck], 0, 5.0)
    line = [x for x in jammed.split("\n") if x.startswith("  1) 01:00.0  ")]
    check("막힘 한 줄: 길 이름과 사실 %s" % line, "막혀서 움직이지 못한 자리: 1번" in jammed and len(line) == 1 and "교차로에서" in line[0] and roads.locate(*[next(
        s for s in reversed(samples) if s["world_s"] <= 60.0)[k] for k in ("x_m", "y_m", "yaw_deg")]) in line[0] and "바퀴 4개 접지, 기어 1, 차 원점이 노면 위 0.35 m" in line[0]
          and "차에 닿아 있던 것 TestTrackActor.Ground, Actor.X" in line[0])
    track = summarize(samples, [dict(events[0], text="map=TestTrack source=offline_test_track build=x drill=track.sprint surface=none"), dict(stuck, text="wheels=2 touch=none")], 0, 5.0)
    check("연습 코스의 막힘: 길 이름 없이 자리만", "막혀서 움직이지 못한 자리: 1번" in track and "01:00.0  [x " in track and "차에 닿아 있던 것 주행면 말고는 없음" in track)
    lost = starting("map=TestTrack source=real_map build=x drill=none surface=none")
    check("실제 지도인데 surface=none: 까닭 한 줄", lost.count("길별 요약은 내지 않습니다: 실제 지도인데 주행면이 없었다고") == 1 and "달린 길" not in lost)
    check("막힘이 없으면 줄도 없다", "막혀서" not in text)
    old = [e for e in events if e["event"] not in ("LAP_START", "LAP_VOID")]
    check("시작·무효 사건이 없던 기록도 도착을 말한다", "출발 기록 없음" in summarize(samples, old, 0, 5.0))


def self_test():
    def s(t, speed, gear, thr=0.0, dt=1 / 60.0, contact=4):
        return {"kind": "S", "world_s": t, "real_s": t, "dt_s": dt, "x_m": t * 10, "y_m": 0.0, "z_m": 0.0, "yaw_deg": 0.0,
                "speed_kmh": speed, "gear": gear, "rpm": 1000 + speed * 30, "throttle": thr, "brake": 0.0, "steer": 0.1,
                "handbrake": "0", "wheels_contact": contact, "input": "Keyboard", "camera": "chase", "event": "", "text": ""}
    samples = []
    for i in range(1200):  # 20초, 60 fps. 300번째 프레임 하나만 아주 짧다.
        t = i / 60.0
        gear = 1 if t < 4 else 2 if t < 8 else 3 if t < 9 else 2 if t < 10 else 3
        samples.append(s(t, min(t * 5, 60), gear, thr=1.0, dt=0.001 if i == 300 else 1 / 60.0))
    events = [{"kind": "E", "world_s": 6.0, "real_s": 6.0, "event": "MARK", "text": "#1 speed=30 gear=2"},
              {"kind": "E", "world_s": 12.0, "real_s": 12.0, "event": "PAUSE", "text": ""}]
    ok = True

    def check(name, cond):
        nonlocal ok
        if not cond:
            ok = False
            print("FAIL: " + name)
    runs = gear_shifts(samples)
    check("변속 4회 (1→2→3→2→3)", [[(a, b) for _, a, b in r] for r in runs] == [[(1, 2), (2, 3), (3, 2), (2, 3)]])
    check("왕복 2회 (3→2, 2→3 이 각각 3초 안에 되돌아옴)", hunting(runs) == 2)
    # 리셋으로 3단 → 1단이 된 것은 변속이 아니다. 후진을 사이에 둔 2 → 1 도 잇지 않는다.
    def g(t, gear):
        return s(t, 30, gear)
    reset_case = [g(0, 2), g(1, 3), g(2, 3), g(2.1, 1), g(3, 2)]
    r = gear_shifts(reset_case, [{"event": "RESET", "world_s": 2.05}])
    check("리셋 앞뒤를 잇지 않는다", [[(a, b) for _, a, b in x] for x in r] == [[(2, 3)]] and hunting(r) == 0)
    # 리셋 사건 뒤 몇 프레임은 기어 값이 아직 3단이다가 1단이 된다 — 그것도 변속으로 세지 않는다.
    lag = [g(0, 2), g(1, 3), g(2.0, 3), g(2.06, 3), g(2.10, 1), g(3.2, 1), g(4, 2)]
    r2 = gear_shifts(lag, [{"event": "RESET", "world_s": 2.05}])
    check("리셋 뒤 늦게 나타난 1단은 변속이 아니다", [[(a, b) for _, a, b in x] for x in r2] == [[(2, 3)], [(1, 2)]])
    ended_paused = summarize(samples, [{"kind": "E", "world_s": 0.0, "real_s": 0.0, "event": "START", "text": "map=T"},
                                       {"kind": "E", "world_s": 20.0, "real_s": 20.0, "event": "PAUSE", "text": ""},
                                       {"kind": "E", "world_s": 20.0, "real_s": 50.0, "event": "END", "text": ""}], 0, 5.0)
    check("멈춘 채 끝낸 기록의 시간", "실제 00:50.0" in ended_paused and "일시정지 00:30.0" in ended_paused)
    check("사건이 없으면 3→1 도 변속", sum(len(x) for x in gear_shifts(reset_case)) == 3)
    rev = gear_shifts([g(0, 2), g(1, -1), g(2, 1), g(3, 2)])
    check("후진 앞뒤를 잇지 않는다", [[(a, b) for _, a, b in x] for x in rev] == [[(1, 2)]])
    early = summarize(samples, [{"kind": "E", "world_s": 1.0, "real_s": 1.0, "event": "MARK", "text": "#1"}], 0, 5.0)
    check("기록 처음 가까이의 표시는 실제 앞 시간을 말한다", "1.0초 전" in early and "5.0초 뒤" in early)
    paused = summarize(samples, [{"kind": "E", "world_s": 3.0, "real_s": 3.0, "event": "PAUSE", "text": ""},
                                 {"kind": "E", "world_s": 3.0, "real_s": 13.5, "event": "RESUME", "text": ""}], 0, 5.0)
    check("일시정지 시간은 사건의 실제 시각으로", "일시정지 00:10.5" in paused)
    check("지도를 연 적이 없으면 적지 않는다", "전체 지도" not in paused)
    maps = summarize(samples, [{"kind": "E", "world_s": float(w), "real_s": float(t), "event": n, "text": x} for w, t, n, x in (
        (3, 3, "PAUSE", "map"), (3, 7, "RESUME", ""), (5, 9, "PAUSE", ""), (5, 11, "RESUME", ""), (6, 12, "PAUSE", "map"), (6, 13, "END", "samples=1200"))], 0, 5.0)
    check("전체 지도와 메뉴를 나눠 센다", "일시정지 00:07.0 (전체 지도 2회 00:05.0)" in maps)
    back = summarize([s(0, -12, -1), s(1, -15, -1), s(2, 5, 1)], [], 0, 5.0)
    check("후진 최고 속도", "후진 최고 15 km/h" in back)
    text = summarize(samples, events, 0, 5.0)
    check("표시 1개", "표시 1개" in text)
    check("표시 구간 기어 1→2→3", "기어 1→2→3" in text)
    check("아주 짧은 프레임 1개", "2 ms 미만 1프레임" in text)
    check("END 없음 경고", "END 사건이 없습니다" in text)
    check("표시 구간의 실제 앞뒤 시간", "5.0초 전" in text and "5.0초 뒤" in text)
    check("사건 순서에 PAUSE", "PAUSE" in text.split("사건 순서")[1])
    lap = [{"kind": "E", "world_s": float(t), "real_s": float(t), "event": n, "text": x} for t, n, x in (
        (1, "LAP_START", "rolling=0 clock_start_m=0.01"), (5, "RECOVERY", "count=1"), (5, "LAP_VOID", "passed=1/8 to_start_m=1124"),
        (9, "LAP_START", "rolling=1 clock_start_m=0.40"), (10, "SOMETHING_NEW", "a=1"))]
    lap_out = summarize(samples, lap, 0, 5.0)
    check("한 바퀴 사건 한 줄", lap_out.count("한 바퀴: 시작 2회 (정지 출발 1, 달리며 시작한 연습 바퀴 1 — 기록 안 함), 무효 1회") == 1)
    def ev(t, name, x):
        return {"kind": "E", "world_s": float(t), "real_s": float(t), "event": name, "text": x}
    two = lap_text([ev(0, "START", "map=T source=real_map build=x drill=downtown.loop.a"), ev(1, "LAP_START", "rolling=0"), ev(2, "LAP_VOID", "passed=1/8"), ev(3, "LAP_START", "rolling=1"),
                    ev(4, "DRILL", "downtown.loop.b"), ev(5, "LAP_START", "rolling=0"), ev(6, "DRILL", "network.free"), ev(7, "DRILL", "downtown.loop.a"), ev(8, "LAP_START", "rolling=0")])
    check("과제마다 한 줄 (A 로 돌아오면 이어서 센다)", two.split("\n") == [
        "  한 바퀴 downtown.loop.a: 시작 3회 (정지 출발 2, 달리며 시작한 연습 바퀴 1 — 기록 안 함), 무효 1회",
        "  한 바퀴 downtown.loop.b: 시작 1회 (정지 출발 1, 달리며 시작한 연습 바퀴 0 — 기록 안 함), 무효 0회"])
    # 연습 코스의 바퀴 도중 R (WD-067): 지금은 RESET 다음에 LAP_VOID 가 남는다. 그 전의 기록에는 RESET 만 있고, 출발 구역에 놓인 무효의 to_start_m 이 한 바퀴 길이다 — 둘 다 그대로 읽힌다
    # (없던 무효를 짐작해 세지 않는다).
    def track(void_events):
        return summarize(samples, [ev(0, "START", "map=TestTrack source=offline_test_track build=x drill=track.sprint surface=none"), ev(1, "DRILL", "track.lap"),
                                   ev(2, "LAP_START", "rolling=0 clock_start_m=0.01"), ev(5, "CHECKPOINT", "1/8"), ev(6, "RESET", "")] + void_events
                         + [ev(8, "LAP_START", "rolling=0 clock_start_m=0.02"), ev(18, "ARRIVED", "seconds=60.0 avg_kmh=40"), ev(19, "END", "")], 0, 5.0)
    new_r, old_r, old_void = track([ev(6, "LAP_VOID", "passed=1/8 to_start_m=0")]), track([]), track([ev(6, "LAP_VOID", "passed=1/8 to_start_m=877")])
    lap_line = "  한 바퀴 track.lap: 시작 2회 (정지 출발 2, 달리며 시작한 연습 바퀴 0 — 기록 안 함), 무효 %d회"
    check("연습 코스의 R: 무효 1회, 사건에 출발선까지의 거리", lap_line % 1 in new_r.split("\n") and "LAP_VOID passed=1/8 to_start_m=0" in new_r.split("사건 순서")[1])
    check("예전 기록의 R(LAP_VOID 없음): 읽히고 무효 0회", lap_line % 0 in old_r.split("\n") and "RESET" in old_r.split("사건 순서")[1] and "LAP_VOID" not in old_r)
    check("예전 기록의 to_start_m(한 바퀴 길이)도 읽힌다", lap_line % 1 in old_void.split("\n") and "to_start_m=877" in old_void)
    check("모르는 사건도 그대로 싣는다", "SOMETHING_NEW a=1" in lap_out.split("사건 순서")[1] and "LAP_VOID passed=1/8" in lap_out)
    check("한 바퀴 사건이 없으면 줄도 없다", "한 바퀴:" not in text)
    check("예전 형식(표시 없음)은 길별 절 대신 까닭", "예전 형식의 기록" in ended_paused and "달린 길" not in ended_paused)
    network_self_test(check)
    check("빈 기록", "프레임 줄이 없습니다" in summarize([], [], 0, 5.0))
    # 파일로 한 바퀴: 쓰고 읽어 같은 요약이 나오는지
    import tempfile
    d = tempfile.mkdtemp(prefix="wd-drive-log-selftest-")
    p = os.path.join(d, "drive.csv")
    with io.open(p, "w", encoding="utf-8", newline="") as f:
        w = csv.writer(f, lineterminator="\n")
        w.writerow(COLUMNS)
        for r in samples:
            w.writerow([r[c] for c in COLUMNS])
        for e in events:
            w.writerow(["E", e["world_s"], e["real_s"]] + [""] * 15 + [e["event"], e["text"]])
        f.write("깨진 줄\n")
    with io.open(os.path.join(d, "drive-2.csv"), "w", encoding="utf-8", newline="") as f:
        f.write(",".join(COLUMNS) + "\n")
    with io.open(os.path.join(d, "drive-10.csv"), "w", encoding="utf-8", newline="") as f:
        f.write(",".join(COLUMNS) + "\n")
    with io.open(os.path.join(d, "other.csv"), "w", encoding="utf-8", newline="") as f:
        f.write("x\n")
    check("폴더의 기록을 번호 순서로", [os.path.basename(x) for x in find_logs(d)] == ["drive.csv", "drive-2.csv", "drive-10.csv"])
    check("파일을 주면 그것만", find_logs(p) == [p])
    for extra in ("drive-2.csv", "drive-10.csv", "other.csv"):
        os.remove(os.path.join(d, extra))
    s2, e2, bad = load(p)
    check("파일에서 읽은 프레임 수", len(s2) == len(samples))
    check("파일에서 읽은 사건 수", len(e2) == 2)
    check("깨진 줄 1개", bad == 1)
    os.remove(p)
    os.rmdir(d)
    print("RESULT: " + ("PASS" if ok else "FAIL"))
    return 0 if ok else 1


def summarize_path(path, window=5.0, roads_path=ROADS_FILE, force_network=False):
    """파일 또는 폴더의 기록 전부. (글, 종료 코드) — 하나라도 못 읽으면 1. 글에는 폴더 경로를 넣지 않는다 (공유 폴더에도 쓴다)."""
    logs = find_logs(path)
    if not logs:
        return "실패: 주행 기록(drive.csv)이 없습니다", 1
    out, rc = [], 0
    for i, log in enumerate(logs):
        if len(logs) > 1:
            out.append("%s[%d/%d] %s" % ("\n" if i else "", i + 1, len(logs), os.path.basename(log)))
        try:
            samples, events, bad = load(log)
        except OSError:
            out.append("실패: 읽을 수 없습니다: %s" % os.path.basename(log))
            rc = 1
        except (ValueError, csv.Error):
            out.append("실패: 주행 기록의 머리줄이 아니거나 깨진 파일입니다: %s" % os.path.basename(log))
            rc = 1
        else:
            out.append(summarize(samples, events, bad, window, roads_path, force_network))
    return "\n".join(out), rc


def main():
    ap = argparse.ArgumentParser(description="주행 기록(drive.csv) 요약")
    ap.add_argument("path", nargs="?")
    ap.add_argument("--window", type=float, default=5.0, help="표시 앞뒤로 볼 시간 (초)")
    ap.add_argument("--roads", default=ROADS_FILE, help="길 이름을 찾을 도로망 그래프 (기본: 이 저장소의 것)")
    ap.add_argument("--network", action="store_true", help="표시가 없어도 다운타운 블록 도로망의 기록으로 본다")
    ap.add_argument("--self-test", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        return self_test()
    if not args.path:
        ap.error("drive.csv 또는 그 폴더를 주십시오")
    text, rc = summarize_path(args.path, args.window, args.roads, args.network)
    if hasattr(sys.stdout, "reconfigure"):   # 한국어가 아닌 콘솔에서도 글자 하나 때문에 멈추지 않게
        sys.stdout.reconfigure(errors="replace")
    print(text)
    return rc


if __name__ == "__main__":
    sys.exit(main())
