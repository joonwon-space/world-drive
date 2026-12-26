#!/usr/bin/env python3
"""과제의 기록 열쇠를 게임과 같은 식으로 셈한다 (WD-080). 도로 자료를 바꾸기 전에, 사람의 최고 기록이 열쇠와 함께 버려지지 않는지 본다.

  python3 -I Scripts/Data/drill_record_keys.py [--surface 파일 --network 파일] [--drills 파일]

열쇠의 과제 자리는 `<id>#c<통과 지점 수>-<배치의 CRC>`, 그 뒤가 10 m 단위의 길이다 (RoadGuide.cpp 의 RoadLoopDrill::BuildPlan·RecordId, DriveRouteRecords.cpp 의 MakeKey).
배치는 통과 지점의 진행거리를 1 m 로 반올림한 줄이라, 교차로를 자르는 자리가 조금만 움직여도 바뀔 수 있다.
여기서는 배치만 셈한다. 과제가 유효한지(면 위의 연결, 출발선의 여유)는 게임이 본다.
"""
import argparse
import json
import math
import os
import re
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ROADS = os.path.join(ROOT, "Content", "WorldData", "Roads")
# 설정 파일의 이름 → (RoadGuide.h 의 항목, 배율). OpenFinishGapCm 은 설정 파일에 없다
INI_NAMES = {"CheckpointAfterJunctionM": ("CheckpointAfterJunctionCm", 100.0), "CheckpointMinGapM": ("CheckpointMinGapCm", 100.0), "TurnAngleDeg": ("TurnAngleDeg", 1.0)}


def guide_values(header=None, ini=None):
    """안내 설정값을 게임의 원본에서 읽는다: RoadGuide.h 의 기본값, 그 위에 Config/DefaultGame.ini [WorldDrive.Guidance]."""
    if header is None:
        with open(os.path.join(ROOT, "Source", "WorldDriveRoad", "Public", "RoadGuide.h"), encoding="utf-8") as f:
            header = f.read()
        with open(os.path.join(ROOT, "Config", "DefaultGame.ini"), encoding="utf-8") as f:
            ini = f.read()
    names = ("CheckpointAfterJunctionCm", "CheckpointMinGapCm", "TurnAngleDeg", "OpenFinishGapCm")
    out = {n: float(re.search(r"double %s = ([0-9.]+)f?;" % n, header).group(1)) for n in names}
    here = False
    for line in (x.strip() for x in ini.splitlines()):
        if line.startswith("["):
            here = line == "[WorldDrive.Guidance]"
        elif here and "=" in line and not line.startswith(";"):
            k, v = line.split("=", 1)
            if k.strip() in INI_NAMES:
                n, scale = INI_NAMES[k.strip()]
                out[n] = float(v.split(";")[0]) * scale
    return tuple(out[n] for n in names)


def crc(text):
    return zlib.crc32(text.encode("utf-32-le"))         # FCrc::StrCrc32: 글자마다 네 바이트


def chains(surface):
    """엣지마다 몸통의 (진행거리 mm, 가운데 점 cm, 누적 거리 cm). 몸통이 하나가 아닌 엣지는 뺀다."""
    v = surface["vertices_mm"]
    by = {}
    for r in surface["regions"]:
        if r["kind"] != "junction":
            by.setdefault(r["edge"], []).append(r)
    out = {}
    for e, rows in by.items():
        st, pts = [], []
        for r in sorted(rows, key=lambda r: r["stations_mm"][0]):
            for i, s in enumerate(r["stations_mm"]):
                if st and i == 0 and s == st[-1]:
                    continue
                a, b = r["right"][i], r["left"][i]
                st.append(s)
                pts.append(tuple((v[3 * a + k] + v[3 * b + k]) / 20.0 for k in range(3)))
        along = [0.0]
        for p, q in zip(pts, pts[1:]):
            along.append(along[-1] + math.dist(p, q))
        out[e] = (st, pts, along)
    return out


def at(chain, s):
    """누적 거리 s 의 (점, 수평 방향)."""
    _, pts, along = chain
    i = next((i for i in range(len(pts) - 1) if s <= along[i + 1]), len(pts) - 2)
    a, b = pts[i], pts[i + 1]
    t = min(1.0, max(0.0, (s - along[i]) / (along[i + 1] - along[i])))
    d = math.hypot(b[0] - a[0], b[1] - a[1])
    return tuple(p + (q - p) * t for p, q in zip(a, b)), ((b[0] - a[0]) / d, (b[1] - a[1]) / d)


