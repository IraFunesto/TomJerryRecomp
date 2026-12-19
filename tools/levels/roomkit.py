"""Room kit: new room shells (.S3D) built from slices of the game's own walls.

A face is (points, uvs, tpage, clut): 3 points, or 4 in the game's Z order.
Slices are cut out of the original shells (walls, doorways with their jambs,
windows, bookcases...), moved, mirrored or turned, and written back as one
model. Nothing here contains game data: it needs the player's own tj_data."""
import math, os, struct
import numpy as np
from s3dlib import G, texel, rgb

_cache = {}


def faces(name):
    if name in _cache:
        return _cache[name]
    b = open(G + name.upper() + '.S3D', 'rb').read()
    V, out = [], []
    uv = lambda w: (float(w & 255), float(w >> 8))
    for o in struct.unpack_from('<7I', b, 4):
        if not 0 < o < len(b):
            continue
        n, p = struct.unpack_from('<H', b, o + 4)[0], o + 8
        tag = b[o:o + 4]
        if tag == b'VERT':
            V = [tuple(map(float, struct.unpack_from('<3h', b, p + 8 * i))) for i in range(n)]
        elif tag == b'FT3 ':
            for i in range(n):
                a = struct.unpack_from('<8H', b, p + 16 * i)
                out.append(([V[x >> 3] for x in a[:3]], [uv(a[4]), uv(a[6]), uv(a[3])], a[7], a[5]))
        elif tag == b'FT4 ':
            for i in range(n):
                a = struct.unpack_from('<10H', b, p + 20 * i)
                out.append(([V[x >> 3] for x in a[:4]], [uv(a[4]), uv(a[6]), uv(a[8]), uv(a[9])], a[7], a[5]))
    _cache[name] = out
    return out


def clip(fs, axis, lo, hi):
    """the part of the faces between lo and hi along an axis"""
    out = []
    for p, u, tp, cl in fs:
        c = [q[axis] for q in p]
        if min(c) >= lo - .5 and max(c) <= hi + .5:
            out.append((p, u, tp, cl))
            continue
        if max(c) <= lo + .5 or min(c) >= hi - .5:
            continue
        tris = [(0, 1, 2)] if len(p) == 3 else [(0, 1, 2), (1, 3, 2)]
        for t in tris:
            poly = [(p[i], u[i]) for i in t]
            for lim, sg in ((lo, 1), (hi, -1)):
                new = []
                for k in range(len(poly)):
                    a, b = poly[k], poly[(k + 1) % len(poly)]
                    da, db = sg * (a[0][axis] - lim), sg * (b[0][axis] - lim)
                    if da >= 0:
                        new.append(a)
                    if da * db < 0:
                        s = da / (da - db)
                        mix = lambda x, y: tuple(i + (j - i) * s for i, j in zip(x, y))
                        new.append((mix(a[0], b[0]), mix(a[1], b[1])))
                poly = new
            for k in range(1, len(poly) - 1):
                q = (poly[0], poly[k], poly[k + 1])
                out.append(([x[0] for x in q], [x[1] for x in q], tp, cl))
    return out


def only(fs, axis, lo, hi):
    """whole faces that lie between lo and hi"""
    return [f for f in fs if min(q[axis] for q in f[0]) >= lo and max(q[axis] for q in f[0]) <= hi]


def move(fs, dx=0, dy=0, dz=0):
    return [([(x + dx, y + dy, z + dz) for x, y, z in p], u, tp, cl) for p, u, tp, cl in fs]


def _flip(p, u):
    return ([p[1], p[0]] + p[2:], [u[1], u[0]] + u[2:]) if len(p) == 3 else ([p[1], p[0], p[3], p[2]], [u[1], u[0], u[3], u[2]])


def mirror(fs):
    """left <-> right (the corner order turned round, or the game would cull them)"""
    out = []
    for p, u, tp, cl in fs:
        p, u = _flip([(-x, y, z) for x, y, z in p], u)
        out.append((p, u, tp, cl))
    return out


def turn(fs, deg):
    c, s = round(math.cos(math.radians(deg)), 6), round(math.sin(math.radians(deg)), 6)
    return [([(x * c + z * s, y, -x * s + z * c) for x, y, z in p], u, tp, cl) for p, u, tp, cl in fs]


# ---- flat colours: the texel of the game's textures nearest to a colour ------
_solid = {}
_texels = None


