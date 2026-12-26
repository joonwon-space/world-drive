#!/usr/bin/env python3
"""패키지 게임을 사람이 운전하도록 띄운다 — 실제 지도(다운타운 블록 도로망) / 예전 한 길 / 연습 코스 / 직접 만든 거리 견본 / 직접 만든 다운타운 (WD-049 · WD-052 · WD-076 · WD-078, CONSULT-043).

Windows 에서는 Scripts\\win-play-map.bat 이 엔진에 딸린 파이썬으로 이 파일을 부른다 (-I). 표준 라이브러리만 쓴다.

    play_map.py run --root <저장소> [map|v1|offline|street|city] [<패키지 폴더>]
    play_map.py mark-package --package <패키지 폴더>     (win-package.bat 이 모든 검사를 통과한 뒤 부른다)
    play_map.py check-package --package <폴더> --mode map|v1|street|city
    play_map.py classify-log <play.log> --mode map|v1|offline|street|city
    play_map.py check-staged --staged <패키지 안의 WorldDrive 폴더> --source <저장소>
        (패키징 스크립트가 부른다 — 주행면·그래프·과제 정의·고지·시험 표본이 스테이징됐고 원본과 같은 바이트인지. WD-052, TD-40)

모드 (WD-052 — 실제 지도의 기본 주행면이 다운타운 블록 도로망으로 바뀌었다):
    map      (인자 없음) 실제 지도 + 다운타운 블록 도로망 (?RoadSurface=santa_monica_surface 를 명시해 넘긴다).  network 는 같은 뜻 (예전 이름).
    v1       실제 지도 + 예전 한 길 — Ocean Ave 띠와 드라이브 루트 (?RoadSurface=v1).                              oceanave 는 같은 뜻.
    offline  연습 코스 (토큰을 읽지 않는다).
    street   직접 만든 거리 견본 (WD-076, ?StreetSample=1) — 오프라인. offline 처럼 토큰을 읽지 않고, 묻지 않고, 지도 서비스에 닿지 않는다.
             견본의 자료(건물 파일·도로망 주행면)가 없는 옛 패키지는 거부한다. 견본이 실제로 지어졌는지는 로그로 확인한다.
    city     직접 만든 다운타운 전체 (WD-078, ?CityDistrict=1) — 오프라인. street 와 같은 규칙이고, 필요한 자료는 건물 파일·땅 파일·도로망 주행면이다.
  주행면을 게임의 기본값에 맡기지 않고 늘 명시한다: 패키지의 설정([WorldDrive.World] RoadSurface=)이 무엇이든 요청한 면으로 열리고,
  로그로 그 면이 실제로 깔렸는지 확인한다 (아니면 종료 코드 5). 패키지의 기본값 자체는 패키지 자동화 시험(WorldDrive.World.DefaultRoadSurface)이 본다.
  도로망 주행면이 없거나 예전 것(차로 이음 이전 — NETWORK_SURFACE_LEVEL 미만)인 패키지로 map 을 켜면 **거부한다** — v1 로 몰래 바꾸지 않는다.
  그 패키지로 예전 한 길을 달리려면 v1 을 명시한다.

지키는 것:
  - 실제 지도(map·v1)는 패키지의 기능 표식(worlddrive-map-safe.txt)이 요구 수준 이상일 때만 연다.
    표식 확인은 토큰을 읽기 **전에** 한다 (CR-043-01: 요청 폭주 차단기 이전의 패키지에 토큰을 주지 않는다).
  - 토큰은 저장소의 Config/Secrets.ini 에서 읽어 **게임 프로세스의 환경에만** 넣는다 (이 파이썬의 환경·사용자·시스템
    환경변수는 바꾸지 않는다). 화면에 찍지 않는다. 단, 게임이 만드는 자식 프로세스는 환경을 물려받을 수 있고,
    Cesium 플러그인은 토큰이 거부되면 로그에 원문을 남길 수 있다 (KI-40) — 그래서 play.log 는 공유하지 않는다.
  - 결과를 구분해 종료 코드로 돌려준다 (CR-043-03). 로그 줄은 화면에 옮기지 않는다 (고정 문구와 분류만).
  - 공유용으로는 이번 실행의 drive*.csv 와 비밀 값이 없는 summary.txt, 그리고 share 안의 drive*.csv **만** 읽어 만든
    한국어 요약 drive-summary.txt (WD-060) 만 share 폴더에 모은다 (CR-043-02). play.log 의 글은 어디에도 옮기지 않는다.

종료 코드 (run):
  0  요청한 월드·주행면으로 시작했고 대체되지 않았다 (도로망 / 예전 한 길 / 연습 코스 / 거리 견본). 타일이 실제로 보였는지는 확인하지 않는다
  1  시작 전에 멈춤 (모르는 인자, 패키지 없음·거부, 취소, 폴더를 만들지 못함) 또는 게임 로그 없음
  2  토큰 파일이 없거나 토큰 줄이 비었다 (연습 코스로 대신 띄우지 않는다)
  3  실제 지도(또는 거리 견본)를 열었지만 연습 코스로 대체됐다
  4  실제 지도로 시작하지 않았다 / 어느 월드로 시작했는지 로그로 알 수 없다
  5  실제 지도는 열렸지만 요청한 주행면이 아니다 (map 인데 도로망이 깔리지 않음 / v1 인데 도로망이 깔림).
     street·city 인데 거리(도시)가 지어졌다는 줄이 없다 (견본을 모르는 옛 게임)
  그 밖   게임이 비정상 종료했다 — 게임의 종료 코드를 그대로 돌려준다
메시지는 ASCII 로만 쓴다 (Windows 콘솔 코드 페이지, win-test.bat 과 같은 이유). 예외 하나: 사람이 보는 콘솔(stdout 이 tty)이면
마지막 영어 줄 바로 아래에 같은 뜻의 한국어 한 줄을 더한다 (Windows 의 파이썬은 콘솔에 유니코드로 쓴다). 파이프·파일이면 영어 줄까지만.
어떻게 끝나든 **마지막 줄**은 "==> <무슨 일>. NEXT: <다음에 할 일>" 이다 (WD-070). 정상으로 달린 뒤에는 보낼 share 폴더의 경로가 여기 있다.
창을 붙들어 두는 일(--pause / --no-pause)은 배치 파일이 한다 — 여기서는 그 말을 받아 넘기기만 한다. 종료 코드는 바뀌지 않는다.
"""
import argparse
import datetime
import importlib.util
import os
import re
import shlex
import shutil
import subprocess
import sys

# ── 패키지 기능 표식 ────────────────────────────────────────────────────────────────
MARKER_NAME = "worlddrive-map-safe.txt"
PACKAGE_OK_NAME = "worlddrive-package-ok.txt"
# 실제 지도 안전 수준. 올리는 기준: 실제 지도 실행을 안전하게 만드는 게임 쪽 보호 장치(요청 제한, 요청 전 점검,
# 토큰 처리)가 새로 생기거나 바뀌어서 그 이전 패키지로는 실제 지도를 열면 안 될 때. 올리면 그 전에 만든 패키지는
# map·network 실행이 거부되고 다시 패키징해야 한다.
#   1 = WD-034 Cesium 콘텐츠 쿡 수정 + WD-038 요청 폭주 차단기·출처 표시 사전 점검 (+ WD-049 실제 지도 화면 프리셋)
MAP_SAFETY_LEVEL = 1
# 새 주행면 수준. 올리는 기준: 주행면 파일 형식이나 런타임이 바뀌어 이전 패키지가 새 주행면을 받지 못할 때,
# 또는 이전 패키지의 주행면으로 사람이 달리면 안 될 때.
#   1 = WD-046 새 주행면 런타임 (worlddrive-road-surface-v1, santa_monica_surface)
#   2 = WD-050 차로 이음 (주행면 generator_version 3 — 넓은 길의 바깥 차로를 그대로 가면 면 밖으로 떨어지던 결함을 고친 면).
#       WD-052 가 이 면을 실제 지도의 기본으로 바꿨다. 그 전의 면(수준 1)은 기본 실행(map)으로 열지 않는다.
NETWORK_SURFACE_LEVEL = 2
# 이 수준의 주행면 파일이 가져야 하는 generator_version 의 최소값 (mark-package 가 파일을 읽어 확인한다)
NETWORK_SURFACE_MIN_GENERATOR = 3
NETWORK_SURFACE_NAME = "santa_monica_surface"

