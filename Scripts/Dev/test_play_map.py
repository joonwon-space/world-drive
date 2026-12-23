#!/usr/bin/env python3
"""play_map.py 의 단위 시험 (WD-049, CONSULT-043). 표준 라이브러리만, 네트워크·게임 없음.

    python3 -I Scripts/Dev/test_play_map.py

가짜 게임은 UTF-8 .py 파일이고 시험이 주입한 실행기(sys.executable)로 돈다 — 제품의 game_command 문자열을
shlex 로 나눠 넘기므로 Windows CreateProcess 의 인용 방식 자체는 여기서 확인하지 않는다(Mac 에서만 돌려 봤다).
가짜 패키지 폴더와 가짜 게임으로 패키지 표식 판정, 토큰을 읽기 전 거부,
토큰이 게임 환경에만 들어가는지, 종료 코드 전파, 로그 분류, 공유 폴더에 play.log 가 들어가지 않는지 본다.
가짜 토큰만 쓴다.
"""
import os
import shlex
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import play_map  # noqa: E402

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
lines = {
    "map": ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰) / ion 토큰 fake…6789 (31자) / Google 키 (없음)",
            "LogWorldDrive: Display: 주행면=v1 (Ocean Ave 띠)"],
    "network": ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰)",
                "LogWorldDrive: Display: 주행면=새 주행면 Content/WorldData/Roads/santa_monica_surface.json (worlddrive-road-surface-v1, 자유 주행. URL 옵션 \"santa_monica_surface\")",
                "LogWorldDrive: Display: 새 주행면 생성: santa_monica_surface (...)"],
    "storm": ["LogWorldDrive: Display: 월드 소스=CesiumIonGoogleTiles (토큰)",
              "LogWorldDrive: Error: 지도 요청 폭주 차단: 60초 안에 5회",
              "LogWorldDrive: Warning: 실제 지도 월드를 쓸 수 없어 오프라인 테스트 트랙으로 다시 엽니다: ...",
              "LogWorldDrive: Display: 월드 소스=OfflineTestTrack (실제 지도 요청이 짧은 시간에 되풀이되어 요청을 멈추고 오프라인 테스트 트랙으로 다시 열었습니다.) / 자격 증명: 읽지 않음"],
    "offline": ["LogWorldDrive: Display: 월드 소스=OfflineTestTrack (강제) / 자격 증명: 읽지 않음"],
}
if scenario != "nolog":
    with open(log, "w", encoding="utf-8") as f:
        f.write("\n".join(lines.get(scenario, lines["map"])) + "\n")
    with open(os.path.join(run_dir, "drive.csv"), "w") as f:
        f.write("t,speed\n0,0\n")
