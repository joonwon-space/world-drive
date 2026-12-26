#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""자동화 테스트 로그 판정 (WD-004, CR-05). Mac 과 Windows 가 같은 기준으로 성공·실패를 정한다.

  python3 check_automation_log.py <automation.log> [--filter WorldDrive] [--engine-exit N] [--allow-skips] [--packaged-headless]
                                  [--expected Scripts/Dev/expected-tests.txt] [--write-expected]

성공(종료 코드 0)의 조건 — 하나라도 어긋나면 1:
  - 로그에 "TEST COMPLETE. EXIT CODE: 0" 이 있다 (중간에 죽거나 끊긴 실행은 실패)
  - 엔진 종료 코드가 0 이다 (--engine-exit 를 준 경우)
  - 발견한 테스트 수 > 0 이고 완료한 수와 같다 (빈 선택·중단은 실패)
  - 실패한 테스트가 없다
  - 지도 서비스 접근 위반 표식이 없다
  - 로그가 한 번의 실행이다 (발견 표식·완료 표식이 하나씩), 로그에 적힌 필터가 --filter 와 같다
  - 시작만 하고 끝나지 않은 테스트가 없다
  - 필터가 기본 전체("WorldDrive")면 완료한 테스트 이름이 기대 목록과 정확히 같다 (빠지거나 새로 생긴 이름은 실패)
  - 본문을 건너뛴 시험이 허용 목록(렌더링이 필요한 WorldDrive.Capture.*) 밖에 없다. --allow-skips 를 주면 Cesium 없이
    빌드했을 때 건너뛰는 시험(CESIUM_SKIPPED)까지 허용한다 (첫 Windows 실행용 — 이름만 Success 이고 기능을 확인한 것이 아니다).
    --packaged-headless(화면 없는 패키지 게임. mac-package-check.sh 와 win-package-test.bat 만 준다)를 주면 PACKAGED_HEADLESS_SKIPPED 의
    이름이 정해진 까닭으로 건너뛴 것만 더 허용하고, 그 이름을 따로 한 줄로 적는다. 에디터 실행에서는 같은 건너뜀이 실패다.
실패하면 로그의 오류 줄과 마지막 부분을 함께 출력한다 (이 출력만으로 원인을 볼 수 있게. 키·토큰처럼 보이는 값은 가린다).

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
# 기본 실행(렌더링 없음)에서 항상 본문을 건너뛰는 시험. 그 밖의 건너뜀은 --allow-skips 없이는 실패다.
ALWAYS_SKIPPED_PREFIXES = ("WorldDrive.Capture.",)
# Cesium 플러그인 없이 빌드하면 본문을 건너뛰는 시험. --allow-skips 는 이 이름들만 허용한다.
CESIUM_SKIPPED = (
    "WorldDrive.Functional.Road.OffRoadRecovery",
    "WorldDrive.Functional.Road.OceanAveSurfaceAndDrive",
    "WorldDrive.Functional.Route.RealRoadRoute",
    "WorldDrive.World.Cesium.GeoreferenceOrigin",
    "WorldDrive.World.Cesium.SurfaceTransform",
)
# 화면 없는 패키지 게임에서만 타일이 필요한 본문을 건너뛰는 시험 (WD-069): 쿠킹된 실행은 화면 없이 메시의 렌더 자원을 만들지 못한다(엔진의 checkf).
# 정확한 이름만, 그리고 까닭이 모두 아래 고정 문구일 때만 (WorldDriveTileDetail.cpp 의 TilesSkippedForTest 와 같아야 한다). 같은 본문은 Mac·Windows 의 에디터 실행이 확인한다.
PACKAGED_HEADLESS_SKIPPED = (
    "WorldDrive.Functional.MapSpots.DetailDryRun",
    "WorldDrive.World.Cesium.TileDetailKeepsTileset",
)
PACKAGED_HEADLESS_REASON = "화면 없는 패키지 실행이라 타일을 만들 수 없어 건너뜁니다"
# 거리 견본(WD-076)도 메시를 실행 중에 만들므로 같은 까닭으로 짓지 못한다. 패키지에서는 화면을 켠 캡처가 확인한다 (mac-package-check.sh 의 6단계).
PACKAGED_HEADLESS_STREET = ("WorldDrive.Street.OfflineWorld", "WorldDrive.Street.StartAndMap")
PACKAGED_HEADLESS_STREET_REASON = "화면 없는 패키지 실행이라 거리 견본을 만들 수 없어 건너뜁니다"
# 구역 도시(WD-078)도 같다. 되돌아가는 시험(FailureReopensTrack)은 메시를 만들기 전에 실패하므로 그대로 돈다.
PACKAGED_HEADLESS_CITY = ("WorldDrive.City.OfflineWorld",)
PACKAGED_HEADLESS_CITY_REASON = "화면 없는 패키지 실행이라 구역 도시를 만들 수 없어 건너뜁니다"
PACKAGED_HEADLESS_REASONS = dict([(name, PACKAGED_HEADLESS_REASON) for name in PACKAGED_HEADLESS_SKIPPED] + [(name, PACKAGED_HEADLESS_STREET_REASON) for name in PACKAGED_HEADLESS_STREET] + [(name, PACKAGED_HEADLESS_CITY_REASON) for name in PACKAGED_HEADLESS_CITY])
# 키·토큰 이름이 보이면 그 뒤는 줄 끝까지 가린다 (Authorization: Bearer xxx, "token": "xxx", key=xxx 모두).
RE_SECRET = re.compile(r"(?i)(authorization|bearer|token|secret|password|passwd|api[_\-]?key|apikey|access[_\-]?key|\bkey\b)(.*)$")
RE_LONG_BLOB = re.compile(r"[A-Za-z0-9_\-\.+/=]{32,}")


