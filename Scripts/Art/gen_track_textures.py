#!/usr/bin/env python3
"""테스트 트랙용 절차적 텍스처 생성기 (WD-033, 그래픽 개편 2차).

표준 라이브러리만 쓴다 (이 Mac 과 UE 내장 Python 에 numpy·PIL 이 없다). PNG 는 zlib 로 직접 쓴다.
모든 텍스처는 가로·세로로 이음매 없이 반복된다(격자 잡음의 주기를 텍스처 크기에 맞춘다).
고정 시드라 다시 실행하면 같은 픽셀이 나온다 — 끝에 픽셀 SHA-256 을 출력한다.

    python3 Scripts/Art/gen_track_textures.py            # Art/Generated/Track/*.png
    python3 Scripts/Art/gen_track_textures.py <폴더>     # 다른 폴더에 (대조용)

이 파일이 원본이다. 결과 PNG 는 Scripts/Editor/create_track_materials.py 가 /Game/Track/Textures 로 임포트한다.

채널 규약
  *_D (선형, sRGB 아님):  R = 밝기 변주(0.5 가 중립)  G = 거칠기  B = 틈·골(1 = 솟은 곳)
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

def make_asphalt(n, rng):
    """새 아스팔트: 어두운 역청 사이로 잔 골재가 살짝 솟아 있다. 2 m 에 한 번 반복하도록 쓴다.

    WD-036: 낮은 해 아래에서 사포·모래처럼 보였다(화면 검수). 밝은 알갱이·밝기 대비·거칠기 대비·노멀 세기를 줄였다.
    """
    fine = value_noise(n, n // 3, n // 3, rng)
    mid = value_noise(n, n // 6, n // 6, rng)
    grit = value_noise(n, n // 2, n // 2, rng)
    low = fbm(n, 6, 3, rng)
    stones = [clamp01((0.5 * a + 0.32 * b + 0.18 * c - 0.44) * 5.0) for a, b, c in zip(fine, mid, grit)]
    # 밝은 골재 알갱이는 드물게
    bright = [clamp01((c - 0.78) * 6.0) * clamp01((a - 0.5) * 4.0) for a, c in zip(fine, grit)]
    height = [0.85 * s + 0.15 * l for s, l in zip(stones, low)]
    lum = [0.5 + (s - 0.5) * 0.16 + (l - 0.5) * 0.22 + br * 0.10 for s, l, br in zip(stones, low, bright)]
    rough = [0.74 - 0.09 * s + (l - 0.5) * 0.10 for s, l in zip(stones, low)]
    cavity = [0.55 + 0.45 * s for s in stones]
    return pack_rgb(lum, rough, cavity), normal_from_height(n, height, 0.75)


def make_grass(n, rng):
    """짧게 깎은 잔디: 잔 결 + 방향이 다른 줄기 무늬."""
    blades_a = fbm(n, 16, 3, rng, aniso=(8, 1))
    blades_b = fbm(n, 16, 3, rng, aniso=(1, 8))
    fine = value_noise(n, n // 2, n // 2, rng)
    clump = fbm(n, 5, 3, rng)
    height = [0.35 * a + 0.35 * b + 0.30 * f for a, b, f in zip(blades_a, blades_b, fine)]
    lum = [0.5 + (h - 0.5) * 0.9 + (c - 0.5) * 0.10 for h, c in zip(height, clump)]
    rough = [0.92 - 0.10 * h for h in height]
    # B: 마른 풀(노란 기) 정도
    dry = [clamp01((c - 0.45) * 2.2) * 0.3 + f * 0.7 for c, f in zip(clump, fine)]
    return pack_rgb(lum, rough, dry), normal_from_height(n, height, 3.0)


def make_gravel(n, rng):
    """자갈 런오프: 둥근 자갈(보로노이) + 틈."""
    dist, ident = worley(n, 40, rng)
    dist2, ident2 = worley(n, 90, rng)
    low = fbm(n, 4, 3, rng)
    big = [clamp01(1.0 - d * 1.55) for d in dist]
    small = [clamp01(1.0 - d * 1.6) for d in dist2]
    height = [max(b ** 0.6, s ** 0.6 * 0.55) for b, s in zip(big, small)]
    lum = [0.5 + (i - 0.5) * 0.55 * clamp01(b * 3.0) + (i2 - 0.5) * 0.25 + (h - 0.6) * 0.45 + (l - 0.5) * 0.2
           for i, i2, b, h, l in zip(ident, ident2, big, height, low)]
    rough = [0.97 - 0.12 * h for h in height]
    return pack_rgb(lum, rough, height), normal_from_height(n, height, 4.0)


def make_concrete(n, rng):
    """타설 콘크리트: 넓은 얼룩 + 잔 기공."""
    low = fbm(n, 3, 5, rng)
    fine = value_noise(n, n // 2, n // 2, rng)
    pores_src = value_noise(n, n // 4, n // 4, rng)
    pores = [clamp01((p - 0.80) * 9.0) for p in pores_src]
    streak = fbm(n, 4, 3, rng, aniso=(8, 1))  # 세로로 흐른 물때 (U 방향으로 촘촘, V 방향으로 길다)
    height = [0.6 + (l - 0.5) * 0.25 + (f - 0.5) * 0.12 - p * 0.5 for l, f, p in zip(low, fine, pores)]
    lum = [0.5 + (l - 0.5) * 0.55 + (f - 0.5) * 0.12 - p * 0.30 - clamp01((s - 0.55) * 2.5) * 0.18
           for l, f, p, s in zip(low, fine, pores, streak)]
    rough = [0.82 + (l - 0.5) * 0.16 + p * 0.10 for l, p in zip(low, pores)]
    cavity = [1.0 - p for p in pores]
    return pack_rgb(lum, rough, cavity), normal_from_height(n, height, 1.6)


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
    d, nrm = make_asphalt(1024, random.Random(33001))
    emit("T_WD_Asphalt_D", 1024, d)
    emit("T_WD_Asphalt_N", 1024, nrm)
    d, nrm = make_grass(512, random.Random(33002))
    emit("T_WD_Grass_D", 512, d)
    emit("T_WD_Grass_N", 512, nrm)
    d, nrm = make_gravel(512, random.Random(33003))
    emit("T_WD_Gravel_D", 512, d)
    emit("T_WD_Gravel_N", 512, nrm)
    d, nrm = make_concrete(512, random.Random(33004))
    emit("T_WD_Concrete_D", 512, d)
    emit("T_WD_Concrete_N", 512, nrm)
    emit("T_WD_Macro", 512, make_macro(512, random.Random(33005)))
    emit("T_WD_Water_N", 512, make_water(512, random.Random(33006)))
    print("픽셀 SHA-256: " + digest.hexdigest())


if __name__ == "__main__":
    main()
