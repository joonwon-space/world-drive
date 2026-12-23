# Art/ThirdParty — 내려받은 공개 에셋 목록 (WD-040)

CEO 승인(2026-12-23) 범위: **Poly Haven(polyhaven.com)과 ambientCG(ambientcg.com) 두 곳의 CC0 에셋만.**
여기 있는 파일은 전부 그 두 곳에서 받은 원본 그대로다(고치지 않았다). 다른 곳에서 받은 것은 없다.

- 라이선스: 전부 **CC0 1.0 Universal**(퍼블릭 도메인 기증 — 출처 표시 의무 없음, 재배포·상업 이용 가능).
  확인 방법: Poly Haven 은 에셋 페이지마다 "CC0 License" 표기와 페이지 메타데이터의 라이선스 링크
  (`https://creativecommons.org/publicdomain/zero/1.0/`)를, ambientCG 는 에셋 페이지의 "All assets are released under the
  Creative Commons CC0 license" 문구를 2026-12-23 에 확인했다.
- 받은 날짜: 전부 **2026-12-23**.
- 받은 방법: Poly Haven 공개 API(`https://api.polyhaven.com/files/<에셋>`)가 알려 준 직접 주소(`https://dl.polyhaven.org/...`)에서
  파일 하나씩. API 가 준 크기·MD5 와 대조했다. ambientCG 는 공개 주소 `https://ambientcg.com/get?file=Grass005_2K-JPG.zip`
  (사이트가 자기 내려받기 서버 `acg-download.struffelproductions.com` 으로 넘긴다). 로그인·API 키·개인 정보 없이 받았다.
- 실행 파일·스크립트는 받지 않았다. ambientCG 압축 파일(39,523,019 바이트)은 빈 폴더에서 목록을 확인한 뒤 JPG 넷만 꺼냈고,
  함께 들어 있던 `.usdc`·`.mtlx`·`.blend`·`.tres`·미리보기 PNG·Displacement·NormalGL 은 꺼내지 않았으며 압축 파일은 지웠다.
- 임포트: `./Scripts/mac-import-thirdparty-assets.sh` → `Content/ThirdParty/<출처>/<에셋>/` (에디터 Python
  `Scripts/Editor/import_thirdparty_assets.py` 가 원본). 노면·건물 머티리얼은 `./Scripts/mac-create-track-assets.sh` 가 만든다.
- 노멀맵은 DirectX 식(`nor_dx`, `NormalDX`)을 받았다 — 언리얼과 같은 방식이라 뒤집지 않는다.
- 모델의 glTF 는 `_1k` 판이고 안에 적힌 텍스처(`textures/..._1k.jpg`)는 받지 않았다: 임포트는 메시만 읽고, 텍스처는 아래 표의
  파일을 따로 임포트해 우리 머티리얼(`/Game/ThirdParty/Materials`)에 붙인다.

## 합계

저장소에 있는 원본: 에셋 9개, 파일 35개, **94,183,283 바이트 (89.8 MB)** — 예산 300 MB.