def redact(line):
    """로그에서 온 글자를 보고에 옮길 때: 키·토큰 이름 뒤와 긴 영숫자 덩어리를 가린다. 넓게 가린다(놓치는 것보다 낫다)."""
    line = RE_SECRET.sub(lambda m: m.group(1) + " <redacted>", line)
    return RE_LONG_BLOB.sub("<redacted>", line)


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
    ap.add_argument("--allow-skips", action="store_true", help="Cesium 없이 빌드하면 건너뛰는 시험(CESIUM_SKIPPED)도 허용한다 (목록은 출력)")
    ap.add_argument("--packaged-headless", action="store_true", help="화면 없는 패키지 게임의 로그: PACKAGED_HEADLESS_SKIPPED 의 이름이 정해진 까닭으로 건너뛴 것을 허용한다 (목록은 출력)")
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
    found_count = 0
    log_filter = None
    complete_count = 0
    results = {}      # path -> result
    duplicates = []
    started = []
    skipped = {}      # path -> 경고 문구 (마지막 것)
    reasons = {}      # path -> 경고 문구 전부
    current = None
    last_done = None
    complete_code = None
    for line in lines:
        m = RE_FOUND.search(line)
        if m:
            found = int(m.group(1))
            log_filter = m.group(2)
            found_count += 1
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
            complete_count += 1
            continue
        if "Warning" in line and any(w in line for w in SKIP_WORDS):
            # 자동화 컨트롤러는 시험의 경고를 "Test Completed" 줄 바로 뒤에 찍는다
            path = current or last_done or "(시험 밖)"
            skipped[path] = line.split("Warning:", 1)[-1].strip()[:160]
            reasons.setdefault(path, []).append(skipped[path])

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
    if found_count > 1 or complete_count > 1:
        problems.append("로그에 실행이 여러 번 섞여 있습니다 (발견 표식 %d개, 완료 표식 %d개)" % (found_count, complete_count))
    if log_filter is not None and log_filter != args.filter:
        problems.append("로그의 필터 '%s' 가 --filter '%s' 와 다릅니다" % (log_filter, args.filter))
    unfinished = sorted(set(started) - set(results))
    if unfinished:
        problems.append("시작만 하고 끝나지 않은 테스트: %s" % ", ".join(unfinished))
    allowed_names = CESIUM_SKIPPED if args.allow_skips else ()
    packaged_skips = sorted(p for p in skipped if args.packaged_headless and p in PACKAGED_HEADLESS_REASONS
                            and all(PACKAGED_HEADLESS_REASONS[p] in reason for reason in reasons[p]))
    unexpected_skips = sorted(p for p in skipped if not p.startswith(ALWAYS_SKIPPED_PREFIXES) and p not in allowed_names and p not in packaged_skips)
    if unexpected_skips:
        problems.append("허용 목록 밖에서 본문을 건너뜀 %d개 (기능을 확인하지 못함%s): %s" % (
            len(unexpected_skips), "" if args.allow_skips else ". Cesium 없는 실행이면 --allow-skips", ", ".join(unexpected_skips)))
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
                tmp_path = args.expected + ".tmp"
                with io.open(tmp_path, "w", encoding="utf-8", newline="\n") as f:
                    f.write(u"# 기본 전체 실행(필터 WorldDrive)에서 완료돼야 하는 자동화 테스트 이름. 한 줄에 하나.\n")
                    f.write(u"# 테스트를 추가·삭제·개명하면 이 파일을 함께 고친다 (다시 쓰기: check_automation_log.py <로그> --write-expected).\n")
                    f.write(u"# Mac 과 Windows 가 같은 목록을 쓴다. 개수는 이 파일의 줄 수이고, 문서에는 PROJECT_STATUS.md 에만 적는다.\n")
                    for name in sorted(results):
                        f.write(name + u"\n")
                os.replace(tmp_path, args.expected)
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
        out("  건너뜀: %s — %s" % (path, redact(skipped[path])))
    if packaged_skips:
        out("패키지에서만 건너뜀: %s (메시를 실행 중에 만드는 본문. 에디터 실행이 확인한다)" % ", ".join(packaged_skips))
    if problems:
        for p in problems:
            out("FAIL: %s" % p)
        # 이 출력만으로 원인을 볼 수 있게: 오류 줄과 로그의 마지막 부분
        errors = [l for l in lines if "Error:" in l or "Fatal error" in l or "Assertion failed" in l or "Unhandled Exception" in l]
        if errors:
            out("-- 로그의 오류 줄 (최대 60줄)")
            for l in errors[:60]:
                out("  " + redact(l.strip())[:400])
        out("-- 로그의 마지막 25줄")
        for l in lines[-25:]:
            out("  " + redact(l.strip())[:400])
        out("RESULT: FAIL")
        return 1
    out("RESULT: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
