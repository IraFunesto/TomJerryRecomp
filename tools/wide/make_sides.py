"""The drawings that go on past the edges of the menu pictures -> SIDES.BIN (tomjerry_wide.c).

    python make_sides.py LIST.json OUT.BIN --model 4x.pth [--preview FOLDER]

LIST.json: [{scene, side (0 left, 1 right), picture, back, ...}]: pictures of 1440 x 720, 1.5 pixels a
point, the game's 640 x 480 in the middle (x 240..1200), `back` the same without what was drawn.
    rows  [y0, y1]      only there (points)             cols  [x0, x1]
    low   [y, x]        below row y the drawing comes in as far as column x
    area  picture       white where the picture itself was drawn again
    solid picture       white where it is there for sure
    hull  [[..]]        rough shapes round it: cut along its black outline (another background); holes: boxes
    erase [[x0,y0,x1,y1], ..]   fade 1: gone at the end of the canvas
Made from the game's art: neither its input nor its output belong in the repo."""
import sys, os, json, struct, zlib
import numpy as np, torch, torch.nn.functional as NF
from PIL import Image, ImageDraw
from scipy import ndimage as nd
S = 1.5; X0 = 160; F = 4
def load(p): return np.asarray(Image.open(p).convert('RGB')).astype(np.float32)
def figure(e):
    a, H, W = load(e['picture']), 720, 1440
    if e.get('shift'): a = np.roll(np.pad(a, ((0, 0), (e['shift'], e['shift']), (0, 0)), mode='edge'), 0, 1)     # another canvas
    if e.get('swap'):
        for x0, y0, x1, y1, p in e['swap']: a[y0:y1, x0:x1] = load(p)[y0:y1, x0:x1]
    z = np.zeros((H, W), bool); side = e['side']; c = 1199 if side else 240
    if side: z[:, 1191:] = 1
    else: z[:, :249] = 1
    if 'low' in e: z[int(e['low'][0] * S):, :int(240 + e['low'][1] * S)] = 1
    if 'hull' in e:                      # inside its black outline; what reaches out of the rough shape is not it
        m = Image.new('L', (W, H))
        for p in e['hull']: ImageDraw.Draw(m).polygon([tuple(q) for q in p], fill=1)
        h = np.asarray(m) > 0; free = (a.max(2) >= e.get('ink', 85)) & z; l, n = nd.label(free)
        gone = np.zeros(n + 1, bool); gone[np.unique(l[z & ~h])] = 1
        for x0, y0, x1, y1 in e.get('holes', []):
            k = np.unique(l[y0:y1, x0:x1]); w = l.copy(); w[y0:y1, x0:x1] = 0; gone[np.setdiff1d(k, np.unique(w))] = 1
        gone[0] = 0; f = h & z & ~gone[l]
        f = nd.binary_opening(np.pad(f, 4, mode='edge'), np.ones((3, 3)), iterations=e.get('open', 1))[4:-4, 4:-4]
        if 'solid' in e: f |= np.asarray(Image.open(e['solid']).convert('L')) > 127
        l, n = nd.label(f); k = np.bincount(l.ravel()); k[0] = 0
        return a, (k >= e.get('least', 60))[l]
    else:
        b = load(e['back']); g = lambda v: nd.gaussian_filter(v, (.6, .6, 0))
        f = np.abs(g(a) - g(b)).max(2) > e.get('t', 34)
    for q in e.get('drop', []): f &= np.abs(nd.gaussian_filter(a, (.6, .6, 0)) - np.array(q)).max(2) > 16
    f &= z
    if 'rows' in e: f[:int(e['rows'][0] * S)] = 0; f[int(e['rows'][1] * S):] = 0
    if 'cols' in e: f[:, :int((e['cols'][0] + X0) * S)] = 0; f[:, int((e['cols'][1] + X0) * S):] = 0
    for x0, y0, x1, y1 in e.get('erase', []): f[y0:y1, x0:x1] = 0
    f = np.pad(f, 8, mode='edge'); f = nd.binary_closing(f, nd.iterate_structure(nd.generate_binary_structure(2, 1), 2))[8:-8, 8:-8] & z
    if not e.get('lines'): f = nd.binary_opening(np.pad(f, 4, mode='edge'), nd.generate_binary_structure(2, 1), iterations=1)[4:-4, 4:-4]
    q = f.copy(); lo = int(e['low'][0] * S) if 'low' in e else 720
    edge = np.zeros_like(q); edge[:lo, c] = nd.binary_closing(np.pad(q[:lo, c], 60), iterations=e.get('gap', 25))[60:-60]      # the picture closes it
    q = nd.binary_fill_holes(q | edge) & z
    if 'solid' in e: q |= np.asarray(Image.open(e['solid']).convert('L')) > 127
    l, n = nd.label(q, np.ones((3, 3))); k = np.bincount(l.ravel()); k[0] = 0
    return a, (k >= e.get('least', 60))[l]
