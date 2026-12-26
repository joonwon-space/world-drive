#!/usr/bin/env python3
"""길·물가·공원의 그림 (WD-078 1b). build_streets.py --figures 가 부른다. 표준 라이브러리만."""
import base64
import math
import os

import ground_figures as gf

COLORS = {"ground": (214, 209, 198), "bluff": (176, 140, 96), "scrub": (150, 160, 110), "sand": (240, 226, 178), "park": (150, 196, 120), "grass": (128, 184, 100), "verge": (170, 205, 140), "paved": (200, 200, 204),
          "pitch": (96, 160, 130), "track": (196, 110, 80), "water": (90, 160, 220), "parking": (150, 150, 160), "service": (128, 128, 136), "path": (226, 196, 150), "steps": (214, 120, 170), "plaza": (222, 190, 190),
          "sidewalk": (244, 244, 244), "cycleway": (110, 200, 190), "road": (84, 84, 92)}
NAMES = {"ground": "그 밖의 땅", "bluff": "비탈면", "scrub": "덤불", "sand": "모래", "park": "공원", "grass": "잔디", "verge": "잔디 띠(어림)", "paved": "포장(어림)", "pitch": "운동장·놀이터", "track": "트랙", "water": "연못·수영장", "parking": "주차장(어림)",
         "service": "골목·진입로", "path": "산책로", "steps": "계단", "plaza": "보행 광장", "sidewalk": "보도", "cycleway": "자전거길", "road": "차도"}
SEA = (150, 190, 224)
VIEWS = [("streets_all", None, 2.0), ("streets_downtown", (-150, -50, 750, 650), 0.75), ("streets_incline", (-1100, 560, -550, 1000), 0.5), ("streets_pier", (-480, -560, 330, 220), 0.65),
         ("streets_residential", (-900, 1100, -450, 1450), 0.4), ("streets_south", (150, -950, 800, -350), 0.55)]
SECTIONS = [("1", "Idaho Ave 부근", -700.0, 919.0), ("2", "부두 북쪽 주차장", -260.0, 280.0), ("3", "Bay St 부근", 470.0, -640.0)]


def view(P, tris, inp, objects, doc_g, box, m):
    x0, y0, x1, y1 = box
    w, h = int((x1 - x0) / m), int((y1 - y0) / m)
    buf = bytearray(bytes(SEA) * (w * h))

    def fill(ring, c):
        for j, a, b in gf.scan(ring, x0, y1, m, w, h):
            buf[(j * w + a) * 3:(j * w + b) * 3] = bytes(c) * (b - a)
    for kind, t in tris:
        r = [P[i][:2] for i in t]
        if max(p[0] for p in r) >= x0 and min(p[0] for p in r) <= x1 and max(p[1] for p in r) >= y0 and min(p[1] for p in r) <= y1:
            fill(r, COLORS[kind])
    for t in inp.road_tris:
        fill([(inp.road_mm[i][0] / 1000.0, inp.road_mm[i][1] / 1000.0) for i in t], (30, 30, 34))
    o = doc_g["pier"]["outline_mm"]
    fill([(o[i] / 1000.0, o[i + 1] / 1000.0) for i in range(0, len(o), 2)], (170, 120, 80))
    b = doc_g["pier"]["bridge_mm"]
    b = [(b[i] / 1000.0, b[i + 1] / 1000.0) for i in range(0, len(b), 3)]
    for p, q in zip(b, b[1:]):
        n = math.dist(p, q)
        u = ((q[1] - p[1]) / n * 2.75, -(q[0] - p[0]) / n * 2.75)
        fill([(p[0] + u[0], p[1] + u[1]), (q[0] + u[0], q[1] + u[1]), (q[0] - u[0], q[1] - u[1]), (p[0] - u[0], p[1] - u[1])], (120, 80, 50))
    for e in inp.buildings:
        for j, a, c in gf.scan(e["rings"][0], x0, y1, m, w, h):
            for i in range(a, c):
                k = (j * w + i) * 3
                buf[k:k + 3] = bytes(int(v * 0.35 + z * 0.65) for v, z in zip(buf[k:k + 3], (128, 108, 120)))
    for kind, x, y, _, source, _ in objects:
        r = 1.6 if kind == "tree" else 0.9
        c = {"osm": (10, 110, 30), "osm_row": (10, 110, 30), "invented": (90, 150, 70)}[source] if kind == "tree" else (230, 60, 60)
        fill([(x / 1000.0 + r * math.cos(k * math.pi / 4), y / 1000.0 + r * math.sin(k * math.pi / 4)) for k in range(8)], c)
    return w, h, gf.png(w, h, buf)


