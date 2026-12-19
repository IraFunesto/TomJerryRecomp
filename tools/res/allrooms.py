"""Make ALLROOMS.WEC, the unused pre-release test level, loadable by the final game.

ALLROOMS has one of each of the 15 room kinds, linked by doors, in the older
level format (10-byte objects) and with pre-release model names. This writes
it in the final format, as level text (see plugins/tomjerry_levels.c):

- objects get the sixth field (0, as most final objects have);
- model names the final game no longer has are mapped to their final models:
  each room shell to the final shell of the same kind and size whose doors
  match best, furniture to its renamed model (fridge -> frimain, ...);
- the item spots of that final room (grid cells with flag 0x0004) are copied
  where the cell is free, so there are things to pick up.
The doors, rooms and furniture placement are ALLROOMS' own.

usage: python tools/res/allrooms.py [tj_data] [out.txt]
"""
import os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import wec

FURNITURE = {'matress': 'kmatress', 'fridge': 'frimain', 'longunit': 'units01',
             'trunkc': 'trunkclo', 'studydsk': 'studydes'}


def pack_levels(root):
    """The 15 final levels as the game has them (from the pack CONGAME.BIN)."""
    ovl = open(os.path.join(root, 'GAME.OVL'), 'rb').read()
    pack = open(os.path.join(root, 'GRAPHICS', 'GAME', 'CONGAME.BIN'), 'rb').read()
    out = []
    t = 0x80065D8E - 0x8003BD40
    while True:
        res, off, size = struct.unpack_from('<hII', ovl, t)
        if res == -1: break
        if 87 <= res <= 101: out.append(wec.decode(pack[off:off + size]))
        t += 12
    return out


def doors(room):
    return {i for i, c in enumerate(room['cells']) if c[0] & 1}


def convert(root):
    lv = wec.decode(open(os.path.join(root, 'LEVELS', 'ALLROOMS.WEC'), 'rb').read(), True)
    finals = [(f, r) for f in pack_levels(root) for r in f['rooms']]
    models = list(lv['models'])
    for room in lv['rooms']:
        shell = room['objs'][0][0]
        best = None
        for f, r in finals:
            if r['kind'] != room['kind'] or (r['w'], r['d']) != (room['w'], room['d']): continue
            score = len(doors(r) ^ doors(room))
            if best is None or score < best[0]: best = (score, f, r)
        if not best:
            raise SystemExit('no final room for kind %d' % room['kind'])
        _, f, r = best
        models[shell] = f['models'][r['objs'][0][0]]
        cells = list(room['cells'])
        for i, c in enumerate(r['cells']):
            if c[0] & 0x0004 and not c[0] & 1 and cells[i] == (0, 0, 0, 0):
                cells[i] = (c[0], 0, 0, 0)
        room['cells'] = cells
    lv['models'] = [FURNITURE.get(m, m) for m in models]
    for m in lv['models']:
        if not os.path.exists(os.path.join(root, 'GRAPHICS', 'GAME', m.upper() + '.S3D')):
            raise SystemExit('model %s not on the disc' % m)
    return lv


def main():
    root = os.path.join(sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, '..', '..', 'tj_data'), 'RESOURCE')
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, 'out', 'ALLROOMS.txt')
    lv = convert(root)
    data = wec.encode(lv)
    back = wec.encode(wec.fromtext(wec.totext(lv)))
    assert back == data, 'text round trip'
    open(out, 'w').write(wec.totext(lv, 'ALLROOMS (pre-release test level, converted to the final format)'))
    print('written', out, len(data), 'bytes')


if __name__ == '__main__':
    main()