def tint(e, a, f):
    """its colours as the picture's own beside its edge, each by the nearest ones there"""
    if 'own' not in e: return a
    o = load(e['own'])
    if e.get('shift'): o = np.pad(o, ((0, 0), (e['shift'], e['shift']), (0, 0)), mode='edge')
    x = slice(1190, 1199) if e['side'] else slice(241, 250); p, q, k = a[:, x], o[:, x], np.repeat(f[:, 1200:1201] if e['side'] else f[:, 238:239], 9, 1)
    k = k & (np.abs(p - q).max(2) < 26) & (nd.maximum_filter(q.max(2), 3) - nd.minimum_filter(q.max(2), 3) < 14)
    if k.sum() < 40: return a
    p, d = p[k], (q - p)[k]; r = a.copy(); ys, xs = np.nonzero(f); u, inv = np.unique((a[ys, xs] // 4).astype(int), axis=0, return_inverse=True)
    c = u * 4. + 2; w = np.exp(-((c[:, None] - p[None]) ** 2).sum(2) / (2 * 14. ** 2)); m = (w[..., None] * d[None]).sum(1) / (w.sum(1)[:, None] + 3)
    r[ys, xs] = (a[ys, xs] + m[inv.ravel()]).clip(0, 255); print('  tint', e['scene'], np.abs(m).max(0).round(1)); return r
class Big:
    def __init__(s, p):
        from spandrel import ModelLoader
        s.m = ModelLoader().load_from_file(p); assert s.m.scale == 4; s.m = s.m.cuda().eval().model.half()
    @torch.inference_mode()
    def __call__(s, a):
        x = torch.from_numpy(a / 255.).permute(2, 0, 1)[None].float().cuda(); q = NF.pad(x, (12,) * 4, mode='replicate')
        y = s.m(q.half()).float()[:, :, 48:-48, 48:-48]; d = NF.avg_pool2d(NF.pad(x - NF.avg_pool2d(y, 4), (1,) * 4, mode='replicate'), 3, 1)
        return (y + NF.interpolate(d, scale_factor=4, mode='bilinear', align_corners=False)).clamp(0, 1)[0].permute(1, 2, 0).cpu().numpy() * 255
def ramp(v, a, b): return np.clip((v - a) / (b - a), 0, 1)
def main():
    A = sys.argv; net = Big(A[A.index('--model') + 1]); prev = A[A.index('--preview') + 1] if '--preview' in A else None; out = []
    for e in json.load(open(A[1])):
        a, f = figure(e); a = tint(e, a, f); side = e['side']
        area = np.asarray(Image.open(e['area']).convert('L')).astype(np.float32) / 255 if 'area' in e else np.zeros(f.shape, np.float32)
        if not (f | (area > .5)).any(): print('nothing', e['scene'], side); continue
        ys, xs = np.nonzero(f | (area > .5)); px0, px1 = xs.min() / S - X0 - 3, xs.max() / S - X0 + 4; py0, py1 = ys.min() / S - 3, ys.max() / S + 4
        x0, x1, y0, y1 = int(np.floor(max(px0, -X0))), int(np.ceil(min(px1, 640 + X0))), int(max(0, py0)), int(min(480, np.ceil(py1)))
        big = lambda v, o: np.stack([nd.zoom(v[..., i], F / S, order=o, grid_mode=True, mode='nearest') for i in range(v.shape[2])], -1)
        cx0, cx1 = int((x0 + X0) // 2 * 3), min(1440, int(-(-(x1 + X0) // 2) * 3)); cy0, cy1 = y0 // 2 * 3, min(720, -(-y1 // 2) * 3)
        up = net(a[cy0:cy1, cx0:cx1]); w, h = (cx1 - cx0) * 2 // 3, (cy1 - cy0) * 2 // 3; x0, y0 = cx0 * 2 // 3 - X0, cy0 * 2 // 3
        rgb = np.asarray(Image.fromarray((up + .5).clip(0, 255).astype('u1')).resize((w * F, h * F), Image.Resampling.LANCZOS)).astype(np.uint32)
        def fine(m, r):
            m = nd.zoom(nd.gaussian_filter(m.astype(np.float32), r)[cy0:cy1, cx0:cx1], F / S, order=1, grid_mode=True, mode='nearest'); return np.clip((m - .5) * 3.2 + .5, 0, 1)
        al = fine(f, .8); X = x0 + (np.arange(w * F) + .5) / F; Y = y0 + (np.arange(h * F) + .5) / F
        X, Y = np.meshgrid(X, Y); inside = ramp(X, 638, 634) if side else ramp(X, 2, 6)          # 0 at its edge, 1 further in
        inside = np.where((X > 0) & (X < 640), inside, 0)
        if 'low' in e: inside *= 1 - ramp(Y, e['low'][0] - 1, e['low'][0] + 1)
        al = al * (1 - inside); al = np.maximum(al, nd.zoom(nd.gaussian_filter(nd.binary_erosion(area > .5, iterations=3).astype(np.float32), 1.2)[cy0:cy1, cx0:cx1], F / S, order=1, grid_mode=True, mode='nearest')) if 'area' in e else al
        if e.get('fade'): al *= ramp(X, 640 + X0 - 1, 640 + X0 - e['fade']) if side else ramp(X, -X0 + 1, -X0 + e['fade'])
        al = (al * 255 + .5).astype(np.uint32); al[al < 3] = 0
        px = (al << 24 | rgb[..., 0] << 16 | rgb[..., 1] << 8 | rgb[..., 2]).astype('<u4'); px[nd.maximum_filter(al, 7) == 0] = 0      # (beside it the colour stays: the game reads between the points)
        out.append((e['scene'], side, x0, y0, w, h, zlib.compress(px.tobytes(), 9))); print(out[-1][:6], len(out[-1][6]))
        if prev:
            k = al[..., None] / 255.; Image.fromarray((rgb * k + np.array([255, 0, 255]) * (1 - k)).astype('u1')).save(os.path.join(prev, 'side_%d_%d.png' % (e['scene'], side)))
    with open(A[2], 'wb') as o:
        o.write(b'TJSIDES1' + struct.pack('<I', len(out)))
        for r in out: o.write(struct.pack('<6iI', *r[:6], len(r[6])) + r[6])
main()
