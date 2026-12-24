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

    def make_detail(self, change=lambda lines: lines, skip_file=None, end=(1, 1), saved=True, size=(2560, 1440), odd=None, laps=None, world="CesiumGoogle3D", which=None):
        """which: 값 묶음의 이름 (None = 이름과 문턱 칸이 없는 예전 로그, 값은 fine). laps: 주행마다 바꿀 값 {열쇠: {over, median, p95, max, done, data, vram}}. max 가 1000 을 넘으면 폐기 표시가 붙고, 재주행은 <열쇠>_r 로 따로 준다."""
        run = tempfile.mkdtemp()
        self.addCleanup(shutil.rmtree, run)
        head = "[2026.12.25-00.00.00:000][  0]LogWorldDrive: Display: "
        values = {k: "%.1f" % v for k, v in csc.DETAIL_SETS[which or "fine"][0].items()}
        drives = csc.DETAIL_SETS[which or "fine"][1]
        fill = " | 채워짐 24 까지 3.10초 · 32 까지 2.10초 · 빈 자리 0 (로드 동안 최대 5, 평균 1.250) · 실패 0" if which else ""
        lines = [head + "[캡처] 월드 소스 %s, 주행면=도로망" % world,
                 head + "[캡처] 세밀도 비교: " + ("묶음 %s · " % which if which else "") + "값 a={a} b={b} c={c}".format(**values) + " | 화면 2560x1440 · DPI 배율 1.00 · 화면 비율 66.67% · 수직 동기 0 · 프레임 상한 0"]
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
            lap = dict({"over": 3.0, "median": 16.4, "p95": 18.6, "max": 47.59, "done": 1, "data": 290, "vram": "VRAM 최대 3100 MB", "unmeasured": 0, "o24": 2.0, "o32": 1.0, "blank": 1, "failed": (0, 0.0)}, **laps.get(key, {}))
            base = key.replace("_r", "")
            segment, first = drives[base]
            pair = " | 문턱 24 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 0.20%%) | 문턱 32 로 덜 채워진 프레임 %.2f%% (넘는 타일의 평균 0.10%%) | 빈 자리 있는 프레임 0.50%% (최대 %d · 평균 0.005) · 실패 최대 %d (%.4f%%)" % ((lap["o24"], lap["o32"], lap["blank"]) + lap["failed"]) if which else ""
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

    # ---- coarse 묶음 (WD-071 criteria.md 3판) ----
    @staticmethod
    def fills(**times):
        """처음 찍은 판이 문턱까지 채워진 시간: {판: [(24 까지, 32 까지), …]} 두 자리. "남음" 은 뒤에 (남음) 을 붙인다."""
        spots = {key: [number for number, order in zip(csc.DETAIL_SPOTS, csc.DETAIL_ORDERS) if order[0] == key] for key in "abc"}

        def change(ls):
            for key, pairs in times.items():
                for number, (low, high) in zip(spots[key], pairs):
                    ls = [l.replace("24 까지 3.10초 · 32 까지 2.10초", "24 까지 %s · 32 까지 %s" % tuple(v if isinstance(v, str) else "%.2f초" % v for v in (low, high))) if "세밀도 %02d turn1_m20 %s chase" % (number, key) in l else l for l in ls]
            return ls
        return change

    GOOD = {"a": [(10.0, 9.0), (20.0, 19.0)], "b": [(4.0, 99.0), (6.0, 99.0)], "c": [(99.0, 3.0), (99.0, 5.0)]}

    def coarse(self, laps=None, change=lambda ls: ls, times=None, **kwargs):
        """모두 통과하는 coarse 실행에서 준 것만 바꾼다."""
        fills = self.fills(**dict(self.GOOD, **(times or {})))
        return self.verdicts(which="coarse", laps=laps, change=lambda ls: change(fills(ls)), **kwargs)

    def test_coarse_all_pass(self):
        got, text, problems = self.coarse()
        self.assertEqual(problems, [])
        self.assertEqual(got, {**{(1, k): "HUMAN" for k in "bc"}, **{(n, k): "PASS" for n in (2, 3, 4, 5) for k in "bc"}})
        self.assertIn("CRITERIA 2-5 (WD-071 criteria.md, 3rd edition)\n", text)
        self.assertIn("DECISION: b PASS(통과), c PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: 24 if b meets it, otherwise 32 if c meets it, otherwise stay at 16.", text)
        for limit in ("two DIFFERENT spots per value", "one drive per value", "the first pass of c (32) was not measured, it follows b (24)", "cannot show tiles changing", "a person must still check", "not repeated automatically"):
            self.assertIn(limit, text)
        # 짝의 문턱으로 견준다: 다른 문턱의 99초는 보지 않는다
        self.assertIn("filled to SSE 24 (no tile above it, no blank tile): 4.00/6.00 s against 10.00/20.00 s of a", text)
        self.assertIn("filled to SSE 32 (no tile above it, no blank tile): 3.00/5.00 s against 9.00/19.00 s of a", text)

    def test_coarse_fill_edges(self):
        """기준 2: 60% 이하, 3초 이상 짧음, a 의 평균이 5초를 넘음. 경계와 같으면 앞의 둘은 통과, 5초는 실패."""
        def two(key, a, low, high=None):
            at = lambda v: (v, 99.0) if key == "b" else (99.0, v)   # noqa: E731
            return self.coarse(times={"a": [at(a[0]), at(a[1])], key: [at(low), at(low if high is None else high)]})[0][2, key]
        for key in "bc":
            self.assertEqual(two(key, (10.0, 20.0), 9.0), "PASS")            # 15 의 60%
            self.assertEqual(two(key, (10.0, 20.0), 9.0, 9.01), "FAIL")
            self.assertEqual(two(key, (10.0, 20.0), 0.0, 18.0), "PASS")      # 평균으로 견준다
            self.assertEqual(two(key, (5.01, 5.01), 2.01), "PASS")           # 3초 짧다
            self.assertEqual(two(key, (5.01, 5.01), 2.01, 2.02), "FAIL")
            self.assertEqual(two(key, (6.0, 6.0), 3.0), "PASS")
            self.assertEqual(two(key, (6.0, 6.0), 3.0, 3.01), "FAIL")        # 60% 이하지만 3초가 모자란다
            self.assertEqual(two(key, (5.0, 5.0), 0.0), "FAIL")              # 이득 없음
            self.assertEqual(two(key, (5.0, 5.01), 0.0), "PASS")
        self.assertIn("nothing to gain (이득 없음)", self.coarse(times={"a": [(5.0, 5.0), (5.0, 5.0)]})[1])
        # 값마다 자기 목표까지의 시간(진행률 100%)은 판정에 쓰지 않는다
        slow = lambda ls: [l.replace("3.2초 (100%)", "44.0초 (100%)") if " b chase |" in l or " c chase |" in l else l for l in ls]   # noqa: E731
        got = self.coarse(change=slow)[0]
        self.assertEqual((got[2, "b"], got[2, "c"]), ("PASS", "PASS"))

    def test_coarse_fill_hold(self):
        """기준 2 의 보류: 채워지지 않은 채 찍힌 처음 도착, 덜 들어온 a, 빠진 사진, 덜 들어온 시작."""
        left = "45.00초(남음)"
        self.assertEqual([self.coarse(times={"b": [(4.0, 1.0), (left, 1.0)]})[0][2, k] for k in "bc"], ["HOLD", "PASS"])
        self.assertEqual([self.coarse(times={"c": [(left, left), (9.0, 1.0)]})[0][2, k] for k in "bc"], ["PASS", "HOLD"])
        self.assertEqual([self.coarse(times={"c": [(left, 3.0), (left, 5.0)]})[0][2, k] for k in "bc"], ["PASS", "PASS"])   # c 는 24 를 넘어도 된다
        self.assertEqual([self.coarse(times={"a": [(left, 9.0), (20.0, 19.0)]})[0][2, k] for k in "bc"], ["HOLD", "PASS"])
        fives = lambda change: [self.coarse(change=change)[0][n, k] for n, k in ((2, "b"), (2, "c"), (5, "b"), (5, "c"))]   # noqa: E731
        self.assertEqual(fives(self.late("22 turn1_m20 b chase")), ["HOLD", "PASS", "FAIL", "PASS"])
        self.assertEqual(fives(self.late("b driver")), ["PASS", "PASS", "FAIL", "PASS"])   # 처음 도착이 아니다
        self.assertEqual(fives(self.late("c driver")), ["PASS", "PASS", "PASS", "FAIL"])
        self.assertEqual(fives(self.late("22 turn1_m20 b2 chase")), ["PASS", "PASS", "FAIL", "PASS"])
        self.assertEqual(fives(self.late("a2 chase")), ["HOLD"] * 4)
        self.assertEqual(fives(self.late("a driver", "b driver")), ["HOLD"] * 4)
        start = "LogWorldDrive: Warning: [캡처] 자리 캡처: 처음 타일 로드가 덜 들어옴 (62%, 300초) — 적고 계속합니다."
        self.assertEqual(fives(lambda ls: [start] + ls), ["HOLD"] * 4)
        self.assertEqual(fives(lambda ls: [l for l in ls if "세밀도 22 turn1_m20 b" not in l]), ["HOLD", "PASS", "HOLD", "PASS"])
        self.assertEqual(fives(lambda ls: [l for l in ls if "세밀도 20 turn1_m20 a chase" not in l]), ["HOLD", "HOLD", "PASS", "PASS"])

    def test_coarse_drive_edges(self):
        """기준 3 · 4: a2 와 같으면 통과, 0.01 이라도 많으면 실패. 프레임 시간은 +0.50 ms 까지."""
        def one(number, **laps):
            got = self.coarse(laps=laps)[0]
            return [got[number, k] for k in "bc"]
        self.assertEqual(one(3, b={"o24": 2.0, "o32": 50.0}, c={"o32": 1.0, "o24": 50.0}), ["PASS", "PASS"])   # 짝의 문턱만 본다
        self.assertEqual(one(3, b={"o24": 2.01}), ["FAIL", "PASS"])
        self.assertEqual(one(3, c={"o32": 1.01}), ["PASS", "FAIL"])
        self.assertEqual(one(3, a2={"o24": 1.99}), ["FAIL", "PASS"])
        self.assertEqual(one(3, a2={"o32": 0.99}), ["PASS", "FAIL"])
        self.assertEqual(one(3, a={"o24": 0.0, "o32": 0.0, "median": 1.0}), ["PASS", "PASS"])   # 준비 주행은 쓰지 않는다
        self.assertEqual(one(4, a={"median": 1.0, "p95": 1.0}), ["PASS", "PASS"])
        # 첫 통과는 문턱 24 로 b_new 와 a_new 를 견주고, c 는 그 결과를 따른다
        self.assertEqual(one(3, b_new={"o24": 2.0, "o32": 99.0}), ["PASS", "PASS"])
        self.assertEqual(one(3, b_new={"o24": 2.01}), ["FAIL", "FAIL"])
        self.assertEqual(one(3, a_new={"o24": 1.99}), ["FAIL", "FAIL"])
        for name, base in (("median", 16.4), ("p95", 18.6)):
            self.assertEqual(one(4, b={name: base + 0.5}, c={name: base + 0.5}), ["PASS", "PASS"])
            self.assertEqual(one(4, b={name: base + 0.51}), ["FAIL", "PASS"])
            self.assertEqual(one(4, c={name: base + 0.51}), ["PASS", "FAIL"])
            self.assertEqual(one(4, a2={name: base - 0.51}), ["FAIL", "FAIL"])

    def test_coarse_drive_hold(self):
        def states(**laps):
            got = self.coarse(laps=laps)[0]
            return [got[n, k] for n, k in ((3, "b"), (3, "c"), (4, "b"), (4, "c"))]
        long = {"max": 1100}
        self.assertEqual(states(b={"max": 1000.01, "median": 99.0, "o24": 99.0}, b_r={}), ["PASS"] * 4)   # 재주행으로 판정한다
        self.assertEqual(states(b={"max": 1000.0, "median": 99.0}), ["PASS", "PASS", "FAIL", "PASS"])
        self.assertEqual(states(b=long, b_r=long), ["HOLD", "PASS", "HOLD", "PASS"])
        self.assertEqual(states(c=long, c_r=long), ["PASS", "HOLD", "PASS", "HOLD"])
        self.assertEqual(states(a2=dict(long, o24=0.0), a2_r={}), ["PASS"] * 4)
        self.assertEqual(states(a2=long, a2_r=long), ["HOLD"] * 4)
        self.assertEqual(states(a={"done": 0}), ["HOLD"] * 4)   # 준비가 끝까지 가지 못했다
        self.assertEqual(states(a=long, a_r=long), ["PASS"] * 4)
        # 첫 통과가 폐기되면 재주행은 첫 통과가 아니다 → 기준 3 은 둘 다 보류 (재주행이 떨어졌어도)
        for laps in ({"b_new": long, "b_new_r": {}}, {"a_new": long, "a_new_r": {}}, {"b_new": {"done": 0}}, {"a_new": long, "a_new_r": {}, "b": {"o24": 9.0}}):
            self.assertEqual(states(**laps), ["HOLD", "HOLD", "PASS", "PASS"])
        for key in ("a2", "b", "c", "b_new", "a_new"):
            self.assertEqual(states(**{key: {"unmeasured": 1, "o24": 0.0, "o32": 0.0}}), ["HOLD", "HOLD", "PASS", "PASS"])

    def test_coarse_failed_tiles(self):
        """끝내 실패한 타일: 그릴 목록의 1% 까지는 괜찮고, 넘은 장·주행을 쓰는 기준만 보류다 (떨어졌을 기준도)."""
        def shots(tag, failed, drawn=300, **kwargs):
            got = self.coarse(change=lambda ls: [l.replace("실패 0 |", "실패 %d |" % failed).replace("타일 그림 288", "타일 그림 %d" % drawn) if tag in l else l for l in ls], **kwargs)[0]
            return sorted("%d%s" % k for k, v in got.items() if v == "HOLD")
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 3), [])          # 3 / 300 = 1%
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 3, 299), ["1b", "2b", "5b"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 4), ["1b", "2b", "5b"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b driver", 4), ["1b", "5b"])   # 처음 도착이 아니다
        self.assertEqual(shots("세밀도 22 turn1_m20 b2 chase", 4), ["5b"])
        self.assertEqual(shots("세밀도 19 turn1_m20 c chase", 4), ["1c", "2c", "5c"])
        self.assertEqual(shots("세밀도 20 turn1_m20 a chase", 4), ["1b", "1c", "2b", "2c"])
        self.assertEqual(shots("세밀도 22 turn1_m20 b chase", 4, times={"b": [(99.0, 99.0), (99.0, 99.0)]}), ["1b", "2b", "5b"])

        def drives(**laps):
            got, text, _ = self.coarse(laps=laps)
            return sorted("%d%s" % k for k, v in got.items() if v == "HOLD"), text
        many = {"failed": (11, 1.0009)}
        self.assertEqual(drives(b={"failed": (11, 1.0)}, a2={"failed": (11, 1.0)}, c={"failed": (11, 1.0)}, b_new={"failed": (11, 1.0)}, a_new={"failed": (11, 1.0)})[0], [])
        self.assertEqual(drives(b=many)[0], ["3b", "4b"])
        self.assertEqual(drives(b=dict(many, o24=99.0, median=99.0))[0], ["3b", "4b"])
        self.assertEqual(drives(b=many, b_new={"o24": 99.0})[0], ["3b", "4b"])   # 첫 통과가 떨어졌어도 c 만 실패로 남는다
        self.assertEqual(drives(c=many)[0], ["3c", "4c"])
        self.assertEqual(drives(a2=many)[0], ["3b", "3c", "4b", "4c"])
        self.assertEqual(drives(a=many)[0], [])   # 준비 주행
        for key in ("b_new", "a_new"):
            found, text = drives(**{key: many})
            self.assertEqual(found, ["3b", "3c"])
            self.assertIn("(drive %s 11)" % key, text)

    def test_coarse_decision(self):
        end = lambda **kwargs: self.coarse(**kwargs)[1].split("DECISION: ")[1].split("\n")[0]   # noqa: E731
        self.assertIn("b FAIL(실패), c PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: 32 (c) if it meets it, otherwise stay at 16", end(laps={"b": {"median": 20.0}}))
        self.assertIn("b HOLD(보류), c PASS(통과) before the reviewers. Criterion 1 (사람 판정 필요) decides: 32 (c)", end(laps={"b": {"max": 1100}, "b_r": {"max": 1100}}))
        self.assertIn("decides: 24 (b) if it meets it", end(laps={"c": {"median": 20.0}}))
        self.assertIn("a criterion failed: stay at 16", end(laps={"b_new": {"o24": 9.0}}))   # b 의 첫 통과가 떨어지면 c 도
        self.assertIn("a criterion failed: stay at 16", end(laps={"b": {"median": 20.0}, "c": {"max": 1100}, "c_r": {"max": 1100}}))
        self.assertIn("undecided (모름, stays 16)", end(laps={"b_new": {"max": 1100}, "b_new_r": {}}))
        self.assertIn("b FAIL(실패), c PASS(통과)", end(change=self.late("b driver")))   # 덜 들어온 사진 하나만으로도 떨어진다
        # 눈가림에 쓸 자리가 모자라면 보류다
        four = lambda ls: [l for l in ls if not any("세밀도 %02d turn1_m20 c driver" % n in l or "세밀도 %02d turn1_m20 c chase" % n in l for n in (20, 26))]   # noqa: E731
        got, text, _ = self.coarse(change=four)
        self.assertEqual((got[1, "c"], got[1, "b"]), ("HOLD", "HUMAN"))
        self.assertIn("decides: 24 (b)", text)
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
        self.assertIn("filled to 24: 3.10 s · 32: 2.10 s · blank 0 (while loading max 5, mean 1.250) · failed 0", report)
        self.assertIn("not filled to SSE 24 2.00% (share above it 0.20%) | not filled to SSE 32 1.00% (share above it 0.10%) | blank in 0.50% (max 1, mean 0.005) · failed max 0 (0.0000%)", report)
        self.assertEqual([l.split()[1] for l in report.splitlines() if "preparation, not judged" in l], ["a"])
        # fine 은 이름이 있든 없든 같은 판정이다
        self.assertEqual(self.verdicts(which="fine")[0], self.verdicts()[0])
        for which in (None, "fine"):
            run, log = self.make_detail(which=which)
            self.assertEqual(csc.main([run, "--detail", "--set", "fine"]), 0)
            self.assertEqual(csc.main([run, "--detail", "--set", "coarse"]), 1)
        for change, text in ((lambda ls: [l.replace("묶음 coarse", "묶음 rough") for l in ls], "unknown value set in the log: rough"),
                             (lambda ls: [re.sub(r" \| 채워짐 [^|]*(?= \|)", "", l) if "세밀도 13 turn1_m20 a driver" in l else l for l in ls], "no numbers for the thresholds"),
                             (lambda ls: [re.sub(r"( \| (문턱|빈 자리) [^|]*)+(?= \|)", "", l) if "주행 c |" in l else l for l in ls], "no numbers for the thresholds")):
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
