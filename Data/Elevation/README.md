# 높이 격자 (다운타운 산타모니카)

`santa_monica_3dep_cm.bin` — USGS 3DEP 의 지표 높이. WD-078 1c 의 땅(`Content/WorldData/Ground`)이 여기서 나온다. **게임은 읽지 않는다.**

- **출처·라이선스**: U.S. Geological Survey, National Map 3D Elevation Program (3DEP). **미국 퍼블릭 도메인.** 서비스가 적어 둔 문구: "USGS National Map 3D Elevation Program (3DEP). December 22, 2026."
- **받은 때**: 2026-12-26 18:38 KST, GET 1회 (CEO 승인 2026-12-26). HTTP 200, `image/tiff`, 28,316,054바이트, SHA-256 `b3b87d62f55659934f044c7c6b3f1801263ca943bba5847b6c018a1ebe5f38d2`. **다시 받지 않는다.** 원본 TIFF 는 저장소에 없다(증거 폴더 `Saved/Evidence/WD-078/usgs-grid/`).
- **주소**: `https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer/exportImage`
- **파라미터**: `bbox=-118.5152,34.0034,-118.4871,34.0284`, `bboxSR=4326`, `imageSR=4326`, `size=2594,2773`, `adjustAspectRatio=false`, `format=tiff`, `pixelType=F32`, `compression=None`, `interpolation=RSP_BilinearInterpolation`, `f=image`. User-Agent `world-drive-data-fetch/1.0`. `mosaicRule` 과 `noData` 는 정하지 않아 서비스 기본값이다.
- **격자**: 2594 × 2773칸, 한 칸 약 1 m, 경위도(EPSG:4326). **1 m 는 요청한 간격이다. 원본 DEM 의 해상도와 측량 연도는 미확인이다.**

## 확인한 것

- **수직 기준**: 서비스 문서에 적혀 있지 않다. 따로 받아 둔 USGS 점 조회(EPQS, NAVD88 m) 1,168점과 대조해 같은 기준으로 본다: 부호 있는 중앙 -0.1 cm, 절대 중앙 0.6 cm, 95% 2.1 cm, 최대 6.5 cm (`fetch_elevation_grid.py --verify`. 원본 TIFF 로는 -0.07 / 0.6 / 2.0 / 6.3 cm).
- 위의 대조는 **같은 USGS 자료끼리**라 자료 자체가 맞는지는 말해 주지 않는다. NAD83 과 WGS84 의 차이(수평 약 1 m 일 수 있음, 어림)는 다루지 않는다.
- **값 없는 칸**: 210,786칸(원본의 ±3e38 이 205,620칸, 그 경계에 섞인 -5 ~ 75 m 밖의 값이 나머지). 모든 칸의 자리를 보니 전부 물가에서 580 m 넘게 떨어진 바다다. 땅에는 영향이 없다.
- **수면**은 정표고 -0.04 m 로 평평하다. 물속의 깊이는 없다.
- **지표만 담았다.** 부두와 그 다리, I-10 을 넘는 Main St·4th St 다리는 없고 그 아래의 땅이 나온다. California Incline 은 노면이 들어 있다.

## 형식

첫 줄은 JSON 머리글(폭, 높이, 서쪽·북쪽 끝, 간격, 출처)이고, 줄바꿈 뒤는 zlib 로 누른 16비트 정수다. 값은 정표고 cm(반올림, 손실 최대 5 mm), 값 없음은 -32768. 행마다 왼쪽 칸과의 차이(65,536 의 나머지)를 리틀 엔디언으로 적었다. 칸의 값은 칸의 가운데에 있다. 읽는 것은 `Scripts/Data/elevation_grid.py`.

28 MB 가 3 MB 가 되어 Git LFS 를 쓰지 않는다.
