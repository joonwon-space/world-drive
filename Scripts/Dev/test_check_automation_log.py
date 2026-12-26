#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""check_automation_log.py 의 건너뜀 판정 시험 (WD-069). 실행: python3 Scripts/Dev/test_check_automation_log.py"""
import contextlib
import io
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import check_automation_log as cal  # noqa: E402

DRY, KEEPS = cal.PACKAGED_HEADLESS_SKIPPED
MARK = cal.PACKAGED_HEADLESS_REASON + ": 그린 타일 수의 확인"
OTHER = "렌더링이 없는 실행이라 스크린샷을 건너뜁니다 (Scripts/mac-capture.sh 사용)."


class SkipTests(unittest.TestCase):
    def judge(self, skips, *args):
        """skips = [(시험 이름, [경고 문구])] → (종료 코드, 출력). 건너뛰지 않는 시험 하나를 더한다."""
        rows = list(skips) + [("WorldDrive.Core.Plain", [])]
        lines = ["LogAutomationCommandLine: Display: Found %d automation tests based on 'WorldDrive'" % len(rows)]
        for path, warnings in rows:
            name = path.rsplit(".", 1)[-1]
            lines.append("LogAutomationController: Display: Test Started. Name={%s} Path={%s}" % (name, path))
            lines.append("LogAutomationController: Display: Test Completed. Result={Success} Name={%s} Path={%s}" % (name, path))
            lines += ["LogAutomationController: Warning: %s [log]" % w for w in warnings]
        lines.append("LogAutomationCommandLine: Display: **** TEST COMPLETE. EXIT CODE: 0 ****")
        with tempfile.TemporaryDirectory() as folder:
            log, expected = os.path.join(folder, "a.log"), os.path.join(folder, "expected.txt")
            for path, content in ((log, lines), (expected, [r[0] for r in rows])):
                with io.open(path, "w", encoding="utf-8") as f:
                    f.write("\n".join(content) + "\n")
            argv, sys.argv = sys.argv, ["check_automation_log.py", log, "--engine-exit", "0", "--expected", expected] + list(args)
            text = io.StringIO()
            try:
                with contextlib.redirect_stdout(text):
                    code = cal.main()
            finally:
                sys.argv = argv
        return code, text.getvalue()

    def test_names(self):
        """허용은 타일의 두 이름, 거리 견본의 두 이름, 구역 도시의 한 이름뿐이다."""
        self.assertEqual(sorted(cal.PACKAGED_HEADLESS_REASONS), sorted(cal.PACKAGED_HEADLESS_SKIPPED + ("WorldDrive.Street.OfflineWorld", "WorldDrive.Street.StartAndMap", "WorldDrive.City.OfflineWorld")))
        self.assertEqual(cal.PACKAGED_HEADLESS_SKIPPED, ("WorldDrive.Functional.MapSpots.DetailDryRun", "WorldDrive.World.Cesium.TileDetailKeepsTileset"))

    def test_without_the_argument(self):
        for args in ((), ("--allow-skips",)):
            code, text = self.judge([(DRY, [MARK]), (KEEPS, [MARK])], *args)
            self.assertEqual(code, 1)
            self.assertIn("본문을 건너뜀 2개", text)
            self.assertNotIn("패키지에서만 건너뜀", text)

    def test_with_the_argument(self):
        code, text = self.judge([(DRY, [MARK]), (KEEPS, [MARK, MARK])], "--packaged-headless")
        self.assertEqual(code, 0, text)
        self.assertIn("패키지에서만 건너뜀: %s, %s (" % (DRY, KEEPS), text)
        code, text = self.judge([], "--packaged-headless")
        self.assertEqual(code, 0)
        self.assertNotIn("패키지에서만 건너뜀", text)

    def test_other_names(self):
        for path in (DRY + "2", KEEPS + ".More", "WorldDrive.Functional.MapSpots.DryRun", "WorldDrive.World.Cesium.VerticalDatumKeepsTileset"):
            code, text = self.judge([(DRY, [MARK]), (path, [MARK])], "--packaged-headless")
            self.assertEqual(code, 1, path)
            self.assertIn("본문을 건너뜀 1개", text)

    def test_other_reasons(self):
        """까닭이 다르거나, 다른 까닭이 하나라도 섞이면(순서와 무관하게) 실패."""
        for warnings in ([OTHER], [MARK, OTHER], [OTHER, MARK]):
            code, text = self.judge([(DRY, warnings)], "--packaged-headless")
            self.assertEqual(code, 1, warnings)
            self.assertNotIn("패키지에서만 건너뜀", text)

    def test_street(self):
        """거리 견본은 자기 문구로만, 패키지에서만 허용한다 (WD-076)."""
        mark = cal.PACKAGED_HEADLESS_STREET_REASON + ": 대조"
        self.assertEqual(cal.PACKAGED_HEADLESS_STREET, ("WorldDrive.Street.OfflineWorld", "WorldDrive.Street.StartAndMap"))
        for name in cal.PACKAGED_HEADLESS_STREET:
            self.assertEqual(self.judge([(name, [mark])], "--packaged-headless")[0], 0)
            self.assertEqual(self.judge([(name, [mark])])[0], 1)
            self.assertEqual(self.judge([(name, [MARK])], "--packaged-headless")[0], 1)
        self.assertEqual(self.judge([(DRY, [mark])], "--packaged-headless")[0], 1)
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        with io.open(os.path.join(root, "Source", "WorldDrive", "Private", "Tests", "StreetSampleTests.cpp"), encoding="utf-8") as f:
            self.assertEqual(f.read().count(cal.PACKAGED_HEADLESS_STREET_REASON), len(cal.PACKAGED_HEADLESS_STREET))

    def test_city(self):
        """구역 도시도 자기 문구로만, 패키지에서만 허용한다 (WD-078)."""
        mark = cal.PACKAGED_HEADLESS_CITY_REASON + ": 대조"
        self.assertEqual(cal.PACKAGED_HEADLESS_CITY, ("WorldDrive.City.OfflineWorld",))
        name = cal.PACKAGED_HEADLESS_CITY[0]
        self.assertEqual(self.judge([(name, [mark])], "--packaged-headless")[0], 0)
        self.assertEqual(self.judge([(name, [mark])])[0], 1)
        self.assertEqual(self.judge([(name, [cal.PACKAGED_HEADLESS_STREET_REASON])], "--packaged-headless")[0], 1)
        self.assertEqual(self.judge([("WorldDrive.City.FailureReopensTrack", [mark])], "--packaged-headless")[0], 1)
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        with io.open(os.path.join(root, "Source", "WorldDrive", "Private", "Tests", "CityDistrictTests.cpp"), encoding="utf-8") as f:
            self.assertEqual(f.read().count(cal.PACKAGED_HEADLESS_CITY_REASON), len(cal.PACKAGED_HEADLESS_CITY))

    def test_capture_as_before(self):
        for args in ((), ("--packaged-headless",)):
            code, text = self.judge([("WorldDrive.Capture.MapDetail", [OTHER])], *args)
            self.assertEqual(code, 0, text)
            self.assertNotIn("패키지에서만 건너뜀", text)

    def test_mark_matches_the_game(self):
        """고정 문구가 게임 코드의 문구와 같고, 인자를 주는 곳은 패키지 스크립트 둘뿐이다."""
        root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
        with io.open(os.path.join(root, "Source", "WorldDriveWorld", "Private", "WorldDriveTileDetail.cpp"), encoding="utf-8") as f:
            self.assertIn('TEXT("%s: %%s")' % cal.PACKAGED_HEADLESS_REASON, f.read())
        users = []
        for name in sorted(os.listdir(os.path.join(root, "Scripts"))):
            if name.endswith((".sh", ".bat")):
                with io.open(os.path.join(root, "Scripts", name), encoding="utf-8") as f:
                    users += [name] if "--packaged-headless" in f.read() else []
        self.assertEqual(users, ["mac-package-check.sh", "win-package-test.bat"])


if __name__ == "__main__":
    unittest.main()
