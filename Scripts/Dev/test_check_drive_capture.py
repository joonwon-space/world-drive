#!/usr/bin/env python3
"""check_drive_capture.py 의 단위 시험 (WD-055). 표준 라이브러리만, 게임·네트워크 없음.

    python3 -I Scripts/Dev/test_check_drive_capture.py

가짜 결과 폴더(PNG 대신 1바이트 파일)와 가짜 로그로 판정만 본다. 실제 지도 실행의 로그로 돌려 본 것은 아니다 —
로그 줄의 꼴은 게임의 연습 실행(WorldDrive.Functional.MapDrive.DryRun)이 남긴 것을 옮겨 적었다.
"""
import contextlib
import io
import os
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.dont_write_bytecode = True   # 저장소에 __pycache__ 를 남기지 않는다
import check_drive_capture as cdc  # noqa: E402

P = "LogWorldDrive: Display: "
KINDS = (("before", "진입 30 m 앞"), ("inside", "교차로 안"), ("after", "나온 뒤 30 m"))
LANES = ("wilshire_blvd_1", "wilshire_blvd_2", "2nd_st_1")


def scene_line(number, turn, tag, label, tile="타일 100%", prefix=P):
    name = "turn%d_%s" % (turn, tag)
    return ("[2026.12.24-01.00.00:000][100]%s[캡처] 주행 장면 %02d %s | 회전 %d (6338433233 → Wilshire Blvd) %s | 과제 진행거리 558 m · 운전자 경로 558 m | "
            "엣지 e397470295_0_0 진행거리 92.1 m | 속도 40 km/h | 기준 경로에서 옆으로 0 cm · 차 중심에서 가장자리까지 313 cm | %s | 파일 cesium_drive_%02d_%s.png"
            % (prefix, number, name, turn, label, tile, number, name))


def spot_line(number, name):
    return ("%s[캡처] 자리 %02d %s | 과제 구간의 기본 차로 | 노드 6338433233 뒤 28.4 m | 엣지 e404024406_0_0 진행거리 28.4 m (경로 e404024406_0_0 → e404024406_0_0) | "
            "차로 e404024406_0_0 의 가운데 선에서 오른쪽 1.75 m (차로 폭 3.5 m. WD-053 의 자리 5.25 m) | 차 (-48669, -54863) cm, 방위 46° | 가장자리까지 좌 10.05 m · 우 6.55 m | "
            "바깥 바퀴 밖 5.60 m | 차 중심 면 위 | 놓기 물리 안정 (닿은 바퀴 4) | 타일 대기 1.5초 (100%%), 위 시점 1.0초 (100%%) | 파일 cesium_drive_lane_%02d_%s_chase.png, cesium_drive_lane_%02d_%s_top.png"
            % (P, number, name, number, name, number, name))


def stat_line(label, samples, tail=""):
    return "%s[캡처] 주행 프레임 | %s | 표본 %d | 중앙값 16.71 ms · 95%% 24.30 ms · 최대 131.02 ms · 평균 17.90 ms%s" % (P, label, samples, tail)


def result_line(completed=1, arrived=1, incomplete_frames=0):
    return ("%s[캡처] 주행 결과: 완주 %d | 운전자 경로 1499 / 1500 m | 월드 155.7초 (예상 155초, 상한 248초), 실제 156.0초 | 복귀 0회 · 전복 0 | 기준 경로 이탈 최대 16 cm · "
            "차 중심의 가장자리 여유 최소 254 cm · 끝까지 꺾은 시간 0.0초 | 게임의 판정: 도착 %d · 체크포인트 8/8 · 시계 151.0초 | 타일: 출발 때 100%%, 100%% 미만이던 프레임 %d / 9340 (최저 100%%) | "
            "월드 틱 최대 16.7 ms | 장면 12/12" % (P, completed, arrived, incomplete_frames))


