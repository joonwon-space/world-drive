#!/usr/bin/env python3
"""play_map.py 의 단위 시험 (WD-049 · WD-052, CONSULT-043). 표준 라이브러리만, 네트워크·게임 없음.

    python3 -I Scripts/Dev/test_play_map.py

가짜 게임은 UTF-8 .py 파일이고 시험이 주입한 실행기(sys.executable)로 돈다 — 제품의 game_command 문자열을
shlex 로 나눠 넘기므로 Windows CreateProcess 의 인용 방식 자체는 여기서 확인하지 않는다(Mac 에서만 돌려 봤다).
가짜 패키지 폴더와 가짜 게임으로 패키지 표식 판정, 토큰을 읽기 전 거부,
토큰이 게임 환경에만 들어가는지, 종료 코드 전파, 로그 분류, 공유 폴더에 play.log 가 들어가지 않는지 본다.
가짜 토큰만 쓴다.
WD-052: 실제 지도의 기본이 다운타운 블록 도로망이 됐다 — map(인자 없음) = 도로망, v1 = 예전 한 길, network·oceanave 는 별칭.
도로망 주행면이 없거나 예전 것인 패키지로 map 을 켜면 거부(v1 로 몰래 바꾸지 않는다)하는 것까지 본다.
"""
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import play_map  # noqa: E402
import summarize_map_check  # noqa: E402

FAKE_TOKEN = "fake-token-for-tests-0123456789"


def put(path, data):
    if isinstance(data, bytes):
        with open(path, "wb") as f:
            f.write(data)
    else:
        with open(path, "w", encoding="utf-8") as f:
            f.write(data)


def get(path):
    with open(path, encoding="utf-8") as f:
        return f.read()

# 가짜 게임: -abslog 경로에 시나리오대로 로그를 쓰고, 토큰이 환경에 있었는지(값이 아니라 여부와 일치 여부)를 옆 파일에 남긴다.
FAKE_GAME = r'''import os, sys
args = sys.argv[1:]
log = [a.split("=", 1)[1] for a in args if a.startswith("-abslog=")][0]
run_dir = [a.split("=", 1)[1] for a in args if a.startswith("-WDDriveLogDir=")][0]
scenario = os.environ.get("FAKE_SCENARIO", "map")
tok = os.environ.get("WORLDDRIVE_CESIUM_ION_TOKEN")
with open(os.path.join(run_dir, "token-seen.txt"), "w") as f:
    f.write("none" if tok is None else ("match" if tok == os.environ.get("FAKE_EXPECT") else "other"))
with open(os.path.join(run_dir, "args.txt"), "w") as f:
    f.write("\n".join(args))
network = ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰) / ion 토큰 fake…6789 (31자) / Google 키 (없음)",
           "LogWorldDrive: Display: 주행면=새 주행면 Content/WorldData/Roads/santa_monica_surface.json (worlddrive-road-surface-v1, 자유 주행. URL 옵션 \"santa_monica_surface\")",
           "LogWorldDrive: Display: 새 주행면 생성: santa_monica_surface (...)"]
lines = {
    # map = 실제 지도 + 다운타운 블록 도로망 (기본), v1 = 실제 지도 + 예전 한 길
    "map": network,
    "network": network,
    "v1": ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰)",
           "LogWorldDrive: Display: 주행면=v1 (Ocean Ave 띠, ocean_ave_roads.json. URL 옵션)"],
    "storm": ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰)",
              "LogWorldDrive: Error: 지도 요청 폭주 차단: 60초 안에 5회",
              "LogWorldDrive: Warning: 실제 지도 월드를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: ...",
              "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (실제 지도 요청이 짧은 시간에 되풀이되어 요청을 멈추고 오프라인 테스트 트랙으로 다시 열었습니다.) / 자격 증명: 읽지 않음"],
    "tiles-arrived": network + ["LogWorldDrive: Display: 지도 불러오기 안내: 시작",
                                "LogWorldDrive: Display: 지도 불러오기 안내: 들어옴 — 차 주변의 타일이 보임 (6.1초, MARK-7)"],
    "tiles-never": network + ["LogWorldDrive: Display: 지도 불러오기 안내: 시작",
                              "LogWorldDrive: Display: 지도 불러오기 안내: 응답 없음 — 안내만 바꾸고 계속 기다림 (20.0초, MARK-7)"],
    "tiles-short": network + ["LogWorldDrive: Display: 지도 불러오기 안내: 시작"],
    "offline": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음"],
    "street": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음",
               "LogWorldDrive: Display: 거리 견본 (WD-076): 구간 208 m, 건물 1채",
               "LogWorldDrive: Display: 맵 표시: 직접 만든 거리 견본 · Ocean Ave"],
    "street-failed": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음",
                      "LogWorldDrive: Warning: 거리 견본을 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: 거리 견본을 만들지 못했습니다: ...",
                      "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (거리 견본을 ...) / 자격 증명: 읽지 않음"],
    "city": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음",
             "LogWorldDrive: Display: 구역 도시 (WD-078): 건물 2739채 가운데 2739채",
             "LogWorldDrive: Display: 맵 표시: 직접 만든 다운타운 (산타모니카). 도로와"],
    "city-failed": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음",
                    "LogWorldDrive: Warning: 구역 도시를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: 구역 도시를 만들지 못했습니다: ...",
                    "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (구역 도시를 ...) / 자격 증명: 읽지 않음"],
}
if scenario != "nolog":
    with open(log, "w", encoding="utf-8") as f:
        f.write("\n".join(lines.get(scenario, lines["map"])) + "\n")
    with open(os.path.join(run_dir, "drive.csv"), "w") as f:
        if os.environ.get("FAKE_DRIVE") == "1":   # 진짜 형식의 짧은 기록 + 토큰이 섞인 게임 로그 (KI-40 을 흉내 낸다)
            f.write("kind,world_s,real_s,dt_s,x_m,y_m,z_m,yaw_deg,speed_kmh,gear,rpm,throttle,brake,steer,handbrake,wheels_contact,input,camera,event,text\n")
            f.write("E,0.000,0.000" + "," * 16 + "START,map=TestTrack source=real_map build=x drill=downtown.loop.a\n")
            for i in range(20):
                f.write("S,%.3f,%.3f,0.1,0.00,0.00,0.50,-45.0,36.00,2,2000,0.30,0.00,0.00,0,4,Keyboard,chase,,\n" % (i * 0.1, i * 0.1))
        else:
            f.write("t,speed\n0,0\n")
    if os.environ.get("FAKE_DRIVE") == "1":
        with open(log, "a", encoding="utf-8") as f:
            f.write("LogCesium: Error: https://example.invalid/?access_token=" + str(tok) + "\n")
sys.exit(int(os.environ.get("FAKE_EXIT", "0")))
'''


def make_package(root, name="Win64-20261224-100000-1", marker=True, level=None, network=True, label="abc123 win64 t", ok=True, surface_gen=3, street=True, city=True):
    pkg = os.path.join(root, "Build", name)
    game = os.path.join(pkg, play_map.GAME_REL)
    os.makedirs(os.path.dirname(game))
    put(game, "not a real executable\n")   # 존재만 본다. 실제로 도는 것은 옆의 fake_game.py
    with open(game + ".fake_game.py", "w", encoding="utf-8") as f:
        f.write(FAKE_GAME)
    if ok:
        put(os.path.join(pkg, play_map.PACKAGE_OK_NAME), "package checks passed\n")
    lab = os.path.join(pkg, play_map.BUILD_LABEL_REL)
    os.makedirs(os.path.dirname(lab))
    put(lab, label + "\n")
    if network:
        surf = os.path.join(pkg, play_map.SURFACE_REL)
        os.makedirs(os.path.dirname(surf))
        # 주행면 파일의 머리만 흉내 낸다 (mark-package 가 generator_version 을 읽는다: 3 = 차로 이음 뒤의 면)
        put(surf, '{\n "format": "worlddrive-road-surface-v1",\n "generator_version": %d\n}\n' % surface_gen)
    if street:
        data = os.path.join(pkg, play_map.STREET_DATA_REL)
        os.makedirs(os.path.dirname(data))
        put(data, "{}")
    for rel in play_map.CITY_DATA_REL if city is True else play_map.CITY_DATA_REL[:1] if city == "no-ground" else ():
        data = os.path.join(pkg, rel)
        os.makedirs(os.path.dirname(data), exist_ok=True)
        put(data, "{}")
    if marker:
        ok_mark, _ = play_map.mark_package(pkg)
        assert ok_mark
        if level is not None:
            text = get(os.path.join(pkg, play_map.MARKER_NAME))
            text = text.replace("map_safety_level=%d" % play_map.MAP_SAFETY_LEVEL, "map_safety_level=%d" % level)
            put(os.path.join(pkg, play_map.MARKER_NAME), text)
    return pkg


