#!/usr/bin/env python3
"""나머지 도로·물가·공원의 OSM 원본(Data/City)을 읽어 접평면 m 좌표로 (WD-078 1b). 네트워크를 쓰지 않는다. 땅(build_ground)과 길(build_streets)이 함께 쓴다."""
import json
import os

import road_surface as rs

RAW = os.path.join(rs.ROOT, "Data", "City", "santa_monica_city_osm.json")


def xy(p):
    return tuple(round(c, 3) for c in rs.enu(p["lon"], p["lat"], rs.ORIGIN_LLH[2])[:2])


def join_rings(parts):
    """끝이 이어지는 선들을 닫힌 고리로. 닫히지 않는 것은 버린다."""
    rings, parts = [], [list(p) for p in parts if len(p) > 1]
    while parts:
        r = parts.pop(0)
        while r[0] != r[-1]:
            for i, q in enumerate(parts):
                if q[0] == r[-1] or q[-1] == r[-1]:
                    r += (q if q[0] == r[-1] else q[::-1])[1:]
                    del parts[i]
                    break
            else:
                break
        if r[0] == r[-1] and len(r) > 3:
            rings.append(r[:-1])
    return rings


class City:
    def __init__(self):
        with open(RAW, encoding="utf-8") as f:
            elements = json.load(f)["elements"]
        self.ways, self.nodes, self.areas, self.restrictions = {}, {}, [], []
        for e in elements:
            t = e.get("tags", {})
            if e["type"] == "node":
                self.nodes[e["id"]] = (t, xy(e))
            elif e["type"] == "way":
                p = [xy(g) for g in e["geometry"]]
                self.ways[e["id"]] = (t, p, e["nodes"])
                if p[0] == p[-1] and len(p) > 3 and ("highway" not in t or t.get("area") == "yes"):
                    self.areas.append(("w%d" % e["id"], t, [p[:-1]], []))
            elif t.get("type") == "multipolygon":
                side = {"outer": [], "inner": []}
                for m in e["members"]:
                    if m.get("geometry") and m.get("role") in side:
                        side[m["role"]].append([xy(g) for g in m["geometry"] if g])
                self.areas.append(("r%d" % e["id"], t, join_rings(side["outer"]), join_rings(side["inner"])))
            elif t.get("type") == "restriction":
                self.restrictions.append((e["id"], t, [(m["type"], m["ref"], m.get("role")) for m in e["members"]]))
        self.areas.sort(key=lambda a: a[0])

    def path(self, ids):
        """way 들을 이은 한 줄. 음수는 거꾸로."""
        out = []
        for w in ids:
            p = self.ways[abs(w)][1]
            p = p[::-1] if w < 0 else p
            out += p[1:] if out and out[-1] == p[0] else p
        return out

    def area(self, ident):
        return next(a for a in self.areas if a[0] == ident)
