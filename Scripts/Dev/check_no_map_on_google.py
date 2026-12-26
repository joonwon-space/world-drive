#!/usr/bin/env python3
"""Google 타일 실행의 로그에 미니맵·전체 지도의 자료가 만들어진 흔적이 있으면 실패 (WD-077, D-27 — 약관 3.2.3(e)).

    python3 -I check_no_map_on_google.py <로그>

게임은 지도 자료를 만들 때 "지도: 도로 정점 …" 한 줄을 남긴다 (Source/WorldDrive/Private/DriveMapSource.cpp). Google 타일을 쓰는 실행에는 그 줄이 없어야 한다.
자동화 시험은 월드 소스 판정만 바꿔 보므로 실제 Google 실행에서 지도가 없는지는 여기서만 확인된다. 새 지도 요청은 하지 않는다 — 이미 끝난 실행의 로그만 읽는다.
쓰는 곳: mac-capture.sh 의 cesium*, check_spot_capture.py·check_drive_capture.py(Windows 의 win-capture-detail.bat 포함), summarize_map_check.py(win-map-check.bat).
오프라인 실행의 로그에는 그 줄이 있어도 된다. 월드 소스 줄이 없는 로그는 판정하지 못했다고 실패로 끝난다 (모듈로 쓰는 쪽은 그 경우를 스스로 판정한다).
"""
import re
import sys

MARK = "지도: 도로 정점"
SOURCE_RE = re.compile(r"월드 소스[ =](\w+)")
GOOGLE = ("CesiumIonGoogleTiles", "GoogleTilesDirect")


def read_log(path):
    with open(path, "rb") as f:
        data = f.read()
    if data[:2] in (b"\xff\xfe", b"\xfe\xff") or b"\x00" in data[:200]:
        return data.decode("utf-16", errors="replace")
    return data.decode("utf-8-sig", errors="replace")


def google_run(text):
    """True: Google 타일로 열렸다. False: 다른 소스뿐이다. None: 소스 줄이 없다."""
    sources = SOURCE_RE.findall(text)
    return any(s in GOOGLE for s in sources) if sources else None


def problems(text):
    """Google 타일 실행인데 지도 자료가 있으면 문제 한 줄. 로그 줄은 옮겨 적지 않는다(키가 섞일 수 있다)."""
    count = sum(1 for line in text.splitlines() if MARK in line and "LogAutomationController" not in line)
    if count and google_run(text):
        return ["the minimap / full map was built in a run that uses Google tiles (%d '%s' log lines) - not allowed (D-27, WD-077)" % (count, MARK)]
    return []


def main(argv):
    if len(argv) != 1:
        print("usage: check_no_map_on_google.py <log>")
        return 2
    try:
        text = read_log(argv[0])
    except OSError as e:
        print("FAILED: cannot read the log (%s)" % e.strerror)
        return 1
    found = problems(text)
    if google_run(text) is None:
        found.append("no world source line in the log")
    print("FAILED: " + "; ".join(found) if found else "OK: no minimap / full map data in a Google tiles run" if google_run(text) else "OK: this run did not use Google tiles")
    return 1 if found else 0


if __name__ == "__main__":
    try:
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    except (AttributeError, ValueError):
        pass
    sys.exit(main(sys.argv[1:]))