sys.exit(int(os.environ.get("FAKE_EXIT", "0")))
'''


def make_package(root, name="Win64-20261224-100000-1", marker=True, level=None, network=True, label="abc123 win64 t", ok=True):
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
        put(surf, "{}")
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
        self.assertEqual(values["network_surface_level"], "1")
        self.assertEqual(values["build"], "abc123 win64 t")

    def test_no_surface_means_network_level_zero(self):
        pkg = make_package(self.root, network=False)
        self.assertEqual(play_map.read_marker(pkg)["network_surface_level"], "0")
        self.assertTrue(play_map.check_package(pkg, "map")[0])
        self.assertFalse(play_map.check_package(pkg, "network")[0])

    def test_old_package_without_marker(self):
        pkg = make_package(self.root, marker=False)
        self.assertFalse(play_map.check_package(pkg, "map")[0])
        self.assertFalse(play_map.check_package(pkg, "network")[0])
        self.assertTrue(play_map.check_package(pkg, "offline")[0])

    def test_lower_level_refused(self):
        pkg = make_package(self.root, level=play_map.MAP_SAFETY_LEVEL - 1)
        self.assertFalse(play_map.check_package(pkg, "map")[0])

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
        self.assertEqual(self.c([src_map], "map"), ("map", 0))
        self.assertEqual(self.c([src_off], "map"), ("not_map", 4))
        self.assertEqual(self.c([], "map"), ("unknown", 4))
        self.assertEqual(self.c([src_map, "Warning: ... 오프라인 테스트 트랙으로 다시 엽니다: x", src_off], "map")[1], 3)
        self.assertEqual(self.c([src_map, src_off], "network")[1], 3)
        self.assertEqual(self.c([src_map, "LogWorldDrive: Display: 주행면=v1 (...)"], "network"), ("map_without_network", 5))
        self.assertEqual(self.c([src_map, "주행면=새 주행면 요청 \"x\" — 파일을 찾지 못했거나", "새 주행면 생성: x"], "network")[1], 5)
        self.assertEqual(self.c([src_map, "주행면=새 주행면 a.json (v1)", "새 주행면 생성: x"], "network"), ("network", 0))
        self.assertEqual(self.c([src_off], "offline"), ("offline", 0))
        self.assertEqual(self.c([src_map], "offline")[1], 4)
        # 공유 요약에는 알려진 월드 소스 이름만 (임의 글자를 옮기지 않는다)
        self.assertEqual(play_map.classify_log("월드 소스=Secret123abc (x)", "map")[2], "started as unknown (token or plugin not usable)")
        # 자동화 컨트롤러가 다시 찍은 줄은 세지 않는다
        self.assertEqual(self.c(["LogAutomationController: " + src_map], "map")[1], 4)

    def test_reason_categories(self):
        base = ["월드 소스=CesiumIonGoogleTiles (x)"]
        why = lambda extra: play_map.classify_log("\n".join(base + extra + ["월드 소스=OfflineTestTrack (y)"]), "map")[2]
        self.assertIn("storm", why(["실제 지도 요청이 짧은 시간에 되풀이되어 요청을 멈추고"]))
        self.assertIn("HTTP 401", why(["실제 지도 로드에 실패해(HTTP 401) 오프라인"]))
        self.assertIn("in time", why(["제한 시간 안에 실제 지도를 불러오지 못해"]))
        self.assertIn("surface", why(["선택한 주행면 데이터를 준비하지 못해 오프라인"]))


class GateTest(unittest.TestCase):
    """win-map-check.bat 이 검사 프로그램의 결과를 받아들이는 규칙 (fail closed). 배치 파일은 같은 규칙을 cmd 로 쓴다."""

    def check(self, pkg):
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "play_map.py"), "check-package", "--package", pkg, "--mode", "map"],
                           capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr

    def test_rule(self):
        self.assertTrue(play_map.gate_passed(0, "OK: map safety level 1\n"))
        self.assertFalse(play_map.gate_passed(0, ""), "출력 없음")
        self.assertFalse(play_map.gate_passed(0, "Traceback (most recent call last):\nOK: x"), "첫 줄이 OK 가 아님")
        for code in (1, 2, -1, -1073741819, 3221225477, 255):
            self.assertFalse(play_map.gate_passed(code, "OK: map safety level 1"), "종료 코드 %d" % code)

    def test_real_checker(self):
        with tempfile.TemporaryDirectory() as root:
            new = make_package(root, name="Win64-20261224-100000-1")
            old = make_package(root, name="Win64-20261222-090000-7", marker=False)
            self.assertTrue(play_map.gate_passed(*self.check(new)))
            self.assertFalse(play_map.gate_passed(*self.check(old)))
            self.assertFalse(play_map.gate_passed(*self.check(os.path.join(root, "nope"))))

    def test_checker_crash_is_refused(self):
        # 검사 프로세스가 비정상 종료한 경우 (DLL 로드 실패·크래시를 흉내: 음수 또는 0 이 아닌 코드, 출력 없음)
        for snippet in ("import os; os.abort()", "import os; os._exit(-1)", "raise SystemExit(-1073741819)",
                        "import sys; sys.stdout.write('OK: x'); sys.stdout.flush(); import os; os.abort()"):
            r = subprocess.run([sys.executable, "-I", "-c", snippet], capture_output=True, text=True)
            self.assertNotEqual(r.returncode, 0, snippet)
            self.assertFalse(play_map.gate_passed(r.returncode, r.stdout + r.stderr), snippet)


class RunTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.root = self.tmp.name
        self.msgs = []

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
        code = play_map.run(self.root, mode, pkg, environ=e, ask=lambda _q: answer, out=self.msgs.append, launcher=fake_launcher)
        self.assertEqual(dict(os.environ), before, "이 프로세스의 환경은 바뀌지 않는다")
        return code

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
        self.assertEqual(args[0], "/Game/Maps/TestTrack")
        self.assertIn("-windowed", args)
        self.assertNotIn(FAKE_TOKEN, "\n".join(args))

    def test_yes_env_skips_question(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], env={"WD_PLAY_MAP_YES": "1"}, answer="n"), 0)

    def test_network_url_and_result(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["network"], scenario="network"), 0)
        args = get(os.path.join(self.run_dir(), "args.txt")).splitlines()
        self.assertEqual(args[0], "/Game/Maps/TestTrack?RoadSurface=santa_monica_surface")

    def test_fallback_and_crash_codes(self):
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"], scenario="storm"), 3)
        self.assertEqual(self.go(["map"], game_exit="7"), 7)
        self.assertEqual(self.go(["map"], scenario="nolog", game_exit="0"), 1)
        self.assertEqual(self.go(["network"], scenario="map"), 5)

    def test_offline_no_token_passed(self):
        make_package(self.root, marker=False)   # 오프라인은 옛 패키지도 된다
        self.assertEqual(self.go(["offline"], scenario="offline"), 0)
        self.assertEqual(get(os.path.join(self.run_dir(), "token-seen.txt")), "none")

    def test_path_with_spaces_and_specials(self):
        sub = os.path.join(self.root, "dir with space & 100%!")
        os.makedirs(sub)
        self.root = sub
        make_package(self.root)
        write_secrets(self.root, "[WorldDrive.Secrets]\nCesiumIonToken=%s\n" % FAKE_TOKEN)
        self.assertEqual(self.go(["map"]), 0)
        self.assertTrue(os.path.isfile(os.path.join(self.run_dir(), "play.log")))


if __name__ == "__main__":
    unittest.main(verbosity=1)
