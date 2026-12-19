"""Convert PlayStation TIM images to PNG.  python tim2png.py OUTDIR file.TIM ..."""
import os, struct, sys
from PIL import Image

def c15(v, stp_black=True):
    r = (v & 31) << 3; g = ((v >> 5) & 31) << 3; b = ((v >> 10) & 31) << 3
    a = 0 if v == 0 else 255
    return (r | r >> 5, g | g >> 5, b | b >> 5, a)

def tim_images(d, off=0):
    """Yield (name, Image) for the TIM at d[off:]."""
    magic, flags = struct.unpack_from('<II', d, off)
    if magic != 0x10: raise ValueError('not a TIM')
    pmode = flags & 7; has_clut = flags & 8
    p = off + 8
    cluts = []
    if has_clut:
        blen, x, y, w, h = struct.unpack_from('<IHHHH', d, p)
        vals = struct.unpack_from('<%dH' % (w * h), d, p + 12)
        cluts = [vals[i * w:(i + 1) * w] for i in range(h)]
        p += blen
    blen, x, y, w, h = struct.unpack_from('<IHHHH', d, p)
    px = d[p + 12:p + blen]
    if pmode == 0:  # 4bpp
        W = w * 4
        idx = [(b >> s) & 15 for b in px for s in (0, 4)]
    elif pmode == 1:
        W = w * 2; idx = list(px)
    elif pmode == 2:
        W = w; v = struct.unpack('<%dH' % (len(px) // 2), px)
        img = Image.new('RGBA', (W, h)); img.putdata([c15(c) for c in v[:W * h]])
        yield '', img; return
    elif pmode == 3:
        W = (w * 2) // 3
        img = Image.frombytes('RGB', (W, h), px[:W * h * 3]); yield '', img; return
    else:
        raise ValueError('pixel mode %d' % pmode)
    for ci, clut in enumerate(cluts or [None]):
        img = Image.new('RGBA', (W, h))
        if clut is None:
            img.putdata([(i * 17, i * 17, i * 17, 255) for i in idx[:W * h]])
        else:
            pal = [c15(c) for c in clut]
            img.putdata([pal[i] if i < len(pal) else (0, 0, 0, 0) for i in idx[:W * h]])
        yield ('' if len(cluts) <= 1 else '_clut%d' % ci), img
        if ci >= 15: break

if __name__ == '__main__':
    out = sys.argv[1]; os.makedirs(out, exist_ok=True)
    for f in sys.argv[2:]:
        d = open(f, 'rb').read()
        base = os.path.splitext(os.path.basename(f))[0]
        try:
            for suffix, img in tim_images(d):
                path = os.path.join(out, base + suffix + '.png'); img.save(path)
                print(path, img.size)
        except Exception as e:
            print(f, 'skipped:', e)
