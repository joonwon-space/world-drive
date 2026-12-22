#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""docs/FIRST_DRIVE.md 의 값 대응표가 실제 차량 설정과 맞는지 본다 (WD-018).

  python3 Scripts/Dev/check_first_drive_doc.py

- 표에 `이름` (기본값) 꼴로 적힌 항목이 모두 UWorldDriveVehicleTuning 의 float 설정 항목이어야 한다.
- 괄호 안의 기본값이 코드 기본값(FWorldDriveVehicleTuningValues, 변속 임계값은 FShiftSchedulerConfig)과 같아야 한다.
어긋나면 1 로 끝난다. 표준 라이브러리만 쓴다.
"""
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def main():
    tuning = read("Source/WorldDriveVehicle/Public/WorldDriveVehicleTuning.h")
    shift = read("Source/WorldDriveVehicle/Public/ShiftScheduler.h")
    doc = read("docs/FIRST_DRIVE.md")
    config_keys = set(re.findall(r"UPROPERTY\(Config\) float (\w+);", tuning))
    defaults = {}
    for text in (shift, tuning):  # 값 구조체의 기본값이 변속 설정의 기본값보다 우선
        for name, value in re.findall(r"^\s*float (\w+) = ([0-9.]+)f;", text, re.M):
            defaults[name] = float(value)
    table = doc.split("## 4.", 1)[1] if "## 4." in doc else ""
    pairs = re.findall(r"`(\w+)` \(([0-9.]+)", table)
    names = set(re.findall(r"`([A-Z]\w+)`", table))
    errors = []
    if not pairs:
        errors.append("대응표에서 `이름` (기본값) 항목을 찾지 못했습니다")
    for name in sorted(names):
        if name not in config_keys:
            errors.append("표의 %s 는 차량 설정 항목이 아닙니다" % name)
    for name, value in pairs:
        if name in defaults and abs(defaults[name] - float(value)) > 1e-6:
            errors.append("표의 %s 기본값 %s 가 코드(%g)와 다릅니다" % (name, value, defaults[name]))
        elif name in config_keys and name not in defaults:
            errors.append("%s 의 코드 기본값을 읽지 못했습니다" % name)
    for e in errors:
        print("FAIL: " + e)
    print("대응표 항목 %d개, 기본값 대조 %d개" % (len(names), len(pairs)))
    print("RESULT: " + ("FAIL" if errors else "PASS"))
    return 1 if errors else 0


if __name__ == "__main__":
    sys.exit(main())
