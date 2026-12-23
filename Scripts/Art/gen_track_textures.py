#!/usr/bin/env python3
"""테스트 트랙용 절차적 텍스처 생성기 (WD-033, 그래픽 개편 2차).

WD-040: 표면의 잔 무늬(아스팔트·잔디·자갈·콘크리트)는 CC0 사진 텍스처(Art/ThirdParty)로 바꿨다. 여기서는
넓은 얼룩(T_WD_Macro)과 바다 잔물결 노멀(T_WD_Water_N)만 만든다 — 시드가 텍스처마다 따로라 이 둘의 픽셀은 예전과 같다.

표준 라이브러리만 쓴다 (이 Mac 과 UE 내장 Python 에 numpy·PIL 이 없다). PNG 는 zlib 로 직접 쓴다.
모든 텍스처는 가로·세로로 이음매 없이 반복된다(격자 잡음의 주기를 텍스처 크기에 맞춘다).
고정 시드라 다시 실행하면 같은 픽셀이 나온다 — 끝에 픽셀 SHA-256 을 출력한다.

    python3 Scripts/Art/gen_track_textures.py            # Art/Generated/Track/*.png
    python3 Scripts/Art/gen_track_textures.py <폴더>     # 다른 폴더에 (대조용)

이 파일이 원본이다. 결과 PNG 는 Scripts/Editor/create_track_materials.py 가 /Game/Track/Textures 로 임포트한다.

채널 규약
  *_N (노멀맵, DirectX 식 초록)
  T_WD_Macro (선형): R·G = 서로 다른 저주파 얼룩, B = 한 방향으로 늘어난 줄무늬(타이어 자국·물때)
"""
import hashlib
import math
import os
import random
import struct
import sys
import zlib


# ---------------------------------------------------------------- PNG

def write_png(path, size, rgb):
    """rgb: 길이 size*size*3 의 bytes (행 우선, 위에서 아래)."""
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)
    stride = size * 3
    raw = b"".join(b"\x00" + rgb[y * stride:(y + 1) * stride] for y in range(size))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 2, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(raw, 9)))
        f.write(chunk(b"IEND", b""))


def pack_rgb(r, g, b):
    """0~1 실수 리스트 3개 → bytes."""
    out = bytearray(len(r) * 3)
    out[0::3] = bytes([0 if v <= 0.0 else 255 if v >= 1.0 else int(v * 255.0 + 0.5) for v in r])
    out[1::3] = bytes([0 if v <= 0.0 else 255 if v >= 1.0 else int(v * 255.0 + 0.5) for v in g])
    out[2::3] = bytes([0 if v <= 0.0 else 255 if v >= 1.0 else int(v * 255.0 + 0.5) for v in b])
    return bytes(out)


# ---------------------------------------------------------------- 잡음

def value_noise(n, cells_x, cells_y, rng):
    """주기 격자 값 잡음 (0~1). cells 는 텍스처 한 변에 들어가는 격자 수 — 반복되므로 이음매가 없다."""
    lat = [[rng.random() for _ in range(cells_x)] for _ in range(cells_y)]
    xs = []
    for x in range(n):
        fx = x * cells_x / n
        i0 = int(fx)
        t = fx - i0
        xs.append((i0 % cells_x, (i0 + 1) % cells_x, t * t * (3.0 - 2.0 * t)))
    out = []
    for y in range(n):
        fy = y * cells_y / n
        j0 = int(fy)
        t = fy - j0
        t = t * t * (3.0 - 2.0 * t)
        a = lat[j0 % cells_y]
        b = lat[(j0 + 1) % cells_y]
        v = [p + (q - p) * t for p, q in zip(a, b)]
        out.extend([v[i] + (v[j] - v[i]) * tx for i, j, tx in xs])
    return out


def fbm(n, cells, octaves, rng, gain=0.5, aniso=(1, 1)):
    """여러 옥타브를 더한 잡음, 0~1 로 정규화."""
    total = [0.0] * (n * n)
    amp = 1.0
    norm = 0.0
    c = cells
    for _ in range(octaves):
        cx = min(n, max(1, c * aniso[0]))
        cy = min(n, max(1, c * aniso[1]))
        layer = value_noise(n, cx, cy, rng)
        total = [t + amp * v for t, v in zip(total, layer)]
        norm += amp
        amp *= gain
        c *= 2
    inv = 1.0 / norm
    return [t * inv for t in total]