GAME_REL = os.path.join("WorldDrive", "Binaries", "Win64", "WorldDrive.exe")
BUILD_LABEL_REL = os.path.join("WorldDrive", "Content", "WorldData", "BuildInfo", "build.txt")
SURFACE_REL = os.path.join("WorldDrive", "Content", "WorldData", "Roads", NETWORK_SURFACE_NAME + ".json")
STREET_DATA_REL = os.path.join("WorldDrive", "Content", "WorldData", "Buildings", "ocean_ave_sample.json")
CITY_DATA_REL = (os.path.join("WorldDrive", "Content", "WorldData", "Buildings", "santa_monica_downtown.json"),
                 os.path.join("WorldDrive", "Content", "WorldData", "Ground", "santa_monica_ground.json"))
PACKAGED_SECRETS_REL = os.path.join("WorldDrive", "Config", "Secrets.ini")

# 내부 모드. 인자는 별칭도 받는다 (ALIASES): network = map (WD-052 전의 이름), oceanave = v1.
MODES = ("map", "v1", "offline", "street", "city")
NO_MAP_SERVICE = ("offline", "street", "city")   # 토큰을 읽지 않고, 묻지 않고, 지도 서비스를 쓰지 않는 모드
ALIASES = {"network": "map", "oceanave": "v1"}
MODE_ARGS = MODES + tuple(ALIASES)


def normalize_mode(text):
    """인자 → 내부 모드. 모르는 값이면 빈 문자열."""
    t = (text or "").strip().lower()
    t = ALIASES.get(t, t)
    return t if t in MODES else ""


def _read_text(path):
    with open(path, "rb") as f:
        raw = f.read()
    if raw[:3] == b"\xef\xbb\xbf":
        raw = raw[3:]
    if raw[:2] in (b"\xff\xfe", b"\xfe\xff"):
        return raw.decode("utf-16", errors="replace")
    return raw.decode("utf-8", errors="replace")


def _build_label(package):
    path = os.path.join(package, BUILD_LABEL_REL)
    if not os.path.isfile(path):
        return ""
    lines = _read_text(path).splitlines()
    return lines[0].strip() if lines else ""


def _nonempty_file(path):
    return os.path.isfile(path) and os.path.getsize(path) > 0


def mark_package(package):
    """패키징이 끝난 폴더에 기능 표식을 쓴다. 빌드 표시가 없으면 쓰지 않는다 (어느 패키지의 표식인지 묶을 수 없다)."""
    label = _build_label(package)
    if not label:
        return False, "no build label in the package (%s)" % BUILD_LABEL_REL
    network = surface_level(os.path.join(package, SURFACE_REL))
    text = ("# WORLD DRIVE package features for real-map runs. Written by Scripts/Dev/play_map.py mark-package.\n"
            "map_safety_level=%d\nnetwork_surface_level=%d\nbuild=%s\n" % (MAP_SAFETY_LEVEL, network, label))
    path = os.path.join(package, MARKER_NAME)
    with open(path, "w", encoding="ascii", errors="replace", newline="\n") as f:
        f.write(text)
    return True, "map_safety_level=%d network_surface_level=%d" % (MAP_SAFETY_LEVEL, network)


def surface_level(path):
    """패키지에 든 도로망 주행면 파일의 수준: 없거나 비었으면 0, 차로 이음 이전의 면(generator_version < 3)이면 1, 아니면 NETWORK_SURFACE_LEVEL.
    파일 전체를 JSON 으로 읽지 않는다(수백 KB) — 머리의 "generator_version": N 만 찾는다. 못 찾으면 1 (예전 면으로 본다)."""
    if not _nonempty_file(path):
        return 0
    try:
        with open(path, "rb") as f:
            head = f.read(4096).decode("utf-8", errors="replace")
    except OSError:
        return 0
    m = re.search(r'"generator_version"\s*:\s*([0-9]{1,4})\b', head)
    return NETWORK_SURFACE_LEVEL if m and int(m.group(1)) >= NETWORK_SURFACE_MIN_GENERATOR else 1


def read_marker(package):
    path = os.path.join(package, MARKER_NAME)
    if not os.path.isfile(path):
        return None
    values = {}
    for line in _read_text(path).splitlines():
        line = line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        values[key.strip()] = value.strip()
    return values


def _level(values, key):
    text = values.get(key, "")
    return int(text) if re.fullmatch(r"[0-9]{1,4}", text) else -1


def check_package(package, mode):
    """(허용 여부, 이유). 토큰을 읽기 전에 부른다. offline·street·city 는 (지도 서비스를 쓰지 않으므로) 기능 표식을 요구하지 않는다."""
    if not os.path.isdir(package):
        return False, "package folder not found"
    if not os.path.isfile(os.path.join(package, PACKAGE_OK_NAME)):
        return False, "no %s - not a package that passed win-package.bat" % PACKAGE_OK_NAME
    if not os.path.isfile(os.path.join(package, GAME_REL)):
        return False, "packaged game executable not found (%s)" % GAME_REL
    # 패키지 안의 토큰 파일은 게임이 환경변수와 함께 읽는다 — 규칙(토큰은 환경변수로만) 위반이라 어느 모드든 거부한다.
    if os.path.exists(os.path.join(package, PACKAGED_SECRETS_REL)):
        return False, "the package holds %s - delete it (the token must come only from the environment)" % PACKAGED_SECRETS_REL
    if mode == "offline":
        return True, "offline"
    if mode == "street":
        if not _nonempty_file(os.path.join(package, STREET_DATA_REL)) or surface_level(os.path.join(package, SURFACE_REL)) < NETWORK_SURFACE_LEVEL:
            return False, "the package is older than the sample street (WD-076: %s and the current road surface are needed). Package again with Scripts\\win-package.bat" % (
                STREET_DATA_REL.replace(os.sep, "/"))
        return True, "sample street"
    if mode == "city":
        missing = [r for r in CITY_DATA_REL if not _nonempty_file(os.path.join(package, r))]
        if missing or surface_level(os.path.join(package, SURFACE_REL)) < NETWORK_SURFACE_LEVEL:
            return False, "the package is older than the self-made downtown (WD-078: %s and the current road surface are needed). Package again with Scripts\\win-package.bat" % (
                ", ".join(r.replace(os.sep, "/") for r in CITY_DATA_REL))
        return True, "self-made downtown"
    values = read_marker(package)
    if values is None:
        return False, ("no %s - the package is older than the request storm breaker check (WD-038/WD-049). "
                       "Package again with Scripts\\win-package.bat" % MARKER_NAME)
    level = _level(values, "map_safety_level")
    if level < MAP_SAFETY_LEVEL:
        return False, "map safety level %d is lower than required %d - package again" % (level, MAP_SAFETY_LEVEL)
    label = _build_label(package)
    if not label or values.get("build", "") != label:
        return False, "the feature marker does not belong to this package (build label differs) - package again"
    if mode == "map":
        # 도로망 주행면이 없거나 예전 것이면 거부한다 — 예전 한 길(v1)로 몰래 바꾸지 않는다 (WD-052).
        hint = "Package again with Scripts\\win-package.bat, or use \"v1\" for the old single road (Ocean Ave)"
        net = _level(values, "network_surface_level")
        if net < NETWORK_SURFACE_LEVEL:
            return False, "the package has no current downtown block network surface (level %d, required %d). %s" % (
                net, NETWORK_SURFACE_LEVEL, hint)
        if surface_level(os.path.join(package, SURFACE_REL)) < NETWORK_SURFACE_LEVEL:
            return False, "the package has no current %s. %s" % (SURFACE_REL.replace(os.sep, "/"), hint)
        return True, "map safety level %d, network surface level %d" % (level, net)
    return True, "map safety level %d (old single road, no network surface needed)" % level


