"""A final level with every door open: the whole house, built from final rooms.

The final levels use 5 to 11 of the house's 15 rooms; the doors to the others
are closed (the room shells show a wall, the grid has no door cell). ALLROOMS,
the unused test level, has the plan of the whole house: all 15 rooms and the
doors between them. This builds level N with that plan:

- the rooms level N has keep everything (furniture, item spots, paths), with
  the room shell that has all of ALLROOMS' doors and ALLROOMS' door cells;
- the other rooms come from the final level whose version of that room has
  the shell matching ALLROOMS' doors best, with its furniture and spots.
Door records (which room a door leads to, and where) are ALLROOMS'.

usage: python tools/res/openhouse.py LEVEL [tj_data] [out.txt]
"""
import os, struct, sys
here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, here)
import wec
from allrooms import pack_levels, doors


def best_room(finals, kind, w, d, want, prefer=None):
    """(level, room) of the final room of this kind/size whose doors match `want` best."""
    best = None
    for li, f in enumerate(finals):
        for r in f['rooms']:
            if r['kind'] != kind or (r['w'], r['d']) != (w, d): continue
            score = (len(doors(r) ^ want), li != prefer)
            if best is None or score < best[0]: best = (score, li, r)
    return best[1], best[2]


def build(root, level):
    old = wec.decode(open(os.path.join(root, 'LEVELS', 'ALLROOMS.WEC'), 'rb').read(), True)
    finals = pack_levels(root)
    base = finals[level - 1]
    models, rooms = [], []

    def model(name):
        # one entry an object, as in the game's levels: the game keeps each
        # object's copy of its model in the slot of that entry
        models.append(name)
        return len(models) - 1

    for ar in old['rooms']:
        want = doors(ar)
        own = [r for r in base['rooms'] if r['kind'] == ar['kind']]
        _, shell_room = best_room(finals, ar['kind'], ar['w'], ar['d'], want)
        if own:
            src, src_models = own[0], base['models']
        else:
            li, src = best_room(finals, ar['kind'], ar['w'], ar['d'], want)
            src_models = finals[li]['models']
        shell_lv = next(f for f in finals if any(r is shell_room for r in f['rooms']))
        shell = shell_lv['models'][shell_room['objs'][0][0]]
        objs = [(model(shell),) + tuple(src['objs'][0][1:])]
        for o in src['objs'][1:]:
            objs.append((model(src_models[o[0]]),) + tuple(o[1:]))
        # cells: the room's own, its doors replaced by ALLROOMS' doors
        w, d = ar['w'], ar['d']
        grid_bytes = 8 * w * d
        data = bytearray(src['data'])
        cells = []
        for i in range(w * d):
            c = src['cells'][i]
            if c[0] & 1: c = (0, 0, 0, 0)
            a = ar['cells'][i]
            if a[0] & 1:
                # the door record, appended after the room's own data
                cell_at = 8 * i
                rec_at = grid_bytes + len(data)
                rec_src = 8 * i + a[2] - grid_bytes   # offset of the record in ALLROOMS' data
                data += ar['data'][rec_src:rec_src + 8]
                c = (a[0], a[1], rec_at - cell_at, a[3])
            cells.append(c)
        rooms.append(dict(w=w, d=d, kind=ar['kind'], objs=objs, cells=cells, data=bytes(data)))
    return dict(rooms=rooms, models=models, tail=base['tail'])


def main():
    level = int(sys.argv[1])
    root = os.path.join(sys.argv[2] if len(sys.argv) > 2 else os.path.join(here, '..', '..', 'tj_data'), 'RESOURCE')
    out = sys.argv[3] if len(sys.argv) > 3 else os.path.join(here, 'out', 'OPEN%d.txt' % level)
    lv = build(root, level)
    data = wec.encode(lv)
    assert wec.encode(wec.fromtext(wec.totext(lv))) == data
    open(out, 'w').write(wec.totext(lv, 'LEVEL%d with every door open' % level))
    print('written', out, len(data), 'bytes,', len(lv['models']), 'models')


if __name__ == '__main__':
    main()
