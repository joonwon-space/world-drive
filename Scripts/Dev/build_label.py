#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""빌드 표시 파일(Content/WorldData/BuildInfo/build.txt)을 만들고·확인하고·지운다 (WD-025, CONSULT-027).

Mac·Windows 패키징 스크립트가 같은 도구를 쓴다 (Windows 는 엔진에 든 Python).
  build_label.py make   --git-root <저장소> --platform win64|mac --out <파일>   → 표시 한 줄을 출력
  build_label.py verify --file <파일> --label "<표시>"
  build_label.py remove --file <파일> --label "<표시>"
  build_label.py --self-test

표시 형식 (게임의 WorldDriveBuildInfo::ParseLabel 과 같다):
  <커밋 7~40자 소문자 16진 | unknown>[+local] <win64|mac> <YYYYMMDD-HHMMSS>
- 커밋을 알 수 없거나 **상태 조회가 실패하면** unknown (깨끗한 것처럼 적지 않는다).
- +local = Source, Config, WorldDrive.uproject, Content/WorldData/Roads 에 커밋되지 않은 변경. 맵과 그 밖의 Content 는 보지 않는다.
안전 규칙: 파일까지의 경로에 심볼릭 링크·정션이 있으면 거부한다. 이미 있는 파일은 덮어쓰지 않는다(다른 실행이나 사람이 둔 것일 수 있다).
지울 때는 내용이 이번 실행의 표시와 같을 때만 지운다. 종료 코드 0 = 성공.
"""
import argparse
import datetime
import os
import re
import stat
import subprocess
import sys

LABEL_RE = re.compile(r"^(?:[0-9a-f]{7,40}|unknown)(?:\+local)? (?:win64|mac) \d{8}-\d{6}$")
CHECKED_PATHS = ["Source", "Config", "WorldDrive.uproject", "Content/WorldData/Roads"]


def fail(msg):
    sys.stderr.write("FAILED: %s\n" % msg)
    sys.exit(1)


def is_link(path):
    """심볼릭 링크 또는 Windows 정션·재분석 지점."""
    try:
        st = os.lstat(path)
    except OSError:
        return False
    if stat.S_ISLNK(st.st_mode):
        return True
    attrs = getattr(st, "st_file_attributes", 0)
    return bool(attrs & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400))


def linked_component(root, target):
    """root 아래 target 까지의 경로 요소 중 링크인 첫 요소 (없으면 None). root 자신은 보지 않는다."""
    root = os.path.abspath(root)
    target = os.path.abspath(target)
    rel = os.path.relpath(target, root)
    if rel.startswith(".."):
        return target  # 루트 밖을 가리키는 경로는 그 자체로 거부
    cur = root
    for part in rel.split(os.sep):
        cur = os.path.join(cur, part)
        if is_link(cur):
            return cur
    return None


def git(root, *args):
    try:
        p = subprocess.run(["git", "-C", root] + list(args), stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, timeout=60)
    except (OSError, subprocess.SubprocessError):
        return None
    return p.stdout.decode("utf-8", "replace") if p.returncode == 0 else None


def compose(commit_out, status_out, platform, now):
    """git 의 두 출력(None = 실패)으로 표시를 만든다."""
    commit = (commit_out or "").strip()
    if not re.match(r"^[0-9a-f]{7,40}$", commit) or status_out is None:
        commit = "unknown"
    elif status_out.strip():
        commit += "+local"
    return "%s %s %s" % (commit, platform, now.strftime("%Y%m%d-%H%M%S"))


def read_exact(path):
    with open(path, "rb") as f:
        data = f.read(1024)
    return data


def matches(data, label):
    """파일 전체가 표시 한 줄(끝의 줄바꿈 하나는 허용)인가."""
    want = label.encode("ascii")
    return data in (want, want + b"\n", want + b"\r\n")


def cmd_make(a):
    root = os.path.abspath(os.path.join(os.path.dirname(a.out), "..", "..", ".."))  # .../Content/WorldData/BuildInfo/build.txt → 프로젝트
    bad = linked_component(root, a.out)
    if bad:
        fail("a link is on the path of the build label file: %s" % bad)
    if os.path.lexists(a.out):
        fail("the build label file already exists (another packaging run, or a leftover - remove it by hand): %s" % a.out)
    label = compose(git(a.git_root, "rev-parse", "--short=7", "HEAD"),
                    git(a.git_root, "status", "--porcelain", "--", *CHECKED_PATHS), a.platform, datetime.datetime.now())
    if not LABEL_RE.match(label):
        fail("internal error: label does not match the format: %r" % label)
    os.makedirs(os.path.dirname(a.out), exist_ok=True)
    bad = linked_component(root, a.out)
    if bad:
        fail("a link is on the path of the build label file: %s" % bad)
    try:
        with open(a.out, "xb") as f:  # x: 이미 있으면 실패 (덮어쓰지 않는다)
            f.write(label.encode("ascii") + b"\n")
    except OSError as e:
        fail("could not write the build label file %s: %s" % (a.out, e))
    if not matches(read_exact(a.out), label):
        fail("the build label file does not read back as written: %s" % a.out)
    print(label)


def cmd_verify(a):
    if not LABEL_RE.match(a.label):
        fail("label does not match the format: %r" % a.label)
    if is_link(a.file) or not os.path.isfile(a.file):
        fail("build label file is missing or not a plain file: %s" % a.file)
    if not matches(read_exact(a.file), a.label):
        fail("build label file does not hold exactly the label of this run (%s): %s" % (a.label, a.file))
    print("build label ok: %s" % a.label)


def cmd_remove(a):
    if not os.path.lexists(a.file):
        return
    root = os.path.abspath(os.path.join(os.path.dirname(a.file), "..", "..", ".."))
    bad = linked_component(root, a.file)
    if bad:
        fail("a link is on the path of the build label file, not removing: %s" % bad)
    if not os.path.isfile(a.file) or not matches(read_exact(a.file), a.label):
        fail("the build label file is not the one this run wrote, not removing: %s" % a.file)
    try:
        os.remove(a.file)
    except OSError as e:
        fail("could not remove the build label file %s: %s" % (a.file, e))


def self_test():
    import tempfile
    now = datetime.datetime(2026, 12, 23, 1, 31, 43)
    assert compose("aeafd1e\n", "", "win64", now) == "aeafd1e win64 20261223-013143"
    assert compose("aeafd1e\n", " M Source/x.cpp\n", "mac", now) == "aeafd1e+local mac 20261223-013143"
    assert compose(None, "", "mac", now) == "unknown mac 20261223-013143"
    assert compose("aeafd1e\n", None, "mac", now) == "unknown mac 20261223-013143", "상태 조회 실패는 깨끗함이 아니다"
    assert compose("abc\n", "", "win64", now).startswith("unknown "), "7자 미만 커밋"
    assert compose("AEAFD1E\n", "", "win64", now).startswith("unknown ")
    for good in ["aeafd1e win64 20261223-013143", "unknown mac 20261223-013143", "aeafd1e+local mac 20261223-013143"]:
        assert LABEL_RE.match(good), good
    for bad in ["aeafd1e WIN64 20261223-013143", "UNKNOWN win64 20261223-013143", "aeafd1e win64 run", "aeafd1e win64 20261223-013143 x",
                "aeafd1e linux 20261223-013143", "aeafd1e win64 2026-12-23"]:
        assert not LABEL_RE.match(bad), bad
    L = "aeafd1e win64 20261223-013143"
    assert matches(L.encode() + b"\r\n", L) and matches(L.encode() + b"\n", L) and matches(L.encode(), L)
    assert not matches(b"3ef0d09 win64 20261223-011455\r\n" + L.encode() + b"\r\n", L), "다른 줄이 섞이면 거부"
    assert not matches(L.encode() + b"\n\n", L) and not matches(b"", L)
    with tempfile.TemporaryDirectory() as d:
        d = os.path.realpath(d)
        proj = os.path.join(d, "proj")
        out = os.path.join(proj, "Content", "WorldData", "BuildInfo", "build.txt")
        os.makedirs(os.path.dirname(out))
        assert linked_component(proj, out) is None
        # 이미 있는 파일은 덮어쓰지 않고, 내용이 다르면 지우지도 않는다
        with open(out, "wb") as f:
            f.write(b"someone else\n")
        ns = argparse.Namespace(out=out, git_root=proj, platform="mac")
        for fn, args in ((cmd_make, ns), (cmd_remove, argparse.Namespace(file=out, label=L))):
            try:
                fn(args)
                raise AssertionError("should have failed")
            except SystemExit as e:
                assert e.code == 1
        assert open(out, "rb").read() == b"someone else\n", "기존 파일 보존"
        os.remove(out)
        # 링크가 낀 경로는 거부 (심볼릭 링크를 만들 수 있는 환경에서만)
        outside = os.path.join(d, "outside")
        os.makedirs(outside)
        link_dir = os.path.join(proj, "Content", "WorldData", "BuildInfo")
        os.rmdir(link_dir)
        try:
            os.symlink(outside, link_dir, target_is_directory=True)
            made_link = True
        except (OSError, NotImplementedError):
            made_link = False
        if made_link:
            assert linked_component(proj, out) == link_dir
            try:
                cmd_make(ns)
                raise AssertionError("should have failed")
            except SystemExit as e:
                assert e.code == 1
            assert os.listdir(outside) == [], "링크 너머에 쓰지 않는다"
            os.remove(link_dir)
        os.makedirs(link_dir, exist_ok=True)
        # 정상 경로: 만들고(저장소가 아니므로 unknown) 확인하고 지운다
        import io, contextlib
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            cmd_make(ns)
        label = buf.getvalue().strip()
        assert LABEL_RE.match(label) and label.startswith("unknown mac "), label
        with contextlib.redirect_stdout(io.StringIO()):
            cmd_verify(argparse.Namespace(file=out, label=label))
        cmd_remove(argparse.Namespace(file=out, label=label))
        assert not os.path.exists(out)
    print("self-test: PASS (link case %s)" % ("run" if made_link else "skipped: cannot create a symlink here"))


def main():
    if "--self-test" in sys.argv:
        self_test()
        return
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    m = sub.add_parser("make"); m.add_argument("--git-root", required=True); m.add_argument("--platform", required=True, choices=["win64", "mac"]); m.add_argument("--out", required=True)
    v = sub.add_parser("verify"); v.add_argument("--file", required=True); v.add_argument("--label", required=True)
    r = sub.add_parser("remove"); r.add_argument("--file", required=True); r.add_argument("--label", required=True)
    a = ap.parse_args()
    {"make": cmd_make, "verify": cmd_verify, "remove": cmd_remove}[a.cmd](a)


if __name__ == "__main__":
    main()