# ── 스테이징 검사 (패키징 스크립트: mac-package-check.sh · win-package.bat) ─────────────────────
ROADS_REL = "Content/WorldData/Roads"
CASES_REL = "Data/Roads/SurfaceCases"
BUILDINGS_REL = "Content/WorldData/Buildings"
GROUND_REL = "Content/WorldData/Ground"
STREETS_REL = "Content/WorldData/Streets"
# 낱개 파일로 실려야 하는 도로 데이터 (DefaultGame.ini DirectoriesToAlwaysStageAsNonUFS). 프로젝트 폴더 기준.
STAGED_REQUIRED = (
    ROADS_REL + "/ocean_ave_roads.json",        # v1 (예전 한 길 — ?RoadSurface=v1 로 돌아갈 길)
    ROADS_REL + "/santa_monica_network.json",   # 도로망 그래프 (주행면이 해시로 가리킨다)
    ROADS_REL + "/santa_monica_surface.json",   # 실제 지도의 기본 주행면 (WD-052)
    ROADS_REL + "/santa_monica_drills.json",    # 한 바퀴 과제 정의 (WD-048)
    ROADS_REL + "/README.md",                   # 도로 데이터의 출처·라이선스 고지 (ODbL)
    BUILDINGS_REL + "/ocean_ave_sample.json",   # 거리 견본의 건물 외곽선 (WD-076, OSM 파생)
    BUILDINGS_REL + "/santa_monica_downtown.json",   # 구역 도시의 건물 외곽선 (WD-078, OSM 파생)
    BUILDINGS_REL + "/README.md",               # 건물 데이터의 출처·라이선스 고지 (ODbL)
    GROUND_REL + "/santa_monica_ground.json",   # 구역 도시의 땅 (WD-078, OSM + USGS)
    GROUND_REL + "/README.md",                  # 땅 데이터의 출처·라이선스 고지 (ODbL)
    STREETS_REL + "/santa_monica_streets.json", # 구역 도시의 길·보도·공원의 면 (WD-081, OSM + USGS)
    STREETS_REL + "/README.md",                 # 길 데이터의 출처·라이선스 고지 (ODbL)
    CASES_REL + "/Routes/santa_monica_routes.json",   # 통합 시험의 경로 목록 (패키지 게임도 WorldDrive.* 시험을 돈다)
)
NOTICES_REL = (ROADS_REL + "/README.md", BUILDINGS_REL + "/README.md", GROUND_REL + "/README.md", STREETS_REL + "/README.md")
NOTICE_WORDS = ("ODbL", "OpenStreetMap")


def read_default_surface(source):
    """저장소의 Config/DefaultGame.ini [WorldDrive.World] RoadSurface= 의 값 (없으면 빈 문자열). 주석 줄은 보지 않는다."""
    path = os.path.join(source, "Config", "DefaultGame.ini")
    if not os.path.isfile(path):
        return ""
    in_section = False
    for line in _read_text(path).splitlines():
        t = line.strip()
        if not t or t.startswith(";") or t.startswith("#"):
            continue
        if t.startswith("["):
            in_section = t.lower() == "[worlddrive.world]"
            continue
        if in_section and "=" in t:
            key, value = t.split("=", 1)
            if key.strip().lower() == "roadsurface":
                return value.strip()
    return ""


def check_staged(staged, source):
    """(문제 목록, 알림 목록). staged = 패키지 안의 프로젝트 폴더(WorldDrive), source = 패키징한 저장소(사본).
    파일이 있고 비어 있지 않으며 원본과 같은 바이트인지, 고지에 출처가 적혀 있는지, 설정의 기본 주행면이 실렸는지 본다.
    pak 안의 설정 파일은 여기서 읽지 못한다 — 패키지에 실린 기본값은 패키지 자동화 시험(WorldDrive.World.DefaultRoadSurface)이 본다."""
    problems, notes = [], []
    if not os.path.isdir(staged):
        return ["staged project folder not found"], notes
    wanted = list(STAGED_REQUIRED)
    cases_dir = os.path.join(source, *CASES_REL.split("/"))
    cases = sorted(n for n in os.listdir(cases_dir) if n.lower().endswith(".json")) if os.path.isdir(cases_dir) else []
    if not cases:
        problems.append("the source has no %s/*.json (fixed samples for the surface tests)" % CASES_REL)
    wanted += ["%s/%s" % (CASES_REL, n) for n in cases]
    same = 0
    for rel in wanted:
        src = os.path.join(source, *rel.split("/"))
        dst = os.path.join(staged, *rel.split("/"))
        if not _nonempty_file(src):
            problems.append("missing or empty in the source: %s" % rel)
            continue
        if not _nonempty_file(dst):
            problems.append("not staged (missing or empty in the package): %s" % rel)
            continue
        try:
            with open(src, "rb") as a, open(dst, "rb") as b:
                equal = a.read() == b.read()
        except OSError:
            problems.append("could not read: %s" % rel)
            continue
        if not equal:
            problems.append("staged file differs from the source: %s" % rel)
        else:
            same += 1
    for rel in NOTICES_REL:
        notice = os.path.join(staged, *rel.split("/"))
        if _nonempty_file(notice):
            text = _read_text(notice)
            missing = [w for w in NOTICE_WORDS if w not in text]
            if missing:
                problems.append("the data notice %s does not name: %s" % (rel, ", ".join(missing)))
    level = surface_level(os.path.join(staged, *(ROADS_REL + "/" + NETWORK_SURFACE_NAME + ".json").split("/")))
    if level < NETWORK_SURFACE_LEVEL:
        problems.append("the staged network surface is not the current one (level %d, required %d)" % (level, NETWORK_SURFACE_LEVEL))
    default = read_default_surface(source)
    if not default or default.lower() in ("v1", "legacy", "oceanave", "default"):
        notes.append("default driving surface (source config): v1 - old single road")
    elif not re.fullmatch(r"[A-Za-z0-9_-]{1,200}", default):
        problems.append("the default driving surface in Config/DefaultGame.ini is not a plain name")
    else:
        notes.append("default driving surface (source config): %s" % default)
        found = [d for d in (ROADS_REL, CASES_REL) if _nonempty_file(os.path.join(staged, *d.split("/"), default + ".json"))]
        if not found:
            problems.append("the default driving surface %s.json is not staged - the real map would fall back to the test track" % default)
    notes.append("road data files identical to the source: %d of %d" % (same, len(wanted)))
    return problems, notes