class DriveCaptureTest(unittest.TestCase):
    def make(self, turns=4, end=(1, 1), saved=True, skip_file=None, extra_lines=(), encoding="utf-8", stats=None, result=result_line(), meaning=True,
             csv_rows=(40, 4), csv=True, scene_tile="타일 100%", lanes=LANES, drill="downtown.loop.a", kind_word="우회전", plan=None):
        """csv_rows = (제외하지 않은 줄, 제외한 줄). stats = {구간: 표본} — None 이면 전체가 csv 와 맞는 기본값."""
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        lines = [P + "[캡처] 월드 소스 CesiumIonGoogleTiles"]
        if drill:   # 계획 줄 (WD-059). plan = (장면 수, 복귀 자리 수) — None 이면 실제로 남기는 것과 같게
            planned = plan or (turns * 3, len(lanes))
            lines.append(P + "[캡처] 주행 계획: 과제 %s (다운타운 한 바퀴) 1484 m, 운전자의 기준 경로 1499 m (기본, 목표 40 km/h, 회전 4번, 가장자리 여유 최소 127 cm), 예상 155초 · 상한 248초(월드), 주행 장면 %d장 + 복귀 자리 %d곳 × 2장" % ((drill,) + planned))
            for turn in range(1, turns + 1):
                lines.append(P + "[캡처] 주행 계획 회전 %d: 노드 6338433233 에서 Wilshire Blvd 으로 %s — 과제 진행거리 558 ~ 633 m (교차로 면 588 ~ 603 m), 운전자 경로 558 ~ 633 m" % (turn, kind_word))
        number = 0
        for turn in range(1, turns + 1):
            for tag, label in KINDS:
                number += 1
                lines.append(scene_line(number, turn, tag, label, tile=scene_tile))
                lines.append(scene_line(number, turn, tag, label, tile=scene_tile, prefix="LogAutomationController: Display: "))   # 제어기가 되적는 줄
                file = "cesium_drive_%02d_turn%d_%s.png" % (number, turn, tag)
                if file != skip_file:
                    with open(os.path.join(tmp.name, file), "wb") as f:
                        f.write(b"x")
        if meaning:
            lines.append(P + "[캡처] 주행 프레임 시간의 뜻: 게임 스레드에서 이 시험의 틱이 불린 시각(FPlatformTime::Seconds)의 프레임 사이 간격 = 한 프레임 전체의 실제 시간(ms)이다. 화면 1280x720, 오프스크린 렌더링(-RenderOffscreen).")
        if stats is None:
            stats = {"전체": csv_rows[0], "직선": csv_rows[0] - 4 * turns}
            stats.update({"회전 %d" % t: 4 for t in range(1, turns + 1)})
        for label, samples in stats.items():
            lines.append(stat_line(label, samples))
        if result:
            lines.append(result)
        if csv:
            rows = [cdc.CSV_HEADER]
            for i in range(csv_rows[0] + csv_rows[1]):
                rows.append("%d,%.4f,16.700,16.667,straight,%d,1.00,1.00,40.0,0.0,100," % (i, i * 0.0167, 1 if i < csv_rows[1] else 0))
            with open(os.path.join(tmp.name, cdc.CSV_NAME), "w", encoding="utf-8", newline="\r\n") as f:
                f.write("\n".join(rows) + "\n")
            lines.append(P + "[캡처] 주행 프레임 표: drive-frames.csv (%d줄)" % (csv_rows[0] + csv_rows[1]))
        for i, name in enumerate(lanes, start=1):
            lines.append(spot_line(i, name))
            for kind in ("chase", "top"):
                file = "cesium_drive_lane_%02d_%s_%s.png" % (i, name, kind)
                if file != skip_file:
                    with open(os.path.join(tmp.name, file), "wb") as f:
                        f.write(b"x")
        lines.append(P + "[캡처] 자리 캡처 파일 %d개 저장 확인 (자리 %d곳 × 2장 + 차로 폭 비교 0장 + 덧붙인 장면 0장). 걸린 시간 20초" % (len(lanes) * 2, len(lanes)))
        if saved:
            lines.append(P + "[캡처] 주행 캡처 파일 %d개 저장 확인 (주행 장면 %d장 + 복귀 자리 장면 %d장 + drive-frames.csv). 걸린 시간 330초" % (number + len(lanes) * 2 + 1, number, len(lanes) * 2))
        if end:
            lines.append(P + "[캡처] 주행 캡처 끝: 타일셋 로드 시작 %d회 (시작 때 %d회)" % end)
        lines.extend(extra_lines)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding=encoding, newline="\r\n") as f:
            f.write("\n".join(lines) + "\n")
        return tmp.name, log

    def test_good_run(self):
        run, log = self.make()
        problems, notes, info = cdc.check(run, log)
        self.assertEqual(problems, [])
        self.assertEqual(notes, [])
        self.assertEqual(len(info["scenes"]), 12)   # 제어기가 되적은 줄은 세지 않는다
        self.assertEqual(info["scenes"][4]["file"], "cesium_drive_05_turn2_inside.png")
        self.assertEqual(len(info["spots"]), 3)
        self.assertEqual(info["spots"][2]["top"], "cesium_drive_lane_03_2nd_st_1_top.png")
        self.assertEqual(sorted(info["stats"]), sorted(["전체", "직선", "회전 1", "회전 2", "회전 3", "회전 4"]))
        self.assertEqual(info["stats"]["회전 2"], {"samples": 4, "median": 16.71, "p95": 24.3, "max": 131.02, "mean": 17.9, "partial": False})
        self.assertTrue(info["result"]["completed"])
        self.assertEqual(info["csv_rows"], 44)
        self.assertEqual(cdc.main([run]), 0)

    def test_lost_tiles(self):
        """받지 못한 타일 (WD-074): 판정의 본문은 test_check_spot_capture.py 가 보고, 여기서는 주행 판정에 이어져 있는지만 본다."""
        raw = "LogCesium: Error: [2026-12-25 12:31:35.710] [error] [TilesetJsonLoader.cpp:1098] Received status code %d for tile content https://tiles.invalid/a.glb?key=FAKEKEY"
        for status, wanted in ((503, 0), (429, 1)):
            run, _ = self.make(extra_lines=(raw % status, P + "[캡처] 받지 못한 타일 1건 (HTTP %d 1건) · 상한 5건 · 판정 통과" % status))
            with open(os.path.join(run, "lost-tiles.csv"), "w") as f:
                f.write("http_status,tiles\n%d,1\ntotal,1\n" % status)
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(cdc.main([run, "--require-lost-summary"]), wanted)
            self.assertTrue(out.getvalue().splitlines()[-1].startswith("*** 받지 못한 타일 1건"), out.getvalue())
        run, _ = self.make()   # 요약 줄이 없는 로그: 새 실행이면 실패, 옛 로그면 통과
        self.assertEqual((cdc.main([run]), cdc.main([run, "--require-lost-summary"])), (0, 1))

    def make_open(self, scenes=12, plan_scenes=12, lanes=("ocean_ave_1",), turn_line=False):
        """열린 과제 (WD-062): 회전 줄이 없고 고르게 나눈 장면만 있다."""
        extra = [P + "[캡처] 주행 계획: 과제 ocean.northbound (Ocean Ave 끝까지) 2734 m, 운전자의 기준 경로 2760 m (기본, 목표 40 km/h, 회전 0번, 가장자리 여유 최소 100 cm), 예상 250초 · 상한 400초(월드), 주행 장면 %d장 + 복귀 자리 1곳 × 2장" % plan_scenes]
        if turn_line:
            extra.append(P + "[캡처] 주행 계획 회전 1: 노드 1 에서 Broadway 으로 좌회전 — 과제 진행거리 1 ~ 2 m")
        for i in range(1, scenes + 1):
            extra.append(P + "[캡처] 주행 장면 %02d at_%04dm | 경로를 고르게 나눈 자리 %d m | 과제 진행거리 %d m · 운전자 경로 %d m | 엣지 e1 진행거리 1.0 m | 속도 40 km/h | 기준 경로에서 옆으로 0 cm · 차 중심에서 가장자리까지 313 cm | 타일 100%% | 파일 cesium_drive_%02d_at_%04dm.png"
                         % (i, i * 210, i * 210, i * 210, i * 210, i, i * 210))
        run, log = self.make(turns=0, drill=None, lanes=lanes, extra_lines=extra)
        for i in range(1, scenes + 1):
            with open(os.path.join(run, "cesium_drive_%02d_at_%04dm.png" % (i, i * 210)), "wb") as f:
                f.write(b"x")
        return run, log

    def test_open_drill(self):
        run, log = self.make_open()
        problems, notes, info = cdc.check(run, log, drill="ocean.northbound")
        self.assertEqual((problems, notes), ([], []))
        self.assertEqual(info["plan"], {"drill": "ocean.northbound", "scenes": 12, "spots": 1, "turns": []})
        self.assertEqual(sorted(info["stats"]), sorted(["전체", "직선"]))
        self.assertEqual(cdc.main([run, "--drill", "ocean.northbound"]), 0)
        run, log = self.make_open(scenes=11, plan_scenes=11)   # 계획이 함께 줄어도 도구가 아는 수와 다르다
        self.assertTrue(any("must have 12 evenly spaced scenes" in p for p in cdc.check(run, log)[0]))
        run, log = self.make_open(turn_line=True)
        self.assertTrue(any("and no turns" in p for p in cdc.check(run, log)[0]))
        run, log = self.make_open(lanes=("ocean_ave_1", "ocean_ave_2"))
        self.assertIn("ocean.northbound must have 1 lane spots, but the log has 2", cdc.check(run, log)[0])

    def test_drill_b(self):
        lanes = ("broadway_1", "4th_st_1", "4th_st_2", "wilshire_blvd_1", "wilshire_blvd_2")
        run, log = self.make(drill="downtown.loop.b", kind_word="좌회전", lanes=lanes)
        problems, _, info = cdc.check(run, log, drill="downtown.loop.b")
        self.assertEqual(problems, [])
        self.assertEqual(info["plan"], {"drill": "downtown.loop.b", "scenes": 12, "spots": 5, "turns": ["좌회전"] * 4})
        self.assertEqual(cdc.main([run, "--drill", "downtown.loop.b"]), 0)
        # 다른 과제를 달렸다
        self.assertEqual(cdc.main([run, "--drill", "downtown.loop.a"]), 1)
        self.assertTrue(any("not downtown.loop.a" in p for p in cdc.check(run, log, drill="downtown.loop.a")[0]))
        # 계획보다 복귀 자리·장면이 적다 (최솟값은 넘어도)
        run, log = self.make(drill="downtown.loop.b", lanes=lanes[:4], plan=(12, 5))
        self.assertEqual(cdc.check(run, log)[0], ["the plan says 5 lane spots, but the log has 4", "downtown.loop.b must have 5 lane spots, but the log has 4"])
        # 게임이 자리를 못 만들어 계획 줄도 함께 줄었다 — 최솟값 3 은 넘지만 과제의 기대값(5)에 못 미친다 (CONSULT-054 5-1)
        memo = P + "[캡처] 주행 계획 메모: 복귀 자리 05 (e404024408_0_0): 놓인 곳이 그 엣지의 띠가 아니다 (?)"
        for count in (3, 4):
            run, log = self.make(drill="downtown.loop.b", lanes=lanes[:count], extra_lines=[memo])
            problems, notes, _ = cdc.check(run, log)
            self.assertEqual(problems, ["downtown.loop.b must have 5 lane spots, but the log has %d" % count])
            self.assertTrue(any("plan memo: 복귀 자리 05" in n for n in notes), notes)
        # 기대값이 없는 과제는 알림으로 남긴다
        run, log = self.make(drill="downtown.loop.x")
        problems, notes, _ = cdc.check(run, log)
        self.assertEqual(problems, [])
        self.assertTrue(any("no expected lane-spot count" in n for n in notes), notes)
        run, log = self.make(plan=(15, 3))
        self.assertTrue(any("the plan says 15 scenes" in p for p in cdc.check(run, log)[0]))
        # 계획 줄이 없는 로그: 과제를 묻지 않으면 예전처럼, 물으면 확인할 수 없다고 한다
        run, log = self.make(drill=None)
        self.assertEqual(cdc.check(run, log)[0], [])
        self.assertTrue(any("cannot be confirmed" in p for p in cdc.check(run, log, drill="downtown.loop.a")[0]))

    def test_windows_log_encodings(self):
        for encoding in ("utf-8-sig", "utf-16"):
            run, log = self.make(encoding=encoding)
            self.assertEqual(cdc.check(run, log)[0], [], encoding)

    def test_log_elsewhere(self):
        run, log = self.make()
        other = log + ".moved"
        os.replace(log, other)
        self.assertEqual(cdc.check(run, other)[0], [])
        self.assertEqual(cdc.main([run, "--log", other]), 0)
        self.assertEqual(cdc.main([run]), 1)   # 기본 자리에 로그가 없다

    def test_missing_scene_png(self):
        run, log = self.make(skip_file="cesium_drive_08_turn3_inside.png")
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("cesium_drive_08_turn3_inside.png", problems[0])
        self.assertEqual(cdc.main([run]), 1)

    def test_missing_lane_png(self):
        run, log = self.make(skip_file="cesium_drive_lane_02_wilshire_blvd_2_top.png")
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("cesium_drive_lane_02_wilshire_blvd_2_top.png (lane spot 02)", problems[0])

    def test_too_few_scenes_and_turns(self):
        run, log = self.make(turns=3)
        problems, _, _ = cdc.check(run, log)
        self.assertTrue(any("only 9 drive scenes" in p for p in problems), problems)
        self.assertTrue(any("'회전 4'" in p for p in problems), problems)
        self.assertEqual(cdc.check(run, log, min_scenes=9, turns=3)[0], [])

    def test_too_few_lane_spots(self):
        run, log = self.make(lanes=LANES[:2])
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 2)
        self.assertIn("downtown.loop.a must have 3 lane spots", problems[0])
        self.assertIn("only 2 lane-spot lines", problems[1])

    def test_stat_line_without_samples(self):
        run, log = self.make(stats={"전체": 40, "직선": 40, "회전 1": 0, "회전 2": 4, "회전 3": 4, "회전 4": 4})
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("'회전 1' has no samples", problems[0])

    def test_no_meaning_line(self):
        run, log = self.make(meaning=False)
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("주행 프레임 시간의 뜻", problems[0])

    def test_csv_missing_or_mismatch(self):
        run, log = self.make(csv=False)
        self.assertTrue(any("missing or empty: drive-frames.csv" in p for p in cdc.check(run, log)[0]))
        run, log = self.make(stats={"전체": 39, "직선": 23, "회전 1": 4, "회전 2": 4, "회전 3": 4, "회전 4": 4})
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("40 rows not excluded, but the log line for '전체' says 39", problems[0])
        run, log = self.make()
        with open(os.path.join(run, cdc.CSV_NAME), "a", encoding="utf-8") as f:
            f.write("1,2,3\n")
        self.assertTrue(any("has 3 columns" in p for p in cdc.check(run, log)[0]))
        with open(os.path.join(run, cdc.CSV_NAME), "w", encoding="utf-8") as f:
            f.write("frame,ms\n0,1\n")
        self.assertTrue(any("header is not the expected one" in p for p in cdc.check(run, log)[0]))

    def test_driver_did_not_finish(self):
        error = "LogAutomationController: Error: 주행 캡처: 운전자가 완주하지 못했습니다 — 상한 시간(예상 155초 × 1.6 = 248초)을 넘었습니다 — 엣지 e42562001_0_0 진행거리 80.0 m, 운전자 경로 900 / 1500 m"
        stats = {"전체": 40, "직선": 24, "회전 1": 4, "회전 2": 4, "회전 3": 4, "회전 4": 4}
        run, log = self.make(result=result_line(completed=0), extra_lines=[error])
        problems, _, info = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("did not finish the loop", problems[0])
        self.assertFalse(info["result"]["completed"])
        self.assertEqual(cdc.main([run]), 1)
        # 오류 줄이 없어도 결과 줄의 "완주 0" 으로 잡힌다
        run, log = self.make(result=result_line(completed=0), stats=stats)
        self.assertTrue(any("완주 0" in p for p in cdc.check(run, log)[0]))
        # 결과 줄이 아예 없다
        run, log = self.make(result=None)
        self.assertTrue(any("no '주행 결과' line" in p for p in cdc.check(run, log)[0]))

    def test_partial_stats_are_marked(self):
        run, log = self.make(extra_lines=[stat_line("회전 4", 4, " | 완주하지 못한 주행의 값")])
        _, _, info = cdc.check(run, log)
        self.assertTrue(info["stats"]["회전 4"]["partial"])
        self.assertFalse(info["stats"]["회전 3"]["partial"])

    def test_stopped_early(self):
        error = "LogAutomationController: Error: 주행 캡처를 멈춥니다: 타일셋 로드 시작 횟수가 캡처 도중 바뀌었습니다 (1 → 2회)."
        run, log = self.make(saved=False, end=(2, 1), extra_lines=[error])
        problems, _, _ = cdc.check(run, log)
        self.assertTrue(any("stopped early" in p for p in problems), problems)
        self.assertTrue(any("tileset load starts changed during the capture: 1 -> 2" in p for p in problems), problems)
        run, log = self.make(extra_lines=["LogAutomationController: Error: 자리 캡처를 멈춥니다: 타일 로드가 실패했습니다."])
        self.assertTrue(any("lane-spot scenes stopped early" in p for p in cdc.check(run, log)[0]))

    def test_tileset_reload_and_missing_end(self):
        run, log = self.make(end=(3, 1))
        problems, _, _ = cdc.check(run, log)
        self.assertEqual(len(problems), 1)
        self.assertIn("1 -> 3", problems[0])
        run, log = self.make(end=None)
        self.assertTrue(any("no '주행 캡처 끝" in p for p in cdc.check(run, log)[0]))
        run, log = self.make(saved=False)
        self.assertTrue(any("저장 확인" in p for p in cdc.check(run, log)[0]))

    def test_notes_are_not_failures(self):
        run, log = self.make(result=result_line(arrived=0, incomplete_frames=1200), scene_tile="타일 87% — 다 들어오지 않음")
        problems, notes, _ = cdc.check(run, log)
        self.assertEqual(problems, [])
        self.assertTrue(any("did not judge an arrival" in n for n in notes), notes)
        self.assertTrue(any("1200 of 9340 frames" in n for n in notes), notes)
        self.assertEqual(sum("was shot with tiles still loading" in n for n in notes), 12)
        self.assertEqual(cdc.main([run]), 0)

    def test_not_run(self):
        # -WDCaptureDrive 없이 돈 로그 (시험이 아무것도 하지 않았다)
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        log = os.path.join(tmp.name, "capture.log")
        with open(log, "w", encoding="utf-8") as f:
            f.write(P + "[캡처] 주행 캡처는 -WDCaptureDrive 를 줬을 때만 달립니다 (Scripts/mac-capture.sh cesium-drive).\n")
        problems, _, _ = cdc.check(tmp.name, log)
        self.assertTrue(any("no drive scene lines" in p for p in problems), problems)
        self.assertEqual(cdc.main([tmp.name]), 1)
        self.assertEqual(cdc.main([os.path.join(tmp.name, "nowhere")]), 1)


if __name__ == "__main__":
    unittest.main()
