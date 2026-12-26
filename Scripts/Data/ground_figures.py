#!/usr/bin/env python3
"""땅의 그림 (WD-078): 위에서 본 높이와 Ocean Ave 를 가로지르는 단면. build_ground.py --figures 가 부른다. 표준 라이브러리만."""
import base64
import math
import os
import struct
import zlib

import ground_mesh as gm

# 높이 → 색 (낮은 곳부터). 한 방향으로 밝아지지 않게 땅의 느낌을 주되, 색마다 높이가 하나다
RAMP = [(-16.0, (222, 205, 160)), (-10.0, (196, 196, 128)), (0.0, (120, 170, 104)), (12.0, (66, 134, 110)), (24.0, (58, 96, 130)), (36.0, (92, 66, 120))]
SECTIONS = [("A", "북서쪽 — 높은 절벽", -1290.0, 1141.0), ("B", "Arizona Ave 부근 — 공원과 절벽, PCH", -330.0, 352.0),
            ("C", "Moomat Ahiko Way — 내려가는 길", 66.0, -110.0), ("D", "Pacific Terrace 부근 — 예외 건물이 모인 비탈", 205.0, -245.0)]
SEA_M, LAND_M = 560.0, 150.0   # 단면: 자리에서 바다 쪽, 육지 쪽


def color(h):
    if h <= RAMP[0][0]:
        return RAMP[0][1]
    for (a, ca), (b, cb) in zip(RAMP, RAMP[1:]):
        if h <= b:
            t = (h - a) / (b - a)
            return tuple(ca[k] + (cb[k] - ca[k]) * t for k in range(3))
    return RAMP[-1][1]


def png(w, h, buf):
    chunk = lambda tag, d: struct.pack(">I", len(d)) + tag + d + struct.pack(">I", zlib.crc32(tag + d))
    raw = b"".join(b"\0" + bytes(buf[y * w * 3:(y + 1) * w * 3]) for y in range(h))
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def scan(ring, x0, y1, m, w, h):
    """다각형 안의 화소를 (줄, 시작, 끝) 으로."""
    ys = [p[1] for p in ring]
    for j in range(max(0, int((y1 - max(ys)) / m)), min(h - 1, int((y1 - min(ys)) / m)) + 1):
        y, xs = y1 - (j + 0.5) * m, []
        for i in range(len(ring)):
            a, b = ring[i - 1], ring[i]
            if (a[1] > y) != (b[1] > y):
                xs.append((b[0] - a[0]) * (y - a[1]) / (b[1] - a[1]) + a[0])
        xs.sort()
        for a, b in zip(xs[::2], xs[1::2]):
            i0, i1 = max(0, math.ceil((a - x0) / m - 0.5)), min(w, math.ceil((b - x0) / m - 0.5))
            if i1 > i0:
                yield j, i0, i1