| 에셋 | 출처 | 종류 | 크기(바이트) | 쓰는 곳 |
|---|---|---|---:|---|
| Asphalt Track (`asphalt_track`) | Poly Haven — https://polyhaven.com/a/asphalt_track | 텍스처 | 9,936,856 | 노면 아스팔트 (M_WD_Track) |
| Gravel Floor 02 (`gravel_floor_02`) | Poly Haven — https://polyhaven.com/a/gravel_floor_02 | 텍스처 | 14,786,218 | 자갈 런오프 (M_WD_Track) |
| Concrete Wall 007 (`concrete_wall_007`) | Poly Haven — https://polyhaven.com/a/concrete_wall_007 | 텍스처 | 8,255,976 | 방호벽(M_WD_Barrier), 피트 건물·관중석·기초(M_WD_Concrete) |
| Painted Metal Shutter (`painted_metal_shutter`) | Poly Haven — https://polyhaven.com/a/painted_metal_shutter | 텍스처 | 1,960,360 | 피트 건물 차고 문 (M_WD_Shutter) |
| Corrugated Iron 03 (`corrugated_iron_03`) | Poly Haven — https://polyhaven.com/a/corrugated_iron_03 | 텍스처 | 1,326,701 | 피트 건물·관중석 지붕과 처마 띠 (M_WD_Roof) |
| Searsia Lucida (`searsia_lucida`) | Poly Haven — https://polyhaven.com/a/searsia_lucida | 모델 + 텍스처 | 24,906,507 | 덤불 — 변형 a·b·c·d 는 3 배쯤 키워 작은 나무로, e·f·g 는 낮은 관목으로 (둔덕·안쪽 필드) |
| Boulder 01 (`boulder_01`) | Poly Haven — https://polyhaven.com/a/boulder_01 | 모델 + 텍스처 | 5,775,748 | 둔덕·안쪽 필드의 바위 |
| Old Tyre (`old_tyre`) | Poly Haven — https://polyhaven.com/a/old_tyre | 모델 + 텍스처 | 2,246,647 | 곡선 바깥 가드레일 앞 타이어 더미 |
| Grass 005 (`Grass005`) | ambientCG — https://ambientcg.com/a/Grass005 | 텍스처 | 24,988,270 | 노면 주변 잔디(M_WD_Track), 둔덕·땅 밖 지형(M_WD_Terrain) |

## 에셋별 파일

### Asphalt Track — `PolyHaven/asphalt_track/`

- 출처 페이지: https://polyhaven.com/a/asphalt_track
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 노면 아스팔트 (M_WD_Track)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `asphalt_track_arm_2k.jpg` | 2,469,962 | 2048x2048 |
| `asphalt_track_diff_2k.jpg` | 3,779,263 | 2048x2048 |
| `asphalt_track_nor_dx_2k.jpg` | 3,687,631 | 2048x2048 |

### Gravel Floor 02 — `PolyHaven/gravel_floor_02/`

- 출처 페이지: https://polyhaven.com/a/gravel_floor_02
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 자갈 런오프 (M_WD_Track)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `gravel_floor_02_arm_2k.jpg` | 4,204,438 | 2048x2048 |
| `gravel_floor_02_diff_2k.jpg` | 4,698,557 | 2048x2048 |
| `gravel_floor_02_nor_dx_2k.jpg` | 5,883,223 | 2048x2048 |

### Concrete Wall 007 — `PolyHaven/concrete_wall_007/`

- 출처 페이지: https://polyhaven.com/a/concrete_wall_007
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 방호벽(M_WD_Barrier), 피트 건물·관중석·기초(M_WD_Concrete)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `concrete_wall_007_arm_2k.jpg` | 2,760,239 | 2048x2048 |
| `concrete_wall_007_diff_2k.jpg` | 2,926,629 | 2048x2048 |
| `concrete_wall_007_nor_dx_2k.jpg` | 2,569,108 | 2048x2048 |

### Painted Metal Shutter — `PolyHaven/painted_metal_shutter/`

- 출처 페이지: https://polyhaven.com/a/painted_metal_shutter
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 피트 건물 차고 문 (M_WD_Shutter)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `painted_metal_shutter_arm_1k.jpg` | 606,809 | 1024x1024 |
| `painted_metal_shutter_diff_1k.jpg` | 627,333 | 1024x1024 |
| `painted_metal_shutter_nor_dx_1k.jpg` | 726,218 | 1024x1024 |

### Corrugated Iron 03 — `PolyHaven/corrugated_iron_03/`

- 출처 페이지: https://polyhaven.com/a/corrugated_iron_03
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 피트 건물·관중석 지붕과 처마 띠 (M_WD_Roof)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `corrugated_iron_03_arm_1k.jpg` | 322,655 | 1024x1024 |
| `corrugated_iron_03_diff_1k.jpg` | 479,372 | 1024x1024 |
| `corrugated_iron_03_nor_dx_1k.jpg` | 524,674 | 1024x1024 |

### Searsia Lucida — `PolyHaven/searsia_lucida/`

