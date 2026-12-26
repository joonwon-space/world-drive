#!/usr/bin/env python3
"""Google 타일 실행의 로그에 미니맵·전체 지도의 흔적이 있으면 실패하는지 (WD-077). 표준 라이브러리만, 게임·네트워크 없음.

    python3 -I Scripts/Dev/test_check_no_map_on_google.py

모든 로그는 가짜다. mac-capture.sh 는 임시 폴더의 사본을, 로그만 쓰는 가짜 엔진으로 돌린다 — 엔진 경로가 임시 폴더라 진짜 엔진도 지도 서비스도 부를 수 없다 (macOS 에서만).
"""
import contextlib
import io
import os
import shutil
import stat
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import check_drive_capture as cdc  # noqa: E402
import check_no_map_on_google as cng  # noqa: E402
import check_spot_capture as csc  # noqa: E402
import summarize_map_check as smc  # noqa: E402

P = "[2026.12.26-01.00.00:000][100]LogWorldDrive: Display: "
BUILT = P + "지도: 도로 정점 7210, 삼각형 9000, 길 이름 29개, 범위 1950 x 2280 m (Google 타일을 쓰지 않는 실행)"
CAPTURE = P + "[캡처] 월드 소스 "
START = P + "월드 소스=%s (이유) / ion 토큰 없음 / Google 키 없음"
SAYS = "minimap / full map was built"


def out_of(call):
    out = io.StringIO()
    with contextlib.redirect_stdout(out):
        code = call()
    return code, out.getvalue()


class NoMapOnGoogleTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, self.tmp)

    def log(self, *lines, encoding="utf-8"):
        path = os.path.join(self.tmp, "capture.log")
        with open(path, "w", encoding=encoding, newline="\r\n") as f:
            f.write("\n".join(lines) + "\n")
        return path

    def test_rule(self):
        for source in cng.GOOGLE:
            for line in (CAPTURE + source, START % source):
                for encoding in ("utf-8", "utf-8-sig", "utf-16"):
                    code, text = out_of(lambda: cng.main([self.log(line, BUILT, encoding=encoding)]))
                    self.assertEqual((code, SAYS in text), (1, True), (source, encoding))
                self.assertEqual(out_of(lambda: cng.main([self.log(line)]))[0], 0)
        self.assertEqual(out_of(lambda: cng.main([self.log(CAPTURE + "OfflineTestTrack", BUILT)]))[0], 0)   # 자체 도시·연습은 지도가 있어도 된다
        self.assertEqual(out_of(lambda: cng.main([self.log(BUILT)]))[0], 1)   # 무엇으로 열렸는지 모르면 통과시키지 않는다
        self.assertEqual(out_of(lambda: cng.main([os.path.join(self.tmp, "none.log")]))[0], 1)

    def test_words_match_the_game(self):
        """찾는 문구가 게임이 남기는 문구 그대로인가. 다르면 판정이 늘 통과한다."""
        with open(os.path.join(ROOT, "Source", "WorldDrive", "Private", "DriveMapSource.cpp"), encoding="utf-8") as f:
            self.assertIn('UE_LOG(LogWorldDrive, Display, TEXT("%s %%d' % cng.MARK, f.read())
        with open(os.path.join(ROOT, "Source", "WorldDriveWorld", "Private", "WorldSourceSelection.cpp"), encoding="utf-8") as f:
            text = f.read()
        for source in cng.GOOGLE:
            self.assertIn('return TEXT("%s");' % source, text)
        self.assertIn('TEXT("월드 소스=%s', text)

    def test_python_judges(self):
        """자리·주행 캡처(Windows 의 win-capture-detail.bat 도 이것을 부른다)와 실제 지도 점검(win-map-check.bat)의 판정이 실제로 이 규칙을 쓴다."""
        for source, wanted in (("CesiumIonGoogleTiles", True), ("OfflineTestTrack", False)):
            path = self.log(CAPTURE + source, START % source, BUILT)
            for call in (lambda: csc.main([self.tmp]), lambda: csc.main([self.tmp, "--detail"]), lambda: cdc.main([self.tmp])):
                code, text = out_of(call)
                self.assertEqual((code, SAYS in text), (1, wanted), source)
            argv, sys.argv = sys.argv, ["summarize_map_check.py", path]
            try:
                code, text = out_of(smc.main)
            finally:
                sys.argv = argv
            self.assertEqual((code, SAYS in text), (1, wanted), source)
        for name, judge in (("win-capture-detail.bat", "check_spot_capture.py"), ("win-map-check.bat", "summarize_map_check.py")):
            with open(os.path.join(ROOT, "Scripts", name), encoding="utf-8") as f:
                self.assertIn(judge, f.read())

    @unittest.skipUnless(sys.platform == "darwin", "mac-capture.sh 는 macOS 전용")
    def test_mac_capture_script(self):
        root, ue = os.path.join(self.tmp, "repo"), os.path.join(self.tmp, "ue")
        os.makedirs(os.path.join(root, "Scripts", "Dev"))
        for name in ("mac-capture.sh", "Dev/check_no_map_on_google.py", "Dev/check_spot_capture.py", "Dev/check_drive_capture.py"):
            shutil.copy(os.path.join(ROOT, "Scripts", name), os.path.join(root, "Scripts", name))
        editor = os.path.join(ue, "Engine", "Binaries", "Mac", "UnrealEditor.app", "Contents", "MacOS", "UnrealEditor")
        os.makedirs(os.path.dirname(editor))
        with open(editor, "w", encoding="utf-8") as f:
            f.write('#!/bin/bash\nfor a in "$@"; do case "$a" in -WDCaptureDir=*) d="${a#*=}" ;; esac; done\n'
                    'for n in $FAKE_PNG; do echo x > "$d/$n.png"; done\ncat "$FAKE_LOG"\n')
        os.chmod(editor, os.stat(editor).st_mode | stat.S_IXUSR)
        good = [CAPTURE + "CesiumIonGoogleTiles", P + "주행면=새 주행면 santa_monica_surface (기본 — 설정)", P + "새 주행면 생성: 정점 1", "TEST COMPLETE. EXIT CODE: 0"]
        v1 = [good[0], P + "주행면=v1 (URL 옵션)", good[3]]
        for mode, lines in (("cesium", good), ("cesium-v1", v1), ("cesium-spots", good), ("cesium-datum", good), ("cesium-contact", good), ("cesium-detail", good), ("cesium-drive", good)):
            for built in (False, True):
                env = dict(PATH=os.environ["PATH"], HOME=self.tmp, UE_ROOT=ue, WD_ALLOW_MAP_CAPTURE="1", FAKE_LOG=self.log(*(lines + [BUILT] * built)),
                           FAKE_PNG=" ".join(PNG), LANG="en_US.UTF-8")
                run = subprocess.run(["/bin/bash", os.path.join(root, "Scripts", "mac-capture.sh"), mode], env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=60)
                text = run.stdout.decode("utf-8", errors="replace")
                self.assertEqual(SAYS in text, built, (mode, text))
                if built:
                    self.assertEqual(run.returncode, 1, (mode, text))
                    self.assertIn("실패: Google 타일 실행에서 미니맵·전체 지도의 자료가 만들어졌습니다", text)
                elif mode in ("cesium", "cesium-v1"):
                    self.assertEqual(run.returncode, 0, (mode, text))   # 지도가 없으면 그대로 통과한다 (나머지 모드는 가짜 로그에 장면이 없어 다른 까닭으로 실패한다)


PNG = ("cesium_01_chase", "cesium_02_driver", "cesium_03_look_off", "cesium_04_look_v1", "cesium_05_look_v2")


if __name__ == "__main__":
    unittest.main()
