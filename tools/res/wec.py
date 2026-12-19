"""Tom and Jerry in House Trap level files (.WEC) <-> readable text.

  python wec.py totext LEVEL.WEC > LEVEL.txt
  python wec.py tobin  LEVEL.txt   LEVEL.WEC
  python wec.py check  FILE.WEC ...      (decode + encode must give the same bytes)

Layout of a .WEC (little endian):
  u32 offsets[rooms + 1]      room sections, then the model-name table
  room: u16 width, u16 depth  floor grid in tiles
        u8 objects, u8 kind   number of objects, which room of the house (0-14)
        u16 grid              offset of the grid from the room start (= 8 + 12 * objects)
        objects[]             u16 model (index into the name table), s16 x, y, z, s16 a, b
        grid[depth][width]    8 bytes a cell: u16 flags + 3 x u16; when flags bit 0 is
                              set, the u16 at +4 is an offset from the cell to a record
                              in the data after the grid (doors and entry points)
        data                  the records the cells point to
  names: u32 offset[models] (from the file start), then the names, NUL-terminated
The old format of ALLROOMS.WEC has 10-byte objects (no b).
"""
import struct, sys


def decode(d, old=False):
    first = struct.unpack_from('<I', d, 0)[0]
    n = (first - 4) // 4
    offs = list(struct.unpack_from('<%dI' % (n + 1), d, 0))
    names_at = offs[n]
    obj_size = 10 if old else 12
    # model names
    first_name = struct.unpack_from('<I', d, names_at)[0]
    count = (first_name - names_at) // 4
    name_offs = struct.unpack_from('<%dI' % count, d, names_at)
    models = []
    for o in name_offs:
        e = d.index(b'\0', o)
        models.append(d[o:e].decode('ascii'))
    end_names = d.index(b'\0', name_offs[-1]) + 1
    tail = d[end_names:]
    rooms = []
    for r in range(n):
        a, b = offs[r], (offs[r + 1] if r + 1 <= n else len(d))
        w, dp, cnt, kind, grid = struct.unpack_from('<HHBBH', d, a)
        objs = []
        for i in range(cnt):
            if old:
                m, x, y, z, ang = struct.unpack_from('<Hhhhh', d, a + 8 + 10 * i)
                objs.append((m, x, y, z, ang, 0))
            else:
                objs.append(struct.unpack_from('<Hhhhhh', d, a + 8 + 12 * i))
        g = a + grid
        cells = [struct.unpack_from('<4H', d, g + 8 * i) for i in range(w * dp)]
        data = d[g + 8 * w * dp:b]
        rooms.append(dict(w=w, d=dp, kind=kind, grid=grid, objs=objs, cells=cells, data=data,
                          gridpad=d[a + 8 + obj_size * cnt:g]))
    return dict(rooms=rooms, models=models, tail=tail)


def encode(lv):
    rooms = lv['rooms']
    n = len(rooms)
    out = bytearray(4 * (n + 1))
    offs = []
    for rm in rooms:
        while len(out) % 4: out += b'\0'
        offs.append(len(out))
        cnt = len(rm['objs'])
        grid = 8 + 12 * cnt + len(rm.get('gridpad', b''))
        out += struct.pack('<HHBBH', rm['w'], rm['d'], cnt, rm['kind'], grid)
        for o in rm['objs']:
            out += struct.pack('<Hhhhhh', *o)
        out += rm.get('gridpad', b'')
        for c in rm['cells']:
            out += struct.pack('<4H', *c)
        out += rm['data']
    while len(out) % 4: out += b'\0'
    offs.append(len(out))
    struct.pack_into('<%dI' % (n + 1), out, 0, *offs)
    names_at = len(out)
    out += bytes(4 * len(lv['models']))
    for i, m in enumerate(lv['models']):
        struct.pack_into('<I', out, names_at + 4 * i, len(out))
        out += m.encode('ascii') + b'\0'
    out += lv['tail']
    return bytes(out)


def model_labels(models):
    """Names as the text shows them: a name listed twice gets :2, :3..."""
    seen, out = {}, []
    for m in models:
        seen[m] = seen.get(m, 0) + 1
        out.append(m if seen[m] == 1 else '%s:%d' % (m, seen[m]))
    return out