def newest_package(root):
    """Build/Win64-<시각>-<번호> 중 이름(=시각)이 가장 늦은, 패키징 검사를 통과한 폴더. 폴더 수정 시각은 쓰지 않는다."""
    build = os.path.join(root, "Build")
    if not os.path.isdir(build):
        return ""
    names = [n for n in os.listdir(build) if n.startswith("Win64-") and os.path.isfile(os.path.join(build, n, PACKAGE_OK_NAME))]
    stamped = [n for n in names if re.match(r"Win64-[0-9]{8}-[0-9]{6}-", n)]
    pick = sorted(stamped or names)
    return os.path.join(build, pick[-1]) if pick else ""


# ── 토큰 ────────────────────────────────────────────────────────────────────────────
def read_ion_token(secrets_path):
    """게임(WorldSourceSelection.cpp ReadIniValue)과 같은 규칙: [WorldDrive.Secrets] 의 첫 CesiumIonToken=, 앞뒤 공백·따옴표 제거."""
    in_section = False
    for line in _read_text(secrets_path).splitlines():
        s = line.strip()
        if not s or s.startswith(";") or s.startswith("#"):
            continue
        if s.startswith("["):
            in_section = s.lower() == "[worlddrive.secrets]"
            continue
        if in_section and "=" in s:
            key, value = s.split("=", 1)
            if key.strip().lower() == "cesiumiontoken":
                value = value.strip()
                if len(value) >= 2 and value[0] == value[-1] and value[0] in "\"'":
                    value = value[1:-1]
                return value.strip()
    return ""


# ── 로그 분류 ───────────────────────────────────────────────────────────────────────
RE_SOURCE = re.compile(r"월드 소스=(\w+)")
# 대체 사유: 첫 월드의 로그 줄과, 다시 연 월드의 "월드 소스=" 줄에 들어가는 사유 문구(WorldSourceSelection::DescribeFallbackReason).
RE_HTTP_FAIL = re.compile(r"로드 실패 ?\(HTTP (\d+)|로드에 실패해\(HTTP (\d+)\)")
FALLBACK = "오프라인 테스트 트랙으로 다시 엽니다"
NETWORK_SELECTED = "주행면=새 주행면 "
NETWORK_REQUEST_FAILED = "주행면=새 주행면 요청"
NETWORK_BUILT = "새 주행면 생성:"
V1_SELECTED = "주행면=v1 "
STORM = ("지도 요청 폭주 차단:", "요청이 짧은 시간에 되풀이되어")
PREPARE_FAILED = ("지도 표시 준비 실패", "표시 준비에 실패해")
SURFACE_FAILED = ("주행면 데이터를 준비하지 못해",)
# 거리 견본 (WD-076, StreetSampleActor.cpp · WorldDriveGameMode.cpp 의 로그 줄 — 시험이 소스와 대조한다)
STREET_BUILT = "거리 견본 (WD-076): 구간"
STREET_SHOWN = "맵 표시: 직접 만든 거리 견본"
STREET_FAILED = "거리 견본을 쓸 수 없어 " + FALLBACK   # 이 줄의 나머지에 까닭이 있다 (street_why)
STREET_SURFACE_FAILED = "거리 견본의 주행면을 준비하지 못했습니다"
STREET_BUILDINGS_FAILED = ("건물 파일", "건물 항목을 읽지 못했습니다", "의 외곽선이 잘못됐습니다", "의 지붕 번호가 잘못됐습니다")
STREET_MATERIALS_FAILED = "거리 견본의 재질"
STREET_NO_SCREEN = "화면 없는 패키지 실행에서는 거리의 메시를 만들 수 없습니다"
# 구역 도시 (WD-078, CityDistrictActor.cpp · CityGround.cpp · StreetBuildings.cpp · WorldDriveGameMode.cpp 의 로그 줄)
CITY_BUILT = "구역 도시 (WD-078): 건물"
CITY_SHOWN = "맵 표시: 직접 만든 다운타운"
CITY_FAILED = "구역 도시를 쓸 수 없어 " + FALLBACK
CITY_DATA_FAILED = ("땅 파일",) + STREET_BUILDINGS_FAILED
CITY_MATERIALS_FAILED = "구역 도시의 재질"
CITY_NO_SCREEN = "화면 없는 패키지 실행에서는 구역 도시의 메시를 만들 수 없습니다"
TIMEOUT = ("제한 시간 안에 실제 지도를",)
# 지도 타일이 들어왔는지 (WD-070, WorldDriveGameMode.cpp 의 로그 줄). 이 줄이 하나도 없으면 WD-070 이전의 패키지다.
TILES_NOTICE = "지도 불러오기 안내:"
TILES_ARRIVED = "지도 불러오기 안내: 들어옴"

# 연습 코스로 대체된 까닭 (화면·summary.txt 에 나가는 고정 문구). 한국어는 WHY_KO — 새 까닭을 더하면 함께 고친다 (시험이 본다).
WHY_SURFACE = "the driving surface data could not be prepared"
WHY_STORM = "the request storm breaker stopped the map"
WHY_PREPARE = "map preparation failed"
WHY_NO_ANSWER = "the map service did not answer"
WHY_TIMEOUT = "the map did not answer in time"
WHY_STREET = "the sample street could not be built"
WHY_STREET_BUILDINGS = "the building data of the sample street could not be read"
WHY_STREET_MATERIALS = "materials of the sample street are missing from the package"
WHY_STREET_NO_SCREEN = "the sample street cannot be built without a screen"
WHY_CITY = "the self-made downtown could not be built"
WHY_CITY_DATA = "the ground or building data of the self-made downtown could not be read"
WHY_CITY_MATERIALS = "materials of the self-made downtown are missing from the package"
WHY_CITY_NO_SCREEN = "the self-made downtown cannot be built without a screen"
WHY_OTHER = "see play.log (do not share it)"
WHY_HTTP = "the map service answered HTTP "
WHY_KO = {
    WHY_SURFACE: "길 데이터를 준비하지 못함",
    WHY_STORM: "지도 요청이 짧은 시간에 되풀이되어 멈춤",
    WHY_PREPARE: "지도 표시 준비 실패",
    WHY_NO_ANSWER: "지도 서버의 답이 없음",
    WHY_TIMEOUT: "지도가 제때 응답하지 않음",
    WHY_STREET: "거리 견본을 만들지 못함",
    WHY_STREET_BUILDINGS: "거리 견본의 건물 데이터를 읽지 못함",
    WHY_STREET_MATERIALS: "거리 견본의 재질이 패키지에 없음",
    WHY_STREET_NO_SCREEN: "화면 없이 켜서 거리 견본을 만들 수 없음",
    WHY_CITY: "직접 만든 다운타운을 만들지 못함",
    WHY_CITY_DATA: "직접 만든 다운타운의 땅·건물 데이터를 읽지 못함",
    WHY_CITY_MATERIALS: "직접 만든 다운타운의 재질이 패키지에 없음",
    WHY_CITY_NO_SCREEN: "화면 없이 켜서 직접 만든 다운타운을 만들 수 없음",
    WHY_OTHER: "까닭은 play.log 에 있음 — 그 파일은 보내지 마세요",
}


KNOWN_SOURCES = ("OfflineTestTrack", "CesiumIonGoogleTiles", "GoogleTilesDirect")


def _known_source(name):
    """공유 요약에는 알려진 월드 소스 이름만 옮긴다 (로그에서 읽은 임의 글자를 옮기지 않는다)."""
    return name if name in KNOWN_SOURCES else "unknown"


def gate_passed(returncode, output):
    """배치 파일이 검사 프로그램(check-package)의 결과를 받아들이는 규칙 — win-map-check.bat 과 같다.
    종료 코드가 정확히 0 이고 첫 줄이 "OK: " 로 시작할 때만 통과. 음수·큰 예외 코드·출력 없음은 전부 거부 (CONSULT-043 2차)."""
    lines = (output or "").splitlines()
    return returncode == 0 and bool(lines) and lines[0].startswith("OK: ")