def write_secrets(root, body):
    os.makedirs(os.path.join(root, "Config"), exist_ok=True)
    with open(os.path.join(root, "Config", "Secrets.ini"), "w") as f:
        f.write(body)


class PackageMarkerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name

    def tearDown(self):
        self.tmp.cleanup()

    def test_marker_content(self):
        pkg = make_package(self.root)
        values = play_map.read_marker(pkg)
        self.assertEqual(values["map_safety_level"], str(play_map.MAP_SAFETY_LEVEL))
        self.assertEqual(values["network_surface_level"], str(play_map.NETWORK_SURFACE_LEVEL))
        self.assertEqual(play_map.NETWORK_SURFACE_LEVEL, 2)
        self.assertEqual(values["build"], "abc123 win64 t")
        self.assertTrue(play_map.check_package(pkg, "map")[0])
        self.assertTrue(play_map.check_package(pkg, "v1")[0])

    def test_modes_and_aliases(self):
        self.assertEqual([play_map.normalize_mode(m) for m in ("map", "MAP", "network", "v1", "oceanave", "OceanAve", "offline", " map ")],
                         ["map", "map", "map", "v1", "v1", "v1", "offline", "map"])
        for bad in ("", "cesium", "v2", "C:\\pkg", "map;v1"):
            self.assertEqual(play_map.normalize_mode(bad), "", bad)

    def test_no_surface_means_map_refused_but_v1_allowed(self):
        # WD-052: 도로망 주행면이 없는 패키지 — 기본 실행(map)은 거부한다(v1 로 몰래 바꾸지 않는다). 예전 한 길은 명시하면 된다.
        pkg = make_package(self.root, network=False)
        self.assertEqual(play_map.read_marker(pkg)["network_surface_level"], "0")
        ok, why = play_map.check_package(pkg, "map")
        self.assertFalse(ok)
        self.assertIn("v1", why)
        self.assertTrue(play_map.check_package(pkg, "v1")[0])
        self.assertTrue(play_map.check_package(pkg, "offline")[0])

    def test_old_surface_means_map_refused_but_v1_allowed(self):
        # 차로 이음 이전의 면(generator_version 2 — 바깥 차로 낙하 결함)이 든 패키지: 수준 1 → map 거부, v1 허용
        pkg = make_package(self.root, surface_gen=2)
        self.assertEqual(play_map.read_marker(pkg)["network_surface_level"], "1")
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertTrue(play_map.check_package(pkg, "v1")[0])
        # 머리에 generator_version 이 없는 파일도 예전 면으로 본다
        put(os.path.join(pkg, play_map.SURFACE_REL), "{}")
        self.assertEqual(play_map.surface_level(os.path.join(pkg, play_map.SURFACE_REL)), 1)
        put(os.path.join(pkg, play_map.SURFACE_REL), "")
        self.assertEqual(play_map.surface_level(os.path.join(pkg, play_map.SURFACE_REL)), 0)

    def test_surface_swapped_after_marking_is_refused(self):
        # 표식은 수준 2 인데 파일이 예전 것으로 바뀌었으면(또는 없어졌으면) map 을 거부한다 — 표식만 믿지 않는다
        pkg = make_package(self.root)
        put(os.path.join(pkg, play_map.SURFACE_REL), '{"generator_version": 2}')
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        os.remove(os.path.join(pkg, play_map.SURFACE_REL))
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertTrue(play_map.check_package(pkg, "v1")[0])

    def test_old_package_without_marker(self):
        pkg = make_package(self.root, marker=False)
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertFalse(play_map.check_package(pkg, "v1")[0])
        self.assertTrue(play_map.check_package(pkg, "offline")[0])

    def test_lower_level_refused(self):
        pkg = make_package(self.root, level=play_map.MAP_SAFETY_LEVEL - 1)
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertFalse(play_map.check_package(pkg, "v1")[0])

    def test_marker_from_other_package_refused(self):
        pkg = make_package(self.root)
        put(os.path.join(pkg, play_map.BUILD_LABEL_REL), "other win64 t\n")
        self.assertFalse(play_map.check_package(pkg, "map")[0])

    def test_garbage_level_refused(self):
        pkg = make_package(self.root)
        put(os.path.join(pkg, play_map.MARKER_NAME), "map_safety_level=x\nbuild=abc123 win64 t\n")
        self.assertFalse(play_map.check_package(pkg, "map")[0])

    def test_no_package_ok_refused_even_offline(self):
        pkg = make_package(self.root, ok=False)
        self.assertFalse(play_map.check_package(pkg, "offline")[0])

    def test_secrets_in_package_refused(self):
        pkg = make_package(self.root)
        os.makedirs(os.path.join(pkg, "WorldDrive", "Config"))
        put(os.path.join(pkg, play_map.PACKAGED_SECRETS_REL), "x")
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertFalse(play_map.check_package(pkg, "offline")[0])

    def test_newest_by_name_not_mtime(self):
        new = make_package(self.root, name="Win64-20261224-100000-1")
        old = make_package(self.root, name="Win64-20261222-090000-7", marker=False)
        os.utime(old, None)   # 옛 폴더를 나중에 건드려도 이름(시각)으로 고른다
        self.assertEqual(play_map.newest_package(self.root), new)


class TokenTest(unittest.TestCase):
    def test_rules(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "s.ini")
            put(p, "[Other]\nCesiumIonToken=nope\n[WorldDrive.Secrets]\n; c\n cesiumiontoken = \"a=b&c%d!e\" \nCesiumIonToken=second\n")
            self.assertEqual(play_map.read_ion_token(p), "a=b&c%d!e")
            put(p, "[WorldDrive.Secrets]\nCesiumIonToken=\nGoogleMapsApiKey=\n")
            self.assertEqual(play_map.read_ion_token(p), "")
            put(p, b"\xef\xbb\xbf[WorldDrive.Secrets]\r\nCesiumIonToken=xyz\r\n")
            self.assertEqual(play_map.read_ion_token(p), "xyz")


class ClassifyTest(unittest.TestCase):
    def c(self, lines, mode):
        return play_map.classify_log("\n".join(lines), mode)[:2]

    def test_cases(self):
        src_map = "LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (x)"
        src_off = "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (x)"
        net = ["주행면=새 주행면 a.json (worlddrive-road-surface-v1, 자유 주행. 기본 — 설정 \"santa_monica_surface\")", "새 주행면 생성: x"]
        v1 = ["LogWorldDrive: Display: 주행면=v1 (Ocean Ave 띠, ocean_ave_roads.json. URL 옵션)"]
        # map = 도로망이 실제로 깔려야 한다 (WD-052)
        self.assertEqual(self.c([src_map] + net, "map"), ("map", 0))
        self.assertEqual(self.c([src_map], "map"), ("map_without_network", 5))
        self.assertEqual(self.c([src_map] + v1, "map"), ("map_without_network", 5))
        self.assertEqual(self.c([src_map, "주행면=새 주행면 요청 \"x\" — 파일을 찾지 못했거나", "새 주행면 생성: x"], "map")[1], 5)
        self.assertEqual(self.c([src_map, net[0]], "map")[1], 5, "고르기만 하고 만들지 못했다")
        # v1 = 예전 한 길이어야 한다: 도로망이 깔렸거나 주행면 줄이 없으면 5
        self.assertEqual(self.c([src_map] + v1, "v1"), ("v1", 0))
        self.assertEqual(self.c([src_map] + net, "v1"), ("v1_not_selected", 5))
        self.assertEqual(self.c([src_map], "v1"), ("v1_not_selected", 5))
        self.assertEqual(self.c([src_off], "map"), ("not_map", 4))
        self.assertEqual(self.c([src_off], "v1"), ("not_map", 4))
        self.assertEqual(self.c([], "map"), ("unknown", 4))
        self.assertEqual(self.c([src_map, "Warning: ... 오프라인 테스트 트랙으로 다시 엽니다: x", src_off], "map")[1], 3)
        self.assertEqual(self.c([src_map] + net + [src_off], "map")[1], 3)
        self.assertEqual(self.c([src_map] + v1 + [src_off], "v1")[1], 3)
        self.assertEqual(self.c([src_off], "offline"), ("offline", 0))
        self.assertEqual(self.c([src_map], "offline")[1], 4)
        # 공유 요약에는 알려진 월드 소스 이름만 (임의 글자를 옮기지 않는다)
        self.assertEqual(play_map.classify_log("월드 소스=Secret123abc (x)", "map")[2], "started as unknown (token or plugin not usable)")
        # 자동화 컨트롤러가 다시 찍은 줄은 세지 않는다
        self.assertEqual(self.c(["LogAutomationController: " + src_map], "map")[1], 4)
        # 명령줄의 classify-log 는 별칭도 받는다
        with tempfile.TemporaryDirectory() as d:
            log = os.path.join(d, "play.log")
            put(log, "\n".join([src_map] + net) + "\n")
            for mode, code in (("map", 0), ("network", 0), ("v1", 5), ("oceanave", 5)):
                r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "play_map.py"), "classify-log", log, "--mode", mode], capture_output=True, text=True)
                self.assertEqual(r.returncode, code, mode)

    def test_reason_categories(self):
        base = ["월드 소스=CesiumIonGoogleTiles (x)"]
        why = lambda extra: play_map.classify_log("\n".join(base + extra + ["월드 소스=OfflineTestTrack (y)"]), "map")[2]
        self.assertIn("storm", why(["실제 지도 요청이 짧은 시간에 되풀이되어 요청을 멈추고"]))
        self.assertIn("HTTP 401", why(["실제 지도 로드에 실패해(HTTP 401) 오프라인"]))
        for code in ("404", "429", "500", "503"):
            self.assertEqual(why(["실제 지도 로드에 실패해(HTTP %s) 오프라인" % code]), play_map.WHY_HTTP + code)
        self.assertEqual(why(["Google 3D Tiles 로드 실패 (HTTP 0, x): y"]), "the map service did not answer")
        self.assertIn("in time", why(["제한 시간 안에 실제 지도를 불러오지 못해"]))
        self.assertIn("surface", why(["선택한 주행면 데이터를 준비하지 못해 오프라인"]))


