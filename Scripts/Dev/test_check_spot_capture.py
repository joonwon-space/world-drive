#!/usr/bin/env python3
"""check_spot_capture.py 의 단위 시험 (WD-053). 표준 라이브러리만, 게임·네트워크 없음.

    python3 -I Scripts/Dev/test_check_spot_capture.py

가짜 결과 폴더(빈 PNG 대신 1바이트 파일)와 가짜 로그로 판정만 본다. 실제 지도 실행의 로그로 돌려 본 것은 아니다 —
로그 줄의 꼴은 게임의 연습 실행(WorldDrive.Functional.MapSpots.DryRun)이 남긴 것과 같게 적었다.
"""
import os
import re
import shutil
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import check_spot_capture as csc  # noqa: E402


def spot_line(number, name, extra="놓기 물리 안정 (닿은 바퀴 4) | 타일 대기 2.1초 (100%), 위 시점 1.5초 (100%)", prefix="LogWorldDrive: Display: "):
    return ("[2026.12.24-01.00.00:000][100]%s[캡처] 자리 %02d %s | 갈림 | 노드 1 뒤 5.0 m | 엣지 e1_0_0 진행거리 5.0 m (경로 e0 → e1) | 차로 중심선에서 오른쪽 7.00 m | "
            "차 (1, 2) cm, 방위 140° | 가장자리까지 좌 16.00 m · 우 1.75 m | 바깥 바퀴 밖 0.80 m | 차 중심 면 위 | %s | 파일 cesium_spot_%02d_%s_chase.png, cesium_spot_%02d_%s_top.png"
            % (prefix, number, name, extra, number, name, number, name))


