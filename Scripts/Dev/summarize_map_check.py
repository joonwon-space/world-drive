#!/usr/bin/env python3
"""실제 지도 한 번 실행(win-map-check.bat, WD-038)의 로그를 요약하고 판정한다.

    python summarize_map_check.py <로그> [--engine-exit N] [--timed-out]

출력은 숫자와 고정 문구만 쓴다 — 로그 줄을 그대로 옮기지 않는다(URL·토큰이 섞여 있을 수 있다, KI-40).
판정(종료 코드 0 = PASS):
  - 월드 소스가 CesiumIonGoogleTiles 로 시작했고 연습 코스로 대체되지 않았다
  - 타일셋 로드 시작(LogCesium "Loading tileset", " done" 제외)이 2회 이하 (정상은 1회)
  - 요청 폭주 차단기가 작동하지 않았다
  - 4xx·5xx 응답이 없다
  - 루트 타일셋이 도착했다 (시작 감시 줄 "루트 타일셋 도착")
  - 차단기의 두 신호(로그 줄, 타일셋 세대)가 모두 1 이상, 준비 실패 없음
  - 엔진 종료 코드가 0 또는 124(시간 제한으로 멈춤)
"""
import argparse
import re
import sys

RE_LOAD = re.compile(r"LogCesium: Loading tileset")
RE_STATUS = re.compile(r"[Ss]tatus code (\d{3})")
RE_HTTP_FAIL = re.compile(r"로드 실패 \(HTTP (\d+), (\w+)\)")
RE_SOURCE = re.compile(r"월드 소스=(\w+)")
RE_ROOT = re.compile(r"루트 타일셋 도착 \(감시 시간 ([0-9.]+)초")
RE_SIGNALS = re.compile(r"차단기 신호 확인: 로그 줄 (\d+), 타일셋 세대 (\d+)")
STORM = "지도 요청 폭주 차단:"
STORM_ARMED = "지도 요청 폭주 차단기: 켜짐"
STORM_BLIND = "신호를 하나도 받지 못했습니다"
PREPARE_FAILED = "지도 표시 준비 실패"
FALLBACK = "오프라인 테스트 트랙으로 다시 엽니다"
MAX_LOAD_STARTS = 2


def read_log(path):
    with open(path, "rb") as f:
        raw = f.read()
    if raw[:2] in (b"\xff\xfe", b"\xfe\xff"):
        return raw.decode("utf-16", errors="replace").splitlines()
    return raw.decode("utf-8", errors="replace").splitlines()


def summarize(lines):
    s = {"load_starts": 0, "statuses": {}, "failures": [], "sources": [], "root_seconds": None,
         "storm": False, "storm_armed": False, "storm_blind": False, "fallback": False,
         "signals": None, "prepare_failed": False}
    for line in lines:
        if "LogAutomationController:" in line:
            continue   # 자동화 컨트롤러가 시험 중의 로그를 한 번 더 찍는다 — 두 번 세지 않는다
        if RE_LOAD.search(line) and not line.rstrip().endswith(" done"):
            s["load_starts"] += 1
        for code in RE_STATUS.findall(line):
            s["statuses"][code] = s["statuses"].get(code, 0) + 1
        m = RE_HTTP_FAIL.search(line)
        if m:
            s["failures"].append((m.group(1), m.group(2)))
        m = RE_SOURCE.search(line)
        if m:
            s["sources"].append(m.group(1))
        m = RE_ROOT.search(line)
        if m and s["root_seconds"] is None:
            s["root_seconds"] = float(m.group(1))
        m = RE_SIGNALS.search(line)
        if m and s["signals"] is None:
            s["signals"] = (int(m.group(1)), int(m.group(2)))
        s["prepare_failed"] |= PREPARE_FAILED in line
        s["storm"] |= STORM in line
        s["storm_armed"] |= STORM_ARMED in line
        s["storm_blind"] |= STORM_BLIND in line
        s["fallback"] |= FALLBACK in line
    return s


def verdict(s, engine_exit=None):
    problems = []
    # 이 점검은 시간 제한에 닿아 끝나는 것이 정상이다(124). 그 밖의 0 이 아닌 코드는 크래시·비정상 종료로 본다.
    if engine_exit is not None and engine_exit not in (0, 124):
        problems.append("engine exit code %d (expected 0 or 124 = stopped by the time limit)" % engine_exit)
    if s["prepare_failed"]:
        problems.append("map preparation failed (pre-check or no request-storm signal)")
    if s["signals"] is None:
        problems.append("request storm breaker signal check not logged")
    elif s["signals"][1] == 0:
        problems.append("second signal (tileset generation) saw nothing")
    elif s["signals"][0] == 0:
        problems.append("log signal (LogCesium lines) saw nothing")
    if not s["sources"] or s["sources"][0] != "CesiumIonGoogleTiles":
        problems.append("first world source is not CesiumIonGoogleTiles")
    if s["fallback"] or len(s["sources"]) > 1:
        problems.append("fell back to the offline test track")
    if s["load_starts"] > MAX_LOAD_STARTS:
        problems.append("tileset load started %d times (normal: 1, limit %d)" % (s["load_starts"], MAX_LOAD_STARTS))
    if s["storm"]:
        problems.append("request storm breaker tripped")
    if not s["storm_armed"]:
        problems.append("request storm breaker was not armed (old package?)")
    if s["storm_blind"]:
        problems.append("request storm breaker saw no load signal")
    bad = sorted(c for c in s["statuses"] if c[0] in "45")
    if bad:
        problems.append("HTTP error responses: " + ", ".join(bad))
    if s["root_seconds"] is None:
        problems.append("root tileset arrival not logged")
    return problems


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("log")
    ap.add_argument("--engine-exit", type=int, default=None)
    ap.add_argument("--timed-out", action="store_true", help="the run was stopped by the time limit")
    a = ap.parse_args()
    s = summarize(read_log(a.log))
    print("world sources      : %s" % (" -> ".join(s["sources"]) or "(none)"))
    print("tileset load starts: %d" % s["load_starts"])
    print("HTTP status codes  : %s" % (", ".join("%s x%d" % (c, n) for c, n in sorted(s["statuses"].items())) or "(none logged)"))
    print("reported failures  : %s" % (", ".join("HTTP %s %s" % f for f in s["failures"]) or "(none)"))
    print("root tileset       : %s" % ("arrived after %.1f s" % s["root_seconds"] if s["root_seconds"] is not None else "not logged"))
    print("breaker signals    : %s" % ("log lines %d, tileset generations %d" % s["signals"] if s["signals"] else "not logged"))
    print("storm breaker      : %s" % ("TRIPPED" if s["storm"] else ("armed" if s["storm_armed"] else "not armed")))
    if a.engine_exit is not None:
        print("engine exit code   : %d%s" % (a.engine_exit, " (stopped by the time limit)" if a.timed_out else ""))
    problems = verdict(s, a.engine_exit)
    for p in problems:
        print("PROBLEM: " + p)
    print("RESULT: " + ("PASS" if not problems else "FAIL"))
    return 0 if not problems else 1


if __name__ == "__main__":
    sys.exit(main())