class GateTest(unittest.TestCase):
    """win-map-check.bat 이 검사 프로그램의 결과를 받아들이는 규칙 (fail closed). 배치 파일은 같은 규칙을 cmd 로 쓴다."""

    def check(self, pkg):
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "play_map.py"), "check-package", "--package", pkg, "--mode", "map"],
                           capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr

    def test_rule(self):
        self.assertTrue(play_map.gate_passed(0, "OK: map safety level 1, network surface level 2\n"))
        self.assertFalse(play_map.gate_passed(0, ""), "출력 없음")
        self.assertFalse(play_map.gate_passed(0, "Traceback (most recent call last):\nOK: x"), "첫 줄이 OK 가 아님")
        for code in (1, 2, -1, -1073741819, 3221225477, 255):
            self.assertFalse(play_map.gate_passed(code, "OK: map safety level 1"), "종료 코드 %d" % code)

    def test_real_checker(self):
        with tempfile.TemporaryDirectory() as root:
            new = make_package(root, name="Win64-20261224-100000-1")
            old = make_package(root, name="Win64-20261222-090000-7", marker=False)
            no_net = make_package(root, name="Win64-20261223-090000-3", network=False)
            self.assertTrue(play_map.gate_passed(*self.check(new)))
            self.assertFalse(play_map.gate_passed(*self.check(old)))
            # win-map-check.bat 은 --mode map 으로 묻는다: 도로망 주행면이 없는 패키지는 기본 실행 점검도 거부된다
            self.assertFalse(play_map.gate_passed(*self.check(no_net)))
            self.assertFalse(play_map.gate_passed(*self.check(os.path.join(root, "nope"))))

    def test_checker_crash_is_refused(self):
        # 검사 프로세스가 비정상 종료한 경우 (DLL 로드 실패·크래시를 흉내: 음수 또는 0 이 아닌 코드, 출력 없음)
        for snippet in ("import os; os.abort()", "import os; os._exit(-1)", "raise SystemExit(-1073741819)",
                        "import sys; sys.stdout.write('OK: x'); sys.stdout.flush(); import os; os.abort()"):
            r = subprocess.run([sys.executable, "-I", "-c", snippet], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0, snippet)
            self.assertFalse(play_map.gate_passed(r.returncode, r.stdout + r.stderr), snippet)


