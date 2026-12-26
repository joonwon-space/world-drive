#!/usr/bin/env python3
"""USGS 3DEP 높이 격자를 받는다 (WD-078 1c, CEO 승인 2026-12-26: 요청 1회, 이미 썼다).

기본은 예정만 출력한다. 실제 요청은 --send 를 줄 때 한 번뿐이고, 결과 파일이 이미 있으면 거부한다. 자동 재시도는 없다.
  python3 -I Scripts/Data/fetch_elevation_grid.py                 # 무엇을 요청할지만
  python3 -I Scripts/Data/fetch_elevation_grid.py --pack <tif>    # 이미 받은 TIFF 를 우리 파일로 (네트워크 없음)
  python3 -I Scripts/Data/fetch_elevation_grid.py --verify        # 기존 점 조회 1,168개와 대조 (네트워크 없음)
"""
import datetime
import hashlib
import json
import os
import statistics
import sys
import urllib.parse
import urllib.request

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
sys.dont_write_bytecode = True
import elevation_grid as eg  # noqa: E402
import road_surface as rs  # noqa: E402

ENDPOINT = "https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer/exportImage"
PARAMETERS = {"bbox": "-118.5152,34.0034,-118.4871,34.0284", "bboxSR": "4326", "imageSR": "4326", "size": "2594,2773", "adjustAspectRatio": "false", "format": "tiff",
              "pixelType": "F32", "compression": "None", "interpolation": "RSP_BilinearInterpolation", "f": "image"}
USER_AGENT = "world-drive-data-fetch/1.0"
CACHES = [os.path.join(rs.ROOT, "Data", "Roads", n) for n in ("usgs_3dep_elevation_cache.json", "usgs_3dep_elevation_cache_downtown.json")]


def save(raw, fetched):
    about = {"endpoint": ENDPOINT, "parameters": PARAMETERS, "fetched": fetched, "tiff_bytes": len(raw), "tiff_sha256": hashlib.sha256(raw).hexdigest(),
             "credit": "USGS National Map 3D Elevation Program (3DEP). December 22, 2026."}
    data = eg.pack(raw, about)
    os.makedirs(os.path.dirname(eg.PATH), exist_ok=True)
    with open(eg.PATH, "wb") as f:
        f.write(data)
    print("저장:", eg.PATH, len(data), "바이트")


def verify():
    """점 조회(EPQS)로 받은 값과의 차이 (m)."""
    grid, out = eg.Grid(), []
    for path in CACHES:
        with open(path, encoding="utf-8") as f:
            for key, h in json.load(f).items():
                lon, lat = (float(v) for v in key.split(","))
                z = grid.ortho(rs.enu(lon, lat, rs.ORIGIN_LLH[2])[:2])
                if z is not None:
                    out.append(z - h)
    return out


def main():
    args = sys.argv[1:]
    url = ENDPOINT + "?" + urllib.parse.urlencode(PARAMETERS)
    if args[:1] == ["--verify"]:
        d = verify()
        a = sorted(abs(v) for v in d)
        print("점 %d, 부호 있는 중앙 %.4f, 절대 중앙 %.4f, 95%% %.4f, 최대 %.4f m" % (len(d), statistics.median(d), statistics.median(a), a[int(len(a) * 0.95)], a[-1]))
        return
    if os.path.exists(eg.PATH):
        sys.exit("이미 있다 — 다시 받거나 덮어쓰지 않는다: " + eg.PATH)
    if args[:1] == ["--pack"]:
        with open(args[1], "rb") as f:
            raw = f.read()
        save(raw, args[2] if len(args) > 2 else "미상")
        return
    print("요청 1회:", url)
    if args != ["--send"]:
        print("요청하지 않았다 (--send 없음)")
        return
    with urllib.request.urlopen(urllib.request.Request(url, headers={"User-Agent": USER_AGENT}), timeout=180) as r:
        raw = r.read()
    save(raw, datetime.datetime.now(datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"))


if __name__ == "__main__":
    main()