def draw(doc, s, folder, only=None):
    os.makedirs(folder, exist_ok=True)
    flat = doc["extra_vertices_mm"]
    P = [tuple(c / 1000.0 for c in p) for p in s.gp] + [(flat[i] / 1000.0, flat[i + 1] / 1000.0, flat[i + 2] / 1000.0) for i in range(0, len(flat), 3)]
    tris = [(k, tuple(f[i:i + 3])) for t in doc["tiles"] for k, f in t["faces"].items() for i in range(0, len(f), 3)]
    made = []
    size = doc["tile_size_mm"] / 1000.0
    xs, ys = [t["tile"][0] for t in doc["tiles"]], [t["tile"][1] for t in doc["tiles"]]
    whole = (min(xs) * size, min(ys) * size, (max(xs) + 1) * size, (max(ys) + 1) * size)
    font = 'font-family="Apple SD Gothic Neo, Malgun Gothic, sans-serif"'
    for name, box, m in VIEWS:
        if only and name not in only:
            continue
        w, h, image = view(P, tris, s.inp, doc["objects"], s.doc, box or whole, m)
        made.append(os.path.join(folder, name + ".png"))
        with open(made[-1], "wb") as f:
            f.write(image)
        if box is None:
            out = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" %s><rect width="%d" height="%d" fill="#fff"/>' % (w + 40, h + 160, w + 40, h + 160, font, w + 40, h + 160),
                   '<text x="20" y="30" font-size="20" font-weight="600" fill="#222">길·물가·공원의 면 (위가 북쪽, 1 화소 = %.0f m)</text>' % m,
                   '<image x="20" y="50" width="%d" height="%d" href="data:image/png;base64,%s"/>' % (w, h, base64.b64encode(image).decode())]
            legend = [("달리는 주행면", (30, 30, 34)), ("건물", (128, 108, 120)), ("부두", (170, 120, 80)), ("바다", SEA)] + [(NAMES[k], COLORS[k]) for k in reversed(doc["kinds"])] + [("나무: OSM", (10, 110, 30)), ("나무: 지어낸 자리", (90, 150, 70))]
            for i, (label, c) in enumerate(legend):
                x, y = 20 + (i % 9) * 150, h + 66 + (i // 9) * 26
                out.append('<rect x="%d" y="%d" width="16" height="16" fill="rgb(%d,%d,%d)" stroke="#888" stroke-width="0.6"/><text x="%d" y="%d" font-size="13" fill="#333">%s</text>' % ((x, y) + c + (x + 22, y + 13, label)))
            made.append(os.path.join(folder, name + ".svg"))
            with open(made[-1], "w", encoding="utf-8") as f:
                f.write("\n".join(out) + "</svg>")
    if not only:
        made.append(sections(doc, s, P, tris, folder, font))
    return made


def sections(doc, s, P, tris, folder, font):
    """해변 단면: 바다에서 Ocean Ave 까지. 높이는 2배로 과장한다."""
    import ground_mesh as gm
    tin = gm.Tin([p[:2] for p in P], [t for _, t in tris])
    kx, kz, left, gap, sea_m, land_m = 1.9, 3.8, 60, 250, 560.0, 90.0
    width = int((sea_m + land_m) * kx) + left + 30
    r2 = math.sqrt(0.5)
    out = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" %s><rect width="%d" height="%d" fill="#fff"/>' % (width, gap * len(SECTIONS) + 80, width, gap * len(SECTIONS) + 80, font, width, gap * len(SECTIONS) + 80),
           '<text x="20" y="30" font-size="20" font-weight="600" fill="#222">해변 단면 (왼쪽이 바다, 높이는 2배로 과장)</text>',
           '<text x="20" y="54" font-size="13" fill="#555">굵은 선의 색: 면의 종류(그림의 색과 같음) · 검정: 주행면 · 파랑 점선: 바다(정표고 0) · 옅은 상자: 건물</text>']
    base = {b[0]: b for b in s.doc["buildings"]}
    road = s.road
    for n, (name, title, cx, cy) in enumerate(SECTIONS):
        zero = 80 + gap * n + 130
        X, Y = lambda d: left + (d + sea_m) * kx, lambda z: zero - z * kz
        a, b = (cx - sea_m * r2, cy - sea_m * r2), (cx + land_m * r2, cy + land_m * r2)
        out.append('<text x="20" y="%d" font-size="14" font-weight="600" fill="#222">%s. %s</text>' % (80 + gap * n + 12, name, title))
        for g in (-20, -10, 0, 10, 20):
            out.append('<path d="M%d %.1fH%d" stroke="#e8e8e8"/><text x="%d" y="%.1f" font-size="11" fill="#777" text-anchor="end">%d m</text>' % (left, Y(g), width - 30, left - 6, Y(g) + 4, g))
        out.append('<path d="M%d %.1fH%.1f" stroke="#2a78d6" stroke-width="1.6" stroke-dasharray="5 4"/>' % (left, Y(-19.36), X(-sea_m + 330)))
        for q in s.inp.buildings:
            cuts = []
            for i, p in enumerate(q["rings"][0]):
                o = q["rings"][0][i - 1]
                u, w = gm.orient(a, b, o), gm.orient(a, b, p)
                if (u > 0) != (w > 0):
                    f = u / (u - w)
                    cuts.append(((o[0] + (p[0] - o[0]) * f - cx) + (o[1] + (p[1] - o[1]) * f - cy)) * r2)
            cuts.sort()
            z0 = base[q["id"]][1] / 1000.0
            for d0, d1 in zip(cuts[::2], cuts[1::2]):
                if -sea_m < d0 and d1 < land_m:
                    out.append('<rect x="%.1f" y="%.1f" width="%.1f" height="%.1f" fill="#c9cdd3" fill-opacity="0.5" stroke="#8b929b" stroke-width="0.8"/>' % (X(d0), Y(z0 + q["h"]), (d1 - d0) * kx, q["h"] * kz))
        for net, up, wide in ((tin, [p[2] for p in P], 4.0), (road, [p[2] / 1000.0 for p in s.inp.road_mm], 5.0)):
            for t, w0, w1 in net.along(a, b):
                e = []
                for q in (w0, w1):
                    x, y = (sum(q[i] * net.xy[net.tris[t][i]][c] for i in range(3)) for c in (0, 1))
                    e += [X(((x - cx) + (y - cy)) * r2), Y(sum(q[i] * up[net.tris[t][i]] for i in range(3)))]
                c = tuple(int(v * 0.85) for v in COLORS[tris[t][0]]) if net is tin else (20, 20, 20)
                out.append('<path d="M%.2f %.2fL%.2f %.2f" stroke="rgb(%d,%d,%d)" stroke-width="%.1f"/>' % (tuple(e) + c + (wide,)))
    path = os.path.join(folder, "beach_sections.svg")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "</svg>")
    return path