def _any(line, needles):
    return any(n in line for n in needles)


def street_why(line):
    """거리 견본이 연습 코스로 대체된 줄 → 고정 문구. 로그의 글은 옮기지 않는다. 모르는 까닭은 "견본을 만들지 못함"."""
    if STREET_SURFACE_FAILED in line:
        return WHY_SURFACE
    if _any(line, STREET_BUILDINGS_FAILED):
        return WHY_STREET_BUILDINGS
    if STREET_MATERIALS_FAILED in line:
        return WHY_STREET_MATERIALS
    if STREET_NO_SCREEN in line:
        return WHY_STREET_NO_SCREEN
    return WHY_STREET


def city_why(line):
    """구역 도시가 연습 코스로 대체된 줄 → 고정 문구 (street_why 와 같은 규칙)."""
    if CITY_MATERIALS_FAILED in line:
        return WHY_CITY_MATERIALS
    if CITY_NO_SCREEN in line:
        return WHY_CITY_NO_SCREEN
    if _any(line, CITY_DATA_FAILED):
        return WHY_CITY_DATA
    return WHY_CITY


def classify_log(text, mode):
    """(결과 이름, 종료 코드, 사유 분류). 로그 줄은 돌려주지 않는다."""
    sources, fallback, net_selected, net_built, v1_selected = [], False, False, False, False
    storm = prepare = surface = timeout = street_built = street_shown = city_built = city_shown = False
    http = None
    why_street, why_city = WHY_STREET, WHY_CITY
    for line in text.splitlines():
        if "LogAutomationController:" in line:
            continue
        m = RE_SOURCE.search(line)
        if m:
            sources.append(m.group(1))
        fallback |= FALLBACK in line
        if NETWORK_SELECTED in line and NETWORK_REQUEST_FAILED not in line:
            net_selected = True
        net_built |= NETWORK_BUILT in line
        v1_selected |= V1_SELECTED in line
        storm |= _any(line, STORM)
        prepare |= _any(line, PREPARE_FAILED)
        surface |= _any(line, SURFACE_FAILED)
        timeout |= _any(line, TIMEOUT)
        if STREET_FAILED in line:
            why_street = street_why(line)
        street_built |= STREET_BUILT in line
        street_shown |= STREET_SHOWN in line
        if CITY_FAILED in line:
            why_city = city_why(line)
        city_built |= CITY_BUILT in line
        city_shown |= CITY_SHOWN in line
        m = RE_HTTP_FAIL.search(line)
        if m and http is None:
            http = m.group(1) or m.group(2)
    if not sources:
        return "unknown", 4, "no world source line in the log"
    first = sources[0]
    if mode == "offline":
        return ("offline", 0, "") if first == "OfflineTestTrack" else ("not_offline", 4, "started as %s" % _known_source(first))
    if mode in ("street", "city"):
        if any(s != "OfflineTestTrack" for s in sources):
            return "not_offline", 4, "opened %s" % _known_source(next(s for s in sources if s != "OfflineTestTrack"))
        if fallback:
            return mode + "_fell_back", 3, why_street if mode == "street" else why_city
        if mode == "city":
            return ("city", 0, "") if city_built and city_shown else ("city_not_built", 5, "the game did not report that the self-made downtown was built")
        return ("street", 0, "") if street_built and street_shown else ("street_not_built", 5, "the game did not report that the sample street was built")
    if first != "CesiumIonGoogleTiles":
        return "not_map", 4, "started as %s (token or plugin not usable)" % _known_source(first)
    if fallback or "OfflineTestTrack" in sources[1:]:
        if surface:
            why = WHY_SURFACE
        elif storm:
            why = WHY_STORM
        elif prepare:
            why = WHY_PREPARE
        elif http is not None and int(http) == 0:
            why = WHY_NO_ANSWER   # HTTP 0 = 서버의 답이 없었다 ("HTTP 0 이라고 답했다" 가 아니다)
        elif http:
            why = WHY_HTTP + http
        elif timeout:
            why = WHY_TIMEOUT
        else:
            why = WHY_OTHER
        return "fell_back", 3, why
    if mode == "map" and not (net_selected and net_built):
        return "map_without_network", 5, "the downtown block network surface was not built"
    if mode == "v1" and (net_selected or net_built or not v1_selected):
        return "v1_not_selected", 5, "the old single road (v1) was not the driving surface"
    return mode, 0, ""


def tiles_state(text):
    """실제 지도의 타일이 화면에 들어왔는가: "arrived" / "never" / "" (알리는 줄이 없는 옛 패키지). 로그 줄은 돌려주지 않는다."""
    lines = [ln for ln in text.splitlines() if TILES_NOTICE in ln and "LogAutomationController:" not in ln]
    if not lines:
        return ""
    return "arrived" if any(TILES_ARRIVED in ln for ln in lines) else "never"


# ── 실행 ────────────────────────────────────────────────────────────────────────────
def game_command(game, mode, run_dir):
    url = "/Game/Maps/TestTrack"
    # 주행면은 늘 명시한다 (패키지의 기본값에 맡기지 않는다 — 머리말).
    if mode == "map":
        url += "?RoadSurface=" + NETWORK_SURFACE_NAME
    elif mode == "v1":
        url += "?RoadSurface=v1"
    elif mode == "offline":
        url += "?WorldSource=Offline"
    elif mode == "street":
        url += "?StreetSample=1"   # 이 옵션이 게임을 오프라인으로 못 박는다 (자격을 읽지 않는다 — WorldDrive.Street.OfflineWorld)
    elif mode == "city":
        url += "?CityDistrict=1"   # 위와 같다 (WorldDrive.City.OfflineWorld)
    log = os.path.join(run_dir, "play.log")
    # 한 문자열로 만든다 (Windows CreateProcess). 경로는 따옴표로 감싼다 — Windows 경로에는 따옴표가 올 수 없다.
    # cmd 를 거치지 않으므로 &·%·! 가 명령으로 해석되지 않는다.
    return '"%s" %s -windowed -ResX=1920 -ResY=1080 -nosplash -abslog="%s" -WDDriveLogDir="%s"' % (game, url, log, run_dir)


def launch(command, env):
    if os.name == "nt":
        return subprocess.call(command, env=env)
    return subprocess.call(shlex.split(command), env=env)   # 시험용(Mac): 같은 문자열을 나눠서


def collect_share(run_dir, summary_lines):
    """이번 실행의 drive*.csv 와 summary.txt 만 share 폴더에. play.log·stdout·요청 캐시는 넣지 않는다."""
    share = os.path.join(run_dir, "share")
    os.makedirs(share, exist_ok=True)
    count = 0
    for name in sorted(os.listdir(run_dir)):
        if re.fullmatch(r"drive(-[0-9]+)?\.csv", name):
            shutil.copy2(os.path.join(run_dir, name), os.path.join(share, name))
            count += 1
    with open(os.path.join(share, "summary.txt"), "w", encoding="ascii", errors="replace", newline="\n") as f:
        f.write("\n".join(summary_lines + ["drive logs: %d" % count]) + "\n")
    return share, count


