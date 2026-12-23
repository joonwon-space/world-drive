#!/usr/bin/env python3
"""도로망의 모든 군집에 국소 주행면 생성을 돌려 보는 참고 통계 (WD-044). build_road_surface.py --scan-all 이 부른다.
여섯 형태에서 통한 알고리즘이 나머지에도 예외 없이 통하는지 보는 것이며, 전체 주행면 생성(WD-045)이 아니다."""
import collections
import sys

import road_surface as rs


def run(nw, an, verbose=True):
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