def solid(colour):
    global _texels
    if colour in _solid:
        return _solid[colour]
    if _texels is None:
        seen, done = {}, set()
        for f in sorted(os.listdir(G)):
            if f.endswith('.S3D') and f not in ('PIANO.S3D', 'LIVING07.S3D', 'CBORDROW.S3D'):
                for p, u, tp, cl in faces(f[:-4]):
                    us, vs = [a for a, _ in u], [b for _, b in u]
                    key = (tp, cl, min(us), min(vs), max(us), max(vs))
                    if key in done:
                        continue
                    done.add(key)
                    gu, gv = np.meshgrid(np.arange(min(us) + 1, max(us), 2), np.arange(min(vs) + 1, max(vs), 2))
                    if not gu.size:
                        continue
                    gu, gv = gu.ravel(), gv.ravel()
                    t = texel(tp, cl, gu, gv)
                    same = np.ones(len(t), bool)      # alike all round: rounding cannot pick another
                    for du, dv in ((1, 0), (-1, 0), (0, 1), (0, -1), (-1, -1)):
                        same &= texel(tp, cl, gu + du, gv + dv) == t
                    for w in set(t[same].tolist()) - {0}:
                        k = int(np.argmax((t == w) & same))
                        seen.setdefault(tuple(int(x) for x in rgb(np.array([w]))[0]), (tp, cl, int(gu[k]), int(gv[k])))
        _texels = seen
    best = min(_texels, key=lambda c: sum((a - b) ** 2 for a, b in zip(c, colour)))
    _solid[colour] = _texels[best]
    return _solid[colour]


def hexrgb(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def floor(x0, x1, z0, z1, pair, y=0, size=87):
    """a checker floor seen from above, as the rooms' own"""
    out = []
    nx, nz = max(1, round((x1 - x0) / size)), max(1, round((z1 - z0) / size))
    for i in range(nx):
        for j in range(nz):
            tp, cl, u, v = solid(hexrgb(pair[(i + j) & 1]))
            a, b = x0 + (x1 - x0) * i / nx, x0 + (x1 - x0) * (i + 1) / nx
            c, d = z0 + (z1 - z0) * j / nz, z0 + (z1 - z0) * (j + 1) / nz
            out.append(([(a, y, c), (b, y, c), (a, y, d), (b, y, d)], [(float(u), float(v))] * 4, tp, cl))
    return out


def write(path, fs):
    V, idx, t3, t4 = [], {}, [], []

    def vert(q):
        k = tuple(int(round(c)) for c in q)
        if k not in idx:
            idx[k] = len(V)
            V.append(k)
        return 8 * idx[k]

    def uv(w):
        return min(255, max(0, int(round(w[0])))) | min(255, max(0, int(round(w[1])))) << 8
    for p, u, tp, cl in fs:
        v, w = [vert(q) for q in p], [uv(q) for q in u]
        if len(set(v)) < len(v):
            if len(v) == 3 or len(set(v)) < 3:
                continue
            k = [v.index(x) for x in dict.fromkeys(v)]   # a quad with two corners in one: a triangle
            o = [0, 1, 3, 2]
            k = [i for i in o if i in k]
            v, w = [v[i] for i in k], [w[i] for i in k]
        if len(v) == 3:
            t3.append(struct.pack('<8H', v[0], v[1], v[2], w[2], w[0], cl, w[1], tp))
        else:
            t4.append(struct.pack('<10H', *v, w[0], cl, w[1], tp, w[2], w[3]))
    pad = b'\xee\xee'
    tag = lambda t, n: t + struct.pack('<H', n) + pad
    lo = [min(v[i] for v in V) for i in range(3)]
    hi = [max(v[i] for v in V) for i in range(3)]
    parts = [tag(b'VERT', len(V)) + b''.join(struct.pack('<4h', *v, 0) for v in V),
             b'FRMS\x01\x00\x00\x00\x00\x00\xcd\xcd',
             tag(b'FT3 ', len(t3)) + b''.join(t3), tag(b'FT4 ', len(t4)) + b''.join(t4),
             tag(b'GT3 ', 0), tag(b'GT4 ', 0),
             tag(b'EXTS', 2) + struct.pack('<3h', *lo) + pad + struct.pack('<3h', *hi) + pad + bytes(44)]
    at, off = 32, []
    for q in parts:
        off.append(at)
        at += len(q)
    with open(path, 'wb') as f:
        f.write(b'.S3D' + struct.pack('<7I', *off) + b''.join(parts))
    return len(V), len(t3), len(t4), at
