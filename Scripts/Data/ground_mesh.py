#!/usr/bin/env python3
"""땅 삼각망의 기하와 풀이 (WD-078). 표준 라이브러리만. 자료를 모른다 — 무엇을 넣을지는 build_ground.py.

좌표는 정수 mm. 방향·원 안 판정을 정수로 해서 반올림이 없고, 어느 PC 에서나 같은 삼각망이 나온다.
"""
import math


def orient(a, b, c):
    return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])


def in_circle(a, b, c, d):
    """반시계 삼각형 abc 의 외접원 안에 d 가 있으면 양수."""
    ax, ay, bx, by, cx, cy = a[0] - d[0], a[1] - d[1], b[0] - d[0], b[1] - d[1], c[0] - d[0], c[1] - d[1]
    a2, b2, c2 = ax * ax + ay * ay, bx * bx + by * by, cx * cx + cy * cy
    return ax * (by * c2 - b2 * cy) - ay * (bx * c2 - b2 * cx) + a2 * (bx * cy - by * cx)


class Delaunay:
    """점을 하나씩 넣는 제약 들로네. tri[t] = [a, b, c] 반시계, nb[t][k] = 꼭짓점 k 의 맞은편 삼각형(-1 없음). 앞의 세 점은 바깥 틀이다."""

    def __init__(self, points):
        far = 4 * max(max(abs(p[0]), abs(p[1])) for p in points) + 10 ** 9
        self.p = [(-3 * far, -3 * far), (3 * far, -3 * far), (0, 3 * far)] + list(points)
        self.tri, self.nb, self.at = [[0, 1, 2]], [[-1, -1, -1]], [0] * len(self.p)
        self.fixed = set()
        self.last = 0
        cell = 100000
        order = sorted(range(3, len(self.p)), key=lambda i: (self.p[i][0] // cell, (self.p[i][1] if (self.p[i][0] // cell) % 2 == 0 else -self.p[i][1]), self.p[i][0], i))
        for i in order:
            self._insert(i)

    def _locate(self, q):
        t, p = self.last, self.p
        while True:
            v = self.tri[t]
            for k in range(3):
                if orient(p[v[(k + 1) % 3]], p[v[(k + 2) % 3]], q) < 0:
                    t = self.nb[t][k]
                    break
            else:
                return t

    def _set(self, t, v, n):
        self.tri[t], self.nb[t] = v, n
        for a in v:
            self.at[a] = t

    def _relink(self, n, old, new):
        if n >= 0:
            self.nb[n][self.nb[n].index(old)] = new

    def _insert(self, i):
        p, q = self.p, self.p[i]
        t = self._locate(q)
        v, n = self.tri[t], self.nb[t]
        zero = [k for k in range(3) if orient(p[v[(k + 1) % 3]], p[v[(k + 2) % 3]], q) == 0]
        if len(zero) > 1:
            raise ValueError("같은 자리의 점: %s" % (q,))
        if not zero:
            a, b, c = v
            t1, t2 = len(self.tri), len(self.tri) + 1
            self.tri += [None, None]
            self.nb += [None, None]
            self._relink(n[0], t, t1)
            self._relink(n[1], t, t2)
            self._set(t1, [i, b, c], [n[0], t2, t])
            self._set(t2, [a, i, c], [t1, n[1], t])
            self._set(t, [a, b, i], [t1, t2, n[2]])
            todo = [(t1, 0), (t2, 1), (t, 2)]
        else:
            todo = self._split(t, zero[0], i)
        self._legalize(todo)
        self.last = self.at[i]

    def _split(self, t, k, i):
        """꼭짓점 k 의 맞은편 변을 점 i 로 나눈다."""
        v, n = self.tri[t], self.nb[t]
        u = n[k]
        c, a, b = v[k], v[(k + 1) % 3], v[(k + 2) % 3]           # 변 ab 위의 점, c 는 이쪽, d 는 저쪽
        nbc, nca = n[(k + 1) % 3], n[(k + 2) % 3]
        j = self.nb[u].index(t)
        d = self.tri[u][j]
        nda, ndb = self.nb[u][(j + 1) % 3], self.nb[u][(j + 2) % 3]   # u = d, b, a
        t1, u1 = len(self.tri), len(self.tri) + 1
        self.tri += [None, None]
        self.nb += [None, None]
        # t: a i c,  t1: i b c,  u: d b i,  u1: d i a
        self._relink(nbc, t, t1)
        self._relink(nda, u, u1)
        self._set(t, [a, i, c], [t1, nca, u1])
        self._set(t1, [i, b, c], [nbc, t, u])
        self._set(u, [d, b, i], [t1, u1, ndb])
        self._set(u1, [d, i, a], [t, nda, u])
        return [(t, 1), (t1, 0), (u, 2), (u1, 1)]

    def _flip(self, t, k):
        """변(꼭짓점 k 의 맞은편)을 뒤집는다. 뒤집힌 두 삼각형: t = (o, a, d), u = (o, d, b)."""
        u = self.nb[t][k]
        o, a, b = self.tri[t][k], self.tri[t][(k + 1) % 3], self.tri[t][(k + 2) % 3]
        j = self.nb[u].index(t)
        d = self.tri[u][j]
        nbo, noa = self.nb[t][(k + 1) % 3], self.nb[t][(k + 2) % 3]
        nad, ndb = self.nb[u][(j + 1) % 3], self.nb[u][(j + 2) % 3]
        self._relink(nad, u, t)
        self._relink(nbo, t, u)
        self._set(t, [o, a, d], [nad, u, noa])
        self._set(u, [o, d, b], [ndb, nbo, t])
        return u

    def _legalize(self, todo):
        p = self.p
        while todo:
            t, k = todo.pop()
            u = self.nb[t][k]
            if u < 0:
                continue
            v = self.tri[t]
            o, a, b = v[k], v[(k + 1) % 3], v[(k + 2) % 3]
            if self.fixed and (min(a, b), max(a, b)) in self.fixed:
                continue
            d = self.tri[u][self.nb[u].index(t)]
            if in_circle(p[v[0]], p[v[1]], p[v[2]], p[d]) > 0:
                u = self._flip(t, k)
                todo += [(t, 0), (u, 0)]

    def _around(self, a):
        """점 a 둘레의 (삼각형, a 의 자리)."""
        t0 = t = self.at[a]
        while True:
            k = self.tri[t].index(a)
            yield t, k
            t = self.nb[t][(k + 1) % 3]
            if t == t0:
                return

    def edge(self, a, b):
        for t, k in self._around(a):
            if self.tri[t][(k + 1) % 3] == b:
                return t, (k + 2) % 3
        return None

    def constrain(self, a, b):
        """변 ab 를 넣고 고정한다."""
        a, b = a + 3, b + 3
        p = self.p
        if self.edge(a, b) is None:
            crossing = []
            for t, k in self._around(a):
                r, l = self.tri[t][(k + 1) % 3], self.tri[t][(k + 2) % 3]
                if orient(p[a], p[b], p[r]) < 0 < orient(p[a], p[b], p[l]):
                    crossing.append((r, l))
                    break
            else:
                raise ValueError("고정선이 점을 지난다: %s %s" % (p[a], p[b]))
            while True:
                r, l = crossing[-1]
                t, k = self.edge(l, r)                        # 저쪽 삼각형
                d = self.tri[t][k]
                if d == b:
                    break
                s = orient(p[a], p[b], p[d])
                if s == 0:
                    raise ValueError("고정선이 점을 지난다: %s %s" % (p[a], p[b]))
                crossing.append((d, l) if s < 0 else (r, d))
            made = []
            while crossing:
                r, l = crossing.pop(0)
                t, k = self.edge(r, l)
                u = self.nb[t][k]
                o, d = self.tri[t][k], self.tri[u][self.nb[u].index(t)]
                if orient(p[o], p[r], p[d]) <= 0 or orient(p[o], p[d], p[l]) <= 0:
                    crossing.append((r, l))                    # 아직 볼록하지 않다
                    continue
                self._flip(t, k)
                so, sd = orient(p[a], p[b], p[o]), orient(p[a], p[b], p[d])
                if (so < 0 < sd) or (sd < 0 < so):
                    crossing.append((o, d) if so < 0 else (d, o))
                else:
                    made.append((o, d))
            self.fixed.add((min(a, b), max(a, b)))
            for o, d in made:
                e = self.edge(o, d)
                if e and {o, d} != {a, b}:
                    self._legalize([e])
        self.fixed.add((min(a, b), max(a, b)))

    def crosses_fixed(self, a, b):
        """선분 ab 가 고정선을 가로지르거나 다른 점을 지나는가."""
        a, b = a + 3, b + 3
        p = self.p
        if self.edge(a, b):
            return False
        for t, k in self._around(a):
            r, l = self.tri[t][(k + 1) % 3], self.tri[t][(k + 2) % 3]
            if orient(p[a], p[b], p[r]) < 0 < orient(p[a], p[b], p[l]):
                break
        else:
            return True
        while True:
            if (min(r, l), max(r, l)) in self.fixed:
                return True
            t, k = self.edge(l, r)
            d = self.tri[t][k]
            if d == b:
                return False
            s = orient(p[a], p[b], p[d])
            if s == 0:
                return True
            r, l = (d, l) if s < 0 else (r, d)

    def outside(self, seam, through=False):
        """seam 은 덩어리(길)를 왼쪽에 둔 방향의 변. 그 오른쪽에서 이어진 삼각형만 (바깥 틀은 빼고) 돌려준다. through 면 seam 만 벽이고 다른 고정선은 넘어간다."""
        keep, stack = set(), []
        wall = {(min(a, b) + 3, max(a, b) + 3) for a, b in seam} if through else self.fixed
        for a, b in seam:
            t, _ = self.edge(b + 3, a + 3)
            if t not in keep:
                keep.add(t)
                stack.append(t)
        while stack:
            t = stack.pop()
            v = self.tri[t]
            for k in range(3):
                a, b, n = v[(k + 1) % 3], v[(k + 2) % 3], self.nb[t][k]
                if n >= 0 and n not in keep and (min(a, b), max(a, b)) not in wall:
                    keep.add(n)
                    stack.append(n)
        return [tuple(i - 3 for i in self.tri[t]) for t in sorted(keep) if min(self.tri[t]) >= 3]


class Overlay(Delaunay):
    """이미 있는 삼각망의 변을 모두 지키면서 선을 더 넣는다 (WD-078 1b: 땅 위의 길 경계). 선이 고정선을 만나면 만나는 자리에 점을 둔다.

    walls 의 변(주행면의 가장자리)은 나누지 않는다. NEAR 안의 점은 같은 점으로 본다.
    """
    NEAR = 80      # mm
    TOUCH = 3      # 선의 끝이 고정선에서 이만큼 안이면 그 위에 있는 것으로 본다
    ALONG = 50     # 선이 점에 이보다 가까이 지나면 그 점을 거친다

    def __init__(self, points, edges, walls, hull=()):
        super().__init__(points)
        self.cells = {}
        for i in range(3, len(self.p)):
            self.cells.setdefault((self.p[i][0] // self.NEAR, self.p[i][1] // self.NEAR), []).append(i)
        for a, b in edges:
            self.constrain(a, b)
        self.walls = {(min(a, b) + 3, max(a, b) + 3) for a, b in walls}
        self.hull = {(min(a, b) + 3, max(a, b) + 3) for a, b in hull}       # 땅의 바깥 둘레: 굽히지 않는다
        self.dropped, self.lost = 0, []         # lost = 넣지 못한 조각의 두 끝

    def _lose(self, a, b):
        self.dropped += 1
        self.lost.append((a, b))

    def _same(self, q):
        x, y, best = q[0] // self.NEAR, q[1] // self.NEAR, None
        for i in (i for dx in (-1, 0, 1) for dy in (-1, 0, 1) for i in self.cells.get((x + dx, y + dy), ())):
            d = (self.p[i][0] - q[0]) ** 2 + (self.p[i][1] - q[1]) ** 2
            if d <= self.NEAR ** 2 and (best is None or (d, i) < best):
                best = (d, i)
        return best and best[1]

    def _new(self, q):
        self.p.append(q)
        self.at.append(0)
        self.cells.setdefault((q[0] // self.NEAR, q[1] // self.NEAR), []).append(len(self.p) - 1)
        return len(self.p) - 1

    def point(self, q):
        """점의 번호. 가까운 점이 있으면 그 점. 주행면 가장자리 위라면 None."""
        i = self._same(q)
        if i:
            return i
        t = self._locate(q)
        v = self.tri[t]
        for k in range(3):                  # 고정선 위(또는 TOUCH 안)의 점은 그 선을 나눈다
            r, l = v[(k + 1) % 3], v[(k + 2) % 3]
            n = math.sqrt((self.p[l][0] - self.p[r][0]) ** 2 + (self.p[l][1] - self.p[r][1]) ** 2)
            if (min(r, l), max(r, l)) in self.fixed and orient(self.p[r], self.p[l], q) <= self.TOUCH * n:
                if (min(r, l), max(r, l)) in self.walls:
                    return None
                i = self._cut(t, k, q)
                if i:
                    return i
        self.last = t
        i = self._new(q)
        self._insert(i)
        return i

    def _cut(self, t, k, q):
        """삼각형 t 의 고정된 변(꼭짓점 k 의 맞은편)을 점 q 로 나눈다. 뒤집히는 삼각형이 생기면 하지 않는다."""
        p = self.p
        r, l, u = self.tri[t][(k + 1) % 3], self.tri[t][(k + 2) % 3], self.nb[t][k]
        o, d = self.tri[t][k], self.tri[u][self.nb[u].index(t)]
        if min(orient(p[o], p[r], q), orient(p[o], q, p[l]), orient(p[d], p[l], q), orient(p[d], q, p[r])) <= 0:
            return None
        i = self._new(q)
        todo = self._split(t, k, i)
        self.fixed.remove((min(r, l), max(r, l)))
        self.fixed.update(((r, i), (l, i)))
        self._legalize(todo)
        self.last = self.at[i]
        return i

    def _first(self, a, b):
        """a 에서 b 로 가며 처음 만나는 것: 점 번호 또는 고정선 (r, l). 없으면 None."""
        p, q = self.p, self.p
        pa, pb = p[a], p[b]
        ux, uy = pb[0] - pa[0], pb[1] - pa[1]
        n2 = ux * ux + uy * uy
        lim = self.ALONG * math.sqrt(n2)

        def close(i):
            x, y = q[i][0] - pa[0], q[i][1] - pa[1]
            along = x * ux + y * uy
            return 0 < along < n2 and abs(ux * y - uy * x) <= lim
        for t, k in self._around(a):
            r, l = self.tri[t][(k + 1) % 3], self.tri[t][(k + 2) % 3]
            sr, sl = orient(pa, pb, p[r]), orient(pa, pb, p[l])
            if sr <= 0 < sl and (sr < 0 or close(r)):
                if sr == 0:
                    return r
                break
        else:
            return -1
        while True:
            if (min(r, l), max(r, l)) in self.fixed:
                return r, l
            for i in (r, l):
                if i != b and close(i):
                    return i
            t, k = self.edge(l, r)
            d = self.tri[t][k]
            if d == b:
                return None
            if close(d):
                return d
            r, l = (d, l) if orient(pa, pb, p[d]) < 0 else (r, d)

    def line(self, q0, q1):
        """선분을 넣는다. 넣지 못한 조각의 수는 dropped 에 쌓인다."""
        a, b = self.point(q0), self.point(q1)
        n = math.sqrt((q1[0] - q0[0]) ** 2 + (q1[1] - q0[1]) ** 2)
        for back in (100, 300, 1000, 3000, 10000, 30000):       # 끝이 walls 에 붙은 선은 떨어지는 곳까지 끝만 당긴다
            if (a is None) == (b is None) or back > n / 2:
                break
            s, e = (q0, q1) if a is None else (q1, q0)
            q = tuple(round(s[k] + (e[k] - s[k]) * back / n) for k in (0, 1))
            i = self.point(q)
            if i is not None:
                self._lose(s, q)
                a, b = (i, b) if a is None else (a, i)
        if a is None or b is None:
            self._lose(q0, q1)
            return
        todo, turns = [(a, b)], 0
        while todo:
            a, b = todo.pop()
            if a == b:
                continue
            turns += 1
            if turns > 4000:
                self._lose(self.p[a], self.p[b])
                return
            if self.edge(a, b):
                self.fixed.add((min(a, b), max(a, b)))
                continue
            hit = self._first(a, b)
            if hit is None:
                self.constrain(a - 3, b - 3)
            elif hit == -1:
                self._lose(self.p[a], self.p[b])
            elif isinstance(hit, int):
                todo += [(hit, b), (a, hit)]
            else:
                v = self._meet(a, b, *hit)
                if v in (a, b) and v is not None and self._bend(*hit, v):
                    todo.append((a, b))
                elif v is None or v in (a, b):
                    self._lose(self.p[a], self.p[b])
                else:
                    todo += [(v, b), (a, v)]

    def _bend(self, r, l, i):
        """고정선 rl 에 TOUCH 안으로 붙은 점 i 를 그 선이 거치게 한다. 못 하면 False."""
        cut = (min(r, l), max(r, l))
        if cut in self.walls or cut in self.hull or i in cut:
            return False
        self.fixed.remove(cut)
        if self.crosses_fixed(r - 3, i - 3) or self.crosses_fixed(i - 3, l - 3):
            self.fixed.add(cut)
            return False
        self.constrain(r - 3, i - 3)
        self.constrain(i - 3, l - 3)
        return True

    def _meet(self, a, b, r, l):
        """ab 와 고정선 rl 이 만나는 자리의 점."""
        cut = (min(r, l), max(r, l))
        if cut in self.walls:
            return None
        p = self.p
        s, e = orient(p[a], p[b], p[r]), orient(p[a], p[b], p[l])
        q = tuple(round(p[r][k] + (p[l][k] - p[r][k]) * s / (s - e)) for k in (0, 1))
        i = self._same(q)
        if i and (i not in (a, b) or (p[i][0] - q[0]) ** 2 + (p[i][1] - q[1]) ** 2 <= self.TOUCH ** 2):
            return i
        return self._cut(*self.edge(r, l), q) or (r if abs(s) < abs(e) else l)


class Boxes:
    """상자를 가진 것들의 격자 색인."""

    def __init__(self, boxes, cell):
        self.cell, self.map, self.boxes = cell, {}, boxes
        for i, b in enumerate(boxes):
            for x in range(int(b[0] // cell), int(b[2] // cell) + 1):
                for y in range(int(b[1] // cell), int(b[3] // cell) + 1):
                    self.map.setdefault((x, y), []).append(i)

    def near(self, x0, y0, x1, y1):
        c, got = self.cell, set()
        for x in range(int(x0 // c), int(x1 // c) + 1):
            for y in range(int(y0 // c), int(y1 // c) + 1):
                got.update(self.map.get((x, y), ()))
        return sorted(i for i in got if self.boxes[i][0] <= x1 and self.boxes[i][2] >= x0 and self.boxes[i][1] <= y1 and self.boxes[i][3] >= y0)


class Segments:
    """가장 가까운 선분 찾기 (m)."""

    def __init__(self, segs, cell=25.0):
        self.segs = segs
        self.idx = Boxes([(min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1])) for a, b in segs], cell)

    def nearest(self, p, limit):
        """(거리, 선분 번호, 자리 0~1) 또는 None. 가까운 상자부터 넓혀 간다."""
        r = self.idx.cell
        while True:
            r = min(r, limit)
            best = None
            for i in self.idx.near(p[0] - r, p[1] - r, p[0] + r, p[1] + r):
                a, b = self.segs[i]
                dx, dy = b[0] - a[0], b[1] - a[1]
                n = dx * dx + dy * dy
                t = 0.0 if n == 0 else max(0.0, min(1.0, ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / n))
                ex, ey = p[0] - a[0] - t * dx, p[1] - a[1] - t * dy
                d = math.sqrt(ex * ex + ey * ey)
                if best is None or d < best[0]:
                    best = (d, i, t)
            if best and best[0] <= r:
                return best
            if r >= limit:
                return None
            r *= 4


class Tin:
    """평면 점(m)과 삼각형. 높이는 부를 때 준다."""

    def __init__(self, xy, tris, cell=20.0):
        self.xy, self.tris = xy, tris
        box = []
        for a, b, c in tris:
            xs, ys = (xy[a][0], xy[b][0], xy[c][0]), (xy[a][1], xy[b][1], xy[c][1])
            box.append((min(xs), min(ys), max(xs), max(ys)))
        self.idx = Boxes(box, cell)

    def find(self, q):
        """(삼각형 번호, 무게 셋) 또는 None."""
        for t in self.idx.near(q[0], q[1], q[0], q[1]):
            a, b, c = (self.xy[i] for i in self.tris[t])
            full = orient(a, b, c)
            u, v = orient(q, b, c) / full, orient(a, q, c) / full
            if u >= -1e-9 and v >= -1e-9 and u + v <= 1 + 1e-9:
                return t, (u, v, 1.0 - u - v)
        return None

    def along(self, p, q):
        """선분 pq 가 지나는 삼각형마다 (삼각형, 들어가는 점의 무게, 나오는 점의 무게). 높이가 삼각형 안에서 평면이라 이 끝점들이 최고·최저를 정확히 준다."""
        out = []
        for t in self.idx.near(min(p[0], q[0]), min(p[1], q[1]), max(p[0], q[0]), max(p[1], q[1])):
            a, b, c = (self.xy[i] for i in self.tris[t])
            full = orient(a, b, c)
            f = [(orient(r, b, c) / full, orient(a, r, c) / full, orient(a, b, r) / full) for r in (p, q)]
            lo, hi = 0.0, 1.0
            for k in range(3):
                s, e = f[0][k], f[1][k]
                if s < 0 and e < 0:
                    hi = -1.0
                elif s < 0:
                    lo = max(lo, s / (s - e))
                elif e < 0:
                    hi = min(hi, s / (s - e))
            if hi >= lo:
                out.append((t,) + tuple(tuple(f[0][k] + (f[1][k] - f[0][k]) * x for k in range(3)) for x in (lo, hi)))
        return out


def stiffness(xy, tris):
    """코탄젠트 무게 (양수로 자름). {(작은 번호, 큰 번호): 무게}"""
    w = {}
    for t in tris:
        for k in range(3):
            a, b, c = t[k], t[(k + 1) % 3], t[(k + 2) % 3]
            ux, uy, vx, vy = xy[a][0] - xy[c][0], xy[a][1] - xy[c][1], xy[b][0] - xy[c][0], xy[b][1] - xy[c][1]
            key = (a, b) if a < b else (b, a)
            w[key] = w.get(key, 0.0) + 0.5 * (ux * vx + uy * vy) / max(abs(ux * vy - uy * vx), 1e-9)
    return {k: min(max(v, 0.01), 100.0) for k, v in w.items()}


def relax(z, free, links, rows, lo, hi, tol=0.002, omega=1.8, limit=3000):
    """막(라플라스) 에너지 + 자료 행의 제곱 오차를 상자 제약 안에서 최소로 (투영 SOR). z 를 고치고 (되풀이 수, 마지막 변화) 를 돌려준다.

    links[i] = [(이웃, 무게)], rows = [(목표, 세기, [(점, 몫)])]
    """
    mine = {}
    total = [sum(a * z[i] for i, a in r[2]) for r in rows]
    for r, (_, k, terms) in enumerate(rows):
        for i, a in terms:
            mine.setdefault(i, []).append((r, a, k * a))
    plan = [(i, links[i], mine.get(i, ()), sum(w for _, w in links[i]) + sum(ka * a for _, a, ka in mine.get(i, ()))) for i in free]
    goal = [r[0] for r in rows]
    for n in range(1, limit + 1):
        worst = 0.0
        for i, link, own, den in plan:
            old = z[i]
            s = 0.0
            for j, w in link:
                s += w * (z[j] - old)
            for r, a, ka in own:
                s += ka * (goal[r] - total[r])
            new = old + omega * s / den
            if new < lo[i]:
                new = lo[i]
            elif new > hi[i]:
                new = hi[i]
            step = new - old
            if step:
                z[i] = new
                for r, a, ka in own:
                    total[r] += a * step
                if step > worst:
                    worst = step
                elif -step > worst:
                    worst = -step
        if worst < tol:
            return n, worst
    return limit, worst
