"""widen.py LEVEL.txt KIND ADD: ADD empty columns on each side of room KIND,
recomputing the cells' relative offsets (record = 8*idx + off - 8*w*d)."""
import sys
p, kind, add = sys.argv[1], sys.argv[2], int(sys.argv[3])
L = open(p, encoding='utf-8').read().split('\n')
i = L.index(f'room {kind}')
w, d = map(int, L[i + 1].split()[1:3])
W = w + 2 * add
L[i + 1] = f'size {W} {d}'
rows = [k for k in range(i, len(L)) if L[k].startswith('row ')][:d]
for r, k in enumerate(rows):
    cells = L[k].split()[1:]
    out = []
    for c, cell in enumerate(cells):
        if cell == '.': out.append(cell); continue
        f = [int(x, 16) for x in cell.split(':')]
        idx, nidx = r * w + c, r * W + c + add
        for j in (1, 2, 3):
            if f[j]: f[j] = (f[j] + 8 * (W * d - w * d) - 8 * (nidx - idx)) & 0xFFFF
        out.append(':'.join(f'{x:04x}' for x in f))
    L[k] = 'row ' + ' '.join(['.'] * add + out + ['.'] * add)
open(p, 'w', encoding='utf-8').write('\n'.join(L))
print(f'room {kind}: {w}x{d} -> {W}x{d}')
