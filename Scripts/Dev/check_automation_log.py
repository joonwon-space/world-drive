#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""자동화 테스트 로그 판정 (WD-004, CR-05). Mac 과 Windows 가 같은 기준으로 성공·실패를 정한다.

  python3 check_automation_log.py <automation.log> [--filter WorldDrive] [--engine-exit N]
                                  [--expected Scripts/Dev/expected-tests.txt] [--write-expected]

성공(종료 코드 0)의 조건 — 하나라도 어긋나면 1:
  - 로그에 "TEST COMPLETE. EXIT CODE: 0" 이 있다 (중간에 죽거나 끊긴 실행은 실패)
  - 엔진 종료 코드가 0 이다 (--engine-exit 를 준 경우)
  - 발견한 테스트 수 > 0 이고 완료한 수와 같다 (빈 선택·중단은 실패)
  - 실패한 테스트가 없다
  - 지도 서비스 접근 위반 표식이 없다
  - 필터가 기본 전체("WorldDrive")면 완료한 테스트 이름이 기대 목록과 정확히 같다 (빠지거나 새로 생긴 이름은 실패)
"건너뜀" 은 실패가 아니지만 따로 센다: 본문을 건너뛰고 경고만 남긴 시험(렌더링 없음, Cesium 미설치 등)은
이름은 Success 여도 그 기능을 확인한 것이 아니다.