class SpotCaptureTest(unittest.TestCase):
    def make(self, count=22, extra_files=(), end=(1, 1), saved=True, skip_file=None, extra_lines=(), encoding="utf-8"):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        lines = ["LogWorldDrive: Display: [캡처] 월드 소스 CesiumIonGoogleTiles"]
        for i in range(1, count + 1):
            name = "fork%d_p05" % i
            lines.append(spot_line(i, name))
            lines.append(spot_line(i, name, prefix="LogAutomationController: Display: "))   # 제어기가 되적는 줄
            for kind in ("chase", "top"):
                file = "cesium_spot_%02d_%s_%s.png" % (i, name, kind)
                if file != skip_file:
                    with open(os.path.join(tmp.name, file), "wb") as f:
                        f.write(b"x")
        for file in extra_files:
            with open(os.path.join(tmp.name, file), "wb") as f:
                f.write(b"x")
        if saved:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 파일 %d개 저장 확인 (자리 %d곳 × 2장 + 덧붙인 장면 %d장). 걸린 시간 170초" % (count * 2 + len(extra_files), count, len(extra_files)))
        if end:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)" % end)
        lines.extend(extra_lines)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding=encoding, newline="\r\n") as f:
            f.write("\n".join(lines) + "\n")
        return tmp.name, log

    def test_good_run(self):
        run, log = self.make()
        problems, spots = csc.check(run, log)
        self.assertEqual(problems, [])
        self.assertEqual(len(spots), 22)   # 제어기가 되적은 줄은 세지 않는다
        self.assertEqual(spots[0]["chase"], "cesium_spot_01_fork1_p05_chase.png")
        self.assertEqual(csc.main([run]), 0)

    def lost_run(self, statuses=(), summary=True, limit=5, in_test=None, verdict=None, table=None, extra=(), encoding="utf-8"):
        """받지 못한 타일이 있는 자리 캡처 (WD-074). 줄의 꼴은 WD-071 세션의 실제 503 줄이고, 주소와 키는 가짜다."""
        url = "https://tiles.invalid/v1/3dtiles/datasets/x/files/y.glb?session=fake&key=FAKEKEY"
        raw = "[2026.12.25-03.31.35:710][932]LogCesium: Error: [2026-12-25 12:31:35.710] [error] [TilesetJsonLoader.cpp:1098] Received status code %d for tile content " + url
        lines = [raw % s for s in statuses]
        lines += ["LogAutomationController: Warning: 타일을 받지 못했습니다: HTTP %d, 1번째 (상한 5건)" % s for s in statuses]
        number = len(statuses) if in_test is None else in_test
        if summary:
            lines.append("[2026.12.25-05.40.01:123][100]LogWorldDrive: Display: [캡처] 받지 못한 타일 %d건%s · 상한 %d건 · 판정 %s"
                         % (number, " (HTTP 503 %d건)" % number if number else "", limit, verdict or ("통과" if number <= limit else "실패")))
        run, log = self.make(extra_lines=lines + list(extra), encoding=encoding)
        if table != "":
            with open(os.path.join(run, "lost-tiles.csv"), "w", encoding="utf-8", newline="\r\n") as f:
                f.write(table or "http_status,tiles\n%stotal,%d\n" % ("503,%d\n" % number if number else "", number))
        return run, log

    def main_text(self, args):
        import contextlib
        import io
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            code = csc.main(args)
        return code, out.getvalue()

    def test_lost_tiles(self):
        for encoding in ("utf-8", "utf-16"):
            run, _ = self.lost_run((503,), encoding=encoding)
            code, text = self.main_text([run])
            self.assertEqual(code, 0)
            self.assertIn("lost tiles (받지 못한 타일): 1 (HTTP 503 x1), .json 0, limit 5", text)
            self.assertNotIn("FAKEKEY", text)
        self.assertEqual(self.main_text([self.lost_run()[0]])[0], 0)
        self.assertEqual(self.main_text([self.lost_run((503,) * 5)[0]])[0], 0)
        code, text = self.main_text([self.lost_run((503,) * 6, in_test=5)[0]])   # 하나는 시험이 시작되기 전
        self.assertEqual(code, 1)
        self.assertIn("more than the limit of 5", text)
        self.assertIn("NOTE: 1 of the lost tiles came before or after", text)
        code, text = self.main_text([self.lost_run((503, 500), limit=1, in_test=1)[0]])   # 상한은 로그에서 읽는다
        self.assertEqual(code, 1)
        self.assertIn("(HTTP 500 x1, HTTP 503 x1), more than the limit of 1", text)

    def test_lost_tiles_refused(self):
        for status in (400, 401, 403, 429):
            code, text = self.main_text([self.lost_run((status,), in_test=0)[0]])
            self.assertEqual(code, 1)
            self.assertIn("refused tiles (key or quota): HTTP %d x1" % status, text)

    def test_lost_tiles_root_and_mismatch(self):
        root = "LogCesium: Error: [2026-12-25 05:30:01.123] [error] [ErrorList.h:89] Errors when loading tileset:"
        single = "LogCesium: Error: [2026-12-25 12:31:35.710] [error] [TilesetJsonLoader.cpp:1098] Received status code 503 for tile content https://tiles.invalid/v1/3dtiles/root.json?key=FAKEKEY"
        for line in (root, single):
            code, text = self.main_text([self.lost_run(extra=(line,))[0]])
            self.assertEqual(code, 1)
            self.assertIn("the root request of the map failed", text)
            self.assertNotIn("FAKEKEY", text)
        cases = (({"statuses": (503,), "summary": False}, "no '받지 못한 타일' summary line"), ({"in_test": 1}, "only 0 such error lines (주소 줄을 뺀 사본이면 원본 로그에서 판정하라)"), ({"statuses": (503,), "table": ""}, "missing: lost-tiles.csv"),
                 ({"statuses": (503,), "table": "http_status,tiles\ntotal,0\n"}, "does not match the summary line"), ({"statuses": (503,), "verdict": "실패"}, "judged its lost tiles as failed"))
        for kwargs, wanted in cases:
            code, text = self.main_text([self.lost_run(**kwargs)[0]])
            self.assertEqual(code, 1, wanted)
            self.assertIn(wanted, text)
        code, text = self.main_text([self.lost_run(summary=False, table="")[0]])   # 옛 판의 로그, 받지 못한 타일 없음
        self.assertEqual(code, 0)
        self.assertIn("NOTE: no '받지 못한 타일' summary line", text)

    def test_lost_tiles_need_summary(self):
        """새 실행은 요약 줄이 있어야 한다 — 유실이 없어도, 어느 캡처의 판정이어도."""
        run = self.lost_run(summary=False, table="")[0]
        code, text = self.main_text([run, "--require-lost-summary"])
        self.assertEqual(code, 1)
        self.assertIn("no '받지 못한 타일' summary line (--require-lost-summary)", text)
        self.assertEqual(self.main_text([self.lost_run()[0], "--require-lost-summary"])[0], 0)
        for mode in ("--datum", "--contact", "--detail"):
            self.assertIn("(--require-lost-summary)", self.main_text([run, mode, "--require-lost-summary"])[1])
        text = self.main_text([self.lost_run((503,), summary=False)[0], "--require-lost-summary"])[1]
        self.assertIn("1 tiles were not received (HTTP 503 x1), but the log has no", text)

    def place_run(self, events, count=None):
        """진행 줄과 유실을 순서대로 둔 로그. 숫자 = 그 자리의 진행 줄, 글자 = 그대로, (상태, 내용의 이름) = 유실."""
        lines = []
        for event in events:
            if isinstance(event, int):
                lines.append(spot_line(event, "fork%d_p05" % event))
                lines.append(spot_line(90 + event, "echo", prefix="LogAutomationController: Display: "))   # 제어기가 되적은 줄은 자리로 쓰지 않는다
            elif isinstance(event, str):
                lines.append("LogWorldDrive: Display: [캡처] " + event)
            else:
                lines.append("LogCesium: Error: [2026-12-25 12:31:35.710] [error] [TilesetJsonLoader.cpp:1098] Received status code %d for tile content https://tiles.invalid/files/%s?session=fake&key=FAKEKEY" % event)
        number = sum(isinstance(e, tuple) for e in events)
        lines.append("LogWorldDrive: Display: [캡처] 받지 못한 타일 %d건 · 상한 5건 · 판정 통과" % (number if count is None else count))
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")
        with open(os.path.join(tmp.name, "lost-tiles.csv"), "w", encoding="utf-8") as f:
            f.write("http_status,tiles\ntotal,%d\n" % (number if count is None else count))
        return csc.lost_tiles(tmp.name, log)

    def test_lost_tiles_places(self):
        """유실마다 바로 앞·바로 뒤의 진행 줄 사이로 적는다. 맨 끝의 경고에도 같은 자리가 있다."""
        glb, sub = (503, "y.glb"), (500, "Sub.JSON")
        problems, report, last = self.place_run([1, glb, glb, sub, 2, "주행 장면 03 turn1_after | 회전 1", glb, "출력 폴더 C:\\x", "주행 프레임 | 전체 | 표본 1", "주행 결과: 완주 1 | x"])
        self.assertEqual(problems, [])
        self.assertEqual(report, ["lost tiles (받지 못한 타일): 4 (HTTP 500 x1, HTTP 503 x3), .json 1, limit 5",
                                  "  lost between (사이) 자리 01 fork1_p05 ~ 자리 02 fork2_p05: HTTP 503 x2",
                                  "  lost between (사이) 자리 01 fork1_p05 ~ 자리 02 fork2_p05: HTTP 500 .json x1",
                                  "  lost between (사이) 주행 장면 03 turn1_after ~ 주행 결과: 완주 1: HTTP 503 x1"])
        self.assertEqual(len(last), 1)
        for wanted in ("받지 못한 타일 4건 (그중 .json 1건", "구멍이 있을 수 있음", "자리 01 fork1_p05 ~ 자리 02 fork2_p05 x3; 주행 장면 03 turn1_after ~ 주행 결과: 완주 1.", "뒤의 자리에도 남을 수 있음"):
            self.assertIn(wanted, last[0])
        self.assertNotIn("tiles.invalid", "".join(report + last))
        self.assertNotIn("FAKEKEY", "".join(report + last))
        # 첫 진행 줄보다 앞, 마지막 진행 줄보다 뒤, 진행 줄이 아예 없음
        self.assertIn("알 수 없음 ~ 자리 01 fork1_p05", self.place_run([glb, 1])[2][0])
        self.assertIn("자리 01 fork1_p05 ~ 알 수 없음", self.place_run([1, glb])[2][0])
        self.assertIn("알 수 없음 ~ 알 수 없음", self.place_run([glb])[2][0])
        # 유실이 없으면 경고도 없다. 줄이 빠진 사본은 자리를 알 수 없다고 적는다
        self.assertEqual(self.place_run([1, 2])[1:], (["lost tiles (받지 못한 타일): 0, .json 0, limit 5"], []))
        self.assertIn("나머지의 자리는 알 수 없음", self.place_run([1, glb, 2], count=2)[2][-1])
        # 주소의 물음표 뒤에 있는 .json 은 내용의 종류가 아니다
        self.assertIn(".json 0", self.place_run([1, (503, "y.glb?from=a.json"), 2])[1][0])

    @staticmethod
    def lap(key, error, *lost, first=("주행 캡처: 처음 타일 로드 완료 (9초)", "주행 캡처: 조향 보정을 건너뜀 — 운전자가 이미 가진 표를 쓴다 (끝까지 꺾은 반경 4.4 m)")):
        """세밀도의 주행 한 번이 남기는 줄의 순서 (WD-071 세션의 실제 로그와 같다). lost 는 출발과 결과 사이에 든다."""
        return ["세밀도 주행 %s 시작: 구간 1, 기본 과제 0 m 부터 800 m, 화면 오차 %s · 캐시 256 MB" % (key, error), *first,
                "주행 계획 메모: turn4_after: 나온 뒤 30 m 는 결승선(1484 m)을 넘는다 — 결승선 4 m 앞", "주행 계획: 과제 downtown.loop.a (다운타운 한 바퀴 A) 1484 m", "주행 출발: 타일 100% (출발선에서 2.0초 기다림). 네 바퀴 닿음 4, 시점 추적 카메라",
                *lost, "주행 프레임 시간의 뜻: 게임 스레드", "주행 프레임 | 전체 | 표본 5008 | 중앙값 16.37 ms", "주행 결과: 완주 1 | 운전자 경로 800 / 1499 m", "주행 프레임 표: detail-drive-%s.csv (5008줄)" % key,
                "주행 캡처: 차·카메라·입력 장치·기록을 시작 상태로 되돌림", "세밀도 주행 %s | 구간 1 · 첫 통과 0 | 화면 오차 %s · 캐시 256 MB" % (key, error)]

    def test_lost_tiles_in_detail_drives(self):
        """세밀도의 주행 도중이면 어느 주행인지 (CONSULT-069 재심). 주행들의 진행 줄은 서로 같아서 키가 없으면 구별되지 않고 합쳐진다."""
        glb = (503, "y.glb")
        end = "세밀도 주행 끝: 2번. 되돌린 값 화면 오차 16.0 · 캐시 256 MB"
        in_b, in_a2 = "세밀도 주행 b (화면 오차 24.0) · 주행 출발: 타일 100% ~ 주행 결과: 완주 1", "세밀도 주행 a2 (화면 오차 16.0) · 주행 출발: 타일 100% ~ 주행 결과: 완주 1"
        # 실제로 있었던 한 건: 주행 b 도중
        _, report, last = self.place_run(self.lap("a", "16.0") + self.lap("b", "24.0", glb) + self.lap("a2", "16.0") + [end])
        self.assertEqual(report[1:], ["  lost between (사이) %s: HTTP 503 x1" % in_b])
        self.assertIn(": %s. 진행 줄은 찍은 뒤에 남으므로 사진은 뒤 진행 줄의 장면부터 본다." % in_b, last[0])
        # 두 주행에서 한 건씩은 합쳐지지 않는다
        _, report, last = self.place_run(self.lap("b", "24.0", glb) + self.lap("a2", "16.0", glb) + [end])
        self.assertEqual(report[1:], ["  lost between (사이) %s: HTTP 503 x1" % p for p in (in_b, in_a2)])
        self.assertIn(": %s; %s. " % (in_b, in_a2), last[0])
        # 주행 밖의 자리에는 키가 붙지 않는다: 첫 주행 전, 끝난 뒤, 시작하지 못한 주행 뒤
        _, report, _ = self.place_run([1, glb, 2] + self.lap("b", "24.0") + [end, glb, 3, glb, 4])
        self.assertEqual(report[1:], ["  lost between (사이) %s: HTTP 503 x1" % p for p in ("자리 01 fork1_p05 ~ 자리 02 fork2_p05", "세밀도 주행 끝: 2번. 되돌린 값 화면 오차 16.0 · 캐시 256 MB ~ 자리 03 fork3_p05", "자리 03 fork3_p05 ~ 자리 04 fork4_p05")])
        _, report, _ = self.place_run(self.lap("b", "24.0") + ["세밀도 주행 c 실패: 과제를 바꾸지 못함", glb] + self.lap("a_new", "16.0"))
        self.assertTrue(report[1].startswith("  lost between (사이) 세밀도 주행 c 실패: 과제를 바꾸지 못함 ~ 세밀도 주행 a_new 시작"), report)

    def test_lost_tiles_labels(self):
        for text, wanted in (("접지 05 fork2_p28 left | 보정 0.68 m", "접지 05 fork2_p28 left"), ("기준 판 13 taper1_p25 a2 | 보정", "기준 판 13 taper1_p25 a2"),
                             ("세밀도 도착 3 fork1_p05 | 차례 2 판 b | 화면 오차 24.0", "세밀도 도착 3 fork1_p05 차례 2 판 b"), ("세밀도 주행 a_new 시작: 구간 1 (첫 통과)", "세밀도 주행 a_new 시작: 구간 1"),
                             ("자리 캡처: 처음 타일 로드 완료 (10초)", "자리 캡처: 처음 타일 로드 완료"), ("월드 소스 CesiumIonGoogleTiles", None), ("받지 못한 타일 1건 · 상한", None), ("주행 https://tiles.invalid/x", None)):
            self.assertEqual(csc.progress_label("LogWorldDrive: Display: [캡처] " + text), wanted)

    def test_lost_tiles_warning_is_the_last_line(self):
        for statuses, code in (((503,), 0), ((503,) * 6, 1)):
            got, text = self.main_text([self.lost_run(statuses)[0]])
            self.assertEqual(got, code)
            self.assertTrue(text.splitlines()[-1].startswith("*** 받지 못한 타일 %d건" % len(statuses)), text)
        self.assertNotIn("***", self.main_text([self.lost_run()[0]])[1])

    def test_wrappers_require_the_summary(self):
        """실제 지도 캡처를 판정하는 래퍼는 모두 요약 줄을 요구하고, 지도가 없는 연습에는 요구하지 않는다."""
        scripts = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        with open(os.path.join(scripts, "mac-capture.sh"), encoding="utf-8") as f:
            mac = f.read()
        calls = [line for line in mac.splitlines() if '"$PYTHON" -I' in line and "_capture.py" in line]
        self.assertEqual(len(calls), 6)
        self.assertTrue(all(" $LOST_ARG ||" in line for line in calls), calls)
        self.assertIn('LOST_ARG=""; case "$MODE" in cesium-*) LOST_ARG="--require-lost-summary" ;; esac', mac)
        with open(os.path.join(scripts, "win-capture-detail.bat"), "rb") as f:
            win = f.read()
        self.assertEqual(win.count(b"\n"), win.count(b"\r\n"))
        calls = [line for line in win.split(b"\r\n") if b"check_spot_capture.py" in line and not line.startswith(b"REM")]
        self.assertTrue(calls and all(line.endswith(b" %LOST_ARG%") for line in calls), calls)
        self.assertIn(b'set "LOST_ARG="\r\nif "%MODE%"=="map" set "LOST_ARG=--require-lost-summary"\r\n', win)

    def test_windows_log_encodings(self):
        for encoding in ("utf-8-sig", "utf-16"):
            run, log = self.make(encoding=encoding)
            self.assertEqual(csc.check(run, log)[0], [], encoding)

    def test_missing_png(self):
        run, log = self.make(skip_file="cesium_spot_03_fork3_p05_top.png")
        problems, _ = csc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("cesium_spot_03_fork3_p05_top.png", problems[0])
        self.assertEqual(csc.main([run]), 1)

    def test_too_few_spots(self):
        run, log = self.make(count=5)
        problems, _ = csc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("only 5 spots", problems[0])
        self.assertEqual(csc.check(run, log, min_spots=5)[0], [])

    def test_required_extra_files(self):
        extras = ("extra_a.png", "extra_b.png")
        run, log = self.make(extra_files=extras[:1])
        self.assertEqual(csc.check(run, log, required=extras[:1])[0], [])
        problems, _ = csc.check(run, log, required=extras)
        self.assertEqual(len(problems), 1)
        self.assertIn("extra_b.png", problems[0])
        self.assertEqual(csc.main([run, "--require", "extra_a.png"]), 0)
        self.assertEqual(csc.main([run, "--require", "extra_a.png", "extra_b.png"]), 1)
        self.assertTrue(csc.check(run, log, required=("../capture.log",))[0])   # 폴더 밖을 가리키는 이름은 받지 않는다

    def test_lane_width_shots(self):
        # WD-054: 차로 폭 비교 장면 — "[캡처] 차로 폭 NN 이름 3.2 m | … | 파일 cesium_lanew_NN_3.2_top.png" 줄마다 파일이 있어야 하고, 수가 모자라면 실패
        def lane_line(number, width, prefix="LogWorldDrive: Display: "):
            return ("[2026.12.24-01.00.00:000][100]%s[캡처] 차로 폭 %02d taper1_p25 %s m | 넓힌 이음 | 노드 1 뒤 25.0 m | 엣지 e1_0_0 진행거리 5.0 m (경로 e0 → e1) | "
                    "차로 e1_0_0 의 가운데 선에서 오른쪽 4.80 m (차로 폭 %s m. WD-053 의 자리 8.75 m) | 차 (1, 2) cm, 방위 140° | 가장자리까지 좌 16.00 m · 우 4.70 m | 바깥 바퀴 밖 3.75 m | "
                    "차 중심 면 위 | 놓기 물리 안정 (닿은 바퀴 4) | 위 시점 1.0초 (100%%) | 파일 cesium_lanew_%02d_%s_top.png" % (prefix, number, width, width, number, width))
        widths = ("3.5", "3.2", "3.0")
        lines = [lane_line(13, w) for w in widths] + [lane_line(13, w, prefix="LogAutomationController: Display: ") for w in widths]
        files = tuple("cesium_lanew_13_%s_top.png" % w for w in widths)
        run, log = self.make(extra_files=files, extra_lines=lines)
        lanes = []
        self.assertEqual(csc.check(run, log, lane_width_shots=3, lane_out=lanes)[0], [])
        self.assertEqual([(s["number"], s["width"], s["top"]) for s in lanes], [(13, w, "cesium_lanew_13_%s_top.png" % w) for w in widths])   # 제어기가 되적은 줄은 세지 않는다
        self.assertEqual(csc.main([run, "--lane-width-shots", "3"]), 0)
        problems, _ = csc.check(run, log, lane_width_shots=18)
        self.assertTrue(any("only 3 lane-width shots" in p for p in problems))
        self.assertEqual(csc.main([run, "--lane-width-shots", "18"]), 1)
        # 줄은 있는데 파일이 없으면 실패
        run, log = self.make(extra_files=files[:2], extra_lines=lines)
        problems, _ = csc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("cesium_lanew_13_3.0_top.png", problems[0])
        # 차로 폭 줄은 자리 줄로 세지 않는다
        self.assertEqual(len(csc.check(run, log)[1]), 22)

    def test_tileset_reload_is_a_failure(self):
        run, log = self.make(end=(2, 1))
        self.assertTrue(any("tileset load starts changed" in p for p in csc.check(run, log)[0]))

    def test_stopped_or_unfinished(self):
        run, log = self.make(saved=False, end=None, extra_lines=["LogAutomationController: Error: 자리 캡처를 멈춥니다: 지도 요청 폭주 차단기가 발동했습니다"])
        self.assertTrue(any("stopped early" in p for p in csc.check(run, log)[0]))
        run, log = self.make(saved=False)
        self.assertTrue(any("did not reach the end" in p for p in csc.check(run, log)[0]))

    def test_nothing_captured(self):
        run, log = self.make(count=0, saved=False, end=None)
        self.assertTrue(any("no spot lines" in p for p in csc.check(run, log)[0]))
        self.assertTrue(csc.check(os.path.join(run, "nope"), log)[0])
        self.assertTrue(csc.check(run, os.path.join(run, "nope.log"))[0])

    def make_datum(self, change=lambda lines: lines, skip_file=None, end=(1, 1), saved=True):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        lines = []
        for number in csc.DATUM_SPOTS:
            lines.append("LogWorldDrive: Display: [캡처] 기준 자리 %02d fork1_p05 | 갈림 | 노드 1 뒤 5.0 m | 놓기 물리 안정 (닿은 바퀴 4)" % number)
            for key in ("a", "b", "c", "d", "a2"):
                files = csc.datum_files(number, key)
                cameras = {"chase": "chase (1200.50, -340.25, 50210.00 / 0.000, -44.700, 0.000) 남은 각 0.031°", "top": "top (1300.00, -400.00, 52500.00 / -90.000, 12.000, 0.000)",
                           "side": "side (900.00, -400.00, 50040.00 / 0.000, 45.300, 0.000)"}
                line = "[캡처] 기준 판 %02d fork1_p05 %s | %s | 타일 대기 chase 1.5초 (100%%), top 1.0초 (100%%), side 6.0초 (97%% — 상한까지 다 들어오지 않음) | 카메라 %s | 파일 %s" % (
                    number, key, csc.DATUM_STATES[key], ", ".join(cameras[v] for v in csc.datum_views(key)), ", ".join(files))
                lines.append("LogWorldDrive: Display: " + line)
                lines.append("LogAutomationController: Display: " + line)
                for name in files:
                    if name != skip_file:
                        with open(os.path.join(tmp.name, name), "wb") as f:
                            f.write(b"x")
        if saved:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 파일 78개 저장 확인 (수직 기준 비교: 자리 6곳 × 13장). 걸린 시간 200초")
        if end:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)" % end)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write("\n".join(change(lines)) + "\n")
        return tmp.name, log

    def test_datum_good_run(self):
        run, log = self.make_datum()
        problems, shots = csc.check_datum(run, log)
        self.assertEqual(problems, [])
        self.assertEqual(len(shots), 30)
        self.assertEqual(sum(len(s["files"]) for s in shots), 78)
        self.assertEqual(csc.main([run, "--datum"]), 0)
        self.assertEqual(csc.main([run]), 1)   # 자리 캡처의 판정으로는 통과하지 않는다 ("기준 자리" 줄을 자리 줄로 세지 않는다)
        self.assertEqual(csc.check(run, log)[1], [])

    def test_datum_failures(self):
        def expect(text, **kwargs):
            run, log = self.make_datum(**kwargs)
            problems, _ = csc.check_datum(run, log)
            self.assertTrue(any(text in p for p in problems), (text, problems))
            self.assertEqual(csc.main([run, "--datum"]), 1)
        expect("missing or empty: cesium_datum_13_b_side.png", skip_file="cesium_datum_13_b_side.png")
        expect("tileset load starts changed", end=(2, 1))
        expect("did not reach the end", saved=False)
        expect("no '자리 캡처 끝", end=None)
        expect("missing case: spot 24 d", change=lambda ls: [l for l in ls if "기준 판 24 fork1_p05 d" not in l])
        expect("spot 01 case a has the wrong state", change=lambda ls: [l.replace("보정 0.00 m (Cesium 원점 높이 -16.40 m)", "보정 0.68 m (Cesium 원점 높이 -17.08 m)") if "기준 판 01" in l else l for l in ls])
        expect("spot 01 case c has the wrong state", change=lambda ls: [l.replace("보정 0.68", "보정 0.90") if "기준 판 01" in l else l for l in ls])
        expect("stopped early", change=lambda ls: ls + ["LogAutomationController: Error: 자리 캡처를 멈춥니다: 타일셋 로드 시작 횟수가 캡처 도중 바뀌었습니다"])
        expect("missing case: spot 13 a2", change=lambda ls: [l for l in ls if "기준 판 13 fork1_p05 a2" not in l])
        expect("spot 20 case a2 has the wrong state", change=lambda ls: [l.replace(csc.DATUM_STATES["a"], csc.DATUM_STATES["c"]) if "기준 판 20 fork1_p05 a2" in l else l for l in ls])
        # 카메라 (CONSULT-060): 첫 판만 덜 돌아온 채 찍혔던 것이 여기서 걸린다
        def edit(tag, old, new):
            return lambda ls: [l.replace(old, new) if tag in l else l for l in ls]
        expect("spot 18 chase: the camera differs between cases a and b", change=edit("기준 판 18 fork1_p05 a |", "0.000, -44.700, 0.000", "0.000, -52.900, 0.000"))
        expect("spot 18 side: the camera differs between cases a and c", change=edit("기준 판 18 fork1_p05 c", "side (900.00", "side (903.00"))
        expect("spot 18 case a: the chase camera had not settled", change=edit("기준 판 18 fork1_p05 a |", "남은 각 0.031°", "남은 각 8.200°"))
        expect("spot 18 case b: no chase camera", change=edit("기준 판 18 fork1_p05 b", "chase (1200.50, -340.25, 50210.00", "chase (0.00, 0.00, 0.00"))
        expect("missing case: spot 01 a", change=lambda ls: [l.split(" | 카메라")[0] + " | 파일" + l.split(" | 파일")[1] if "기준 판 01" in l else l for l in ls])   # 카메라 없는 예전 줄
        expect("no case lines", change=lambda ls: [])

    def test_spot_chase_settled(self):
        def with_left(degrees):
            return spot_line(1, "fork1_p05", "놓기 물리 안정 (닿은 바퀴 4) | 타일 대기 2.1초 (100%%), 위 시점 1.5초 (100%%) | 추적 카메라 남은 각 %s°" % degrees)
        for degrees, good in (("0.031", True), ("8.200", False)):
            run, log = self.make()
            with open(log, encoding="utf-8") as f:
                lines = f.read().splitlines()
            lines = [with_left(degrees) if "자리 01 " in l and "LogWorldDrive" in l else l for l in lines]
            with open(log, "w", encoding="utf-8") as f:
                f.write("\n".join(lines))
            problems, spots = csc.check(run, log)
            self.assertEqual(len(spots), 22)
            self.assertEqual(problems == [], good, problems)

    def make_contact(self, change=lambda lines: lines, skip_file=None, end=(1, 1), saved=True):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        lines = []
        cameras = {"chase": "chase (-650.00, 0.00, 50240.00 / 0.000, 0.000, 0.000) 남은 각 0.002°", "left": "left (0.00, -400.00, 50040.00 / 0.000, 90.000, 0.000)", "right": "right (0.00, 400.00, 50040.00 / 0.000, -90.000, 0.000)",
                   "rhigh": "rhigh (180.00, 275.00, 50135.00 / -29.500, -129.000, 0.000)"}
        for number in range(1, 26):
            lines.append("LogWorldDrive: Display: [캡처] 접지 자리 %02d fork1_p05 | 갈림 | 노드 1 뒤 5.0 m | 놓기 %s" % (number, "붙들어 둠(바퀴가 면 밖) (닿은 바퀴 2, 원점은 노면 위 17.7 cm)" if number == 24 else "물리 안정 (닿은 바퀴 4, 원점은 노면 위 17.6 cm)"))
            for view in csc.CONTACT_VIEWS:
                name = "cesium_contact_%02d_%s.png" % (number, view)
                line = "[캡처] 접지 %02d fork1_p05 %s | %s | 타일 대기 6.1초 (100%%) | 카메라 %s | 차 (0.00, 0.00, 50015.40) | 파일 %s" % (number, view, csc.CONTACT_STATE, cameras[view], name)
                lines += ["LogWorldDrive: Display: " + line, "LogAutomationController: Display: " + line]
                if name != skip_file:
                    with open(os.path.join(tmp.name, name), "wb") as f:
                        f.write(b"x")
        if saved:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 파일 100개 저장 확인 (접지 확인: 자리 25곳 × 4장). 걸린 시간 400초")
        if end:
            lines.append("LogWorldDrive: Display: [캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)" % end)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write("\n".join(change(lines)) + "\n")
        return tmp.name, log

    def test_contact_good_run(self):
        run, log = self.make_contact()
        problems, shots = csc.check_contact(run, log)
        self.assertEqual(problems, [])
        self.assertEqual(len(shots), 100)
        self.assertEqual(csc.main([run, "--contact"]), 0)
        self.assertEqual(csc.main([run]), 1)   # 다른 캡처의 판정으로는 통과하지 않는다
        self.assertEqual(csc.main([run, "--datum"]), 1)
        self.assertEqual(csc.check(run, log)[1], [])   # "접지 자리" 줄을 자리 줄로 세지 않는다

    def test_contact_failures(self):
        def edit(tag, old, new):
            return lambda ls: [l.replace(old, new) if tag in l else l for l in ls]

        def expect(text, **kwargs):
            run, log = self.make_contact(**kwargs)
            problems, _ = csc.check_contact(run, log)
            self.assertTrue(any(text in p for p in problems), (text, problems))
            self.assertEqual(csc.main([run, "--contact"]), 1)
        expect("missing or empty: cesium_contact_20_right.png", skip_file="cesium_contact_20_right.png")
        expect("missing shot: spot 25 left", change=lambda ls: [l for l in ls if "접지 25 fork1_p05 left" not in l])
        expect("spot 07 chase was not shot with the game's default settings", change=edit("접지 07 fork1_p05 chase", "데칼 끔", "데칼 세기 0.90 · 깊이 120 cm"))
        expect("spot 07 left was not shot with the game's default settings", change=edit("접지 07 fork1_p05 left", "보정 0.68 m (Cesium 원점 높이 -17.08 m)", "보정 0.00 m (Cesium 원점 높이 -16.40 m)"))
        expect("spot 18: the chase camera had not settled", change=edit("접지 18 fork1_p05 chase", "남은 각 0.002°", "남은 각 8.200°"))
        expect("spot 18: the chase camera had not settled", change=edit("접지 18 fork1_p05 chase", " 남은 각 0.002°", ""))
        expect("spot 03: the left and right cameras are not mirrored", change=edit("접지 03 fork1_p05 right", "right (0.00, 400.00", "right (0.00, 300.00"))
        expect("spot 03: the left and right cameras are not mirrored", change=edit("접지 03 fork1_p05 right", "-90.000, 0.000)", "90.000, 0.000)"))
        expect("missing shot: spot 20 rhigh", change=lambda ls: [l for l in ls if "접지 20 fork1_p05 rhigh" not in l])
        expect("missing or empty: cesium_contact_20_rhigh.png", skip_file="cesium_contact_20_rhigh.png")
        expect("spot 20: the high right camera is not ahead-right", change=edit("접지 20 fork1_p05 rhigh", "rhigh (180.00, 275.00", "rhigh (180.00, -275.00"))
        expect("spot 20: the high right camera is not ahead-right", change=edit("접지 20 fork1_p05 rhigh", "rhigh (180.00", "rhigh (-180.00"))
        expect("tileset load starts changed", end=(2, 1))
        expect("did not reach the end", saved=False)
        expect("no '자리 캡처 끝", end=None)
        expect("no contact lines", change=lambda ls: [])

    def test_contact_car_stands(self):
        """"접지 자리" 줄: 차가 제대로 서지 않은 자리는 이름을 대고 실패한다. 24번만 붙들어 둔 것을 받아 준다."""
        good, pinned = "물리 안정 (닿은 바퀴 4, 원점은 노면 위 17.6 cm)", "붙들어 둠(바퀴가 면 밖) (닿은 바퀴 2, 원점은 노면 위 17.7 cm)"

        def problems_with(number, old, new):
            run, log = self.make_contact(change=lambda ls: [l.replace(old, new) if "접지 자리 %02d " % number in l else l for l in ls])
            problems, shots = csc.check_contact(run, log)
            self.assertEqual(len(shots), 100)
            self.assertEqual(csc.main([run, "--contact"]), 1 if problems else 0)
            return problems
        for new, text in (
                ("물리 미안정 (닿은 바퀴 4, 원점은 노면 위 17.6 cm)", "not settled"),
                ("물리 안정 (닿은 바퀴 2, 원점은 노면 위 17.6 cm)", "2 wheels in contact"),
                ("물리 안정 (닿은 바퀴 4, 원점은 노면 위 23.6 cm)", "origin 23.6 cm"),
                ("물리 안정 (닿은 바퀴 4, 원점은 노면 위 11.9 cm)", "origin 11.9 cm"),
                ("물리 안정 (닿은 바퀴 4, 원점은 노면 위 -1000.0 cm)", "origin -1000.0 cm"),
                (pinned, "the car was pinned"),
                ("알 수 없는 꼴", "no '접지 자리' line")):
            problems = problems_with(17, good, new)
            self.assertEqual(len(problems), 1, problems)
            self.assertIn("spot 17", problems[0])
            self.assertIn(text, problems[0])
        self.assertEqual(problems_with(24, pinned, good), [])   # 24번이 제대로 서 있으면 그것도 된다
        self.assertEqual(len(problems_with(24, pinned, "물리 안정 (닿은 바퀴 2, 원점은 노면 위 17.7 cm)")), 1)
        for edge in ("12.0", "20.0"):
            self.assertEqual(problems_with(17, "17.6", edge), [])

    def test_contact_stopped_keeps_earlier_shots(self):
        def stop(ls):   # 13번 자리의 추적까지 찍고 멈춘 실행
            at = next(i for i, l in enumerate(ls) if "접지 13 fork1_p05 left" in l)
            return ls[:at] + ["LogAutomationController: Error: 자리 캡처를 멈춥니다: 지도 요청 폭주 차단기가 발동했습니다"]
        run, log = self.make_contact(change=stop)
        problems, shots = csc.check_contact(run, log)
        self.assertIn("stopped early", problems[0])
        self.assertEqual(len(shots), 12 * 4 + 1)
        self.assertEqual(csc.main([run, "--contact"]), 1)

    def make_detail(self, change=lambda lines: lines, skip_file=None, end=(1, 1), saved=True, size=(2560, 1440), odd=None, laps=None, world="CesiumGoogle3D", which=None, arrive=None):
        """which: 값 묶음의 이름 (None = 이름과 문턱 칸이 없는 예전 로그, 값은 fine). laps: 주행마다 바꿀 값 {열쇠: {over, median, p95, max, done, data, vram}}. max 가 1000 을 넘으면 폐기 표시가 붙고, 재주행은 <열쇠>_r 로 따로 준다.
        arrive: 도착만 재는 자리(coarse)의 채워진 시간 {판: [자리 여섯의 24 까지]}. 문자열은 그대로 적는다 ("45.00초(남음)")."""
        run = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, run)
        head = "[2026.12.25-00.00.00:000][  0]LogWorldDrive: Display: "
        values = {k: "%.1f" % v for k, v in csc.DETAIL_SETS[which or "fine"][0].items()}
        drives = csc.DETAIL_SETS[which or "fine"][1]
        fill = " | 채워짐 24 까지 3.10초 · 32 까지 2.10초 · 빈 자리 0 (로드 동안 최대 5, 평균 1.250) · 실패 0 (로드 동안 최대 2) · 일시 실패 0 (로드 동안 최대 3) · 그림 없음 6" if which else ""
        lines = [head + "[캡처] 월드 소스 %s, 주행면=도로망" % world,
                 head + "[캡처] 세밀도 비교: " + ("묶음 %s · " % which if which else "") + "값 a={a} b={b} c={c}".format(**values) + " | 화면 2560x1440 · DPI 배율 1.00 · 화면 비율 66.67% · 수직 동기 0 · 프레임 상한 0"]
        if which == "coarse":
            seconds = lambda v: v if isinstance(v, str) else "%.2f초" % v   # noqa: E731
            left = {k: list((arrive or {}).get(k, [3.1] * 6)) for k in "ab"}
            for order, key in enumerate("a" "abbaabbaabba"):
                low = left[key].pop(0) if order else 99.0   # 버리는 자리와 32 의 칸은 보지 않아야 한다
                lines.append(head + "[캡처] 세밀도 도착 %d ocean_mid | 차례 %d 판 %s | 화면 오차 %s · 캐시 256 MB | 상한 45초 | 로드 3.2초 (100%%), 가장 긴 프레임 40.1 ms | 타일 그림 288 · 올라옴 575 · 거침 0 · 끝 12 · 안 펼침 3 · 대기 0 · 깊이 18 · 자료 211 MB%s | 차 (22854, -9482)"
                             % (100 + order, order, key, values[key], fill.replace("3.10초", seconds(low)).replace("2.10초", "99.00초")))
        for i, number in enumerate(csc.DETAIL_SPOTS):
            lines.append(head + "[캡처] 세밀도 자리 %02d turn1_m20 | 회전 전 | 놓기 물리 안정" % number)
            for step, (key, view) in enumerate(csc.detail_steps(i)):
                name = csc.detail_file(number, key, view)
                camera = "chase (1.00, 2.00, 3.00 / 0.000, 45.000, 0.000) 남은 각 0.002°" if view == "chase" else "driver (5.00, 6.00, 7.00 / -3.000, 45.000, 0.010)"
                lines.append(head + "[캡처] 세밀도 %02d turn1_m20 %s %s | 화면 오차 %s · 캐시 256 MB | 로드(%s) 3.2초 (100%%), 가장 긴 프레임 40.1 ms | 프레임 표본 120 · 중앙값 16.40 ms · 95%% 18.60 ms · 최대 43.50 ms"
                             " | 타일 그림 288 · 올라옴 575 · 거침 0 · 끝 12 · 안 펼침 3 · 대기 0 · 깊이 18 · 자료 211 MB%s | 프로세스 3470 MB · VRAM 2900/7600 MB | 카메라 %s | 파일 %s"
                             % (number, key, view, values[key[0]], "자리" if step == 0 else "시점" if step % 2 else "값", fill, camera, name))
                if name != skip_file:
                    with open(os.path.join(run, name), "wb") as f:
                        w, h = (1280, 720) if name == odd else size
                        f.write(b"\x89PNG\r\n\x1a\n" + struct.pack(">I", 13) + b"IHDR" + struct.pack(">II", w, h))
        laps = laps or {}
        for key in [k for base in drives for k in (base, base + "_r") if k in drives or k in laps]:
            lap = dict({"over": 3.0, "median": 16.4, "p95": 18.6, "max": 47.59, "done": 1, "data": 290, "vram": "VRAM 최대 3100 MB", "unmeasured": 0, "o24": 2.0, "o32": 1.0, "o36": 30.0, "o48": 20.0, "empty": 40.0, "failed": (0, 0.0)}, **laps.get(key, {}))
            base = key.replace("_r", "")
            segment, first = drives[base]
            pair = " | 문턱 24 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 0.20%%) | 문턱 32 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 0.10%%) | 문턱 36 를 넘는 타일이 있는 프레임 %.2f%% (평균 0.30%%) | 문턱 48 를 넘는 타일이 있는 프레임 %.2f%% (평균 0.40%%) | 빈 자리 있는 프레임 %.2f%% (최대 1 · 평균 0.005) · 실패 최대 %d (%.4f%%) · 그림 없음 최대 7" % ((lap["o24"], lap["o32"], lap["o36"], lap["o48"], lap["empty"]) + lap["failed"]) if which else ""
            retry = base != key
            lines.append(head + "[캡처] 세밀도 주행 %s 시작: 구간 1, 기본 과제 0 m 부터 800 m, 화면 오차 8.0 · 캐시 256 MB" % key)
            lines.append(head + "[캡처] 세밀도 주행 %s | 구간 %d · 첫 통과 %d · 재주행 %d · 폐기 %d | 화면 오차 %s · 캐시 256 MB | 완주 %d · %.0f m · 82.4초 | 프레임 표본 4943 · 중앙값 %.2f ms · 95%% %.2f ms · 최대 %.2f ms | 타일 100%% 미만인 프레임 61.00%%"
                         " | 덜 들어온 타일을 그린 프레임 12.50%% (그린 타일의 평균 1.20%%) | 화면 오차 16.0 를 넘는 타일을 그린 프레임 %.2f%% (평균 0.10%%)%s | 화면 오차를 잴 수 없는 프레임 %d | 타일 그림 최대 876 · 끝 최대 20 · 안 펼침 최대 4 · 올라옴 최대 1491 · 자료 최대 %d MB | 프로세스 3594 MB · %s | 표 detail-drive-%s.csv"
                         % (key, segment, first and not retry, retry, lap["max"] > 1000, values[key[0]], lap["done"], csc.DETAIL_SEGMENT_M[segment], lap["median"], lap["p95"], lap["max"], lap["over"], pair, lap["unmeasured"], lap["data"], lap["vram"], key))
            with open(os.path.join(run, "detail-drive-%s.csv" % key), "w") as f:
                f.write("x\n")
        if saved:
            lines.append(head + "[캡처] 자리 캡처 파일 42개 저장 확인")
        if end:
            lines.append(head + "[캡처] 자리 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)" % end)
        log = os.path.join(run, "capture.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write("\n".join(change(lines)) + "\n")
        return run, log

    def verdicts(self, **kwargs):
        run, log = self.make_detail(**kwargs)
        problems, shots, laps, info = csc.check_detail(run, log)
        return {k: v[0].split("(")[0] for k, v in csc.detail_verdicts(shots, laps, info).items()}, "\n".join(csc.detail_decision(shots, laps, info)), problems

    def test_detail_good_run(self):
        run, log = self.make_detail()
        problems, shots, laps, info = csc.check_detail(run, log, (2560, 1440))
        self.assertEqual(problems, [])
        self.assertEqual((len(shots), len(laps)), (42, 6))
        self.assertIn("2560x1440", info["screen"])
        self.assertTrue(info["map"])
        self.assertEqual(csc.main([run, "--detail", "--size", "2560x1440"]), 0)
        self.assertEqual(csc.main([run]), 1)   # 다른 캡처의 판정으로는 통과하지 않는다
        self.assertEqual(csc.main([run, "--contact"]), 1)

    def test_detail_failures(self):
        def edit(tag, old, new):
            return lambda ls: [l.replace(old, new) if tag in l else l for l in ls]

        def expect(text, **kwargs):
            run, log = self.make_detail(**kwargs)
            problems = csc.check_detail(run, log, (2560, 1440))[0]
            self.assertTrue(any(text in p for p in problems), (text, problems))
            self.assertEqual(csc.main([run, "--detail", "--size", "2560x1440"]), 1)
        expect("missing or empty: cesium_detail_13_b2_chase.png", skip_file="cesium_detail_13_b2_chase.png")
        expect("missing: 19 c driver", change=lambda ls: [l for l in ls if "세밀도 19 turn1_m20 c driver" not in l])
        expect("spot 22 b chase: the tileset had screen-space error 16.0, expected 8.0", change=edit("세밀도 22 turn1_m20 b chase", "화면 오차 8.0", "화면 오차 16.0"))
        expect("spot 26 a2 chase: the chase camera had not settled", change=edit("세밀도 26 turn1_m20 a2 chase", "남은 각 0.002°", "남은 각 3.000°"))
        expect("spot 02 a driver: the camera differs from case b", change=edit("세밀도 02 turn1_m20 a driver", "driver (5.00", "driver (95.00"))
        expect("PNG sizes are 1280x720, expected 2560x1440", size=(1280, 720))   # -ForceRes 를 빠뜨린 실행
        expect("PNG sizes are 1280x720, 2560x1440", odd="cesium_detail_20_a_chase.png")
        expect("tileset load starts changed during the capture: 1 -> 2", end=(2, 1))
        expect("did not reach the end", saved=False)
        expect("the short drives are not b, a, b2, c, b_new, a_new", change=lambda ls: [l for l in ls if "세밀도 주행 a |" not in l])
        expect("the short drives are not b, b_r, a, b2, c, b_new, a_new", laps={"b": {"max": 1100}})   # 폐기했는데 다시 달리지 않았다
        expect("drive a: its segment, first-pass, repeat or discard mark is wrong", change=edit("세밀도 주행 a |", "최대 47.59 ms", "최대 1147.59 ms"))
        expect("drive a_new: its segment, first-pass", change=edit("세밀도 주행 a_new |", "구간 3", "구간 2"))
        expect("drive b: its segment, first-pass", change=edit("세밀도 주행 b |", "첫 통과 0", "첫 통과 1"))
        expect("drive b_new: 800 m, expected 400", change=edit("세밀도 주행 b_new |", "400 m", "800 m"))
        expect("drive b2 was not completed", change=edit("세밀도 주행 b2 |", "완주 1", "완주 0"))
        expect("drive c could not start: 과제", change=lambda ls: ls + ["LogWorldDrive: Warning: [캡처] 세밀도 주행 c 실패: 과제를 만들지 못했습니다"])
        expect("spot 26 failed and was left: 카메라", change=lambda ls: ls + ["LogWorldDrive: Warning: [캡처] 세밀도 자리 26 실패: 카메라가 판끼리 다릅니다"])
        expect("drive a: the tileset had screen-space error 8.0", change=edit("세밀도 주행 a |", "화면 오차 16.0 · 캐시", "화면 오차 8.0 · 캐시"))
        expect("the tile cache size changed", change=edit("세밀도 주행 a |", "캐시 256", "캐시 512"))
        expect("no detail lines", change=lambda ls: [])

    def test_detail_incomplete_and_no_drive(self):
        run, log = self.make_detail(change=lambda ls: [l.replace("3.2초 (100%)", "45.0초 (97% — 상한까지 다 들어오지 않음)") if "세밀도 20 turn1_m20 b chase" in l else l for l in ls if "세밀도 주행" not in l])
        problems, shots, laps, info = csc.check_detail(run, log, drive=False)
        self.assertEqual(problems, [])
        text = "\n".join(csc.detail_report(shots, laps, info))
        self.assertEqual(text.count("TILES INCOMPLETE (97%)"), 1)
        self.assertEqual(csc.main([run, "--detail", "--no-drive"]), 0)
        self.assertEqual(csc.main([run, "--detail"]), 1)

    def test_detail_criteria_all_pass(self):
        got, text, problems = self.verdicts()
        self.assertEqual(problems, [])
        self.assertEqual(got, {(1, "b"): "HUMAN", (1, "c"): "HUMAN", (4, "b"): "PASS", **{(n, k): "PASS" for n in (2, 3, 5, 6) for k in "bc"}})
        self.assertIn("DECISION: b PASS(통과), c PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: 8 if a-b is won, otherwise 11 if a-c is won, otherwise stay at 16", text)
        self.assertIn("mean share of such tiles 0.10%, of unrefined tiles 1.20%, unopened max 4", text)   # 함께 보고하는 값
        self.assertIn("Write with the result: VRAM max 3100 MB", text)
        self.assertIn("VRAM max 3100 MB of 7600 MB budget", text)
        self.assertNotIn("NOT A VERDICT", text)

    def test_detail_criteria_edges(self):
        """criteria.md 3판의 상한마다: 같으면 통과, 로그의 가장 작은 자리만큼 넘으면 실패."""
        def edge(criterion, passing, failing, **more):
            for laps, want in ((passing, "PASS"), (failing, "FAIL")):
                got = self.verdicts(laps=laps, **more)[0]
                self.assertEqual(got[criterion], want, (criterion, laps))
        for key, drive in (("b", "b2"), ("c", "c")):
            edge((2, key), {drive: {"median": 18.0}}, {drive: {"median": 18.01}})
            edge((2, key), {drive: {"p95": 21.6}}, {drive: {"p95": 21.61}})   # a 의 18.60 보다 3 ms
            edge((2, key), {drive: {"p95": 22.0}, "a": {"p95": 21.0}}, {drive: {"p95": 22.01}, "a": {"p95": 21.0}})
            edge((2, key), {drive: {"median": 16.1}, "a": {"median": 13.1}}, {drive: {"median": 16.11}, "a": {"median": 13.1}})
            edge((3, key), {drive: {"over": 8.0}}, {drive: {"over": 8.01}})
            edge((3, key), {drive: {"over": 90.0}, "a": {"over": 85.0}}, {drive: {"over": 90.01}, "a": {"over": 85.0}})
            edge((6, key), {drive: {"data": 1536}}, {drive: {"data": 1537}})
        edge((4, "b"), {"b_new": {"over": 50.0}, "a_new": {"over": 45.0}}, {"b_new": {"over": 50.01}, "a_new": {"over": 45.0}})
        edge((4, "b"), {"b_new": {"over": 13.0}}, {"b_new": {"over": 13.01}})   # a_new 3.00 보다 10%p
        edge((4, "b"), {"b_new": {"p95": 25.0}}, {"b_new": {"p95": 25.01}})
        # 절대 상한은 a_new 가 50% 이하일 때만: 50.00 이면 걸리고 50.01 이면 견주는 것만 남는다
        edge((4, "b"), {"b_new": {"over": 60.01}, "a_new": {"over": 50.01}}, {"b_new": {"over": 60.0}, "a_new": {"over": 50.0}})
        edge((4, "b"), {"b_new": {"over": 80.0}, "a_new": {"over": 70.0}}, {"b_new": {"over": 80.01}, "a_new": {"over": 70.0}})
        self.assertEqual(self.verdicts(laps={"b": {"over": 99.0, "p95": 99.0, "median": 99.0}})[0][4, "b"], "PASS")   # 준비 주행은 판정에 쓰지 않는다
        for number, key in ((22, "b"), (2, "b"), (19, "c"), (13, "c")):   # 그 값이 처음 찍히는 자리
            for seconds, want in (("20.0초", "PASS"), ("20.1초", "FAIL")):
                got = self.verdicts(change=lambda ls: [l.replace("3.2초", seconds) if "세밀도 %02d turn1_m20 %s chase" % (number, key) in l else l for l in ls])[0]
                self.assertEqual(got[5, key], want)
                self.assertEqual(got[5, "c" if key == "b" else "b"], "PASS")
        # 앞 판이 받아 둔 타일로 시작한 장의 로드 시간은 보지 않는다
        self.assertEqual(self.verdicts(change=lambda ls: [l.replace("3.2초", "30.0초") if "turn1_m20 b driver" in l else l for l in ls])[0][5, "b"], "PASS")

    @staticmethod
    def late(*tags):
        """이 장들이 상한까지 다 들어오지 않았다."""
        return lambda ls: [l.replace("3.2초 (100%)", "45.0초 (97% — 상한까지 다 들어오지 않음)") if any("turn1_m20 %s |" % t in l and "세밀도 20" in l or t in l and "로드(" in l and t[0].isdigit() for t in tags) else l for l in ls]

    def test_detail_criteria_network(self):
        """후보만 덜 들어왔으면 실패, a 도 덜 들어왔거나 처음부터 덜 들어왔으면 망 의심이라 보류."""
        fives = lambda change: tuple(self.verdicts(change=change)[0][5, k] for k in "bc")   # noqa: E731
        self.assertEqual(fives(self.late("b driver")), ("FAIL", "PASS"))
        self.assertEqual(fives(self.late("c driver")), ("PASS", "FAIL"))
        self.assertEqual(fives(self.late("22 turn1_m20 b2 chase")), ("FAIL", "PASS"))   # 다시 찍은 b2 도 센다
        self.assertEqual(fives(self.late("b driver", "a driver")), ("HOLD", "HOLD"))
        self.assertEqual(fives(self.late("a2 chase")), ("HOLD", "HOLD"))
        start = "LogWorldDrive: Warning: [캡처] 자리 캡처: 처음 타일 로드가 덜 들어옴 (62%, 300초) — 적고 계속합니다."
        self.assertEqual(fives(lambda ls: [start] + self.late("b driver")(ls)), ("HOLD", "HOLD"))
        got, text, _ = self.verdicts(change=lambda ls: [start] + ls)
        self.assertEqual((got[5, "b"], got[5, "c"], got[2, "b"]), ("HOLD", "HOLD", "PASS"))
        self.assertIn("undecided (default stays 16)", text)
        self.assertNotIn(": stay at 16", text)

    def test_detail_unmeasured(self):
        """화면 오차를 잴 수 없던 프레임이 하나라도 있으면 기준 3 · 4 는 보류다. 0% 로 통과하지 않는다."""
        for key in ("a", "b2", "c", "b_new", "a_new"):
            got, text, problems = self.verdicts(laps={key: {"unmeasured": 1, "over": 0.0}})
            self.assertEqual([got[k] for k in ((3, "b"), (3, "c"), (4, "b"))], ["HOLD"] * 3)
            self.assertEqual((got[2, "b"], got[2, "c"]), ("PASS", "PASS"))
            self.assertIn("잴 수 없음): %s 1" % key, text)
            self.assertIn("undecided (default stays 16)", text)
            self.assertEqual(problems, [])
        run, log = self.make_detail(change=lambda ls: [l.replace("거침 0", "거침 잴 수 없음") if "세밀도 20" in l else l for l in ls])
        problems, shots, laps, info = csc.check_detail(run, log)
        self.assertEqual((problems, len(shots), shots[0]["coarse"]), ([], 42, None))
        self.assertIn("coarse ?", "\n".join(csc.detail_report(shots, laps, info)))

    def test_detail_too_few_blind_spots(self):
        """쓸 수 있는 자리가 다섯이면 사람에게, 넷이면 기준 1 은 보류."""
        def drop(*numbers):
            return lambda ls: [l for l in ls if not any("세밀도 %02d turn1_m20 c " % n in l for n in numbers)]
        self.assertEqual(self.verdicts(change=drop(20))[0][1, "c"], "HUMAN")
        got = self.verdicts(change=drop(20, 26))[0]
        self.assertEqual((got[1, "c"], got[1, "b"]), ("HOLD", "HUMAN"))

    def test_detail_criteria_hold(self):
        # 1초 프레임으로 폐기 → 재주행이 멀쩡하면 다시 지나는 주행의 판정은 재주행으로 한다. 정확히 1000 ms 는 폐기가 아니다
        got = self.verdicts(laps={"b2": {"max": 1000.01, "median": 99.0}, "b2_r": {}})[0]
        self.assertEqual((got[2, "b"], got[3, "b"]), ("PASS", "PASS"))
        self.assertEqual(self.verdicts(laps={"b2": {"max": 1000.0, "median": 99.0}})[0][2, "b"], "FAIL")
        got = self.verdicts(laps={"b2": {"max": 1100}, "b2_r": {"max": 1200}})[0]
        self.assertEqual((got[2, "b"], got[3, "b"], got[2, "c"]), ("HOLD", "HOLD", "PASS"))
        got = self.verdicts(laps={"a": {"max": 1100}, "a_r": {"max": 1200}})[0]
        self.assertEqual({got[n, k] for n in (2, 3) for k in "bc"}, {"HOLD"})
        # a 가 없으면 후보가 상한을 넘어도 보류다 (3판: 두 번 다 폐기면 보류)
        self.assertEqual(self.verdicts(laps={"a": {"done": 0}, "c": {"median": 18.01}})[0][2, "c"], "HOLD")
        # 준비 주행이 구간 1 을 다 지나지 못했으면 a 는 다시 지나는 주행이 아니다. 폐기된 것은 괜찮다
        self.assertEqual(self.verdicts(laps={"b": {"done": 0}})[0][2, "c"], "HOLD")
        self.assertEqual(self.verdicts(laps={"b": {"max": 1100}, "b_r": {"max": 1100}})[0][2, "c"], "PASS")
        # 첫 통과(b_new · a_new)의 재주행은 첫 통과가 아니다 → 기준 4 보류, b 와 c 모두 채택하지 않는다. 다른 상한을 넘었어도 보류다
        for laps in ({"b_new": {"max": 1100}, "b_new_r": {}}, {"a_new": {"max": 1100}, "a_new_r": {}}, {"a_new": {"max": 1100}, "a_new_r": {}, "b_new": {"over": 50.01, "p95": 30.0}}, {"b_new": {"done": 0}}):
            got, text, _ = self.verdicts(laps=laps)
            self.assertEqual(got[4, "b"], "HOLD")
            self.assertIn("DECISION: b HOLD(보류), c HOLD(보류)", text)
            self.assertIn("undecided (default stays 16)", text)
        # b 의 첫 통과가 실패면 c 의 나머지가 모두 통과여도 채택할 수 없다. b 가 다른 까닭으로 떨어지면 c 가 남는다
        self.assertIn("a criterion failed: stay at 16", self.verdicts(laps={"b_new": {"over": 60.0}})[1])
        self.assertIn("decides: 11 (c) if its pair is won, otherwise stay at 16", self.verdicts(laps={"b2": {"median": 19.0}})[1])
        self.assertIn("decides: 8 (b) if its pair is won", self.verdicts(laps={"c": {"median": 19.0}})[1])
        # 실패와 보류가 섞이면 실패가 이긴다
        self.assertIn("stay at 16", self.verdicts(laps={"b2": {"median": 19.0}, "c": {"max": 1100}, "c_r": {"max": 1100}})[1].split("failed: ")[1])
        # 사진이 빠진 자리가 있으면 기준 5 는 보류, 전체를 멈춘 실행이면 모두 보류 → 모름
        self.assertEqual(self.verdicts(change=lambda ls: [l for l in ls if "세밀도 19 turn1_m20 c" not in l])[0][5, "c"], "HOLD")
        for kwargs in ({"end": (2, 1)}, {"change": lambda ls: ls + ["LogWorldDrive: Error: [캡처] 자리 캡처를 멈춥니다: 지도 요청 폭주 차단기가 발동했습니다"]},
                       {"change": lambda ls: ls[:2] + ["LogWorldDrive: Error: [캡처] 자리 캡처를 멈춥니다: 300초 동안 화면에 나온 지도 타일이 없습니다 (망 의심, 0%). 찍지 않습니다."]}):
            got, text, problems = self.verdicts(**kwargs)
            self.assertEqual(set(got.values()), {"HOLD"})
            self.assertIn("undecided (default stays 16)", text)
            self.assertTrue(problems)

    def test_detail_not_a_map_verdict(self):
        for kwargs in ({"world": "OfflineTestTrack"}, {"size": (1280, 720)}, {"change": lambda ls: [l.replace("c=11.0", "c=12.0").replace("화면 오차 11.0", "화면 오차 12.0") for l in ls]}):
            text = self.verdicts(**kwargs)[1]
            self.assertIn("NOT A VERDICT ON THE MAP", text)
            self.assertIn("DECISION: none", text)
        text = self.verdicts(change=lambda ls: [l.replace("VRAM 2900/7600 MB", "VRAM 미확인").replace("VRAM 최대 3100 MB", "VRAM 미확인") for l in ls])
        self.assertIn("VRAM 미확인", text[1])
        self.assertEqual(text[2], [])

    def test_detail_map_notice(self):
        """지도 안내가 떠 있는 동안 찍은 사진만 표시한다 (WD-070 의 로그 줄)."""
        def notice(ls):
            at = next(i for i, l in enumerate(ls) if "세밀도 20 turn1_m20 a chase" in l)
            end = next(i for i, l in enumerate(ls) if "세밀도 20 turn1_m20 b chase" in l)
            return (ls[:at] + ["LogWorldDrive: Display: 지도 불러오기 안내: 시작"] + ls[at:end - 1] + ["LogWorldDrive: Display: 지도 불러오기 안내: 응답 없음"] + ls[end - 1:end]
                    + ["LogWorldDrive: Display: 지도 불러오기 안내: 들어옴 — 31.0초"] + ls[end:])
        run, log = self.make_detail(change=notice)
        problems, shots, laps, info = csc.check_detail(run, log)
        self.assertEqual(problems, [])
        self.assertEqual([(s["number"], s["key"], s["view"]) for s in shots if s["notice"]], [(20, "a", "chase"), (20, "a", "driver")])
        self.assertEqual("\n".join(csc.detail_report(shots, laps, info)).count("MAP NOTICE"), 2)

    # ---- coarse 묶음 (WD-071 criteria.md 5판) ----
    GOOD = {"a": [10.0, 11.0, 12.0, 13.0, 14.0, 15.0], "b": [4.0] * 6}
    LEFT = "45.00초(남음)"

    def coarse(self, laps=None, change=lambda ls: ls, times=None, **kwargs):
        """모두 통과하는 coarse 실행에서 준 것만 바꾼다."""
        return self.verdicts(which="coarse", laps=laps, change=change, arrive=dict(self.GOOD, **(times or {})), **kwargs)

    def fill(self, a, own, change=lambda ls: ls):
        """기준 2 의 판정과 그 줄."""
        got, text, _ = self.coarse(times={"a": a, "b": own}, change=change)
        return got[2, "b"], next(l for l in text.splitlines() if "criterion 2, b" in l)

    def test_coarse_all_pass(self):
        got, text, problems = self.coarse()
        self.assertEqual(problems, [])
        self.assertEqual(got, {**{(1, k): "HUMAN" for k in "bc"}, **{(n, k): "PASS" for n in (2, 3, 4, 5) for k in "bc"}, (2, "c"): "NOT MEASURED"})
        self.assertIn("CRITERIA 2-5 (WD-071 criteria.md, 5th edition)\n", text)
        self.assertIn("DECISION: b (24) PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: adopt 24 if b meets it, stay at 16 if b fails it, undecided", text)
        for limit in ("c (32) was measured for reference only and cannot be adopted", "every arrival has one value only", "one drive per value", "the first pass of c was not measured", "cannot show tiles changing", "a person must still check", "not repeated automatically"):
            self.assertIn(limit, text)
        self.assertEqual([l.split(":")[0].split(", ")[1] for l in text.splitlines() if "[reference only]" in l], ["c (SSE 32) [reference only]"] * 5)
        # 32 까지의 99초와 버리는 자리의 99초는 보지 않는다
        self.assertIn("filled to SSE 24 (no tile above it, no blank tile): a 10.00/11.00/12.00/13.00/14.00/15.00; b 4.00/4.00/4.00/4.00/4.00/4.00; median of a 12.500 s; median of b 4.000 s = 0.3200 of a (limit 0.6); 8.500 s shorter (3 s needed); b faster in 36.0 of 36 pairs (29 needed)", text)

    def test_coarse_fill_median(self):
        """기준 2 (가): b 의 중앙값이 a 의 0.6배 이하이고 3초 이상 짧다. a 의 중앙값이 5초 이하이면 이득 없음."""
        state = lambda a, own: self.fill(a, own)[0]   # noqa: E731
        self.assertEqual(state([10.0] * 6, [6.0] * 6), "PASS")
        self.assertEqual(state([10.0] * 6, [6.0] * 3 + [6.01] * 3), "FAIL")   # 가운데 둘의 평균
        self.assertEqual(state([10.0] * 6, [6.0] * 4 + [9.9] * 2), "PASS")    # 평균이 아니라 중앙값
        self.assertEqual(state([9.0] * 4 + [44.0] * 2, [5.4] * 6), "PASS")
        self.assertEqual(state([9.0] * 4 + [44.0] * 2, [5.41] * 6), "FAIL")
        self.assertEqual(state([7.5] * 6, [4.5] * 6), "PASS")                 # 정확히 3초
        self.assertEqual(state([7.0] * 6, [4.0] * 6), "PASS")
        self.assertEqual(state([7.0] * 6, [4.01] * 6), "FAIL")                # 비율은 되지만 3초가 모자란다
        self.assertEqual(state([5.0] * 6, [0.0] * 6), "FAIL")
        self.assertEqual(state([5.01] * 6, [0.0] * 6), "PASS")
        self.assertIn("nothing to gain (이득 없음)", self.fill([5.0] * 6, [1.0] * 6)[1])
        # 진행률 100% 까지의 시간은 판정에 쓰지 않는다
        got = self.coarse(change=lambda ls: [l.replace("로드 3.2초 (100%)", "로드 45.0초 (99% — 상한까지 다 들어오지 않음)") if "세밀도 도착" in l else l for l in ls])[0]
        self.assertEqual(got[2, "b"], "PASS")

    def test_coarse_fill_pairs(self):
        """기준 2 (나): 모든 짝에서 b 가 빠른 수. (가) 가 되는데 모자라면 보류, (가) 가 아니면 짝과 관계없이 실패."""
        a = [10.0, 20.0, 20.0, 20.0, 20.0, 20.0]
        # b 하나가 느릴 때 이기는 짝: 5.0 다섯은 30, 10.0 은 5.5, 20.0 은 2.5, 21.0 은 0
        state, text = self.fill([20.0] * 6, [5.0] * 4 + [20.0, 21.0])
        self.assertEqual(state, "HOLD")
        self.assertIn("b faster in 27.0 of 36 pairs (29 needed) <-- not met: could be chance", text)
        self.assertEqual(self.fill([20.0] * 5 + [22.0], [5.0] * 4 + [20.0, 21.0])[1].split("b faster in ")[1].split(" ")[0], "28.5")   # 24 + (2.5 + 1) + 1
        self.assertEqual(self.fill([20.0] * 5 + [22.0], [5.0] * 4 + [20.0, 21.0])[0], "HOLD")
        self.assertEqual(self.fill([20.0] * 4 + [20.5, 22.0], [5.0] * 4 + [20.0, 21.0])[0], "PASS")   # 24 + (2 + 2) + 1 = 29
        self.assertEqual(self.fill(a, [5.0] * 5 + [10.0])[0], "PASS")
        self.assertEqual(self.fill([10.0] * 6, [7.0] * 6)[0], "FAIL")   # 모든 짝에서 빨라도
        # 빠진 자리: 다섯 곳까지는 판정한다 (a 는 100 + 1 4 5 8 9 12, b 는 2 3 6 7 10 11)
        gone = lambda *tags: lambda ls: [l for l in ls if not any("세밀도 도착 %d" % tag in l for tag in tags)]   # noqa: E731
        slow = [5.0] * 4 + [21.0] * 2   # 이기는 짝: 자리 여섯 24, a 가 다섯이면 20 (25 필요)
        for tags, own, want in (((101,), [5.0] * 6, "PASS"), ((101,), slow, "HOLD"), ((102,), [21.0] + [5.0] * 5, "PASS"),   # 30 / 30
                                ((102,), [5.0] * 5 + [21.0], "HOLD"), ((102, 101), [5.0] * 6, "PASS"), ((102, 101), [5.0] * 5 + [21.0], "HOLD"),   # 24 / 30 · 20 / 25
                                ((101, 104), [5.0] * 6, "HOLD"), ((102, 103), [5.0] * 6, "HOLD"), ((100,), [5.0] * 6, "PASS")):
            self.assertEqual(self.fill([20.0] * 6, own, gone(*tags))[0], want, (tags, own))
        # 문턱 바로 위와 아래: 30 짝의 25, 25 짝의 21 (반 짝을 섞어서)
        self.assertEqual(self.fill([20.0] * 6, [5.0] * 5 + [20.0], gone(102))[0], "PASS")     # 24 + 3 = 27
        self.assertEqual(self.fill([20.0] * 5 + [22.0], [5.0] * 5 + [21.0], gone(102))[0], "PASS")    # 24 + 1 = 25
        self.assertEqual(self.fill([20.0] * 5 + [21.0], [5.0] * 5 + [21.0], gone(102))[0], "HOLD")    # 24 + 0.5
        self.assertEqual(self.fill([20.0] * 5 + [22.0], [5.0] * 5 + [21.0], gone(101, 102))[0], "PASS")   # 20 + 1 = 21
        self.assertEqual(self.fill([20.0] * 5 + [21.0], [5.0] * 5 + [21.0], gone(101, 102))[0], "HOLD")   # 20 + 0.5
        self.assertIn("only 4 arrivals of a and 6 of b (5 of each needed)", self.fill([20.0] * 6, [5.0] * 6, gone(101, 104))[1])
        self.assertIn("the arrivals are not the expected 13 in order (missing: 102 b)", " ".join(self.coarse(change=gone(102))[2]))
        failed = lambda ls: gone(102)(ls) + ["LogWorldDrive: Warning: [캡처] 세밀도 도착 자리 102 실패: 차가 제한 시간 안에 자리에 놓이지 않았습니다"]   # noqa: E731
        self.assertIn("spot 102 failed and was left", " ".join(self.coarse(change=failed)[2]))
        # 판이나 값이 다르면 수치를 통째로 못 쓴다
        for old, new, text in (("차례 2 판 b | 화면 오차 24.0", "차례 2 판 a | 화면 오차 16.0", "the arrivals are not the expected"), ("차례 2 판 b | 화면 오차 24.0", "차례 2 판 b | 화면 오차 16.0", "arrival 102 b: the tileset had screen-space error 16.0, expected 24.0")):
            got, _, problems = self.coarse(change=lambda ls: [l.replace(old, new) if "세밀도 도착 102" in l else l for l in ls])   # noqa: B023
            self.assertIn(text, " ".join(problems))
            self.assertEqual(set(got.values()), {"HOLD"})

    def test_coarse_fill_cap(self):
        """상한까지 안 채워진 판은 상한 시간이다. 둘 다 상한이면 같은 것이다 (반 짝)."""
        left = self.LEFT
        state, text = self.fill([left] * 6, [27.0] * 6)   # 45 의 60%
        self.assertEqual(state, "PASS", text)
        self.assertIn("a 45.00/45.00", text)
        self.assertEqual(self.fill([left] * 6, [27.01] * 6)[0], "FAIL")
        self.assertEqual(self.fill(["12.00초(남음)"] * 6, [27.0] * 6)[0], "PASS")   # 마지막으로 넘은 때가 아니라 상한
        self.assertIn("b faster in 30.5 of 36 pairs", self.fill([10.0] * 5 + [left], [4.0] * 5 + [left])[1])
        self.assertEqual(self.fill([left] * 6, [left] * 6)[0], "FAIL")

    def test_coarse_fill_scenarios(self):
        """세션 전체의 가상 로그 (CONSULT-066 재심이 요구한 셋). a 는 WD-069 의 첫 도착에서 나온 폭(14.8 ~ 31.6초)으로 흩어진다."""
        wide = [31.6, 14.8, 22.0, 27.5, 18.3, 25.0]
        end = lambda b: self.coarse(times={"a": wide, "b": b})   # noqa: E731
        got, text, problems = end([v / 2 for v in (20.1, 31.6, 14.8, 24.0, 28.2, 17.5)])   # (i) 정말 절반의 시간
        self.assertEqual((problems, got[2, "b"]), ([], "PASS"))
        self.assertIn("DECISION: b (24) PASS", text)
        got, text, _ = end(wide[::-1])   # (ii) 같은 분포
        self.assertEqual(got[2, "b"], "FAIL")
        self.assertIn("DECISION: b (24) FAIL(실패) before the reviewers. A criterion failed: stay at 16", text)
        # (iii) 둘 다 같은 폭으로 흩어지고 우연히 b 의 중앙값만 낮다 (17.2 / 29.5 = 0.583)
        got, text, _ = self.coarse(times={"a": [31.6, 15.0, 29.0, 14.8, 30.0, 31.0], "b": [17.4, 31.5, 14.9, 31.0, 15.2, 17.0]})
        self.assertEqual(got[2, "b"], "HOLD")
        self.assertIn("= 0.5831 of a (limit 0.6); 12.300 s shorter (3 s needed); b faster in 19.5 of 36 pairs (29 needed) <-- not met", text)
        self.assertIn("DECISION: b (24) HOLD(보류) before the reviewers. Nothing failed, but the run cannot tell: undecided (모름, stays 16)", text)

    def test_coarse_blocked(self):
        """도착 둘이 잇따라 막혀 끝난 세션: 결정이 없다."""
        def blocked(ls):
            at = next(i for i, l in enumerate(ls) if "세밀도 도착 104" in l)
            return ls[:at] + ["LogWorldDrive: Display: [캡처] 세밀도 막힘: 도착 102 · 103 이 잇따라 상한 45초에 걸렸고 실패한 타일(끝내 실패 + 일시 실패)이 늘었습니다 (0 → 40 · 90개).",
                              "LogAutomationController: Error: 자리 캡처를 멈춥니다: 막힘 — 도착 102 · 103 이 …", ls[-1]]
        got, text, problems = self.coarse(change=blocked, saved=False)
        self.assertEqual(set(got.values()), {"HOLD"})
        self.assertIn("BLOCKED (막힘), the session ended itself before the pictures: 도착 102 · 103", problems[0])
        self.assertIn("DECISION: none (결정 없음) -- BLOCKED (막힘)", text)
        self.assertNotIn("DECISION: b", text)
        run, _ = self.make_detail(which="coarse", change=blocked, saved=False)
        self.assertEqual(csc.main([run, "--detail", "--set", "coarse", "--size", "2560x1440"]), 1)

    def test_coarse_blank_never_counted(self):
        """어느 도착 · 주행에서도 빈 자리가 없었으면 "정보 없음" 을 적는다. 한 곳이라도 있었으면 적지 않는다."""
        note = "빈 자리 항목은 정보 없음"
        arrivals = lambda ls: [l.replace("최대 5, 평균", "최대 0, 평균") if "세밀도 도착" in l else l for l in ls]   # noqa: E731
        both = lambda ls: [l.replace("(최대 1 · 평균", "(최대 0 · 평균") for l in arrivals(ls)]   # noqa: E731
        self.assertNotIn(note, self.coarse()[1])
        self.assertNotIn(note, self.coarse(change=arrivals)[1])   # 주행에는 있었다
        got, text, _ = self.coarse(change=both)
        self.assertIn(note, text)
        self.assertEqual(got[2, "b"], "PASS")
        one = lambda ls: [l if "세밀도 도착 105" in l else k for l, k in zip(ls, both(ls))]   # noqa: E731
        self.assertNotIn(note, self.coarse(change=one)[1])

    def test_coarse_stills(self):
        """기준 5 와 망 의심은 사진만 본다. 사진의 첫 도착은 기준 2 에 쓰지 않는다."""
        fives = lambda change: [self.coarse(change=change)[0][n, k] for n, k in ((2, "b"), (5, "b"), (5, "c"))]   # noqa: E731
        self.assertEqual(fives(self.late("22 turn1_m20 b chase")), ["PASS", "FAIL", "PASS"])
        self.assertEqual(fives(self.late("c driver")), ["PASS", "PASS", "FAIL"])
        self.assertEqual(fives(self.late("22 turn1_m20 b2 chase")), ["PASS", "FAIL", "PASS"])
        self.assertEqual(fives(self.late("a2 chase")), ["PASS", "HOLD", "HOLD"])
        self.assertEqual(fives(self.late("a driver", "b driver")), ["PASS", "HOLD", "HOLD"])
        start = "LogWorldDrive: Warning: [캡처] 자리 캡처: 처음 타일 로드가 덜 들어옴 (62%, 300초) — 적고 계속합니다."
        self.assertEqual(fives(lambda ls: [start] + ls), ["PASS", "HOLD", "HOLD"])
        self.assertEqual(fives(lambda ls: [l for l in ls if "세밀도 22 turn1_m20 b" not in l]), ["PASS", "HOLD", "PASS"])
        self.assertEqual(fives(lambda ls: [l.replace("24 까지 3.10초", "24 까지 45.00초(남음)") if "turn1_m20" in l else l for l in ls]), ["PASS"] * 3)

    def test_coarse_drive_edges(self):
        """기준 3: 빈 자리와 1.5배 문턱. 재주행 +5, 첫 통과 +10 까지. 기준 4: 중앙값 +0.50, 95% +2.00 ms 까지."""
        def one(number, **laps):
            got = self.coarse(laps=laps)[0]
            return [got[number, k] for k in "bc"]
        self.assertEqual(one(3, b={"o24": 99.0, "o32": 99.0, "o48": 99.0, "o36": 35.0, "empty": 45.0}, c={"o24": 99.0, "o32": 99.0, "o36": 99.0, "o48": 25.0, "empty": 45.0}), ["PASS", "PASS"])   # 자기 문턱만, 여유와 같으면 통과
        self.assertEqual(one(3, b={"o36": 35.01}), ["FAIL", "PASS"])
        self.assertEqual(one(3, b={"empty": 45.01}), ["FAIL", "PASS"])
        self.assertEqual(one(3, c={"o48": 25.01}), ["PASS", "FAIL"])
        self.assertEqual(one(3, c={"empty": 45.01}), ["PASS", "FAIL"])
        self.assertEqual(one(3, a2={"o36": 24.99}), ["FAIL", "PASS"])
        self.assertEqual(one(3, a2={"o48": 14.99}), ["PASS", "FAIL"])
        self.assertEqual(one(3, a2={"empty": 34.99}), ["FAIL", "FAIL"])
        self.assertEqual(one(3, a={"o36": 0.0, "o48": 0.0, "empty": 0.0}), ["PASS", "PASS"])   # 준비 주행은 쓰지 않는다
        # 첫 통과는 b_new 와 a_new 를 문턱 36 으로 견주고, c 는 그 결과를 따른다
        self.assertEqual(one(3, b_new={"o36": 40.0, "empty": 50.0, "o24": 99.0, "o48": 99.0}), ["PASS", "PASS"])
        self.assertEqual(one(3, b_new={"o36": 40.01}), ["FAIL", "FAIL"])
        self.assertEqual(one(3, b_new={"empty": 50.01}), ["FAIL", "FAIL"])
        self.assertEqual(one(3, a_new={"o36": 19.99}), ["FAIL", "FAIL"])
        text = self.coarse(laps={"b": {"o36": 33.0, "o24": 7.0}})[1]
        self.assertIn("frames with a tile above SSE 36: 33.00% against 30.00%, +3.00 points (limit +5; mean share of such tiles 0.30% against 0.30%); for reference, not filled to SSE 24 7.00% against 2.00%, SSE 32 1.00% against 1.00%", text)
        for name, base, room in (("median", 16.4, 0.5), ("p95", 18.6, 2.0)):
            self.assertEqual(one(4, b={name: base + room}, c={name: base + room}), ["PASS", "PASS"])
            self.assertEqual(one(4, b={name: base + room + 0.01}), ["FAIL", "PASS"])
            self.assertEqual(one(4, c={name: base + room + 0.01}), ["PASS", "FAIL"])
            self.assertEqual(one(4, a2={name: base - room - 0.01}), ["FAIL", "FAIL"])
        self.assertEqual(one(4, a={"median": 1.0, "p95": 1.0}), ["PASS", "PASS"])
        # 잡음의 눈금
        self.assertIn("the two drives of a differ by -0.60 ms (median) and +1.60 ms (p95)", self.coarse(laps={"a": {"median": 17.0, "p95": 17.0}})[1])
        self.assertIn("the two drives of a cannot be compared", self.coarse(laps={"a": {"max": 1100}, "a_r": {"max": 1100}})[1])

    def test_coarse_drive_hold(self):
        def states(**laps):
            got = self.coarse(laps=laps)[0]
            return [got[n, k] for n, k in ((3, "b"), (3, "c"), (4, "b"), (4, "c"))]
        long = {"max": 1100}
        self.assertEqual(states(b={"max": 1000.01, "median": 99.0, "o36": 99.0}, b_r={}), ["PASS"] * 4)   # 재주행으로 판정한다
        self.assertEqual(states(b={"max": 1000.0, "median": 99.0}), ["PASS", "PASS", "FAIL", "PASS"])
        self.assertEqual(states(b=long, b_r=long), ["HOLD", "PASS", "HOLD", "PASS"])
        self.assertEqual(states(c=long, c_r=long), ["PASS", "HOLD", "PASS", "HOLD"])
        self.assertEqual(states(a2=dict(long, o36=0.0), a2_r={}), ["PASS"] * 4)
        self.assertEqual(states(a2=long, a2_r=long), ["HOLD"] * 4)
        self.assertEqual(states(a={"done": 0}), ["HOLD"] * 4)   # 준비가 끝까지 가지 못했다
        self.assertEqual(states(a=long, a_r=long), ["PASS"] * 4)
        # 첫 통과가 폐기되면 재주행은 첫 통과가 아니다 → 기준 3 은 둘 다 보류 (재주행이 떨어졌어도)
        for laps in ({"b_new": long, "b_new_r": {}}, {"a_new": long, "a_new_r": {}}, {"b_new": {"done": 0}}, {"a_new": long, "a_new_r": {}, "b": {"o36": 99.0}}):
            self.assertEqual(states(**laps), ["HOLD", "HOLD", "PASS", "PASS"])
        for key in ("a2", "b", "c", "b_new", "a_new"):
            self.assertEqual(states(**{key: {"unmeasured": 1, "o36": 30.0}}), ["HOLD", "HOLD", "PASS", "PASS"])

    def test_coarse_failed_tiles(self):
        """끝내 실패한 타일: 그릴 목록의 1% 까지는 괜찮고, 넘은 장·주행을 쓰는 기준만 보류다 (떨어졌을 기준도)."""
        def shots(tag, failed, drawn=300, **kwargs):
            got = self.coarse(change=lambda ls: [l.replace("실패 0 (", "실패 %d (" % failed).replace("타일 그림 288", "타일 그림 %d" % drawn) if tag in l else l for l in ls], **kwargs)[0]
            return sorted("%d%s" % k for k, v in got.items() if v == "HOLD")
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 3), [])          # 3 / 300 = 1%
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 3, 299), ["1b", "5b"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 4), ["1b", "5b"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b driver", 4), ["1b", "5b"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b2 chase", 4), ["5b"])
        self.assertEqual(shots("세밀도 19 turn1_m20 c chase", 4), ["1c", "5c"])
        self.assertEqual(shots("세밀도 20 turn1_m20 a chase", 4), ["1b", "1c"])
        # 도착 자리는 기준 2 에만, 버리는 자리는 아무 데도
        self.assertEqual(shots("세밀도 도착 102", 3), [])
        for number in (101, 102, 112):
            self.assertEqual(shots("세밀도 도착 %d" % number, 4), ["2b"])
        self.assertEqual(shots("세밀도 도착 100", 4), [])
        self.assertEqual(shots("세밀도 도착 102", 4, times={"b": [99.0] * 6}), ["2b"])

        def drives(**laps):
            got, text, _ = self.coarse(laps=laps)
            return sorted("%d%s" % k for k, v in got.items() if v == "HOLD"), text
        many = {"failed": (11, 1.0001)}
        self.assertEqual(drives(b={"failed": (11, 1.0)}, a2={"failed": (11, 1.0)}, c={"failed": (11, 1.0)}, b_new={"failed": (11, 1.0)}, a_new={"failed": (11, 1.0)})[0], [])
        self.assertEqual(drives(b=many)[0], ["3b", "4b"])
        self.assertEqual(drives(b=dict(many, o36=99.0, median=99.0))[0], ["3b", "4b"])
        self.assertEqual(drives(b=many, b_new={"o36": 99.0})[0], ["3b", "4b"])   # 첫 통과가 떨어졌어도 c 만 실패로 남는다
        self.assertEqual(drives(c=many)[0], ["3c", "4c"])
        self.assertEqual(drives(a2=many)[0], ["3b", "3c", "4b", "4c"])
        self.assertEqual(drives(a=many)[0], [])   # 준비 주행
        for key in ("b_new", "a_new"):
            found, text = drives(**{key: many})
            self.assertEqual(found, ["3b", "3c"])
            self.assertIn("(drive %s 11)" % key, text)

    def test_coarse_decision(self):
        end = lambda **kwargs: self.coarse(**kwargs)[1].split("DECISION: ")[1].split("\n")[0]   # noqa: E731
        for laps in ({"b": {"median": 20.0}}, {"b_new": {"o36": 99.0}}, {"b": {"median": 20.0}, "c": {"max": 1100}, "c_r": {"max": 1100}}):
            self.assertIn("b (24) FAIL(실패) before the reviewers. A criterion failed: stay at 16", end(laps=laps))
        for laps in ({"b": {"max": 1100}, "b_r": {"max": 1100}}, {"b_new": {"max": 1100}, "b_new_r": {}}):
            self.assertIn("b (24) HOLD(보류) before the reviewers. Nothing failed, but the run cannot tell: undecided (모름, stays 16)", end(laps=laps))
        self.assertIn("b (24) FAIL(실패)", end(change=self.late("b driver")))   # 덜 들어온 사진 하나만으로도 떨어진다
        # c 가 어떻든 결정은 같다
        for kwargs in ({"laps": {"c": {"median": 20.0, "o48": 99.0}}}, {"laps": {"c": {"max": 1100}, "c_r": {"max": 1100}}}, {"change": self.late("c driver")}):
            self.assertIn("b (24) PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: adopt 24", end(**kwargs))
        # 눈가림에 쓸 자리가 모자라면 보류다
        four = lambda ls: [l for l in ls if not any("세밀도 %02d turn1_m20 c driver" % n in l or "세밀도 %02d turn1_m20 c chase" % n in l for n in (20, 26))]   # noqa: E731
        got, text, _ = self.coarse(change=four)
        self.assertEqual((got[1, "c"], got[1, "b"]), ("HOLD", "HUMAN"))
        self.assertIn("b (24) PASS(통과)", text)
        few = lambda ls: [l for l in ls if not any("세밀도 %02d turn1_m20 b " % n in l for n in (20, 26))]   # noqa: E731
        got, text, _ = self.coarse(change=few)
        self.assertEqual(got[1, "b"], "HOLD")
        self.assertIn("b (24) HOLD(보류)", text)
        # 기준 1 만 보류여도 결정은 보류다: b 의 사진 두 자리가 지도 안내에 가렸다
        def covered(ls):
            out = []
            for l in ls:
                hit = any("세밀도 %02d turn1_m20 b " % n in l for n in (20, 26))
                out += (["LogWorldDrive: Display: 지도 불러오기 안내: 시작"] if hit else []) + [l] + (["LogWorldDrive: Display: 지도 불러오기 안내: 들어옴"] if hit else [])
            return out
        got, text, _ = self.coarse(change=covered)
        self.assertEqual([got[n, "b"] for n in range(1, 6)], ["HOLD", "PASS", "PASS", "PASS", "PASS"])
        self.assertIn("b (24) HOLD(보류)", text)
        for kwargs in ({"end": (2, 1)}, {"size": (1280, 720)}, {"world": "OfflineTestTrack"}):
            got, text, _ = self.coarse(**kwargs)
            self.assertEqual(sorted(got), [(n, k) for n in range(1, 6) for k in "bc"])
            self.assertTrue(set(got.values()) == {"HOLD"} and "undecided" in text or "NOT A VERDICT ON THE MAP" in text and "DECISION: none" in text)
        self.assertIn("not 16/24/32 at 2560x1440", self.coarse(size=(1280, 720))[1])

    def test_value_sets(self):
        """묶음의 이름: 로그에서 읽고, --set 과 다르거나 모르는 이름이거나 문턱 칸이 없으면 판정하지 않는다."""
        run, log = self.make_detail(which="coarse")
        self.assertEqual(csc.main([run, "--detail", "--set", "coarse", "--size", "2560x1440"]), 0)
        self.assertEqual(csc.main([run, "--detail"]), 0)
        self.assertEqual(csc.main([run, "--detail", "--set", "fine"]), 1)
        self.assertIn("the log is of the value set coarse, not fine", " ".join(csc.check_detail(run, log, expected_set="fine")[0]))
        problems, shots, laps, info = csc.check_detail(run, log)
        self.assertEqual([lap["key"] for lap in laps], ["a", "b", "a2", "c", "b_new", "a_new"])
        report = "\n".join(csc.detail_report(shots, laps, info))
        self.assertIn("filled to 24: 3.10 s · 32: 2.10 s · blank 0 (while loading max 5, mean 1.250) · failed 0 (while loading max 2) · failed for now 0 (while loading max 3) · without a picture 6", report)
        self.assertEqual(report.count("  arrival "), 13)
        self.assertIn("arrival 100 ocean_mid      THROWN AWAY a SSE 16.0", report)
        self.assertIn("arrival 112 ocean_mid      cold 12 a SSE 16.0 | load   3.2 s | filled to 24: 3.10 s", report)
        self.assertIn("not filled to SSE 24 2.00% (share above it 0.20%) | not filled to SSE 32 1.00% (share above it 0.10%) | tiles above SSE 36 in 30.00% (share 0.30%) | tiles above SSE 48 in 20.00% (share 0.40%) | blank in 40.00% (max 1, mean 0.005) · failed max 0 (0.0000%) · without a picture max 7", report)
        self.assertEqual([l.split()[1] for l in report.splitlines() if "preparation, not judged" in l], ["a"])
        run, log = self.make_detail(which="coarse", change=lambda ls: [l.replace("32 까지 2.10초", "32 까지 2.10초(남음)") if "세밀도 13 turn1_m20 a driver" in l else l for l in ls])
        _, shots, laps, info = csc.check_detail(run, log)
        self.assertIn("filled to 24: 3.10 s · 32: 2.10 s <-- NOT FILLED", "\n".join(csc.detail_report(shots, laps, info)))
        # fine 은 이름이 있든 없든 같은 판정이다
        self.assertEqual(self.verdicts(which="fine")[0], self.verdicts()[0])
        for which in (None, "fine"):
            run, log = self.make_detail(which=which)
            self.assertEqual(csc.main([run, "--detail", "--set", "fine"]), 0)
            self.assertEqual(csc.main([run, "--detail", "--set", "coarse"]), 1)
        for change, text in ((lambda ls: [l.replace("묶음 coarse", "묶음 rough") for l in ls], "unknown value set in the log: rough"),
                             (lambda ls: [re.sub(r" \| 채워짐 [^|]*(?= \|)", "", l) if "세밀도 13 turn1_m20 a driver" in l else l for l in ls], "no numbers for the thresholds"),
                             (lambda ls: [re.sub(r"( \| (문턱|빈 자리) [^|]*)+(?= \|)", "", l) if "주행 c |" in l else l for l in ls], "no numbers for the thresholds"),
                             (lambda ls: [re.sub(r"( \| 문턱 (36|48) [^|]*)+(?= \|)", "", l) for l in ls], "no numbers for the thresholds"),   # 3판의 실행 파일
                             (lambda ls: [re.sub(r" \| 채워짐 [^|]*(?= \|)", "", l) if "세밀도 도착 104" in l else l for l in ls], "no numbers for the thresholds")):
            got, _, problems = self.verdicts(which="coarse", change=change)
            self.assertIn(text, " ".join(problems))
            self.assertEqual(set(got.values()), {"HOLD"})
        # fine 의 차례로 달린 coarse 는 온전하지 않다
        self.assertIn("the short drives are not a, b, a2, c, b_new, a_new", " ".join(self.verdicts(which="coarse", change=lambda ls: [l.replace("주행 a2 |", "주행 b2 |") for l in ls])[2]))

    def test_camera_difference(self):
        at = (0.0, 0.0, 0.0)
        self.assertAlmostEqual(csc.camera_difference(at + (0.0, 179.98, 0.0), at + (0.0, -179.98, 0.0))[0], 0.04, places=6)   # ±180° 를 넘어도
        self.assertAlmostEqual(csc.camera_difference(at + (-90.0, 30.0, 0.0), at + (-90.0, 0.0, 30.0))[0], 0.0, places=6)   # 수직: 요와 롤이 같은 회전
        self.assertGreater(csc.camera_difference(at + (-90.0, 30.0, 0.0), at + (-90.0, 0.0, 0.0))[0], 20.0)
        self.assertAlmostEqual(csc.camera_difference(at + (0.0, 0.0, 0.0), (3.0, 4.0, 0.0, 0.0, 0.0, 0.0))[1], 5.0)

    def test_summary_flags(self):
        line = csc.SPOT_RE.search(spot_line(24, "runoff1_p43", "놓기 붙들어 둠(바퀴가 면 밖) (닿은 바퀴 2) | 타일 대기 15.0초 (93% — 상한까지 다 들어오지 않음), 위 시점 1.5초 (100%)"))
        text = csc.summarize({"number": 24, "name": line.group(2), "detail": line.group(3), "chase": line.group(4), "top": line.group(5)})
        self.assertIn("TILES INCOMPLETE", text)
        self.assertIn("PINNED", text)
        self.assertIn("가장자리까지 좌 16.00 m · 우 1.75 m", text)


if __name__ == "__main__":
    unittest.main()