def write_drive_summary(share):
    """share 폴더의 drive*.csv 를 summarize_drive_log.py 로 요약해 drive-summary.txt 로 쓴다 (WD-060). 썼으면 True.
    읽는 것은 share 안의 주행 기록과 저장소의 도로망·과제 이름뿐이다 (토큰 파일·게임 로그·환경을 읽지 않는다). 요약에 실패해도 실행 결과를 바꾸지 않는다."""
    try:
        tool = os.path.join(os.path.dirname(os.path.abspath(__file__)), "summarize_drive_log.py")
        spec = importlib.util.spec_from_file_location("summarize_drive_log", tool)   # -I 로 돌아 옆 파일을 import 할 수 없다
        module = importlib.util.module_from_spec(spec)
        keep, sys.dont_write_bytecode = sys.dont_write_bytecode, True   # 저장소에 __pycache__ 를 남기지 않는다
        try:
            spec.loader.exec_module(module)
        finally:
            sys.dont_write_bytecode = keep
        text, code = module.summarize_path(share)
        if code != 0:
            return False
        # 메모장이 한국어를 바로 읽게 BOM 을 붙인다
        with open(os.path.join(share, "drive-summary.txt"), "w", encoding="utf-8-sig", errors="replace") as f:
            f.write(text + "\n")
        return True
    except Exception:   # noqa: BLE001 — 요약은 덤이다. 이유는 화면에 옮기지 않는다 (경로·내용이 섞이지 않게)
        return False


PACKAGE_AGAIN = ("run Scripts\\win-package.bat, then start again", "Scripts\\win-package.bat 을 실행해 게임을 다시 만든 뒤 켜세요")


def closing(what, todo, what_ko, todo_ko):
    """어떻게 끝나든 화면에 남는 마지막 말: 무슨 일인지와 다음에 할 일 (WD-070). (ASCII 영어 줄, 같은 뜻의 한국어 줄)"""
    return "==> %s. NEXT: %s." % (what, todo), "==> %s. 다음: %s." % (what_ko, todo_ko)


def print_korean(line):
    """사람이 보는 콘솔일 때만 한국어 한 줄을 쓴다. 어떤 까닭으로든 못 쓰면 조용히 그만둔다 — 영어 줄은 이미 나갔고 종료 코드는 그대로여야 한다."""
    try:
        if not sys.stdout.isatty():
            return
        sys.stdout.flush()
        line.encode(sys.stdout.encoding or "ascii")   # 이 콘솔의 인코딩에 한글이 없으면 쓰기 전에 그만둔다
    except Exception:   # noqa: BLE001
        return
    try:
        print(line, flush=True)
    except Exception:   # noqa: BLE001 — 버퍼에 남은 글자를 끝날 때 다시 쓰다 실패하면 파이썬이 종료 코드를 120 으로 바꾼다. 그래서 놓는다
        sys.stdout = None


def finish(out, korean, lines):
    """마지막 말을 내보낸다: 영어, 바로 아래 한국어."""
    out(lines[0])
    (korean or print_korean)(lines[1])


def closing_for_result(outcome, why, game_exit, share, drives, tiles=""):
    """게임이 끝난 뒤의 마지막 말. 결과 분류와 share 폴더의 경로만 쓴다 (로그의 글은 옮기지 않는다). tiles = tiles_state 의 결과."""
    if not share:
        send, send_ko = "tell the developer that the share folder could not be made", "보낼 폴더(share)를 만들지 못했다고 개발자에게 알려 주세요"
    elif not drives:
        send = "tell the developer that no drive log was recorded and send \"%s\"" % share
        send_ko = "주행 기록이 남지 않았다고 알리고 \"%s\" 폴더를 보내 주세요" % share
    else:
        send, send_ko = "send the files in \"%s\" with your notes" % share, "\"%s\" 폴더의 파일을 느낀 점과 함께 보내 주세요" % share
    if game_exit != 0:
        return closing("The game ended abnormally (exit code %d)" % game_exit, send + " and say what was on the screen last",
                       "게임이 비정상으로 끝났습니다 (종료 코드 %d)" % game_exit, "마지막에 본 화면을 알려 주시고, " + send_ko)
    if outcome in MODES:
        if outcome not in NO_MAP_SERVICE and tiles == "never":
            return closing("The real map was opened, but the game ENDED BEFORE THE MAP HAD COME IN", "if you waited for it, check the internet connection before you start again, and " + send,
                           "실제 지도를 열었지만 지도가 다 들어오기 전에 끝났습니다", "기다려도 나오지 않았다면 다시 켜기 전에 인터넷 연결을 확인하세요. 그리고 " + send_ko)
        where, where_ko = {"offline": ("test track", "연습 코스를"), "street": ("sample street", "직접 만든 거리 견본을"),
                           "city": ("self-made downtown", "직접 만든 다운타운을")}.get(outcome, ("real map", "실제 지도를"))
        return closing("Finished - you were on the %s" % where, send, "끝났습니다 — %s 달렸습니다" % where_ko, send_ko)
    if outcome == "street_fell_back":
        return closing("The sample street did not open, so you were on the TEST TRACK (%s)" % why, "do not start again yet - " + send,
                       "거리 견본이 열리지 않아 연습 코스로 바뀌었습니다 (%s)" % WHY_KO.get(why, WHY_KO[WHY_OTHER]), "다시 켜도 같습니다. " + send_ko)
    if outcome == "street_not_built":
        return closing("The game did not show the sample street", PACKAGE_AGAIN[0], "거리 견본이 나오지 않았습니다", PACKAGE_AGAIN[1])
    if outcome == "city_fell_back":
        return closing("The self-made downtown did not open, so you were on the TEST TRACK (%s)" % why, "do not start again yet - " + send,
                       "직접 만든 다운타운이 열리지 않아 연습 코스로 바뀌었습니다 (%s)" % WHY_KO.get(why, WHY_KO[WHY_OTHER]), "다시 켜도 같습니다. " + send_ko)
    if outcome == "city_not_built":
        return closing("The game did not show the self-made downtown", PACKAGE_AGAIN[0], "직접 만든 다운타운이 나오지 않았습니다", PACKAGE_AGAIN[1])
    if outcome == "fell_back":
        if why in (WHY_HTTP + "401", WHY_HTTP + "403"):
            todo, todo_ko = "check the line CesiumIonToken= in Config\\Secrets.ini, then start again", "Config\\Secrets.ini 의 CesiumIonToken= 줄을 확인하고 다시 켜세요"
        elif why in (WHY_NO_ANSWER, WHY_TIMEOUT):
            todo, todo_ko = "check the internet connection, then start again", "인터넷 연결을 확인하고 다시 켜세요"
        elif why == WHY_HTTP + "429":
            todo = "do not start again now - the request limit was reached, and each start uses more of it; " + send
            todo_ko = "지금 다시 켜지 마세요. 지도 요청 한도에 닿았고, 켤 때마다 한도를 더 씁니다. 그리고 " + send_ko
        else:   # 서버가 답한 다른 오류(404·5xx), 요청 폭주 차단, 준비 실패: 다시 켜도 나아진다는 근거가 없다
            todo, todo_ko = "do not start again yet - " + send, "아직 다시 켜지 마세요. " + send_ko
        why_ko = "지도 서버가 HTTP %s 로 답함" % why[len(WHY_HTTP):] if why.startswith(WHY_HTTP) else WHY_KO.get(why, WHY_KO[WHY_OTHER])
        return closing("The real map did not open, so you were on the TEST TRACK (%s)" % why, todo,
                       "실제 지도가 열리지 않아 연습 코스로 바뀌었습니다 (%s)" % why_ko, todo_ko)
    if outcome == "not_map":
        return closing("The real map was NOT opened", "check the line CesiumIonToken= in Config\\Secrets.ini, or " + send,
                       "실제 지도가 열리지 않았습니다", "Config\\Secrets.ini 의 CesiumIonToken= 줄을 확인하세요. 맞게 되어 있으면 " + send_ko)
    if outcome in ("map_without_network", "v1_not_selected"):
        return closing("The real map opened on the WRONG driving surface", send, "실제 지도가 요청한 것과 다른 길로 열렸습니다", send_ko)
    return closing("It is not known which world the game opened", send, "게임이 어느 맵을 열었는지 알 수 없습니다", send_ko)


