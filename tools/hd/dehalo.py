"""The pale fringe beside the outlines of the menus' pictures, taken away.

The game keeps those pictures packed as a film's frames are: beside a black line the colour
comes out too light, and four times as large it is seen (Tom looked washed out along his
outlines). In a drawing a colour is one up to the line. So near a line each point takes the
colour found further from it, if that one is nearly the same; what is really another colour,
and the lines themselves, stay."""
import numpy as np
from scipy import ndimage as nd
def dehalo(im, reach=13, ink=78, near=46):
    a = im.astype(np.float32); y = a.max(2)
    line = nd.binary_opening(y < ink, np.ones((3, 3)))
    # what is evenly dark is a colour, not a line
    wide = nd.binary_opening(line, np.ones((25, 25))); line &= ~nd.binary_dilation(wide, iterations=2) | (y < 30)
    d, at = nd.distance_transform_edt(~line, return_indices=True)
    g = np.stack([np.arange(a.shape[0])[:, None] - at[0], np.arange(a.shape[1])[None] - at[1]]).astype(np.float32) / np.maximum(d, 1e-3)
    soft = np.stack([nd.median_filter(a[..., k], 5) for k in range(3)], -1)
    Y, X = np.mgrid[:a.shape[0], :a.shape[1]].astype(np.float32)
    todo = (d > 0) & (d < reach)
    ys, xs = np.nonzero(todo); D = d[ys, xs]; G = g[:, ys, xs]; me = a[ys, xs]; best = me.copy(); far = D.copy()
    for to in np.arange(2, reach + 5, 1.):          # outwards while it goes away from every line and stays the same colour
        py, px = ys + G[0] * (to - D), xs + G[1] * (to - D)
        iy, ix = np.clip(np.rint(py).astype(int), 0, a.shape[0] - 1), np.clip(np.rint(px).astype(int), 0, a.shape[1] - 1)
        c = soft[iy, ix]; ok = (to > D) & (d[iy, ix] > far - .5) & (d[iy, ix] > to - 1.6) & (np.abs(c - me).max(1) < near)
        best[ok] = c[ok]; far[ok] = d[iy, ix][ok]
    # only what is lighter than its colour, and the same for the points round it
    less = best - me; less[less.sum(1) > -6] = 0; less = np.minimum(less, 0)
    way = np.zeros_like(a); way[ys, xs] = less
    q = nd.distance_transform_edt(~todo, return_distances=False, return_indices=True); way = way[q[0], q[1]]     # the lines do not water it down
    way = np.stack([nd.median_filter(way[..., k], 9) for k in range(3)], -1)
    way = np.stack([nd.gaussian_filter(way[..., k], 1.4) for k in range(3)], -1)
    k = np.clip((d - 1.2) / 1.6, 0, 1) * np.clip((reach - d) / 2, 0, 1)      # the line's own soft edge stays
    return (a + way * k[..., None]).clip(0, 255).astype(np.uint8)
def pack(folder, only=640):
    """the whole pictures of a finished pack (make_hd.py), in place"""
    import os, struct, sys
    sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
    from concurrent.futures import ProcessPoolExecutor
    from make_hd import bc7, GUT
    W = np.array([0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64])
    b = open(os.path.join(folder, 'pack.bin'), 'rb').read(); _, _, size, n = struct.unpack_from('<4I', b); job = []
    for k in range(n):
        r = struct.unpack_from('<4H2B4H2Q3H', b, 16 + 40 * k)
        if r[4] != 2 or r[8] != only or r[9] != 480: continue
        l, x, y = r[12:]; f = np.memmap(os.path.join(folder, 'layer%d.bc7' % l), '<u8', 'r', shape=(size // 4 * (size // 4), 2)).reshape(size // 4, size // 4, 2)[y // 4:y // 4 + 480, x // 4:x // 4 + only]
        lo, hi = f[..., 0].copy(), f[..., 1].copy(); g = lambda v, a, c: ((v >> np.uint64(a)) & np.uint64((1 << c) - 1)).astype(int); o = np.zeros((1920, only * 4, 3), 'u1')
        for c in range(3):
            e0 = g(lo, 7 + 14 * c, 7) * 2 + g(lo, 63, 1); e1 = g(lo, 14 + 14 * c, 7) * 2 + g(hi, 0, 1)
            for i in range(16):
                w = W[g(hi, 4 * i, 4) if i else g(hi, 1, 3)]; o[i // 4::4, i % 4::4, c] = ((64 - w) * e0 + w * e1 + 32) >> 6
        job.append((k, l, x, y, o))
    with ProcessPoolExecutor(5) as e: new = list(e.map(dehalo, [j[4] for j in job]))
    for (k, l, x, y, _), im in zip(job, new):
        im = np.pad(im, ((GUT, GUT), (GUT, GUT), (0, 0)), mode='edge'); im = np.concatenate([im, np.full(im.shape[:2] + (1,), 255, 'u1')], 2); x -= GUT; y -= GUT; s, at = size, 0
        with open(os.path.join(folder, 'layer%d.bc7' % l), 'r+b') as f:
            for level in range(3):
                x0, y0 = -x % 4, -y % 4; q = im[y0:, x0:]; q = np.ascontiguousarray(q[:q.shape[0] // 4 * 4, :q.shape[1] // 4 * 4]); m = bc7(q).reshape(q.shape[0] // 4, q.shape[1] // 4, 2)
                for i, row in enumerate(m): f.seek(at + 16 * (((y + y0) // 4 + i) * (s // 4) + (x + x0) // 4)); f.write(row.astype('<u8').tobytes())
                at += s * s; s //= 2; assert x % 2 == 0 and y % 2 == 0; x //= 2; y //= 2
                im = ((im[::2, ::2].astype(np.uint16) + im[1::2, ::2] + im[::2, 1::2] + im[1::2, 1::2] + 2) >> 2).astype(np.uint8)
        print(k, flush=True)
if __name__ == '__main__':
    import sys
    if sys.argv[1] == '--pack': pack(sys.argv[2])
    else:
        from PIL import Image
        Image.fromarray(dehalo(np.asarray(Image.open(sys.argv[1]).convert('RGB')))).save(sys.argv[2])
