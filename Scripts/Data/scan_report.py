#!/usr/bin/env python3
"""도로망의 모든 군집을 하나씩 국소 주행면으로 만들어 검사하는 군집별 통계 (WD-044). build_road_surface.py --scan-all 이 부른다.
어느 군집이 기준에 못 미치는지 군집 단위로 본다. 전체 주행면의 검사는 build_road_surface.py --report 와 test_road_surface.py."""
import collections
import sys

import road_surface as rs


def collect(nw, an):
    """군집마다 (군집, 종류, 노드 수, 삼각형 수, 실패 목록, 목표 미달 목록, 검사 결과)."""
    rows = []
    for c in sorted(an.members):
        if an.kind[c] == "end":
            continue
        try:
            doc = rs.build_case(an, [c], "scan_" + c)
            res = rs.check_all(doc, nw)
            fails, below = rs.verdict(res)
            rows.append((c, an.kind[c], len(an.members[c]), doc["triangle_count"], fails, below, res))
        except rs.SurfaceError as ex:
            rows.append((c, an.kind[c], len(an.members[c]), 0, ["생성 실패: %s" % ex], [], None))
    return rows


def run(nw, an, verbose=True):
    rows = collect(nw, an)
    by = collections.Counter()
    for c, kind, n, tris, fails, below, res in rows:
        by[(kind, "통과" if not fails else "실패")] += 1
        if verbose and (fails or below):
            print("%-22s %-5s 노드 %d 삼각형 %4d  %s%s" % (c, kind, n, tris, ("실패: " + "; ".join(fails)) if fails else "통과",
                                                      ("  (목표 미달: " + "; ".join(below) + ")") if below else ""))
    print("군집 %d개 (차수 1 끝 제외): %s" % (len(rows), dict(sorted(by.items()))))
    print("흡수된 엣지 %d개: %s" % (len(an.absorbed), sorted(an.absorbed)))
    print("전체 분석에서 찾은 문제: %s" % (an.problems or "없음"))
    return 0


if __name__ == "__main__":
    _nw = rs.Network()
    sys.exit(run(_nw, rs.Analysis(_nw)))