def draw(doc, inp, folder):
    os.makedirs(folder, exist_ok=True)
    v = doc["vertices_mm"]
    P = [(v[i] / 1000.0, v[i + 1] / 1000.0, v[i + 2] / 1000.0) for i in range(0, len(v), 3)]
    tris = [tuple(t["triangles"][i:i + 3]) for t in doc["tiles"] for i in range(0, len(t["triangles"]), 3)]
    size = doc["tile_size_mm"] / 1000.0
    xs, ys = [t["tile"][0] for t in doc["tiles"]], [t["tile"][1] for t in doc["tiles"]]
    x0, x1, y0, y1 = min(xs) * size, (max(xs) + 1) * size, min(ys) * size, (max(ys) + 1) * size
    m = 2.5
    w, h = int((x1 - x0) / m), int((y1 - y0) / m)
    buf = bytearray(b"\xff" * (w * h * 3))
    for t in tris:
        a, b, c = (P[i] for i in t)
        n = gm.orient(a, b, c)
        gx = ((b[2] - a[2]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[2] - a[2])) / n
        gy = ((b[0] - a[0]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[0] - a[0])) / n
        shade = max(0.35, min(1.25, 1.0 + 1.6 * (gx * 0.7 - gy * 0.7) / math.sqrt(1 + 4 * (gx * gx + gy * gy))))      # 빛은 북서쪽에서
        for j, i0, i1 in scan((a, b, c), x0, y1, m, w, h):
            y = y1 - (j + 0.5) * m
            for i in range(i0, i1):
                q = color(a[2] + gx * (x0 + (i + 0.5) * m - a[0]) + gy * (y - a[1]))
                o = (j * w + i) * 3
                buf[o:o + 3] = bytes(max(0, min(255, int(k * shade))) for k in q)
    over = {e["id"] for e in doc["exceptions"]["over_limit"]}
    gone = {e["id"] for e in doc["exceptions"]["rejected_ground"]}
    for b in inp.buildings:
        mark = (225, 40, 40) if b["id"] in over else (240, 150, 20) if b["id"] in gone else None
        for j, i0, i1 in scan(b["rings"][0], x0, y1, m, w, h):
            for i in range(i0, i1):
                o = (j * w + i) * 3
                buf[o:o + 3] = bytes(mark or (int(k * 0.55 + 255 * 0.45) for k in buf[o:o + 3]))
    for t in inp.road_tris:
        for j, i0, i1 in scan([(inp.road_mm[i][0] / 1000.0, inp.road_mm[i][1] / 1000.0) for i in t], x0, y1, m, w, h):
            buf[(j * w + i0) * 3:(j * w + i1) * 3] = bytes((38, 38, 42)) * (i1 - i0)
    image = png(w, h, buf)
    made = [os.path.join(folder, "height_map.png"), os.path.join(folder, "height_map.svg"), os.path.join(folder, "ocean_ave_sections.svg")]
    with open(made[0], "wb") as f:
        f.write(image)

    font = 'font-family="Apple SD Gothic Neo, Malgun Gothic, sans-serif"'
    s = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" %s><rect width="%d" height="%d" fill="#fff"/>' % (w + 40, h + 130, w + 40, h + 130, font, w + 40, h + 130),
         '<text x="20" y="30" font-size="20" font-weight="600" fill="#222">다운타운 산타모니카의 땅 높이 (위가 북쪽, 원점 기준 m)</text>',
         '<text x="20" y="52" font-size="13" fill="#555">검정: 주행면 (땅이 비어 있음) · 옅은 칸: 건물 · 빨강: 기단 3 m 초과 예외 · 주황: 땅 높이를 쓰지 않은 건물 · 점선: 200 m 구역 · A–D: 단면</text>',
         '<image x="20" y="70" width="%d" height="%d" href="data:image/png;base64,%s"/>' % (w, h, base64.b64encode(image).decode())]
    at = lambda x, y: (20 + (x - x0) / m, 70 + (y1 - y) / m)
    for t in doc["tiles"]:
        a = at(t["tile"][0] * size, (t["tile"][1] + 1) * size)
        s.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="none" stroke="#fff" stroke-opacity="0.45" stroke-width="0.6" stroke-dasharray="3 4"/>' % (a[0], a[1], size / m, size / m))
    r2 = math.sqrt(0.5)
    for name, _, x, y in SECTIONS:
        a, b = at(x - SEA_M * r2, y - SEA_M * r2), at(x + LAND_M * r2, y + LAND_M * r2)
        s.append('<path d="M%.1f %.1fL%.1f %.1f" stroke="#fff" stroke-width="4"/><path d="M%.1f %.1fL%.1f %.1f" stroke="#c2185b" stroke-width="1.8"/>' % (a + b + a + b))
        for look in ('stroke="#fff" stroke-width="4" fill="#fff"', 'fill="#c2185b"'):
            s.append('<text x="%.1f" y="%.1f" font-size="17" font-weight="700" %s>%s</text>' % (a[0] - 16, a[1] + 8, look, name))
    for k in range(260):
        s.append('<rect x="%.1f" y="%d" width="2.2" height="14" fill="rgb(%d,%d,%d)"/>' % ((20 + k * 2, h + 84) + tuple(int(c) for c in color(-16 + 52 * k / 259.0))))
    for e in (-16, -10, 0, 12, 24, 36):
        s.append('<text x="%.1f" y="%d" font-size="12" fill="#333" text-anchor="middle">%d</text>' % (20 + (e + 16) / 52.0 * 518 + (6 if e == -16 else 0), h + 113, e))
    s.append("</svg>")
    with open(made[1], "w", encoding="utf-8") as f:
        f.write("\n".join(s))

    # 단면: 가로세로 같은 비율
    tin = gm.Tin([p[:2] for p in P], tris)
    road = gm.Tin([(p[0] / 1000.0, p[1] / 1000.0) for p in inp.road_mm], inp.road_tris)
    pins = {i for k in ("outside_grid", "bridge_fill", "sea_edge") for i in doc["assumed_vertices"][k]}
    k, gap, left = 1.9, 200, 60
    width = int((SEA_M + LAND_M) * k) + left + 30
    s = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" %s><rect width="%d" height="%d" fill="#fff"/>' % (width, gap * len(SECTIONS) + 90, width, gap * len(SECTIONS) + 90, font, width, gap * len(SECTIONS) + 90),
         '<text x="20" y="30" font-size="20" font-weight="600" fill="#222">Ocean Ave 를 가로지르는 단면 (왼쪽이 바다, 가로세로 같은 비율)</text>',
         '<text x="20" y="54" font-size="13" fill="#555">초록: 땅 · 점선: 격자에 없어 높이가 어림인 구간 (범위 밖, 다리 자리, 물속) · 검정: 주행면 · 회색 상자: 건물 (바닥 = 파일의 base, 빨강은 예외) · 파랑 점선: 바다의 높이 (정표고 0)</text>']
    base = {b[0]: b for b in doc["buildings"]}
    for n, (name, title, cx, cy) in enumerate(SECTIONS):
        zero = 90 + gap * n + 130
        X = lambda d: left + (d + SEA_M) * k
        Y = lambda z: zero - z * k
        a, b = (cx - SEA_M * r2, cy - SEA_M * r2), (cx + LAND_M * r2, cy + LAND_M * r2)
        s.append('<text x="20" y="%d" font-size="14" font-weight="600" fill="#222">%s. %s</text>' % (90 + gap * n, name, title))
        for g in (-20, 0, 20, 40):
            s.append('<path d="M%d %.1fH%d" stroke="#e4e4e4"/><text x="%d" y="%.1f" font-size="11" fill="#777" text-anchor="end">%d m</text>' % (left, Y(g), width - 30, left - 6, Y(g) + 4, g))
        s.append('<path d="M%d %.1fH%.1f" stroke="#2a78d6" stroke-width="1.4" stroke-dasharray="5 4"/>' % (left, Y(-19.36), X(-150)))
        for q in inp.buildings:
            c = q["c"]
            if abs((c[0] - cx) * r2 - (c[1] - cy) * r2) > 120 or not -SEA_M - 80 < (c[0] - cx) * r2 + (c[1] - cy) * r2 < LAND_M + 80:
                continue
            cuts = []
            for i, p in enumerate(q["rings"][0]):
                o = q["rings"][0][i - 1]
                u, w2 = gm.orient(a, b, o), gm.orient(a, b, p)
                if (u > 0) != (w2 > 0):
                    f = u / (u - w2)
                    cuts.append(((o[0] + (p[0] - o[0]) * f - cx) + (o[1] + (p[1] - o[1]) * f - cy)) * r2)
            cuts.sort()
            z0 = base[q["id"]][1] / 1000.0
            for d0, d1 in zip(cuts[::2], cuts[1::2]):
                d0, d1 = max(d0, -SEA_M), min(d1, LAND_M)
                if d1 > d0:
                    s.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="%s" fill-opacity="0.45" stroke="%s" stroke-width="0.8"/>' % (X(d0), Y(z0 + q["h"]), (d1 - d0) * k, q["h"] * k, "#e57373" if q["id"] in over else "#b9bec5", "#c62828" if q["id"] in over else "#8b929b"))
        for net, zs, stroke, wide in ((tin, [p[2] for p in P], "#2e7d32", 2.4), (road, [p[2] / 1000.0 for p in inp.road_mm], "#111", 4.0)):
            for t, w0, w1 in net.along(a, b):
                ends = []
                for q in (w0, w1):
                    e = [sum(q[i] * net.xy[net.tris[t][i]][c] for i in range(3)) for c in (0, 1)]
                    ends += [X(((e[0] - cx) + (e[1] - cy)) * r2), Y(sum(q[i] * zs[net.tris[t][i]] for i in range(3)))]
                dash = ' stroke-dasharray="4 3"' if net is tin and sum(i in pins for i in net.tris[t]) >= 1 else ""
                s.append('<path d="M%.2f %.2fL%.2f %.2f" stroke="%s" stroke-width="%.1f" stroke-linecap="%s"%s/>' % (tuple(ends) + (stroke, wide, "butt" if dash else "round", dash)))
    s.append("</svg>")
    with open(made[2], "w", encoding="utf-8") as f:
        f.write("\n".join(s))
    return made