def worley(n, cells, rng, jitter=0.9):
    """주기 보로노이: (가장 가까운 점까지의 거리 0~1, 그 점의 무작위 값)."""
    pts = [[(rng.random() * jitter + (1 - jitter) * 0.5, rng.random() * jitter + (1 - jitter) * 0.5, rng.random())
            for _ in range(cells)] for _ in range(cells)]
    dist = [0.0] * (n * n)
    ident = [0.0] * (n * n)
    scale = cells / n
    for y in range(n):
        fy = y * scale
        cy = int(fy)
        row = y * n
        for x in range(n):
            fx = x * scale
            cx = int(fx)
            best = 9.0
            bid = 0.0
            for oy in (-1, 0, 1):
                prow = pts[(cy + oy) % cells]
                dy0 = cy + oy - fy
                for ox in (-1, 0, 1):
                    px, py, pid = prow[(cx + ox) % cells]
                    dx = cx + ox + px - fx
                    dy = dy0 + py
                    d = dx * dx + dy * dy
                    if d < best:
                        best = d
                        bid = pid
            dist[row + x] = math.sqrt(best)
            ident[row + x] = bid
    return dist, ident


def clamp01(v):
    return 0.0 if v < 0.0 else 1.0 if v > 1.0 else v


def normal_from_height(n, h, strength):
    """높이(0~1) → 노멀맵 RGB(0~1). 가장자리는 반대편으로 이어서 미분한다(반복 유지)."""
    r = [0.0] * (n * n)
    g = [0.0] * (n * n)
    b = [0.0] * (n * n)
    for y in range(n):
        row = y * n
        up = ((y - 1) % n) * n
        dn = ((y + 1) % n) * n
        for x in range(n):
            xl = (x - 1) % n
            xr = (x + 1) % n
            dx = (h[row + xr] - h[row + xl]) * strength
            dy = (h[dn + x] - h[up + x]) * strength
            inv = 1.0 / math.sqrt(dx * dx + dy * dy + 1.0)
            r[row + x] = 0.5 - 0.5 * dx * inv
            g[row + x] = 0.5 - 0.5 * dy * inv
            b[row + x] = 0.5 + 0.5 * inv
    return pack_rgb(r, g, b)


# ---------------------------------------------------------------- 표면별

def make_macro(n, rng):
    """반복을 깨는 저주파 얼룩. 40 m·170 m 등 큰 크기로 쓴다."""
    r = fbm(n, 3, 5, rng, gain=0.55)
    g = fbm(n, 5, 5, rng, gain=0.6)
    b = fbm(n, 4, 4, rng, gain=0.6, aniso=(1, 12))  # U 방향으로 길게 늘어난 줄

    def stretch(vals):
        lo = min(vals)
        hi = max(vals)
        k = 1.0 / (hi - lo)
        return [(v - lo) * k for v in vals]
    return pack_rgb(stretch(r), stretch(g), stretch(b))


def make_water(n, rng):
    """바다 잔물결 노멀."""
    a = fbm(n, 8, 5, rng, gain=0.55, aniso=(1, 2))
    ridged = [1.0 - abs(v * 2.0 - 1.0) for v in a]
    b = fbm(n, 12, 4, rng, gain=0.5)
    height = [0.6 * r + 0.4 * v for r, v in zip(ridged, b)]
    return normal_from_height(n, height, 3.0)


# ---------------------------------------------------------------- 실행

def main():
    root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    out_dir = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "Art", "Generated", "Track")
    os.makedirs(out_dir, exist_ok=True)
    digest = hashlib.sha256()

    def emit(name, size, data):
        write_png(os.path.join(out_dir, name + ".png"), size, data)
        digest.update(name.encode() + data)
        print("  %-22s %4d x %-4d" % (name, size, size))

    print("텍스처 생성: " + out_dir)
    # 표면마다 시드를 따로 둔다: 하나를 고쳐도 다른 텍스처가 바뀌지 않게.
    emit("T_WD_Macro", 512, make_macro(512, random.Random(33005)))
    emit("T_WD_Water_N", 512, make_water(512, random.Random(33006)))
    print("픽셀 SHA-256: " + digest.hexdigest())


if __name__ == "__main__":
    main()