def key(drill, surface, network):
    """(과제 자리의 열쇠, 10 m 단위의 길이, 통과 지점들 m)."""
    after_cm, gap_cm, turn_deg, finish_gap_cm = guide_values()
    edges = {e["id"]: e for e in network["edges"]}
    body = chains(surface)
    arms = {n: len(g["arms"]) for g in surface["junction_groups"] for n in g["nodes"]}
    closed = drill["kind"] == "loop"
    steps, node = [], drill["start_node"]
    for i in drill["edges"]:
        e = edges[i]
        back = e["from"] != node
        if back and (e["to"] != node or e["oneway"]):
            raise ValueError("%s: %s 로 이어지지 않는다" % (drill["id"], i))
        node = e["from"] if back else e["to"]
        steps.append((i, back, node))

    def along(i, station_mm):
        st, _, al = body[i]
        for k in range(len(st) - 1):
            if st[k] <= station_mm <= st[k + 1]:
                return al[k] + (al[k + 1] - al[k]) * (station_mm - st[k]) / (st[k + 1] - st[k])
        raise ValueError("%s: 출발·도착 지점이 몸통 밖이다" % drill["id"])
    start = along(steps[0][0], drill["start_station_m"] * 1000.0)
    pieces = []                                         # (단계 번호, 어디서, 어디까지)
    for n, (i, back, _) in enumerate(steps):
        if i in body:
            full = body[i][2][-1]
            pieces.append((n, start if n == 0 else (full if back else 0.0), 0.0 if back else full))
    if closed:
        pieces.append((0, body[steps[0][0]][2][-1] if steps[0][1] else 0.0, start))
    path, legs, finish = [], [], None
    for k, (n, lo, hi) in enumerate(pieces):
        i, back, _ = steps[n]
        c = body[i]
        sign = -1.0 if back else 1.0
        inner = [(a, p) for a, p in zip(c[2], c[1]) if min(lo, hi) + 1.0 < a < max(lo, hi) - 1.0]
        end = along(i, drill["end_station_m"] * 1000.0) if not closed and k == len(pieces) - 1 else None
        if end is not None:
            inner = sorted(inner + [(end, at(c, end)[0])])
        inner = inner[::-1] if back else inner
        first = len(path)
        path.append(at(c, lo)[0])
        for a, p in inner + [(hi, at(c, hi)[0])]:
            if math.dist(path[-1], p) >= 1.0:
                path.append(p)
            if a == end:
                finish = len(path) - 1
        d0, d1 = at(c, lo)[1], at(c, hi)[1]
        legs.append((first, len(path) - 1, tuple(sign * x for x in d0), tuple(sign * x for x in d1), n))
    cum = [0.0]
    for p, q in zip(path, path[1:]):
        cum.append(cum[-1] + math.dist(p, q))
    length = cum[-1] if closed else cum[finish]
    marks = []
    for (_, _, _, out, _), (a, b, into, _, n) in zip(legs, legs[1:]):
        turned = out[0] * into[0] + out[1] * into[1] < math.cos(math.radians(turn_deg))
        if turned or arms.get(steps[n - 1][2], 0) >= 3:
            s = cum[a] + min(after_cm, (cum[b] - cum[a]) * 0.5)
            before = marks[-1] if marks else 0.0
            gap = gap_cm if closed else max(gap_cm, finish_gap_cm)
            if s - before >= gap_cm and length - s >= gap or turned and s - before >= 100.0 and length - s >= 2000.0:
                marks.append(s)
    marks.append(length)
    text = "".join("%d," % math.floor(s / 100.0 + 0.5) for s in marks)
    return "%s#c%d-%08x" % (drill["id"], len(marks), crc(text)), "%dm" % (math.floor(length / 1000.0 + 0.5) * 10), [round(s / 100.0, 3) for s in marks]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--surface", default=os.path.join(ROADS, "santa_monica_surface.json"))
    ap.add_argument("--network", default=os.path.join(ROADS, "santa_monica_network.json"))
    ap.add_argument("--drills", default=os.path.join(ROADS, "santa_monica_drills.json"))
    a = ap.parse_args()
    s, n, d = (json.load(open(f, encoding="utf-8")) for f in (a.surface, a.network, a.drills))
    for x in d["drills"]:
        print("%s|%s  %s" % key(x, s, n))
    return 0


if __name__ == "__main__":
    sys.exit(main())
