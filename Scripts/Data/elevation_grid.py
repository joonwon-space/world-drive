"""USGS 3DEP 높이 격자를 읽는다 (WD-078 1c). 원본과 형식: Data/Elevation/README.md. 네트워크를 쓰지 않는다.

파일: 머리글 한 줄(JSON) + 줄바꿈 + zlib(행마다 왼쪽 칸과의 차이, 16비트 정수 cm, 리틀 엔디언). 값 없음 = NONE.
"""
import array
import json
import os
import struct
import sys
import zlib

import road_surface as rs

PATH = os.path.join(rs.ROOT, "Data", "Elevation", "santa_monica_3dep_cm.bin")
NONE = -32768
ORTHO_TO_UP_M = -35.756 - rs.ORIGIN_LLH[2]        # 정표고(NAVD88) → 원점의 up. build_roads.py 의 지오이드고와 같은 값
VALID_M = (-5.0, 75.0)     # 이 밖은 값 없음. 원본의 값 없는 칸은 ±3e38 이고 그 경계에는 섞인 큰 값이 있다


def read_tiff(raw):
    """(폭, 높이, float 배열, 서쪽, 북쪽, dx, dy). 타일로 나뉘고 압축이 없는 F32 한 장짜리만."""
    if raw[:4] != b"II*\0":
        raise ValueError("리틀 엔디언 TIFF 가 아니다")
    at = struct.unpack_from("<I", raw, 4)[0]
    tags = {}
    for i in range(struct.unpack_from("<H", raw, at)[0]):
        p = at + 2 + 12 * i
        tag, kind, count = struct.unpack_from("<HHI", raw, p)
        code, size = {3: ("H", 2), 4: ("I", 4), 12: ("d", 8), 11: ("f", 4)}.get(kind, (None, 1))
        if code:
            q = p + 8 if size * count <= 4 else struct.unpack_from("<I", raw, p + 8)[0]
            tags[tag] = struct.unpack_from("<%d%s" % (count, code), raw, q)
    w, h, tw, th = (tags[t][0] for t in (256, 257, 322, 323))
    if tags[259][0] != 1 or tags[258][0] != 32 or tags[339][0] != 3:
        raise ValueError("압축 없는 F32 가 아니다")
    z = array.array("f", bytes(4 * w * h))
    across = -(-w // tw)
    for k, o in enumerate(tags[324]):
        a = array.array("f")
        a.frombytes(raw[o:o + tw * th * 4])
        if sys.byteorder == "big":
            a.byteswap()
        x, y = k % across * tw, k // across * th
        n = min(tw, w - x)
        for r in range(min(th, h - y)):
            z[(y + r) * w + x:(y + r) * w + x + n] = a[r * tw:r * tw + n]
    return w, h, z, tags[33922][3], tags[33922][4], tags[33550][0], tags[33550][1]


def pack(raw, about):
    """TIFF → 우리 파일의 바이트."""
    w, h, z, west, north, dx, dy = read_tiff(raw)
    cm = [round(v * 100) if VALID_M[0] < v < VALID_M[1] else NONE for v in z]
    step = array.array("H", ((cm[i] - (cm[i - 1] if i % w else 0)) & 65535 for i in range(w * h)))
    if sys.byteorder == "big":
        step.byteswap()
    head = dict(about, format="worlddrive-elevation-v1", width=w, height=h, west=west, north=north, dx=dx, dy=dy, unit="cm", none=NONE, none_count=cm.count(NONE))
    return (json.dumps(head, ensure_ascii=False, sort_keys=True) + "\n").encode() + zlib.compress(step.tobytes(), 9)


class Grid:
    CELL = 200.0    # ENU → 격자 칸의 변환을 이 간격으로 정확히 셈하고 사이는 이중 선형으로 (오차 1 mm 아래)

    def __init__(self, path=PATH):
        with open(path, "rb") as f:
            head, body = f.read().split(b"\n", 1)
        self.head = json.loads(head)
        self.w, self.h = self.head["width"], self.head["height"]
        step = array.array("H")
        step.frombytes(zlib.decompress(body))
        if sys.byteorder == "big":
            step.byteswap()
        cm = array.array("h", bytes(2 * len(step)))
        for r in range(self.h):
            v = 0
            for i in range(r * self.w, (r + 1) * self.w):
                v = (v + step[i]) & 65535
                cm[i] = v - 65536 if v > 32767 else v
        self.cm = cm
        self.nodes = {}

    def _node(self, i, j):
        got = self.nodes.get((i, j))
        if got is None:
            x, y = i * self.CELL, j * self.CELL
            lon, lat = rs.ORIGIN_LLH[0] + x / 92400.0, rs.ORIGIN_LLH[1] + y / 110900.0
            for _ in range(5):
                q = rs.enu(lon, lat, rs.ORIGIN_LLH[2])
                lon, lat = lon + (x - q[0]) / 92400.0, lat + (y - q[1]) / 110900.0
            got = self.nodes[i, j] = ((lon - self.head["west"]) / self.head["dx"] - 0.5, (self.head["north"] - lat) / self.head["dy"] - 0.5)
        return got

    def cell(self, p):
        """동·북(m) → 격자의 (열, 행). 정수가 칸의 가운데다."""
        x, y = p[0] / self.CELL, p[1] / self.CELL
        i, j = int(x // 1), int(y // 1)
        u, v = x - i, y - j
        a, b, c, d = self._node(i, j), self._node(i + 1, j), self._node(i, j + 1), self._node(i + 1, j + 1)
        return tuple((a[k] * (1 - u) + b[k] * u) * (1 - v) + (c[k] * (1 - u) + d[k] * u) * v for k in (0, 1))

    def ortho(self, p, clamp=False):
        """정표고 m. 범위 밖이나 값이 없으면 None. clamp 면 범위 밖은 가장 가까운 가장자리의 값."""
        x, y = self.cell(p)
        if clamp:
            x, y = min(max(x, 0.0), self.w - 1.001), min(max(y, 0.0), self.h - 1.001)
        i, j = int(x // 1), int(y // 1)
        if not (0 <= i < self.w - 1 and 0 <= j < self.h - 1):
            return None
        u, v, k = x - i, y - j, j * self.w + i
        a, b, c, d = self.cm[k], self.cm[k + 1], self.cm[k + self.w], self.cm[k + self.w + 1]
        if NONE in (a, b, c, d):
            return None
        return ((a * (1 - u) + b * u) * (1 - v) + (c * (1 - u) + d * u) * v) / 100.0

    def beyond(self, p):
        """격자의 범위에서 벗어난 거리 (대략 m). 안이면 0."""
        x, y = self.cell(p)
        return max(0.0, -x, x - self.w + 1.001, -y, y - self.h + 1.001)

    def nearest(self, p):
        """격자의 범위 안에서 p 에 가장 가까운 자리 (동·북)."""
        x, y = self.cell(p)
        ux, uy = self.cell((p[0] + 1.0, p[1]))
        vx, vy = self.cell((p[0], p[1] + 1.0))
        dx, dy = min(max(x, 0.0), self.w - 1.001) - x, min(max(y, 0.0), self.h - 1.001) - y
        a, b, c, d = ux - x, vx - x, uy - y, vy - y
        n = a * d - b * c
        return p[0] + (dx * d - b * dy) / n, p[1] + (a * dy - dx * c) / n