def run(root, mode, package_arg, environ=None, ask=input, out=print, launcher=None, korean=None):
    """실행하고 종료 코드를 돌려준다. 예상하지 못한 오류도 마지막 한 줄로 끝낸다 (이유는 종류 이름만 — 토큰·경로가 섞이지 않게).
    korean 은 한국어 줄을 받는 함수 (시험용). 없으면 콘솔일 때만 화면에 쓴다."""
    try:
        return _run(root, mode, package_arg, environ, ask, out, launcher, korean)
    except KeyboardInterrupt:
        finish(out, korean, closing("Stopped with Ctrl+C", "close the game window if it is still open, then start again if you want",
                                    "Ctrl+C 로 멈췄습니다", "게임 창이 남아 있으면 닫고, 원하면 다시 켜세요"))
        return 1
    except Exception as e:   # noqa: BLE001 — 창에 까닭 없는 traceback 만 남지 않게
        out("FAILED: unexpected error in play_map.py (%s)." % e.__class__.__name__)
        finish(out, korean, closing("The start script failed", "tell the developer the line above",
                                    "시작 스크립트가 실패했습니다", "위의 FAILED 줄을 개발자에게 알려 주세요"))
        return 1


def _run(root, mode, package_arg, environ, ask, out, launcher, korean):
    environ = dict(os.environ if environ is None else environ)
    mode = normalize_mode(mode)
    if not mode:
        out("FAILED: unknown mode. Use map (downtown block network), v1 (old single road), offline (test track), street (sample street) or city (self-made downtown).")
        finish(out, korean, closing("Nothing was started", "use one of the words above, or no word at all for the real map",
                                    "모르는 말이라 아무것도 켜지 않았습니다", "map, v1, offline, street, city 중 하나를 쓰거나, 실제 지도면 아무 말도 붙이지 마세요"))
        return 1
    package = os.path.abspath(package_arg) if package_arg else newest_package(root)
    if not package:
        out("FAILED: no finished package folder Build\\Win64-* (with %s) found. Run Scripts\\win-package.bat first." % PACKAGE_OK_NAME)
        finish(out, korean, closing("Nothing was started - there is no packaged game yet", PACKAGE_AGAIN[0],
                                    "만들어 둔 게임(패키지)이 없어 아무것도 켜지 않았습니다", PACKAGE_AGAIN[1]))
        return 1
    ok, why = check_package(package, mode)
    if not ok:
        out("REFUSED (%s): %s" % (mode, why))
        out("Package: \"%s\"" % package)
        if not os.path.isdir(package):
            todo = ("check the folder name you gave (or give none to use the newest package)", "적은 폴더 이름을 확인하세요 (적지 않으면 가장 새 패키지를 씁니다)")
        elif os.path.exists(os.path.join(package, PACKAGED_SECRETS_REL)):
            todo = ("delete %s inside that package, then start again" % PACKAGED_SECRETS_REL, "그 패키지 안의 %s 를 지우고 다시 켜세요" % PACKAGED_SECRETS_REL)
        else:
            todo = PACKAGE_AGAIN
        finish(out, korean, closing("Nothing was started - this package cannot be used", todo[0],
                                    "이 패키지로는 켤 수 없어 아무것도 켜지 않았습니다", todo[1]))
        return 1
    env = environ
    env.pop("WORLDDRIVE_GOOGLE_MAPS_KEY", None)   # 직접 키 경로는 구현되지 않았다 — 넘기지 않는다
    env.pop("WORLDDRIVE_CESIUM_ION_TOKEN", None)  # 바깥 환경의 토큰은 쓰지 않는다 (아래에서 파일의 것만)
    if mode not in NO_MAP_SERVICE:
        secrets = os.path.join(root, "Config", "Secrets.ini")
        if not os.path.isfile(secrets):
            out("FAILED: \"%s\" not found. Copy Config\\Secrets.ini.example to Config\\Secrets.ini and put the Cesium ion token" % secrets)
            out("on the line CesiumIonToken= - or use \"offline\" for the test track. Not starting the test track instead.")
            finish(out, korean, closing("Nothing was started - there is no map token file", "make Config\\Secrets.ini as described above, then start again",
                                    "지도 열쇠 파일이 없어 아무것도 켜지 않았습니다", "Config\\Secrets.ini.example 을 복사해 Config\\Secrets.ini 를 만들고 열쇠를 넣은 뒤 다시 켜세요"))
            return 2
        token = read_ion_token(secrets)
        if not token:
            out("FAILED: the line CesiumIonToken= in \"%s\" is missing or empty (section [WorldDrive.Secrets])." % secrets)
            out("The real map needs a Cesium ion token. Not starting the test track instead - use \"offline\" for that.")
            finish(out, korean, closing("Nothing was started - the map token is empty", "put the token on that line, save the file, then start again",
                                    "지도 열쇠가 비어 있어 아무것도 켜지 않았습니다", "Config\\Secrets.ini 의 CesiumIonToken= 뒤에 열쇠를 넣고 저장한 뒤 다시 켜세요"))
            return 2
        if environ.get("WD_PLAY_MAP_YES", "") != "1":
            try:
                answer = ask("This run opens the real map and uses the free Google/Cesium quota (1 session). Continue? [Y/N] ")
            except EOFError:
                answer = ""
            if answer.strip().lower() not in ("y", "yes"):
                out("Cancelled - nothing was started.")
                finish(out, korean, closing("Cancelled, no map quota was used", "start again and answer Y when you want to drive",
                                    "취소했습니다 — 지도 한도를 쓰지 않았습니다", "달리고 싶을 때 다시 켜고 Y 를 치세요"))
                return 1
        env["WORLDDRIVE_CESIUM_ION_TOKEN"] = token   # 게임 프로세스의 환경에만 (os.environ 은 그대로)
        token = None
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    # 실행마다 새 폴더 (있는 폴더는 쓰지 않는다 — 다른 실행의 로그와 섞이지 않게).
    run_dir = ""
    for n in range(1, 50):
        candidate = os.path.join(root, "Saved", "PlayLogs", "%s-%d-%s%s" % (stamp, os.getpid(), mode, "" if n == 1 else "-%d" % n))
        try:
            os.makedirs(candidate)
            run_dir = candidate
            break
        except FileExistsError:
            continue
        except OSError:
            break
    if not run_dir:
        out("FAILED: could not create a new log folder under \"%s\"" % os.path.join(root, "Saved", "PlayLogs"))
        finish(out, korean, closing("Nothing was started - the log folder could not be made", "check the free space and that you can write to that folder",
                                    "기록 폴더를 만들지 못해 아무것도 켜지 않았습니다", "디스크의 남은 공간과 그 폴더에 쓸 수 있는지 확인하세요"))
        return 1
    out("Package: \"%s\"" % package)
    out("Mode: %s" % {"map": "map - real map, downtown block network (the default driving surface)",
                      "v1": "v1 - real map, old single road (Ocean Ave strip and its route)", "offline": "offline - test track",
                      "street": "street - sample street built by us (WD-076), no map service is used",
                      "city": "city - the whole downtown built by us (WD-078), no map service is used"}[mode])
    out("Logs: \"%s\"" % run_dir)
    out("Close the game window to end. W/S throttle-brake, A/D steer, Space handbrake, C camera, R reset, Esc/P pause, M mark%s." % (", Tab full map" if mode in ("street", "city") else ""))
    try:
        game_exit = (launcher or launch)(game_command(os.path.join(package, GAME_REL), mode, run_dir), env)
    except OSError as e:
        out("FAILED: could not start the game (%s)" % e.__class__.__name__)
        finish(out, korean, closing("The game did not start", "check that Windows or the virus scanner did not block WorldDrive.exe, then start again",
                                    "게임이 켜지지 않았습니다", "Windows 나 백신이 WorldDrive.exe 를 막지 않았는지 확인하고 다시 켜세요"))
        return 1
    finally:
        env.pop("WORLDDRIVE_CESIUM_ION_TOKEN", None)
    log = os.path.join(run_dir, "play.log")
    summary = ["mode: %s" % mode, "game exit code: %d" % game_exit]
    if not os.path.isfile(log):
        out("FAILED: the game wrote no log (it did not start). Exit code %d." % game_exit)
        finish(out, korean, closing("The game did not start (exit code %d)" % game_exit, "tell the developer this line and what was on the screen",
                                    "게임이 시작되지 않았습니다 (종료 코드 %d)" % game_exit, "이 줄과 그때 화면에 보인 것을 개발자에게 알려 주세요"))
        return game_exit if game_exit != 0 else 1
    tiles = ""
    try:
        text = _read_text(log)
        outcome, code, why = classify_log(text, mode)
        tiles = tiles_state(text) if mode not in NO_MAP_SERVICE else ""
    except (OSError, ValueError):
        outcome, code, why = "unknown", 4, "the log could not be read"
    summary += ["result: %s" % outcome] + (["reason: %s" % why] if why else [])
    if tiles:
        summary.append("map tiles: %s" % {"arrived": "arrived", "never": "not reported as arrived"}[tiles])
    # 공유 폴더를 만들지 못해도 게임의 결과(종료 코드)는 가리지 않는다.
    try:
        share, drives = collect_share(run_dir, summary)
        summarized = write_drive_summary(share) if drives else False
    except OSError:
        share, drives, summarized = "", 0, False
        out("WARNING: could not create the share folder - send nothing from this run's folder.")
    if game_exit != 0:
        out("FAILED: the game ended abnormally with exit code %d (result before that: %s)." % (game_exit, outcome))
        code = game_exit
    elif outcome in MODES:
        out("RESULT: started on %s and did not fall back%s." % (
            {"map": "the real map with the downtown block network", "v1": "the real map with the old single road (Ocean Ave)",
             "offline": "the test track", "street": "the sample street", "city": "the self-made downtown"}[outcome],
            "" if outcome in NO_MAP_SERVICE else {
                "arrived": " (the game reported that the map tiles arrived)",
                "never": ", but the game never reported that the map tiles arrived",
            }.get(tiles, " (whether the map tiles really showed is not checked here)")))
    elif outcome == "fell_back":
        out("RESULT: the real map was opened but the game fell back to the test track: %s." % why)
    elif outcome == "street_fell_back":
        out("RESULT: the sample street was asked for but the game fell back to the test track: %s." % why)
    elif outcome == "street_not_built":
        out("RESULT: the game did not show the sample street: %s." % why)
    elif outcome == "city_fell_back":
        out("RESULT: the self-made downtown was asked for but the game fell back to the test track: %s." % why)
    elif outcome == "city_not_built":
        out("RESULT: the game did not show the self-made downtown: %s." % why)
    elif outcome in ("map_without_network", "v1_not_selected"):
        out("RESULT: the real map was opened but NOT on the requested driving surface: %s." % why)
    else:
        out("RESULT: the game did not start on the requested world: %s." % why)
    if share:
        out("To send feedback: send ONLY the files in \"%s\" (drive logs: %d, summary.txt%s) with your notes." % (
            share, drives, ", drive-summary.txt" if summarized else ""))
        if drives and not summarized:
            out("NOTE: the readable drive summary (drive-summary.txt) could not be made. The drive logs are enough - send them.")
    out("Do NOT send play.log or anything else from the log folder - it can contain the map token (KI-40).")
    finish(out, korean, closing_for_result(outcome, why, game_exit, share, drives, tiles))
    return code