표준 라이브러리만 쓴다 (엔진에 들어 있는 Python 으로 실행: Engine/Binaries/ThirdParty/Python3).
출력은 ASCII 가 아닌 글자를 포함하므로 Windows 콘솔에서 깨질 수 있다 — 판정은 종료 코드로 한다.
"""
import argparse
import io
import os
import re
import sys

FULL_FILTER = "WorldDrive"
VIOLATION = "WD_MAP_SERVICE_ACCESS_VIOLATION"
RE_FOUND = re.compile(r"Found (\d+) automation tests based on '([^']*)'")
RE_DONE = re.compile(r"Test Completed\. Result=\{(\w+)\} Name=\{[^}]*\} Path=\{([^}]+)\}")
RE_COMPLETE = re.compile(r"TEST COMPLETE\. EXIT CODE: (-?\d+)")
RE_STARTED = re.compile(r"Test Started\. Name=\{[^}]*\} Path=\{([^}]+)\}")
# 본문을 건너뛴 시험이 남기는 경고 (테스트 코드의 문구와 맞춘다)
SKIP_WORDS = ("건너뜁니다", "건너뜀")


def read_log(path):
    """Mac 은 UTF-8. Windows 에서 리디렉션한 로그가 UTF-16 일 수도 있어 BOM 을 본다."""
    with open(path, "rb") as f:
        raw = f.read()
    if raw.startswith(b"\xff\xfe") or raw.startswith(b"\xfe\xff"):
        return raw.decode("utf-16", errors="replace")
    if raw.startswith(b"\xef\xbb\xbf"):
        raw = raw[3:]
    return raw.decode("utf-8", errors="replace")


def read_expected(path):
    names = []
    with io.open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if line and not line.startswith("#"):
                names.append(line)
    return names


def out(text):
    """콘솔 인코딩이 받지 못하는 글자가 있어도 죽지 않는다."""
    try:
        print(text)
    except UnicodeEncodeError:
        enc = sys.stdout.encoding or "ascii"
        print(text.encode(enc, errors="replace").decode(enc, errors="replace"))


def main():
    ap = argparse.ArgumentParser(add_help=True)
    ap.add_argument("log")
    ap.add_argument("--filter", default=FULL_FILTER)
    ap.add_argument("--engine-exit", type=int, default=None)
    ap.add_argument("--expected", default=os.path.join(os.path.dirname(os.path.abspath(__file__)), "expected-tests.txt"))
    ap.add_argument("--write-expected", action="store_true", help="이 로그의 테스트 이름으로 기대 목록을 다시 쓴다 (전체 실행이 성공했을 때만)")
    args = ap.parse_args()

    problems = []
    if not os.path.isfile(args.log):
        out("FAIL: log not found / 로그가 없습니다: %s" % args.log)
        return 1
    text = read_log(args.log)
    lines = text.splitlines()

    found = None
    results = {}      # path -> result
    duplicates = []
    started = []
    skipped = {}      # path -> 경고 문구
    current = None
    last_done = None
    complete_code = None
    for line in lines:
        m = RE_FOUND.search(line)
        if m:
            found = int(m.group(1))
            continue
        m = RE_STARTED.search(line)
        if m:
            current = m.group(1)
            started.append(current)
            continue
        m = RE_DONE.search(line)
        if m:
            if m.group(2) in results:
                duplicates.append(m.group(2))
            results[m.group(2)] = m.group(1)
            current = None
            last_done = m.group(2)
            continue
        m = RE_COMPLETE.search(line)
        if m:
            complete_code = int(m.group(1))
            continue
        if "Warning" in line and any(w in line for w in SKIP_WORDS):
            # 자동화 컨트롤러는 시험의 경고를 "Test Completed" 줄 바로 뒤에 찍는다
            skipped[current or last_done or "(시험 밖)"] = line.split("Warning:", 1)[-1].strip()[:160]

    failed = sorted(p for p, r in results.items() if r != "Success")
    success = sum(1 for r in results.values() if r == "Success")
    violations = sum(1 for line in lines if VIOLATION in line)

    if complete_code is None:
        problems.append("완료 표식(TEST COMPLETE)이 없습니다 — 실행이 중간에 끝났습니다")
    elif complete_code != 0:
        problems.append("자동화 종료 코드 %d" % complete_code)
    if args.engine_exit is not None and args.engine_exit != 0:
        problems.append("엔진 종료 코드 %d" % args.engine_exit)
    if found is None:
        problems.append("발견한 테스트 수를 로그에서 찾지 못했습니다")
    elif found == 0:
        problems.append("필터 '%s' 에 맞는 테스트가 없습니다 (빈 선택)" % args.filter)
    elif found != len(results):
        problems.append("발견 %d개 중 %d개만 완료했습니다" % (found, len(results)))
    if not results:
        problems.append("완료한 테스트가 없습니다")
    if failed:
        problems.append("실패 %d개: %s" % (len(failed), ", ".join(failed)))
    if duplicates:
        problems.append("같은 테스트가 두 번 완료됨: %s" % ", ".join(sorted(set(duplicates))))
    if violations:
        problems.append("지도 서비스 접근 위반 %d건" % violations)

    compared = "대조 안 함 (부분 실행)"
    if args.filter == FULL_FILTER:
        if args.write_expected:
            if problems:
                out("FAIL: 실패한 실행으로는 기대 목록을 쓰지 않습니다")
            else:
                with io.open(args.expected, "w", encoding="utf-8", newline="\n") as f:
                    f.write(u"# 기본 전체 실행(필터 WorldDrive)에서 완료돼야 하는 자동화 테스트 이름. 한 줄에 하나.\n")
                    f.write(u"# 테스트를 추가·삭제·개명하면 이 파일을 함께 고친다 (다시 쓰기: check_automation_log.py <로그> --write-expected).\n")
                    f.write(u"# Mac 과 Windows 가 같은 목록을 쓴다. 개수는 이 파일의 줄 수이고, 문서에는 PROJECT_STATUS.md 에만 적는다.\n")
                    for name in sorted(results):
                        f.write(name + u"\n")
                out("기대 목록을 다시 썼습니다: %s (%d개)" % (args.expected, len(results)))
        if not os.path.isfile(args.expected):
            problems.append("기대 목록이 없습니다: %s" % args.expected)
        else:
            expected = set(read_expected(args.expected))
            missing = sorted(expected - set(results))
            extra = sorted(set(results) - expected)
            if missing:
                problems.append("기대 목록에 있는데 실행되지 않음 %d개: %s" % (len(missing), ", ".join(missing)))
            if extra:
                problems.append("기대 목록에 없는 테스트 %d개 (expected-tests.txt 갱신 필요): %s" % (len(extra), ", ".join(extra)))
            compared = "기대 목록 %d개와 %s" % (len(expected), "일치" if not missing and not extra else "불일치")

    out("SUMMARY found=%s completed=%d success=%d failed=%d skipped=%d violations=%d" % (
        "?" if found is None else found, len(results), success, len(failed), len(skipped), violations))
    out("요약: 발견 %s / 완료 %d / 성공 %d / 실패 %d / 본문 건너뜀 %d / %s" % (
        "?" if found is None else found, len(results), success, len(failed), len(skipped), compared))
    for path in sorted(skipped):
        out("  건너뜀: %s — %s" % (path, skipped[path]))
    if problems:
        for p in problems:
            out("FAIL: %s" % p)
        out("RESULT: FAIL")
        return 1
    out("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