def totext(lv, title=''):
    L = []
    L.append('# Tom and Jerry in House Trap - level %s' % title)
    L.append('# The game builds the level from this file. Lines starting with # are')
    L.append('# comments. Delete the file to get the original level back.')
    L.append('#')
    L.append('# model NAME                  a model the rooms use (GRAPHICS\\GAME\\NAME.S3D)')
    L.append('# room KIND                   a room of the house (0-14), then:')
    L.append('#   size WIDTH DEPTH          its floor grid, in tiles')
    L.append('#   object MODEL X Y Z A B    a model placed in the room (the first is the room itself)')
    L.append('#   row CELL CELL ...         one line per row of the floor grid, front to back;')
    L.append('#                             "." = empty, else four hex words: flags:a:b:c')
    L.append('#   data HEX ...              the records door cells point to (offsets are')
    L.append('#                             relative to the cell, so they stay valid)')
    L.append('')
    labels = model_labels(lv['models'])
    for m in labels:
        L.append('model %s' % m)
    for i, rm in enumerate(lv['rooms']):
        L.append('')
        L.append('room %d' % rm['kind'])
        L.append('size %d %d' % (rm['w'], rm['d']))
        for o in rm['objs']:
            L.append('object %s %d %d %d %d %d' % ((labels[o[0]],) + tuple(o[1:])))
        for r in range(rm['d']):
            row = rm['cells'][r * rm['w']:(r + 1) * rm['w']]
            L.append('row ' + ' '.join('.' if c == (0, 0, 0, 0) else '%04x:%04x:%04x:%04x' % c
                                       for c in row))
        for k in range(0, len(rm['data']), 32):
            L.append('data ' + rm['data'][k:k + 32].hex())
    if lv['tail']:
        L.append('')
        L.append('tail ' + lv['tail'].hex())
    return '\n'.join(L) + '\n'


def fromtext(text):
    models, rooms, tail = [], [], b''
    rm = None
    for line in text.splitlines():
        t = line.split('#', 1)[0].split()
        if not t: continue
        k = t[0]
        if k == 'model':
            models.append(t[1])
        elif k == 'room':
            rm = dict(kind=int(t[1]), w=0, d=0, objs=[], cells=[], data=b'')
            rooms.append(rm)
        elif k == 'size':
            rm['w'], rm['d'] = int(t[1]), int(t[2])
        elif k == 'object':
            if t[1] not in models: models.append(t[1])
            rm['objs'].append((models.index(t[1]),) + tuple(int(v) for v in t[2:7]))
        elif k == 'row':
            for c in t[1:]:
                rm['cells'].append((0, 0, 0, 0) if c == '.' else tuple(int(v, 16) for v in c.split(':')))
        elif k == 'data':
            rm['data'] += bytes.fromhex(''.join(t[1:]))
        elif k == 'tail':
            tail += bytes.fromhex(''.join(t[1:]))
        else:
            raise ValueError('unknown line: ' + line)
    return dict(models=[m.split(':')[0] for m in models], rooms=rooms, tail=tail)


if __name__ == '__main__':
    cmd = sys.argv[1]
    if cmd == 'totext':
        d = open(sys.argv[2], 'rb').read()
        sys.stdout.write(totext(decode(d, 'ALLROOMS' in sys.argv[2].upper()), sys.argv[2]))
    elif cmd == 'tobin':
        open(sys.argv[3], 'wb').write(encode(fromtext(open(sys.argv[2]).read())))
    elif cmd == 'check':
        for f in sys.argv[2:]:
            d = open(f, 'rb').read()
            old = 'ALLROOMS' in f.upper()
            lv = decode(d, old)
            e = encode(fromtext(totext(lv)))
            ok = e == d
            if not ok:
                k = next((i for i in range(min(len(e), len(d))) if e[i] != d[i]), None)
                print(f, 'DIFF at', k, len(e), len(d))
            else:
                print(f, 'ok', len(d), 'rooms', len(lv['rooms']), 'models', len(lv['models']))