RUN_USAGE = "Usage: win-play-map.bat [map, v1, offline, street or city] [<package folder>] [--pause or --no-pause]"


def main(argv=None):
    argv = list(sys.argv[1:] if argv is None else argv)
    if argv[:1] == ["run"]:
        # 배치 파일의 스위치 (창을 붙들지는 배치가 정한다). 저장소 경로(--root 의 값)는 건드리지 않는다.
        argv = [a for i, a in enumerate(argv) if a.lower() not in ("--pause", "--no-pause") or argv[i - 1] == "--root"]
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    r = sub.add_parser("run")
    r.add_argument("--root", required=True)
    r.add_argument("rest", nargs="*", help="[map|v1|offline|street|city] [<package folder>]  (network = map, oceanave = v1)")
    m = sub.add_parser("mark-package")
    m.add_argument("--package", required=True)
    c = sub.add_parser("check-package")
    c.add_argument("--package", required=True)
    c.add_argument("--mode", choices=MODE_ARGS, required=True)
    g = sub.add_parser("check-staged")
    g.add_argument("--staged", required=True, help="the project folder inside the package (…/WorldDrive)")
    g.add_argument("--source", required=True, help="the checkout (or copy) the package was made from")
    k = sub.add_parser("classify-log")
    k.add_argument("log")
    k.add_argument("--mode", choices=MODE_ARGS, required=True)
    try:
        a = ap.parse_args(argv)
    except SystemExit as e:
        # 모르는 옵션: argparse 의 종료 코드 2 는 run 에서 "토큰 없음" 이라 쓰지 않는다 (-h 의 0 은 그대로)
        if argv[:1] != ["run"] or not e.code:
            raise
        sys.stderr.flush()
        print("FAILED: unknown option. " + RUN_USAGE)
        finish(print, None, closing("Nothing was started", "use only the words shown above",
                                    "모르는 옵션이라 아무것도 켜지 않았습니다", "위의 Usage 줄에 있는 말만 쓰세요"))
        return 1
    if a.cmd == "mark-package":
        ok, msg = mark_package(a.package)
        print(("Package features: " if ok else "FAILED: ") + msg)
        return 0 if ok else 1
    if a.cmd == "check-package":
        ok, msg = check_package(a.package, normalize_mode(a.mode))
        print(("OK: " if ok else "REFUSED: ") + msg)
        return 0 if ok else 1
    if a.cmd == "check-staged":
        problems, notes = check_staged(a.staged, a.source)
        # 첫 줄이 판정이다 (배치 파일이 종료 코드와 함께 본다 — gate_passed 와 같은 규칙)
        print("OK: staged road data" if not problems else "FAILED: staged road data - %d problem(s)" % len(problems))
        for line in notes:
            print("  " + line)
        for line in problems:
            print("  PROBLEM: " + line)
        return 0 if not problems else 1
    if a.cmd == "classify-log":
        outcome, code, why = classify_log(_read_text(a.log), normalize_mode(a.mode))
        print("result: %s%s" % (outcome, (" (%s)" % why) if why else ""))
        return code
    rest = list(a.rest)
    mode = "map"
    if rest and normalize_mode(rest[0]):
        mode = normalize_mode(rest.pop(0))
    if len(rest) > 1:
        print("FAILED: too many arguments. " + RUN_USAGE)
        finish(print, None, closing("Nothing was started", "put a folder name with spaces between double quotes",
                                    "붙인 말이 너무 많아 아무것도 켜지 않았습니다", "빈칸이 있는 폴더 이름은 큰따옴표로 묶으세요"))
        return 1
    return run(os.path.abspath(a.root), mode, rest[0] if rest else "")


if __name__ == "__main__":
    sys.exit(main())