class StagedDataTest(unittest.TestCase):
    """패키징 스크립트의 스테이징 검사 (WD-052, TD-40): 주행면·그래프·과제 정의·고지·시험 표본이 실렸고 원본과 같은가."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.src = os.path.join(self.tmp.name, "src")
        self.staged = os.path.join(self.tmp.name, "pkg", "WorldDrive")
        files = {
            "Content/WorldData/Roads/ocean_ave_roads.json": '{"format": "worlddrive-roads-v1"}',
            "Content/WorldData/Roads/santa_monica_network.json": '{"format": "worlddrive-road-network-v2"}',
            "Content/WorldData/Roads/santa_monica_surface.json": '{\n "format": "worlddrive-road-surface-v1",\n "generator_version": 3\n}',
            "Content/WorldData/Roads/santa_monica_drills.json": '{"format": "worlddrive-road-drills-v1"}',
            "Content/WorldData/Roads/README.md": "도로: © OpenStreetMap contributors, ODbL 1.0\n",
            "Content/WorldData/Buildings/ocean_ave_sample.json": '{"format": "worlddrive-buildings-v1"}',
            "Content/WorldData/Buildings/santa_monica_downtown.json": '{"format": "worlddrive-buildings-v1"}',
            "Content/WorldData/Ground/santa_monica_ground.json": '{"format": "worlddrive-ground-v1"}',
            "Content/WorldData/Ground/README.md": "땅: © OpenStreetMap contributors, ODbL 1.0\n",
            "Content/WorldData/Streets/santa_monica_streets.json": '{"format": "worlddrive-streets-v1"}',
            "Content/WorldData/Streets/README.md": "길: © OpenStreetMap contributors, ODbL 1.0\n",
            "Content/WorldData/Buildings/README.md": "건물: © OpenStreetMap contributors, ODbL 1.0\n",
            "Data/Roads/SurfaceCases/case1.json": '{"generator_version": 3}',
            "Data/Roads/SurfaceCases/case2.json": '{"generator_version": 3}',
            "Data/Roads/SurfaceCases/Routes/santa_monica_routes.json": '{"format": "worlddrive-surface-test-routes-v1"}',
        }
        for base in (self.src, self.staged):
            for rel, text in files.items():
                path = os.path.join(base, *rel.split("/"))
                os.makedirs(os.path.dirname(path), exist_ok=True)
                put(path, text)
        self.set_default("santa_monica_surface")

    def tearDown(self):
        self.tmp.cleanup()

    def set_default(self, value, commented=False):
        os.makedirs(os.path.join(self.src, "Config"), exist_ok=True)
        put(os.path.join(self.src, "Config", "DefaultGame.ini"),
            "[Other]\nRoadSurface=nope\n[WorldDrive.World]\n; 주석\n;RoadSurface=commented\n%sRoadSurface=%s\n[Staging]\n" % (";" if commented else "", value))

    def staged_path(self, rel):
        return os.path.join(self.staged, *rel.split("/"))

    def check(self):
        return play_map.check_staged(self.staged, self.src)

    def test_complete_package_passes(self):
        problems, notes = self.check()
        self.assertEqual(problems, [])
        self.assertIn("default driving surface (source config): santa_monica_surface", notes)
        self.assertIn("road data files identical to the source: 15 of 15", notes)

    def test_default_read_from_the_right_section(self):
        self.assertEqual(play_map.read_default_surface(self.src), "santa_monica_surface")
        self.set_default("santa_monica_surface", commented=True)
        self.assertEqual(play_map.read_default_surface(self.src), "")
        problems, notes = self.check()
        self.assertEqual(problems, [])
        self.assertIn("default driving surface (source config): v1 - old single road", notes)
        # 이 저장소의 실제 설정: 기본은 다운타운 블록 도로망 (WD-052). 되돌리면 이 줄도 고친다.
        repo = os.path.dirname(os.path.dirname(HERE))
        self.assertEqual(play_map.read_default_surface(repo), play_map.NETWORK_SURFACE_NAME)

    def test_each_missing_or_empty_file_is_a_problem(self):
        for rel in play_map.STAGED_REQUIRED + ("Data/Roads/SurfaceCases/case2.json",):
            path = self.staged_path(rel)
            with open(path, "rb") as f:
                keep = f.read()
            os.remove(path)
            self.assertTrue(any(rel in p for p in self.check()[0]), "없음: " + rel)
            put(path, b"")
            self.assertTrue(any(rel in p for p in self.check()[0]), "빈 파일: " + rel)
            put(path, keep)
        self.assertEqual(self.check()[0], [])

    def test_changed_file_is_a_problem(self):
        put(self.staged_path("Content/WorldData/Roads/santa_monica_drills.json"), '{"format": "other"}')
        problems, _ = self.check()
        self.assertEqual(len(problems), 1)
        self.assertIn("differs", problems[0])

    def test_notice_must_name_the_sources(self):
        for folder in ("Roads", "Buildings", "Ground"):
            rel = "Content/WorldData/%s/README.md" % folder
            with open(self.staged_path(rel), "rb") as f:
                keep = f.read()
            for base in (self.src, self.staged):
                put(os.path.join(base, *rel.split("/")), "데이터\n")
            problems, _ = self.check()
            self.assertEqual(len(problems), 1, problems)
            self.assertTrue(rel in problems[0] and "ODbL" in problems[0] and "OpenStreetMap" in problems[0], problems)
            for base in (self.src, self.staged):
                put(os.path.join(base, *rel.split("/")), keep)

    def test_old_surface_is_a_problem(self):
        for base in (self.src, self.staged):
            put(os.path.join(base, "Content", "WorldData", "Roads", "santa_monica_surface.json"), '{"generator_version": 2}')
        self.assertTrue(any("not the current one" in p for p in self.check()[0]))

    def test_default_surface_must_be_staged(self):
        self.set_default("other_surface")
        self.assertTrue(any("other_surface.json is not staged" in p for p in self.check()[0]))
        self.set_default("case1")   # 표본 폴더의 이름도 게임이 받는다
        self.assertEqual(self.check()[0], [])
        self.set_default("../x")
        self.assertTrue(any("not a plain name" in p for p in self.check()[0]))

    def test_command_line_first_line_and_exit_code(self):
        tool = [sys.executable, "-I", os.path.join(HERE, "play_map.py"), "check-staged", "--staged", self.staged, "--source", self.src]
        r = subprocess.run(tool, capture_output=True, text=True)
        self.assertEqual((r.returncode, r.stdout.splitlines()[0]), (0, "OK: staged road data"))
        os.remove(self.staged_path("Content/WorldData/Roads/santa_monica_surface.json"))
        r = subprocess.run(tool, capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)
        self.assertTrue(r.stdout.startswith("FAILED: staged road data"))
        r = subprocess.run(tool[:-4] + ["--staged", os.path.join(self.tmp.name, "nope"), "--source", self.src], capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)


class MapCheckSurfaceTest(unittest.TestCase):
    """win-map-check.bat 의 요약(summarize_map_check.py)이 주행면을 판정하는 규칙 (WD-052): 옵션 없이 띄운 패키지는 도로망으로 시작해야 한다."""

    HEAD = ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (x)", "LogWorldDrive: Display: 지도 요청 폭주 차단기: 켜짐",
            "LogWorldDrive: Display: 차단기 신호 확인: 로그 줄 1, 타일셋 세대 1", "LogWorldDrive: Display: 루트 타일셋 도착 (감시 시간 3.2초)",
            "LogCesium: Loading tileset x"]
    NET = ['LogWorldDrive: Display: 주행면=새 주행면 /p/santa_monica_surface.json (worlddrive-road-surface-v1, 자유 주행. 기본 — 설정 [WorldDrive.World] RoadSurface "santa_monica_surface")',
           "LogWorldDrive: Display: 새 주행면 생성: santa_monica_surface (...)"]
    V1 = ['LogWorldDrive: Display: 주행면=v1 (Ocean Ave 띠 — 예전 한 길, ocean_ave_roads.json. URL 옵션 "v1")']

    def problems(self, lines, expect):
        s = summarize_map_check.summarize(lines)
        return s, summarize_map_check.verdict(s, 124, expect)

    def test_default_run_must_be_the_network_surface(self):
        s, problems = self.problems(self.HEAD + self.NET, "network")
        self.assertEqual(problems, [])
        self.assertEqual((s["surface"], s["surface_origin"], s["surface_built"]), ("network", "default", True))
        self.assertIn("chosen by default (config), built", summarize_map_check.surface_text(s))
        # 옵션 없이 띄웠는데 v1 이면(예전 패키지·되돌린 설정) 실패
        s, problems = self.problems(self.HEAD + [self.V1[0].replace("URL 옵션 \"v1\"", "기본 — 설정 없음")], "network")
        self.assertTrue(any("not the downtown block network" in p for p in problems))
        self.assertEqual(s["surface_origin"], "default")
        # 골랐지만 만들지 못했다 / 파일이 없다 / 주행면 줄이 없다
        self.assertTrue(any("not built" in p for p in self.problems(self.HEAD + self.NET[:1], "network")[1]))
        missing = ['LogWorldDrive: Display: 주행면=새 주행면 요청 "santa_monica_surface" — 파일을 찾지 못했거나 받을 수 없는 값 (기본 — 설정 [WorldDrive.World] RoadSurface)']
        s, problems = self.problems(self.HEAD + missing, "network")
        self.assertEqual(s["surface"], "network_missing")
        self.assertTrue(problems)
        self.assertTrue(self.problems(self.HEAD, "network")[1])

    def test_v1_run_and_any(self):
        s, problems = self.problems(self.HEAD + self.V1, "v1")
        self.assertEqual(problems, [])
        self.assertEqual((s["surface"], s["surface_origin"]), ("v1", "url"))
        self.assertTrue(self.problems(self.HEAD + self.NET, "v1")[1])
        self.assertEqual(self.problems(self.HEAD + self.V1, "any")[1], [])
        self.assertEqual(self.problems(self.HEAD + self.NET, "any")[1], [])

    def test_surface_prepare_failure_is_always_a_problem(self):
        lines = self.HEAD + self.NET[:1] + ["LogWorldDrive: Warning: 새 주행면 준비 실패: x"]
        self.assertTrue(any("could not be prepared" in p for p in self.problems(lines, "any")[1]))

    def test_only_the_first_world_counts_and_controller_echo_is_ignored(self):
        lines = ["LogAutomationController: " + self.V1[0]] + self.HEAD + self.NET + ["LogWorldDrive: Display: 주행면=v1 (다시 연 월드)"]
        s, _ = self.problems(lines, "network")
        self.assertEqual(s["surface"], "network")


class RunTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        self.msgs = []
        self.seen = 0
        self.ko = []

    def tearDown(self):
        self.tmp.cleanup()

    def go(self, args, env=None, answer="y", scenario="map", game_exit="0"):
        e = {"PATH": os.environ.get("PATH", ""), "FAKE_SCENARIO": scenario, "FAKE_EXIT": game_exit, "FAKE_EXPECT": FAKE_TOKEN,
             "WORLDDRIVE_CESIUM_ION_TOKEN": "outer-env-token", "WORLDDRIVE_GOOGLE_MAPS_KEY": "outer-key"}
        e.update(env or {})
        mode, pkg = (args + ["", ""])[:2]
        before = dict(os.environ)
        for key in ("SystemRoot", "SYSTEMROOT", "TEMP", "TMP"):   # Windows 에서 프로세스 시작에 필요한 것
            if key in os.environ:
                e.setdefault(key, os.environ[key])

        def fake_launcher(command, env):
            argv = shlex.split(command, posix=True)
            return subprocess.call([sys.executable, argv[0] + ".fake_game.py"] + argv[1:], env=env)
        code = play_map.run(self.root, mode, pkg, environ=e, ask=lambda _q: answer, out=self.msgs.append, launcher=fake_launcher,
                            korean=lambda line: self.ko.append((len(self.msgs), line)))
        self.assertEqual(dict(os.environ), before, "이 프로세스의 환경은 바뀌지 않는다")
        # 어떻게 끝나든 마지막 줄이 무슨 일인지와 다음 행동을 말한다 (WD-070). 이 줄은 하나뿐이고 ASCII 이며 토큰이 없다.
        last = self.msgs[-1]
        self.assertRegex(last, r"^==> [^\n]+\. NEXT: [^\n]+\.$")
        self.assertFalse(any(m.startswith("==>") for m in self.msgs[self.seen:-1]))
        self.seen = len(self.msgs)
        self.check_korean(last)
        self.assertTrue(last.isascii() or self.root in last, last)
        self.assertNotIn(FAKE_TOKEN, self.all_output())
        return code

    def check_korean(self, last):
        """영어 마지막 줄 바로 아래에 한국어 줄이 꼭 하나: 같은 경로를 말하고 토큰이 없다."""
        self.assertEqual([n for n, _ in self.ko], [len(self.msgs)], "한국어 줄은 영어 마지막 줄 바로 뒤에 하나")
        line = self.ko.pop()[1]
        self.assertRegex(line, r"^==> [^\n]*[가-힣][^\n]*\. 다음: [^\n]*[가-힣][^\n]*\.$")
        self.assertNotIn(FAKE_TOKEN, line)
        self.assertEqual(re.findall(r'"([^"]*)"', line), re.findall(r'"([^"]*)"', last), "보낼 폴더가 같다")
        self.last_ko = line

    def last(self):
        return self.msgs[-1]

    def write_token(self):
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)

    def test_closing_line_says_what_and_next(self):
        # 시작하지 못한 끝
        self.assertEqual(self.go(["map"]), 1)
        self.assertIn("no packaged game yet. NEXT: run Scripts\\win-package.bat", self.last())
        old = make_package(self.root, marker=False)
        self.assertEqual(self.go(["map"]), 1)
        self.assertIn("this package cannot be used. NEXT: run Scripts\\win-package.bat", self.last())
        self.assertEqual(self.go(["map", old + "-nope"]), 1)
        self.assertIn("check the folder name", self.last())
        shutil.rmtree(old)
        pkg = make_package(self.root)
        self.assertEqual(self.go(["map"]), 2)
        self.assertIn("no map token file. NEXT: make Config\\Secrets.ini", self.last())
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=\n")
        self.assertEqual(self.go(["map"]), 2)
        self.assertIn("token is empty", self.last())
        self.write_token()
        self.assertEqual(self.go(["map"], answer="n"), 1)
        self.assertIn("Cancelled, no map quota was used", self.last())
        self.assertEqual(self.go(["cesium"]), 1)
        self.assertIn("Nothing was started", self.last())
        self.assertEqual(self.run_dir(), "", "여기까지 아무것도 띄우지 않았다")
        # 게임이 돈 뒤의 끝: 보낼 폴더의 경로를 말한다
        self.assertEqual(self.go(["map"]), 0)
        self.assertIn("you were on the real map", self.last())
        self.assertIn('"%s"' % os.path.join(self.run_dir(), "share"), self.last())
        self.assertEqual(self.go(["offline"], scenario="offline"), 0)
        self.assertIn("you were on the test track", self.last())
        self.assertEqual(self.go(["map"], scenario="storm"), 3)
        self.assertIn("TEST TRACK (the request storm breaker", self.last())
        self.assertIn("do not start again yet", self.last())
        self.assertEqual(self.go(["map"], scenario="v1"), 5)
        self.assertIn("WRONG driving surface", self.last())
        self.assertEqual(self.go(["map"], game_exit="7"), 7)
        self.assertIn("ended abnormally (exit code 7)", self.last())
        self.assertEqual(self.go(["map"], scenario="nolog"), 1)
        self.assertIn("The game did not start", self.last())
        os.makedirs(os.path.join(pkg, "WorldDrive", "Config"), exist_ok=True)
        put(os.path.join(pkg, "WorldDrive", "Config", "Secrets.ini"), "x")
        self.assertEqual(self.go(["map"]), 1)
        self.assertIn("NEXT: delete ", self.last())

    def test_closing_line_for_unusual_ends(self):
        def f(*a, **k):
            en, ko = play_map.closing_for_result(*a, **k)
            self.assertTrue(en.isascii(), en)
            self.assertRegex(ko, r"^==> .*[가-힣].*\. 다음: .*[가-힣].*\.$")
            return en, ko
        # 연습 코스로 대체된 까닭마다: 다시 켜도 되는 것(토큰·인터넷을 고친 뒤)과 아닌 것
        http = play_map.WHY_HTTP
        for why, words, words_ko, again in (
                (http + "401", "CesiumIonToken=", "CesiumIonToken=", True), (http + "403", "CesiumIonToken=", "CesiumIonToken=", True),
                (play_map.WHY_NO_ANSWER, "internet connection", "인터넷", True), (play_map.WHY_TIMEOUT, "internet connection", "인터넷", True),
                (http + "429", "do not start again now - the request limit", "지금 다시 켜지 마세요. 지도 요청 한도", False),
                (http + "404", "do not start again yet", "아직 다시 켜지 마세요", False), (http + "500", "do not start again yet", "아직 다시 켜지 마세요", False),
                (http + "503", "do not start again yet", "아직 다시 켜지 마세요", False), (play_map.WHY_STORM, "do not start again yet", "아직 다시 켜지 마세요", False),
                (play_map.WHY_PREPARE, "do not start again yet", "아직 다시 켜지 마세요", False), (play_map.WHY_SURFACE, "do not start again yet", "아직 다시 켜지 마세요", False),
                (play_map.WHY_OTHER, "do not start again yet", "아직 다시 켜지 마세요", False)):
            en, ko = f("fell_back", why, 0, "s", 1)
            self.assertIn(words, en)
            self.assertIn(words_ko, ko)
            self.assertIn("(%s)" % why, en)
            self.assertEqual("then start again" in en, again, en)
            self.assertEqual("다시 켜세요" in ko, again, ko)
            if not again:
                self.assertNotIn("internet", en)
                self.assertNotIn("인터넷", ko)
        self.assertEqual(set(play_map.WHY_KO), {getattr(play_map, n) for n in dir(play_map) if n.startswith("WHY_") and n not in ("WHY_KO", "WHY_HTTP")})
        for args, en, ko in ((("not_map", "x", 0, "s", 1), "NOT opened", "열리지 않았습니다"), (("unknown", "x", 0, "s", 1), "not known", "알 수 없습니다"),
                             (("map_without_network", "x", 0, "s", 1), "WRONG", "다른 길"), (("v1_not_selected", "x", 0, "s", 1), "WRONG", "다른 길"),
                             (("map", "", 0, "s", 1), "real map", "실제 지도를 달렸습니다"), (("v1", "", 0, "s", 1), "real map", "실제 지도를 달렸습니다"),
                             (("offline", "", 0, "s", 1), "test track", "연습 코스를 달렸습니다"), (("map", "", -1073741819, "s", 1), "abnormally", "비정상"),
                             (("map", "", 0, "s", 0), "no drive log was recorded", "남지 않았다고"), (("map", "", 0, "", 0), "could not be made", "만들지 못했다고")):
            self.assertIn(en, f(*args)[0])
            self.assertIn(ko, f(*args)[1])

    def test_tiles_never_arrived(self):
        # WD-070: 안내 로그가 있는데 "들어옴" 이 없으면 달렸다고 하지 않는다. 종료 코드의 뜻은 그대로. 로그의 글은 옮기지 않는다.
        make_package(self.root)
        self.write_token()
        for scenario, words, words_ko, tiles in (("tiles-arrived", "you were on the real map", "실제 지도를 달렸습니다", "map tiles: arrived"),
                                                 ("tiles-never", "ENDED BEFORE THE MAP HAD COME IN", "다 들어오기 전에 끝났습니다", "map tiles: not reported as arrived"),
                                                 ("tiles-short", "ENDED BEFORE THE MAP HAD COME IN", "다 들어오기 전에 끝났습니다", "map tiles: not reported as arrived"),
                                                 ("map", "you were on the real map", "실제 지도를 달렸습니다", "")):
            self.assertEqual(self.go(["map"], scenario=scenario), 0, scenario)
            self.assertIn(words, self.last())
            self.assertIn(words_ko, self.last_ko)
            summary = get(os.path.join(self.run_dir(), "share", "summary.txt"))
            self.assertEqual([ln for ln in summary.splitlines() if ln.startswith("map tiles")], [tiles] if tiles else [])
            self.assertTrue(summary.isascii())
            for text in ("지도 불러오기", "MARK-7"):
                self.assertNotIn(text, self.all_output() + summary + self.last_ko)
        self.assertEqual(play_map.tiles_state("LogAutomationController: 지도 불러오기 안내: 들어옴"), "")
        # 게임이 실제로 남기는 글자와 같은가
        repo = os.path.dirname(os.path.dirname(HERE))
        cpp = get(os.path.join(repo, "Source", "WorldDrive", "Private", "WorldDriveGameMode.cpp"))
        self.assertIn('TEXT("%s 시작")' % play_map.TILES_NOTICE, cpp)
        self.assertIn('TEXT("%s %%s (' % play_map.TILES_NOTICE, cpp)
        self.assertEqual(cpp.count('TEXT("들어옴 — '), 2)

    def test_korean_only_on_a_console(self):
        tool = [sys.executable, "-I", os.path.join(HERE, "play_map.py"), "run", "--root", self.root]
        r = subprocess.run(tool, capture_output=True, stdin=subprocess.DEVNULL)
        self.assertEqual(r.returncode, 1)
        self.assertTrue(r.stdout.isascii(), "파이프에는 ASCII 만")
        self.assertTrue(r.stdout.strip().splitlines()[-1].startswith(b"==> Nothing was started"))

    @unittest.skipIf(os.name == "nt", "pty 는 Windows 에 없다 — 콘솔의 한국어는 Windows 에서 사람이 본다")
    def test_korean_on_a_real_terminal(self):
        import pty
        tool = [sys.executable, "-I", os.path.join(HERE, "play_map.py"), "run", "--root", self.root]
        for locale, has_korean in (("en_US.UTF-8", True), ("en_US.ISO8859-1", False)):   # 뒤의 것은 한글을 쓸 수 없는 콘솔
            master, slave = pty.openpty()
            p = subprocess.Popen(tool, stdin=subprocess.DEVNULL, stdout=slave, stderr=slave, env={"PATH": os.environ.get("PATH", ""), "LC_ALL": locale})
            os.close(slave)
            data = b""
            while True:
                try:
                    chunk = os.read(master, 4096)
                except OSError:
                    break
                if not chunk:
                    break
                data += chunk
            os.close(master)
            self.assertEqual(p.wait(), 1, locale)
            lines = data.decode("utf-8").replace("\r", "").strip().splitlines()
            english = next(i for i, ln in enumerate(lines) if ln.startswith("==> Nothing was started"))
            self.assertEqual(len(lines) - 1 - english, 1 if has_korean else 0, lines)
            if has_korean:
                self.assertRegex(lines[-1], r"^==> 만들어 둔 게임.* 다음: ")

    def test_korean_failure_keeps_the_exit_code(self):
        # 한국어 줄을 쓰다 어떤 오류가 나도(인코딩·콘솔 쓰기 실패) 영어 줄과 종료 코드는 그대로다. 쓰기 실패는 버퍼에 글자를 남기므로 진짜 파이썬의 끝까지 본다.
        for kind in ("UnicodeEncodeError('x', 'x', 0, 1, 'x')", "OSError(22, 'x')", "ValueError('x')"):
            code = ("import importlib.util, io, sys\n"
                    "sys.dont_write_bytecode = True\n"
                    "spec = importlib.util.spec_from_file_location('play_map', %r); m = importlib.util.module_from_spec(spec); spec.loader.exec_module(m)\n"
                    "class Raw(io.RawIOBase):\n"
                    "    def writable(self): return True\n"
                    "    def isatty(self): return True\n"
                    "    def write(self, b):\n"
                    "        if not bytes(b).isascii(): raise %s\n"
                    "        return sys.__stdout__.buffer.write(b)\n"
                    "sys.stdout = io.TextIOWrapper(io.BufferedWriter(Raw()), encoding='utf-8')\n"
                    "sys.exit(m.run(%r, 'map', '', environ={}))\n") % (os.path.join(HERE, "play_map.py"), kind, self.root)
            r = subprocess.run([sys.executable, "-I", "-c", code], capture_output=True, text=True)
            self.assertEqual(r.returncode, 1, kind + r.stderr)
            self.assertTrue(r.stdout.strip().splitlines()[-1].startswith("==> Nothing was started"), r.stdout)

    def test_unknown_option_is_not_the_token_code(self):
        make_package(self.root)
        tool = [sys.executable, "-I", os.path.join(HERE, "play_map.py"), "run", "--root", self.root]
        for rest in (["--foo"], ["map", "--foo", "--pause"], ["-x", "offline"], ["map", "a", "b", "c"]):
            r = subprocess.run(tool + rest, capture_output=True, text=True, stdin=subprocess.DEVNULL)
            self.assertEqual(r.returncode, 1, rest)
            self.assertRegex(r.stdout.strip().splitlines()[-1], r"^==> Nothing was started\. NEXT: .+\.$")
        self.assertEqual(self.run_dir(), "")

    def test_closing_line_when_the_script_itself_fails(self):
        make_package(self.root)

        def raising(error):
            def launcher(_command, _env):
                raise error
            return launcher
        for error, code, words in ((OSError("secret-path"), 1, "The game did not start"), (KeyboardInterrupt(), 1, "Ctrl+C"),
                                   (RuntimeError("secret-path"), 1, "start script failed")):
            msgs, ko = [], []
            self.assertEqual(play_map.run(self.root, "offline", "", environ={}, out=msgs.append, launcher=raising(error), korean=ko.append), code)
            self.assertEqual(len(ko), 1)
            self.assertRegex(ko[0], r"^==> .*[가-힣].*\. 다음: ")
            self.assertNotIn("secret-path", ko[0])
            self.assertRegex(msgs[-1], r"^==> .*NEXT: ")
            self.assertIn(words, msgs[-1])
            self.assertNotIn("secret-path", "\n".join(msgs))

    def test_pause_switches_are_only_passed_through(self):
        # 창을 붙들지는 배치가 정한다. 파이썬은 그 말을 모드나 패키지 폴더로 잘못 읽지 않는다. 저장소 경로는 그대로다.
        tool = [sys.executable, "-I", os.path.join(HERE, "play_map.py"), "run", "--root", self.root]
        for rest in (["--pause"], ["map", "--no-pause"], ["--PAUSE", "offline"], ["offline", "nope folder", "--no-pause"]):
            r = subprocess.run(tool + rest, capture_output=True, text=True, stdin=subprocess.DEVNULL)
            self.assertEqual(r.returncode, 1, rest)
            self.assertEqual(r.stderr, "", rest)
            lines = r.stdout.strip().splitlines()
            self.assertRegex(lines[-1], r"^==> .*NEXT: ")
            self.assertIn("check the folder name" if "nope folder" in rest else "no packaged game yet", lines[-1])

    def run_dir(self):
        base = os.path.join(self.root, "Saved", "PlayLogs")
        dirs = sorted(os.listdir(base)) if os.path.isdir(base) else []
        return os.path.join(base, dirs[-1]) if dirs else ""

    def all_output(self):
        return "\n".join(self.msgs)

    def test_old_package_refused_before_token_read(self):
        make_package(self.root, marker=False)
        # 토큰 파일이 없어도 코드 1(거부) — 토큰을 찾기 전에 멈췄다는 뜻 (토큰 파일 없음은 코드 2)
        self.assertEqual(self.go(["map"]), 1)
        self.assertIn("REFUSED", self.all_output())
        self.assertEqual(self.run_dir(), "")

    def test_missing_and_empty_token(self):
        make_package(self.root)
        self.assertEqual(self.go(["map"]), 2)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=\n")
        self.assertEqual(self.go(["map"]), 2)
        self.assertEqual(self.run_dir(), "")

    def test_cancel(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], answer="n"), 1)
        self.assertEqual(self.run_dir(), "")

    def test_map_run_token_only_in_game_and_not_printed(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"]), 0)
        d = self.run_dir()
        self.assertEqual(get(os.path.join(d, "token-seen.txt")), "match")
        self.assertNotIn(FAKE_TOKEN, self.all_output())
        share = os.listdir(os.path.join(d, "share"))
        self.assertEqual(sorted(share), ["drive.csv", "summary.txt"])
        self.assertNotIn(FAKE_TOKEN, get(os.path.join(d, "share", "summary.txt")))
        args = get(os.path.join(d, "args.txt")).splitlines()
        # 인자 없음(map) = 다운타운 블록 도로망을 명시해 연다 (WD-052)
        self.assertEqual(args[0], "/Game/Maps/TestTrack?RoadSurface=santa_monica_surface")
        self.assertIn("-windowed", args)
        self.assertIn("downtown block network", self.all_output())
        self.assertNotIn(FAKE_TOKEN, "\n".join(args))

    def test_drive_summary_is_made_from_the_shared_csv_only(self):
        # WD-060: share 에 한국어 요약이 더해진다. 게임 로그의 글(여기서는 토큰 원문)은 들어가지 않는다.
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], env={"FAKE_DRIVE": "1"}), 0)
        d = self.run_dir()
        share = os.path.join(d, "share")
        self.assertIn(FAKE_TOKEN, get(os.path.join(d, "play.log")))
        self.assertEqual(sorted(os.listdir(share)), ["drive-summary.txt", "drive.csv", "summary.txt"])
        for name in os.listdir(share):
            self.assertNotIn(FAKE_TOKEN, get(os.path.join(share, name)), name)
        text = get(os.path.join(share, "drive-summary.txt"))
        self.assertIn("Ocean Ave", text)
        self.assertIn("다운타운 한 바퀴 A", text)
        self.assertNotIn(self.root, text)
        self.assertIn("drive-summary.txt", self.all_output())

    def test_drive_summary_failure_does_not_change_the_result(self):
        # 읽을 수 없는 기록(가짜 게임의 기본 csv): 요약 파일은 없고, 종료 코드·기록 파일은 그대로다
        make_package(self.root)
        self.assertEqual(self.go(["offline"], scenario="offline"), 0)
        self.assertEqual(sorted(os.listdir(os.path.join(self.run_dir(), "share"))), ["drive.csv", "summary.txt"])
        self.assertIn("could not be made", self.all_output())
        self.assertFalse(play_map.write_drive_summary(os.path.join(self.root, "no-such-folder")))

    def test_yes_env_skips_question(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], env={"WD_PLAY_MAP_YES": "1"}, answer="n"), 0)

    def test_network_is_the_same_as_map(self):
        # 예전 이름 network 는 map 과 같은 뜻으로 남아 있다 (호환)
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["network"], scenario="network"), 0)
        d = self.run_dir()
        self.assertTrue(d.endswith("-map"), d)
        args = get(os.path.join(d, "args.txt")).splitlines()
        self.assertEqual(args[0], "/Game/Maps/TestTrack?RoadSurface=santa_monica_surface")

    def test_v1_url_and_result(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        for name in ("v1", "oceanave"):
            self.assertEqual(self.go([name], scenario="v1"), 0, name)
            d = self.run_dir()
            self.assertEqual(get(os.path.join(d, "args.txt")).splitlines()[0], "/Game/Maps/TestTrack?RoadSurface=v1")
            self.assertEqual(get(os.path.join(d, "token-seen.txt")), "match")
            self.assertIn("result: v1", get(os.path.join(d, "share", "summary.txt")))
        self.assertIn("old single road", self.all_output())
        # 요청한 면이 아니면 5: v1 을 요청했는데 도로망이 깔렸다 / map 을 요청했는데 예전 한 길이다
        self.assertEqual(self.go(["v1"], scenario="map"), 5)
        self.assertEqual(self.go(["map"], scenario="v1"), 5)

    def test_package_without_network_surface(self):
        # 도로망 주행면이 없는(또는 예전 면인) 패키지: map 은 토큰을 읽기 전에 거부하고 아무것도 띄우지 않는다. v1 은 열린다.
        for kwargs in ({"network": False}, {"surface_gen": 2}):
            with tempfile.TemporaryDirectory() as root:
                self.root, self.msgs, self.seen = root, [], 0
                make_package(root, **kwargs)
                self.assertEqual(self.go(["map"]), 1)          # 토큰 파일이 없는데도 2 가 아니라 1 = 토큰을 찾기 전에 멈췄다
                self.assertIn("REFUSED", self.all_output())
                self.assertIn("v1", self.all_output())
                self.assertEqual(self.run_dir(), "")
                write_secrets(root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
                self.assertEqual(self.go(["network"]), 1)
                self.assertEqual(self.run_dir(), "")
                self.assertEqual(self.go(["v1"], scenario="v1"), 0)
                self.assertEqual(get(os.path.join(self.run_dir(), "args.txt")).splitlines()[0], "/Game/Maps/TestTrack?RoadSurface=v1")
        self.root = self.tmp.name

    def test_unknown_mode_starts_nothing(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["cesium"]), 1)
        self.assertEqual(self.run_dir(), "")

    def test_fallback_and_crash_codes(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], scenario="storm"), 3)
        self.assertEqual(self.go(["map"], game_exit="7"), 7)
        self.assertEqual(self.go(["map"], scenario="nolog", game_exit="0"), 1)
        self.assertEqual(self.go(["network"], scenario="v1"), 5)

    def test_offline_no_token_passed(self):
        make_package(self.root, marker=False)   # 오프라인은 옛 패키지도 된다
        self.assertEqual(self.go(["offline"], scenario="offline"), 0)
        self.assertEqual(get(os.path.join(self.run_dir(), "token-seen.txt")), "none")

    def test_street_no_token_no_question(self):
        """거리 견본 (WD-076): 열쇠 파일이 있어도 읽지 않고, 묻지 않고, 바깥 환경의 열쇠도 넘기지 않는다."""
        make_package(self.root, marker=False)   # 지도 서비스를 쓰지 않으므로 기능 표식이 필요 없다
        self.write_token()
        real, asked = play_map.read_ion_token, []
        play_map.read_ion_token = lambda _p: asked.append("token") or FAKE_TOKEN
        try:
            self.assertEqual(self.go(["street"], scenario="street", answer="n"), 0)   # 물었다면 n 이라 취소됐을 것이다
        finally:
            play_map.read_ion_token = real
        self.assertEqual(asked, [])
        self.assertEqual(get(os.path.join(self.run_dir(), "token-seen.txt")), "none")
        args = get(os.path.join(self.run_dir(), "args.txt")).split("\n")
        self.assertEqual(args[0], "/Game/Maps/TestTrack?StreetSample=1")
        self.assertIn("-windowed", args)
        self.assertIn("you were on the sample street", self.last())
        self.assertIn('"%s"' % os.path.join(self.run_dir(), "share"), self.last())
        self.assertIn("거리 견본을 달렸습니다", self.last_ko)
        self.assertTrue(any("Tab full map" in m for m in self.msgs))
        self.assertFalse(any("quota" in m or "real map" in m for m in self.msgs))
        self.assertTrue(os.path.isfile(os.path.join(self.run_dir(), "share", "drive.csv")))

    def test_street_that_did_not_come_up(self):
        make_package(self.root)
        self.assertEqual(self.go(["street"], scenario="street-failed"), 3)
        self.assertIn("so you were on the TEST TRACK (the sample street could not be built)", self.last())
        self.assertIn("연습 코스로 바뀌었습니다 (거리 견본을 만들지 못함)", self.last_ko)
        self.assertEqual(self.go(["street"], scenario="offline"), 5)   # 옵션을 모르는 옛 게임은 연습 코스를 연다
        self.assertIn("did not show the sample street. NEXT: run Scripts\\win-package.bat", self.last())
        self.assertEqual(self.go(["street"], scenario="map"), 4)
        self.assertEqual(self.go(["street"], scenario="street", game_exit="7"), 7)

    def test_street_failure_reasons(self):
        """대체된 까닭을 가른다: 길 데이터 / 건물 데이터 / 재질 / 화면 없음 / 그 밖. 로그의 글은 옮기지 않는다."""
        head = "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제)\nLogWorldDrive: Warning: 거리 견본을 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: "
        built = "거리 견본을 만들지 못했습니다: "
        for tail, want in ((play_map.STREET_SURFACE_FAILED + ": 요청한 주행면 파일을 찾지 못했습니다", play_map.WHY_SURFACE),
                           (built + "건물 파일을 읽지 못했습니다: /secret/path.json", play_map.WHY_STREET_BUILDINGS),
                           (built + "건물 w1 의 외곽선이 잘못됐습니다.", play_map.WHY_STREET_BUILDINGS),
                           (built + "거리 견본의 재질 2개가 없습니다.", play_map.WHY_STREET_MATERIALS),
                           (built + "화면 없는 패키지 실행에서는 거리의 메시를 만들 수 없습니다.", play_map.WHY_STREET_NO_SCREEN),
                           (built + "거리 견본 구간의 블록 둘레를 주행면에서 찾지 못했습니다.", play_map.WHY_STREET)):
            self.assertEqual(play_map.classify_log(head + tail, "street"), ("street_fell_back", 3, want), tail)
            self.assertIn(want, play_map.WHY_KO)

    def test_street_needs_a_package_that_has_it(self):
        for kwargs in ({"street": False}, {"network": False}, {"surface_gen": 2}):
            pkg = make_package(self.root, **kwargs)
            self.assertEqual(self.go(["street"], scenario="street"), 1, kwargs)
            self.assertIn("this package cannot be used. NEXT: run Scripts\\win-package.bat", self.last())
            self.assertEqual(self.run_dir(), "", "아무것도 띄우지 않았다")
            shutil.rmtree(pkg)

    def test_street_lines_match_the_game(self):
        """로그에서 찾는 문구가 게임 코드에 그대로 있다."""
        src = os.path.join(os.path.dirname(os.path.dirname(HERE)), "Source", "WorldDrive", "Private")
        self.assertIn('TEXT("' + play_map.STREET_BUILT, get(os.path.join(src, "StreetSampleActor.cpp")))
        mode = get(os.path.join(src, "WorldDriveGameMode.cpp"))
        self.assertIn('TEXT("' + play_map.STREET_SHOWN, mode)
        self.assertIn(play_map.FALLBACK, mode)
        self.assertIn('TEXT("' + play_map.STREET_SURFACE_FAILED, mode)
        self.assertIn('TEXT("거리 견본을")', mode)
        reasons = get(os.path.join(src, "StreetSampleActor.cpp")) + get(os.path.join(src, "StreetBuildings.cpp"))
        for words in play_map.STREET_BUILDINGS_FAILED + (play_map.STREET_MATERIALS_FAILED, play_map.STREET_NO_SCREEN):
            self.assertIn(words, reasons)

    def test_city_no_token_no_question(self):
        """직접 만든 다운타운 (WD-078): street 와 같은 규칙 — 열쇠 파일을 읽지 않고, 묻지 않고, 바깥 환경의 열쇠도 넘기지 않는다."""
        make_package(self.root, marker=False)
        self.write_token()
        real, asked = play_map.read_ion_token, []
        play_map.read_ion_token = lambda _p: asked.append("token") or FAKE_TOKEN
        try:
            self.assertEqual(self.go(["city"], scenario="city", answer="n"), 0)
        finally:
            play_map.read_ion_token = real
        self.assertEqual(asked, [])
        self.assertEqual(get(os.path.join(self.run_dir(), "token-seen.txt")), "none")
        args = get(os.path.join(self.run_dir(), "args.txt")).split("\n")
        self.assertEqual(args[0], "/Game/Maps/TestTrack?CityDistrict=1")
        self.assertIn("-windowed", args)
        self.assertIn("you were on the self-made downtown", self.last())
        self.assertIn("직접 만든 다운타운을 달렸습니다", self.last_ko)
        self.assertTrue(any("Tab full map" in m for m in self.msgs))
        self.assertFalse(any("quota" in m or "real map" in m for m in self.msgs))
        self.assertTrue(os.path.isfile(os.path.join(self.run_dir(), "share", "drive.csv")))

    def test_city_that_did_not_come_up(self):
        make_package(self.root)
        self.assertEqual(self.go(["city"], scenario="city-failed"), 3)
        self.assertIn("so you were on the TEST TRACK (the self-made downtown could not be built)", self.last())
        self.assertIn("연습 코스로 바뀌었습니다 (직접 만든 다운타운을 만들지 못함)", self.last_ko)
        for scenario in ("offline", "street"):   # 옵션을 모르는 옛 게임, 견본만 지어진 게임
            self.assertEqual(self.go(["city"], scenario=scenario), 5, scenario)
            self.assertIn("did not show the self-made downtown. NEXT: run Scripts\\win-package.bat", self.last())
        self.assertEqual(self.go(["street"], scenario="city"), 5)
        self.assertEqual(self.go(["city"], scenario="map"), 4)
        self.assertEqual(self.go(["city"], scenario="city", game_exit="7"), 7)

    def test_city_failure_reasons(self):
        head = "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제)\nLogWorldDrive: Warning: 구역 도시를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: 구역 도시를 만들지 못했습니다: "
        for tail, want in (("땅 파일이 없습니다: /secret/path.json", play_map.WHY_CITY_DATA),
                           ("건물 파일을 읽지 못했습니다: /secret/path.json", play_map.WHY_CITY_DATA),
                           ("구역 도시의 재질이 없습니다: /Game/X", play_map.WHY_CITY_MATERIALS),
                           ("화면 없는 패키지 실행에서는 구역 도시의 메시를 만들 수 없습니다.", play_map.WHY_CITY_NO_SCREEN),
                           ("도로망에 Ocean Avenue 가 없습니다.", play_map.WHY_CITY)):
            self.assertEqual(play_map.classify_log(head + tail, "city"), ("city_fell_back", 3, want), tail)
            self.assertIn(want, play_map.WHY_KO)

    def test_city_needs_a_package_that_has_it(self):
        for kwargs in ({"city": False}, {"city": "no-ground"}, {"network": False}, {"surface_gen": 2}):
            pkg = make_package(self.root, **kwargs)
            self.assertEqual(self.go(["city"], scenario="city"), 1, kwargs)
            self.assertIn("this package cannot be used. NEXT: run Scripts\\win-package.bat", self.last())
            self.assertEqual(self.run_dir(), "", "아무것도 띄우지 않았다")
            shutil.rmtree(pkg)

    def test_city_lines_match_the_game(self):
        src = os.path.join(os.path.dirname(os.path.dirname(HERE)), "Source", "WorldDrive", "Private")
        actor, mode = get(os.path.join(src, "CityDistrictActor.cpp")), get(os.path.join(src, "WorldDriveGameMode.cpp"))
        self.assertIn('TEXT("' + play_map.CITY_BUILT, actor)
        self.assertIn('TEXT("' + play_map.CITY_SHOWN, mode)
        self.assertIn('TEXT("구역 도시를")', mode)
        for words in (play_map.CITY_MATERIALS_FAILED, play_map.CITY_NO_SCREEN, "땅 파일이 없습니다"):
            self.assertIn(words, actor)

    def test_path_with_spaces_and_specials(self):
        sub = os.path.join(self.root, "dir with space & 100%!")
        os.makedirs(sub)
        self.root = sub
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"]), 0)
        self.assertTrue(os.path.isfile(os.path.join(self.run_dir(), "play.log")))


class BatchFileTest(unittest.TestCase):
    """더블클릭용 배치의 글자 검사 (WD-070). **cmd 로 실행해 본 것이 아니다** — 창이 남는지는 Windows 에서 사람이 본다."""

    def read(self, name):
        with open(os.path.join(os.path.dirname(HERE), name), "rb") as f:
            raw = f.read()
        self.assertTrue(raw.isascii(), name)
        text = raw.decode("ascii").replace("\r\n", "\n")
        return [ln for ln in text.split("\n") if ln.strip() and not ln.upper().startswith("REM")]

    def test_every_way_out_goes_through_the_pause(self):
        lines = self.read("win-play-map.bat")
        finish = lines.index(":finish")
        self.assertFalse([ln for ln in lines[:finish] if "exit" in ln.lower().split()], ":finish 앞에서 끝나는 길이 있다")
        tail = lines[finish:]
        self.assertEqual(tail[1], 'if not "%PAUSE_AT_END%"=="1" exit /b %RC%')
        self.assertEqual(tail[-2:], ["pause", "exit /b %RC%"])
        run = next(i for i, ln in enumerate(lines) if "play_map.py" in ln)
        self.assertEqual(lines[run + 1:run + 3], ['set "RC=%ERRORLEVEL%"', "goto :finish"], "게임의 종료 코드를 바로 잡는다")
        no_python = lines[lines.index(":no_python"):finish]
        self.assertIn('set "RC=1"', no_python)
        self.assertTrue(any(ln.startswith("echo ==^>") and "NEXT:" in ln for ln in no_python))
        labels = {ln[1:] for ln in lines if ln.startswith(":")}
        for ln in lines:
            for target in re.findall(r"goto :(\w+)", ln):
                self.assertIn(target, labels)

    def test_shortcut_only_calls_the_other_file(self):
        lines = self.read("PLAY_REAL_MAP.bat")
        self.assertEqual(lines[-2:], ['call "%~dp0win-play-map.bat" map %*', "exit /b %ERRORLEVEL%"])
        self.assertFalse(any("YES" in ln or "TOKEN" in ln.upper() for ln in lines), "확인 질문을 건너뛰거나 토큰을 만지지 않는다")

    def test_street_shortcut(self):
        """PLAY_STREET.bat 은 PLAY_REAL_MAP.bat 과 모드 한 낱말만 다르다. 줄 끝은 CRLF."""
        street = self.read("PLAY_STREET.bat")
        self.assertEqual(street[-2:], ['call "%~dp0win-play-map.bat" street %*', "exit /b %ERRORLEVEL%"])
        self.assertEqual([ln.replace('" street %*', '" map %*') for ln in street], self.read("PLAY_REAL_MAP.bat"))
        city = self.read("PLAY_CITY.bat")
        self.assertEqual([ln.replace('" city %*', '" street %*') for ln in city], street)
        for name in ("PLAY_CITY.bat", "PLAY_STREET.bat", "PLAY_REAL_MAP.bat", "win-play-map.bat"):
            with open(os.path.join(os.path.dirname(HERE), name), "rb") as f:
                raw = f.read()
            self.assertEqual(raw.count(b"\n"), raw.count(b"\r\n"), name)

    def test_handout_tells_about_the_street(self):
        text = get(os.path.join(os.path.dirname(os.path.dirname(HERE)), "Packaging", "README_PLAY.txt"))
        for word in ("PLAY_STREET.bat", "Tab", "건물은 통과", "Broadway", "Santa Monica Blvd", "PLAY_CITY.bat", "보이는 땅과 바퀴가 닿는 땅"):
            self.assertIn(word, text)


if __name__ == "__main__":
    unittest.main(verbosity=1)
