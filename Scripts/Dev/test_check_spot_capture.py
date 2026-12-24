#!/usr/bin/env python3
"""check_spot_capture.py 의 단위 시험 (WD-053). 표준 라이브러리만, 게임·네트워크 없음.

    python3 -I Scripts/Dev/test_check_spot_capture.py

가짜 결과 폴더(빈 PNG 대신 1바이트 파일)와 가짜 로그로 판정만 본다. 실제 지도 실행의 로그로 돌려 본 것은 아니다 —
로그 줄의 꼴은 게임의 연습 실행(WorldDrive.Functional.MapSpots.DryRun)이 남긴 것과 같게 적었다.
"""
import os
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