- 출처 페이지: https://polyhaven.com/a/searsia_lucida
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 덤불 — 변형 a·b·c·d 는 3 배쯤 키워 작은 나무로, e·f·g 는 낮은 관목으로 (둔덕·안쪽 필드)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `searsia_lucida.bin` | 17,913,396 | — |
| `searsia_lucida_1k.gltf` | 31,443 | — |
| `searsia_lucida_alpha_2k.png` | 126,913 | 2048x2048 |
| `searsia_lucida_arm_2k.jpg` | 2,029,933 | 2048x2048 |
| `searsia_lucida_diff_2k.jpg` | 1,797,791 | 2048x2048 |
| `searsia_lucida_nor_dx_2k.jpg` | 3,007,031 | 2048x2048 |

### Boulder 01 — `PolyHaven/boulder_01/`

- 출처 페이지: https://polyhaven.com/a/boulder_01
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 둔덕·안쪽 필드의 바위

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `boulder_01.bin` | 2,938,808 | — |
| `boulder_01_1k.gltf` | 2,773 | — |
| `boulder_01_arm_1k.jpg` | 659,386 | 1024x1024 |
| `boulder_01_diff_1k.jpg` | 987,467 | 1024x1024 |
| `boulder_01_nor_dx_1k.jpg` | 1,187,314 | 1024x1024 |

### Old Tyre — `PolyHaven/old_tyre/`

- 출처 페이지: https://polyhaven.com/a/old_tyre
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 곡선 바깥 가드레일 앞 타이어 더미

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `old_tyre.bin` | 84,160 | — |
| `old_tyre_1k.gltf` | 2,734 | — |
| `old_tyre_arm_1k.jpg` | 776,823 | 1024x1024 |
| `old_tyre_diff_1k.jpg` | 650,708 | 1024x1024 |
| `old_tyre_nor_dx_1k.jpg` | 732,222 | 1024x1024 |

### Grass 005 — `ambientCG/Grass005/`

- 출처 페이지: https://ambientcg.com/a/Grass005
- 라이선스: CC0 1.0 · 받은 날짜: 2026-12-23
- 쓰는 곳: 노면 주변 잔디(M_WD_Track), 둔덕·땅 밖 지형(M_WD_Terrain)

| 파일 | 크기(바이트) | 해상도 |
|---|---:|---|
| `Grass005_2K-JPG_AmbientOcclusion.jpg` | 4,167,608 | 2048x2048 |
| `Grass005_2K-JPG_Color.jpg` | 7,710,363 | 2048x2048 |
| `Grass005_2K-JPG_NormalDX.jpg` | 9,636,597 | 2048x2048 |
| `Grass005_2K-JPG_Roughness.jpg` | 3,473,702 | 2048x2048 |

## 받았다가 뺀 것 (저장소에 없다)

- **Shrub 02** (`shrub_02`, Poly Haven, https://polyhaven.com/a/shrub_02, CC0 1.0): glTF·bin·텍스처 넷(1K), 합계 2,044,475 바이트를
  2026-12-23 에 받아 임포트해 봤으나, 잎이 적은 가지형 식물이라 화면에서 앙상한 마른 가지로만 보여 쓰지 않기로 하고
  원본과 임포트 결과를 지웠다. 낮은 관목 자리는 Searsia Lucida 의 작은 변형(e·f·g)이 맡는다.

## 살펴봤지만 받지 않은 것

- Poly Haven 나무 모델(`jacaranda_tree` 삼각형 약 386만·glTF 버퍼 208 MB, `island_tree_02` 약 107만·41 MB, `tree_small_02` 95 MB):
  용량·삼각형 수가 예산을 넘어 받지 않았다. 큰 나무는 계속 엔진 템플릿의 `HillTree_02` 를 쓴다.
- HDRI: 받지 않았다(하늘은 실시간 구름·대기를 쓴다).
- 고르는 데 쓴 미리보기 그림(256 px)과 API 응답(JSON)은 저장소에 넣지 않았다.
