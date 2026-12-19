"""VILLA: a new house for Tom and Jerry, 12 large rooms.

  python villa.py            writes tj_data/RESOURCE/LEVELS/VILLA/ and the
                             room models VL_*.S3D in it
  python villa.py --preview  also draws every room (villa_preview.png)

          kitchen -- dining --- study --- games         nursery
             |          |         |          |           |    |
          laundry -- LIVING --- hall --- garden       landing-bedroom
                                  |                      |  |
                                  +---(up the stairs)----+  bathroom
"""
import os, struct, sys
from roomkit import *

HERE = os.path.dirname(os.path.abspath(__file__))
LEVELS = os.path.join(HERE, '..', '..', 'tj_data', 'RESOURCE', 'LEVELS')
NAME = 'VILLA'
KIND = dict(hall=0, kitchen=1, living=2, dining=3, laundry=4, games=5, study=6, garden=7, landing=10,
            bedroom=11, nursery=12, bathroom=13)
T = 87

# ---- the looks: wall slices (shell, from x, to x) of every room ----------------
# shell: width in cells, z of its back wall
SHELL = dict(LIVING01=(30, 307), HALL06=(20, 252), WASHRM01=(20, 255), KITCHN04=(30, 339), DINROOM=(25, 339),
             STUDY03=(20, 254), GAMERM03=(25, 339), GARDEN06=(30, 522), LNDING09=(20, 249), BEDRM08=(25, 297),
             NURSERY8=(20, 254), BATHRM07=(20, 254))
# d: rows; back: shell; fill: the panel repeated along the wall; door: its doorway; floor: checker; prop: what one sees through a door
LOOK = dict(
    living=dict(d=7, back='LIVING01', fill=(560, 722), door=(738, 1057), floor=('8282b4', '8c8cbe'), prop='SOFA'),
    hall=dict(d=6, back='HALL06', fill=(169, 339), door=(478, 797), floor=('b8986e', 'af9069'), prop='PHONETAB'),
    laundry=dict(d=6, back='WASHRM01', fill=(172, 341), door=(479, 798), floor=('7f975a', '778d53'), prop='WASHMACH'),
    kitchen=dict(d=8, back='KITCHN04', fill=(178, 348), door=(649, 968), floor=('c8c8d4', '99adca'), prop='KITSHELV'),
    dining=dict(d=8, back='DINROOM', fill=(382, 551), door=None, floor=('b89060', 'a9834f'), prop='DDRESSER'),
    study=dict(d=6, back='STUDY03', fill=(-292, -103), door=(389, 714), floor=('b8986e', 'af9069'), prop='STUDYDES'),
    games=dict(d=8, back='GAMERM03', fill=(43, 213), door=(-918, -599), floor=('4a8f69', '468663'), prop='GUMBALL'),
    garden=dict(d=12, back='GARDEN06', fill=(-136, 33), door=None, floor=('00c800', '00b400'), prop='FIRTREE'),
    landing=dict(d=6, back='LNDING09', fill=(340, 509), door=(-197, 124), floor=('b8986e', 'af9069'), prop='PLANT1'),
    bedroom=dict(d=7, back='BEDRM08', fill=(-974, -804), door=(-663, -344), floor=('eb93b2', 'e888aa'), prop='BEDSIDET'),
    nursery=dict(d=6, back='NURSERY8', fill=(-678, -406), door=None, floor=('7cb7d5', '72a9c5'), prop='DRAWERS'),
    bathroom=dict(d=6, back='BATHRM07', fill=(357, 527), door=(-113, 205), floor=('72cbb7', '8af6de'), prop='TOILET'))


def slab(shell, a, b, deep=35, view=None, front=12):
    """a slice of a shell's back wall, from x = 0, its face at z = 0; deep:
    how far behind the wall its parts may go; view: (from, to, z) also the
    scenery behind a window"""
    w, z = SHELL[shell]
    fs = clip(only(faces(shell), 2, z - front, z + deep), 0, a, b)
    if view:
        fs += clip(only(faces(shell), 2, z + deep, z + view[2]), 0, view[0], view[1])
    return move(fs, -a, 0, -z)


def side(shell, which, hw, scenery=False):
    """a side wall of a shell, moved to the wall of a room hw wide each way.
    which: 'L' or 'R', 'ML'/'MR' the mirror image of the other one's"""
    src = which if len(which) == 1 else 'L'if which == 'MR' else 'R'
    sw = SHELL[shell][0] * T / 2
    sg = -1 if src == 'L' else 1
    d = SHELL[shell][1]
    out = []
    for f in faces(shell):
        xs, zs = [sg * p[0] for p in f[0]], [p[2] for p in f[0]]
        if min(xs) < sw - 46 - (45 if scenery else 0):
            continue
        front = max(zs) < -d + 12 and max(xs) < sw + 90          # the brick end of the wall
        if front or max(xs) <= sw + 32 and max(zs) <= d + 45 or scenery:
            out.append(f)
    out = move(out, -sg * sw)
    if len(which) == 2:
        out = mirror(out)
        sg = -sg
    return move(out, sg * hw)


class Room:
    def __init__(self, name, w):
        self.name, self.w, self.look = name, w, LOOK[name]
        self.d, self.kind = self.look['d'], KIND[name]
        self.hw, self.hd = (w * T) / 2, (self.d * T) / 2
        self.zb = SHELL[self.look['back']][1]
        self.obj, self.cell, self.data, self.shell = [], {}, bytearray(), []
        self.mods, self.gaps, self.pieces, self.tiles, self.low = [], [], [], [], []
        self.ox, self.oz = (w * T) >> 1, (self.d * T) >> 1
        self.links = []

    def X(self, col):
        return round(col * T - self.hw)

    # ---- furniture
    def put(self, model, col, z, y=0, a=0, block=True):
        self.obj.append([model, self.X(col), y, z, a, 0])
        if block:
            self._block(model, self.X(col), z, a)
        return self

    def at_wall(self, model, x, z, y=0, a=0, block=True):
        self.obj.append([model, round(x), y, z, a, 0])
        if block:
            self._block(model, x, z, a)

    def _block(self, model, x, z, a):
        P = [q for f in turn(faces(model), a) for q in f[0]]
        x0, x1 = min(p[0] for p in P) + x, max(p[0] for p in P) + x
        z0, z1 = min(p[2] for p in P) + z, max(p[2] for p in P) + z
        for r in range(self.d):
            for c in range(self.w):
                cx, cz = c * T - self.ox + 43, r * T - self.oz + 43
                if x0 - 15 < cx < x1 + 15 and z0 - 15 < cz < z1 + 15:
                    self.flag(c, r, 0x80)

    def flag(self, c, r, f):
        self.cell.setdefault((c, r), [0, 0, 0, 0])[0] |= f

    def spot(self, *cr, special=False):
        for c, r in cr:
            c, r = min(((x, z) for x in range(1, self.w - 1) for z in range(1, self.d - 1) if (x, z) not in self.cell),
                       key=lambda q: (q[0] - c) ** 2 + (q[1] - r) ** 2)       # the nearest free cell
            self.flag(c, r, 0x8004 if special else 4)

    def route(self, pts):
        """where the room's moving thing (vacuum cleaner, mower) drives round:
        points (x, z); the game looks for the route nearest to it, kept at a cell"""
        c, r = int((pts[0][0] + self.ox) // T), int((pts[0][1] + self.oz) // T)
        t = self.cell.setdefault((c, r), [0, 0, 0, 0])
        t[0] |= 2
        t[3] = ('rec', struct.pack('<HH', len(pts), 0) + b''.join(struct.pack('<hhhh', round(x), round(z), round(x), round(z)) for x, z in pts))

    def stamp(self, level, model, col, near=0):
        """a live piece of furniture (telly, radio, bed...) of another level with
        the floor cells that make it work, its centre near column col"""
        src = read_room(level, self.kind if near == 0 else near)
        i, o = next((i, o) for i, o in enumerate(src['obj']) if o[0].upper() == model)
        sox = (src['w'] * T) >> 1
        k = round((self.X(col) - o[1]) / T + (self.ox - sox) / T)
        dx = k * T - self.ox + sox
        n = len(self.obj) + 1
        self.obj.append([model, o[1] + dx, o[2], o[3], o[4], o[5]])
        for (c, r), v in src['cell'].items():
            if v[0] & 1:
                continue
            for fld, bits in ((1, 0x18), (2, 0x60)):
                if not v[fld]:
                    continue
                at = 8 * (r * src['w'] + c) + v[fld] - 8 * src['w'] * src['d']
                if at < 0 or at + 4 > len(src['data']):
                    continue
                ob, p, q = struct.unpack_from('<HBB', src['data'], at)
                if ob != i or not (0 <= c + k < self.w and r < self.d):
                    continue
                t = self.cell.setdefault((c + k, r), [0, 0, 0, 0])
                t[0] |= v[0] & bits
                t[fld] = ('rec', struct.pack('<HBB', n, p, q))
        self._block(model, o[1] + dx, o[3], o[4])
        return dx

    # ---- walls
    def wall(self, x, fs, width):
        """a piece of the back wall from x on"""
        self.mods.append((x, x + width))
        self.shell += move(fs, x, 0, self.zb)

    def opening(self, x0, x1):
        self.mods.append((x0, x1))

    def door_back(self, col, y=0):
        a, b = self.look['door']
        fs = slab(self.look['back'], a, b)
        x = self.X(col) - (b - a) / 2
        self.mods.append((x, x + b - a))
        self.shell += move(fs, x, y, self.zb)

    def fill(self, panels=None):
        """the wall left over: the room's panel, or panels [(to column, shell, a, b)]"""
        lk = self.look
        panels = panels or [(self.w, lk['back'], *lk['fill'])]
        x = -self.hw
        for to, shell, a, b in panels:
            end = self.X(to)
            cuts = sorted(m for m in self.mods if m[1] > x and m[0] < end)
            for m0, m1 in cuts + [(end, end)]:
                while x < m0 - 1:
                    w = min(b - a, m0 - x)
                    self.shell += move(slab(shell, a, a + w), x, 0, self.zb)
                    x += w
                x = max(x, m1)
            x = max(x, end) if not cuts or cuts[-1][1] <= end else cuts[-1][1]

    def sides(self, left, right, scenery=''):
        for s, spec in (('L', left), ('R', right)):
            if spec == 'plain':     # the back wall's panel turned round
                a, b = self.look['fill']
                z, fs = -self.zb, []
                while z < self.zb - 1:
                    w = min(b - a, self.zb - z)
                    fs += move(slab(self.look['back'], a, a + w), z)
                    z += w
                # seen from the room: turned a quarter to the left or right
                fs = turn(fs, -90 if s == 'L' else 90)
                self.shell += move(fs, (-1 if s == 'L' else 1) * (self.hw - 12))
                self.shell += brick(s, self.hw, self.hd)
            else:
                self.shell += side(self.look['back'], spec, self.hw, s in scenery)


def brick(s, hw, hd):
    """the cut end of a side wall, in front (living room's)"""
    fs = [f for f in faces('LIVING01') if max(p[2] for p in f[0]) < -280 and min(p[0] for p in f[0]) > 1255 and max(p[0] for p in f[0]) < 1400]
    fs = move(fs, -1305, 0, 291 - hd)
    return move(mirror(fs) if s == 'L' else fs, -hw if s == 'L' else hw)


# ---- the game's own levels, for the live furniture -----------------------------
_rooms = {}


def read_room(level, kind):
    if (level, kind) in _rooms:
        return _rooms[level, kind]
    cur = None
    name = level if isinstance(level, str) else 'LEVEL%d' % level
    path = os.path.join(LEVELS, name, name + '.txt')
    for l in open(path):
        p = l.split('#')[0].split()
        if not p:
            continue
        if p[0] == 'room':
            cur = dict(w=0, d=0, obj=[], cell={}, data=b'', rows=0)
            _rooms[level, int(p[1])] = cur
        elif cur is None:
            continue
        elif p[0] == 'size':
            cur['w'], cur['d'] = int(p[1]), int(p[2])
        elif p[0] == 'object':
            cur['obj'].append((p[1].split(':')[0], *map(int, p[2:])))
        elif p[0] == 'row':
            for c, v in enumerate(p[1:]):
                if v != '.':
                    cur['cell'][c, cur['rows']] = [int(x, 16) for x in v.split(':')]
            cur['rows'] += 1
        elif p[0] == 'data':
            cur['data'] += bytes.fromhex(p[1])
    return _rooms[level, kind]


# ---- doors ---------------------------------------------------------------------
def rows_of(room, side_):
    """the rows of a side doorway: the three under the shell's opening"""
    mid = {'living': -57, 'hall': -44, 'laundry': -15, 'kitchen': -42, 'dining': 42, 'study': -28, 'games': -127,
           'garden': -29, 'landing': -49, 'bedroom': 0}[room.name]
    r = round((mid + room.oz - 43) / T)
    return [r - 1, r, r + 1]


def door_cells(room, where, col):
    """(cells, arrival x, z)"""
    if where in 'LR':
        rs = rows_of(room, where)
        c = 0 if where == 'L' else room.w - 1
        return [(c, r) for r in rs], (-1 if where == 'L' else 1) * (room.ox - 1), rs[1] * T - room.oz + 43
    r = room.d - 1 if where == 'B' else 0
    c = int(col)
    return [(c - 1, r), (c, r), (c + 1, r)], c * T - room.ox + 43, (1 if where == 'B' else -1) * (room.oz - 1)


def inset(fs):
    """keep clear of the last texel row and column (transparent in the garden's boards)"""
    out = []
    for p, u, tp, cl in fs:
        if cl in (0x7f, 0xbc, 0xfc):
            for a in (0, 1):
                lo, hi = min(q[a] for q in u), max(q[a] for q in u)
                if hi - lo > 8:
                    k, m = 1 - 4 / (hi - lo), (lo + hi) / 2
                    u = [tuple(m + (v - m) * k if i == a else v for i, v in enumerate(q)) for q in u]
        out.append((p, u, tp, cl))
    return out


def straighten(fs):
    """the boards stand a few units out of line: cracks once they are cut and put side by side"""
    f = lambda q: (-1273.0 if abs(q[0] + 1283) < 18 else q[0], q[1], 522.0 if abs(q[2] - 525) < 9 else q[2])
    return [([f(q) for q in p], u, tp, cl) for p, u, tp, cl in fs]


faces('GARDEN06')[:] = straighten(inset(faces('GARDEN06')))

def sky(x0, z0, x1, z1, y0=-500, y1=-60):
    """plain sky behind a window, far enough not to end inside it (both sides)"""
    tp, cl, u, v = solid(hexrgb('a8b0f0'))
    uv = (float(u), float(v))
    q = [(x0, y0, z0), (x1, y0, z1), (x0, y1, z0), (x1, y1, z1)]
    return [(q, [uv] * 4, tp, cl), ([q[1], q[0], q[3], q[2]], [uv] * 4, tp, cl)]


rooms = {}


def room(name, w):
    rooms[name] = Room(name, w)
    return rooms[name]


# textures of the free pieces: (tile, tpage, clut, u0, v0, u1, v1)
WOOD = (128, 0x2c0e, 0x02bc, 141, 53, 182, 102)
LAVENDER = (150, 0x2c0b, 0x0d3f, 80, 236, 127, 253)
WATER = (200, 0x2c0b, 0x0cbf, 160, 149, 193, 168)
PANEL = (170, 0x2c0e, 0x097f, 197, 193, 225, 221)
ABC = [(130, 0x2c09, 0x063e, 176, v, 190, v + 14) for v in (41, 57, 73)]
YELLOW = (87, 0x2c09, 0x0b7f, 72, 113, 78, 119)


TILES = (170, 0x240d, 0x05bd, 144, 51, 169, 85)


def box(kind, r, c0, c1, z0, z1, h0, h1, t):
    """a ramp, stairs or block from column c0 to c1 (height h0 -> h1)"""
    xa, xb = r.X(c0), r.X(c1)
    if z1 > r.zb - 10:       # against the back wall: on to the room's end, or one falls behind it at a door
        z1 = round(r.hd) + 25
    q = [(xa, -h0, z1), (xb, -h1, z1), (xa, -h0, z0), (xb, -h1, z0)]
    r.pieces.append('%s %d  %s  %g 0x%04x 0x%04x %d %d %d %d' % (
        kind, r.kind, '  '.join('%g %g %g' % p for p in q), *t))


# ============================ the rooms ==========================================
living = room('living', 40)          # the game starts here (its code says so)
r = living
r.wall(r.X(2.6), slab('LIVING01', -1060, -700), 360)
fx = -160                             # the game puts Jerry at x -400: left of the table, as in its own levels
r.opening(fx - 268, fx + 268)
r.wall(r.X(25), slab('LIVING01', 300, 540), 240)
r.door_back(30.5)
r.wall(r.X(33.6), slab('LIVING01', -1060, -700), 360)
r.fill()
r.sides('L', 'R')
r.at_wall('FIRE07', fx, 266)
r.stamp(2, 'TELLY', 13.4)
r.put('PLANT1', 0.95, 259).put('SOFA', 4.8, 199).put('BIGLAMP', 8.4, 250)
r.stamp(2, 'RADIOTAB', 23.3)
r.put('RUG02', 18.2, -58, block=False).put('COFTABLE', 18.2, -86)
r.put('PLANT1', 10.3, 259).put('SOFA', 35.7, 199).put('BIGLAMP', 39.1, 250)
r.put('RUG01', 35.7, -20, block=False).put('SHOERACK', 26.9, 262)

hall = room('hall', 30)
r = hall
UP = 150                              # how high the stairs go
r.door_back(5.5)
r.door_back(18.5, -UP)
r.fill()
r.sides('ML', 'MR')
r.put('HALLRUG', 13, -60, block=False).put('PHONETAB', 1.6, 172).put('GRANDCLK', 8.5, 226)
box('stairs', r, 10, 16, 85, 252, 0, UP, LAVENDER)
box('block', r, 16, 21, 85, 252, UP, UP, LAVENDER)
r.put('COAT', 25, 227, -294, block=False).put('SHOERACK', 22.6, 215).put('ELEFOOT', 26.2, 205, -15)
r.put('PLANT1', 29, 195)

laundry = room('laundry', 26)
r = laundry
r.door_back(20.5)
dx = r.stamp(2, 'IRONBD', 12.2)
r.wall(dx - 345, slab('WASHRM01', -345, 95, 160, None, 30), 440)
r.fill()
r.sides('ML', 'MR', 'L')
r.put('WASHMACH', 2.6, 170).put('WASHMACH', 4.8, 170).put('LBASKET', 7.2, 182)
r.put('WSHELFFI', 16, 160, 0).put('WSHELFFI', 17.6, 160).put('CHORSE', 23.7, 120, a=330)
r.put('WASHLINE', 6, -243, -311, 18, False).put('WASHLINE', 16, -243, -311, -18, False)

kitchen = room('kitchen', 36)
r = kitchen
wx = r.X(21.5)
r.wall(wx - 240, slab('KITCHN04', -495, -15, 40, (-760, 260, 140)), 480)
for k in (-2, -1, 1, 2):               # the view out of the window goes on to both sides
    r.shell += move(clip(only(faces('KITCHN04'), 2, 339 + 100, 339 + 140), 0, -475, -58), wx - 240 + 495 + 417 * k, 0, r.zb - 339)
r.shell += sky(wx - 700, r.zb + 160, wx + 900, r.zb + 160)
r.fill([(15, 'KITCHN04', -933, -763), (36, 'KITCHN04', 178, 348)])
r.sides('plain', 'MR')
r.at_wall('UNITS01', wx + 298, 248)
r.put('TCUPBORD', 3.1, 250)
r.stamp(2, 'FRIMAIN', 7.4)
r.put('SWBIN', 9.6, 270).put('KITSHELV', 12, 270).put('KITSHELV', 34, 270)
r.put('GRDNTABL', 4.2, -110).put('PLANT1', 1, -20)

dining = room('dining', 34)
r = dining
r.wall(r.X(17) - 254, slab('DINROOM', -296, 212), 508)
r.fill()
r.sides('ML', 'R')
r.put('CANDLE', 17, 16, -204, block=False).put('DINTABLE', 17, -2)
r.stamp(2, 'VACUUM', 17.4)
# its route round the table is made by the bake (tjedit --bake), for this table
r.put('DDRESSER', 9, 262).put('DDRESSER', 25, 262)
r.put('PLANT1', 1.6, 262).put('GRANDCLK', 29, 290).put('PLANT1', 32.4, 262)

study = room('study', 28)
r = study
r.wall(r.X(0.6), slab('STUDY03', 84, 389), 305)
r.wall(r.X(23.6), slab('STUDY03', 84, 389), 305)
r.fill()
r.sides('L', 'MR')
r.put('STUDYDES', 9, 140).put('OSCARSHE', 14.6, 200, -1)
r.put('SOFA', 19.4, 140).put('BIGLAMP', 23, 185).put('PLANT1', 5.4, 185)
r.put('RUG02', 19.4, -60, block=False)

games = room('games', 36)
r = games
r.fill()
r.sides('ML', 'MR', 'R')
r.put('TRUNKF', 2.4, 200, a=36).put('CUEHOLDE', 9.5, 304).put('POOLTAB1', 14, 0).put('GUMBALL', 18.6, 285)
H = 70                                # the raised corner
box('block', r, 24, 35.4, 90, 339, H, H, WOOD)
box('ramp', r, 21.5, 24, 150, 300, 0, H, WOOD)
r.put('SOFA', 28, 215, -H).put('BIGLAMP', 24.8, 290, -H).put('RADIOTAB', 31.9, 270, -H).put('GRDNTABL', 33.6, 170, -H)

garden = room('garden', 56)
r = garden
# the house (its side wall's planks, turned to face us) with the games room's door
def planks(a, b):
    fs = clip([f for f in faces('GARDEN06') if all(-1300 < p[0] < -1266 for p in f[0])], 2, a, b)
    return move(turn(move(fs, 1273), 90 if True else 0), 0)
def facing(fs):     # the turn must leave the wall's front towards us
    (p, u, tp, cl) = max(fs, key=lambda f: np.ptp([q[0] for q in f[0]]))
    n = np.cross(np.subtract(p[1], p[0]), np.subtract(p[2], p[0]))
    return n[2]
pl = planks(-496, -156)
x0 = min(q[0] for f in pl for q in f[0])
pl = move(pl, -x0)
door = planks(-330, 280)
x = -r.hw
EDGE = r.X(16.4)
dm = r.X(8.5)
for a, b in ((x, dm - 127), (dm + 127, EDGE)):
    while a < b - 1:
        w = min(333, b - a)
        r.shell += move(clip(pl, 0, 0, min(340, w + 7)), a, 0, r.zb)      # over the next one: no seam
        a += w
r.opening(-r.hw, EDGE)
r.wall(r.X(26), slab('GARDEN06', -1272, -930), 342)
r.wall(r.X(44), slab('GARDEN06', 376, 679), 303)
r.fill()
r.shell += clip(move(slab('HALL06', 478, 797), dm - 159, 0, r.zb), 1, -339, 10)
r.sides('L', 'R')
corner = lambda p: max(q[0] for q in p) < -r.hw + 60 and min(q[2] for q in p) > 340
r.shell = [f for f in r.shell if not (corner(f[0]) and max(q[0] for q in f[0]) < -r.hw + 34 and np.ptp([q[0] for q in f[0]]) < 6)]
wing = clip([f for f in faces('GARDEN06') if all(-1300 < p[0] < -1266 for p in f[0])], 2, -356, -156)
r.shell += move(wing, 1305 - r.hw, 0, 353 + 326)
r.shell += move(clip(pl, 0, 0, 70), -r.hw - 38, 0, 98)     # the side door's far jamb, as deep as the boards
r.put('FIRTREE', 1.1, -191, a=180).put('FIRTREE', 1.1, 156, a=180)
r.put('FIRTREE', 6, 450).put('FIRTREE', 11, 450)
r.put('TRASHCAN', 13.2, 455).put('TRASHCAN', 14.9, 455).put('CRATE', 3, 440)
r.put('KENNEL_1', 21, 390)
r.put('GRDNTABL', 14.5, 110).put('TREE_1', 25.5, 400).put('TREE4', 36.5, 440).put('TREE3', 50.5, 420)
r.put('HAMMOCKT', 45, 180).put('POND2', 41.5, -330).put('TREE_1', 53.6, -60)
r.stamp(11, 'MOWER', 20.5)
r.route([(r.X(c), z) for c, z in ((19.5, -378), (15, -386), (11, -378), (8.6, -230), (8.6, 60), (10.5, 260), (16, 270), (20, 230),
                                  (24, 120), (25, -100), (23.5, -300), (21.3, -378))])          # round the lawn
for i, (c, z) in enumerate(((2.2, -20), (5.2, -60), (8.4, 330), (8.6, 160), (8.2, -30), (11.4, -70), (14.6, -40), (17.8, -60),
                            (21, -30), (24.2, -50), (36.8, -50), (40, -80), (43.2, -40), (46.6, -70), (50, -40))):
    r.put('STONE0%d' % (i % 3 + 1), c, z, block=False)
B = 60                                # the bridge over the stream: three rows wide (the water cannot be walked on)
BZ = (4 * T - r.oz, 7 * T - r.oz)
for c in (29, 30, 31):
    for z in range(r.d):
        if not 4 <= z <= 6:
            r.flag(c, z, 0x80)
box('water', r, 29, 32, -522, BZ[0], 1, 1, WATER)
box('water', r, 29, 32, BZ[1], 522, 1, 1, WATER)
box('floor', r, 29, 32, *BZ, 1, 1, WATER)          # under the bridge
box('ramp', r, 26, 28.5, *BZ, 0, B, WOOD)
box('floor', r, 28.5, 32.5, *BZ, B, B, WOOD)
box('ramp', r, 32.5, 35, *BZ, B, 0, WOOD)

landing = room('landing', 36)
r = landing
r.door_back(9.5)
r.fill()
r.sides('L', 'R')
r.put('LANDRUG', 14, -20, block=False).put('PLANT1', 1.2, 190).put('PHONETAB', 4.4, 180)
r.put('GRANDCLK', 13.5, 215).put('DRESSER2', 17.8, 170).put('SOFA', 23.2, 140)
r.put('BIGLAMP', 27.5, 180).put('FIRTREE', 31, 215).put('PLANT1', 34.8, 195)

bedroom = room('bedroom', 36)
r = bedroom
r.door_back(7.5)
dx = r.stamp(8, 'BED', 20.5)
r.wall(dx - 344, slab('BEDRM08', -344, 892, 70), 1236)
r.fill()
r.sides('L', 'R')
r.at_wall('BEDSIDET', dx - 124, 190)
r.at_wall('BEDSIDET', dx + 728, 190)
r.put('DRESSER2', 3, 215).put('DRESSER2', 33.4, 215).put('PLANT1', 10.8, 225).put('SHOERACK', 29.7, 245)
r.at_wall('RUG01', dx - 124, -66, block=False)
r.at_wall('RUG01', dx + 728, -66, block=False)
r.at_wall('WARDROBE', r.hw - 88, -86)

nursery = room('nursery', 32)
r = nursery
r.wall(r.X(16) - 254, slab('NURSERY8', -237, 271, 30, (-520, 560, 230)), 508)
r.fill()
r.sides('L', 'R')
r.put('DRAWERS', 2.4, 200)
r.stamp(8, 'JACKOPEN', 6.4)
r.put('TRUNKF', 9.8, 150, a=24).put('COT', 15.8, 110, -2).put('DOLLSHSE', 30.4, 60, a=42).put('TRUCK', 11.6, -110, a=24)
S = 130                               # the slide
box('stairs', r, 19.6, 22.4, 90, 250, 0, S, ABC[0])
box('block', r, 22.4, 24.4, 90, 250, S, S, ABC[1])
box('ramp', r, 24.4, 29, 90, 250, S, 0, YELLOW)

bathroom = room('bathroom', 26)
r = bathroom
r.door_back(17.5)
r.wall(r.X(9), slab('BATHRM07', -424, -113), 311)
r.fill([(9, 'BATHRM07', -763, -593), (26, 'BATHRM07', 357, 527)])
r.sides('L', 'R')
r.put('BATH', 4.6, 110).put('LBASKET', 13.6, 170).put('TOILET', 21.8, 130, -1).put('PLANT1', 24.7, 190)
r.put('BASIN', 24.9, -120, a=90).put('BASIN', 24.9, 30, a=90)
r.put('RUG01', 9.5, -60, block=False)
r.low.append((9.1, 250, 9.1, 60))     # a low tiled wall beside the bath

# carpets on the floor grid: (colours, first column, row, last column, row)
dining.tiles.append(('c85164', 'ae3246', 8, 1, 25, 6))
study.tiles.append(('ae3246', 'a32f42', 4, 1, 23, 4))
games.tiles.append(('b8986e', 'af9069', 24, 5, 35, 7))
garden.tiles.append(('c1af92', 'b09f83', 0, 10, 15, 11))

# ---- the doors (room, wall, column, room, wall, column); same house, both ways --
DOORS = [(living, 'L', 0, laundry, 'R', 0), (living, 'R', 0, hall, 'L', 0), (living, 'B', 30, dining, 'F', 4),
         (laundry, 'B', 20, kitchen, 'F', 16), (kitchen, 'R', 0, dining, 'L', 0), (dining, 'R', 0, study, 'L', 0),
         (hall, 'B', 5, study, 'F', 12), (study, 'R', 0, games, 'L', 0), (hall, 'R', 0, garden, 'L', 0),
         (games, 'F', 7, garden, 'B', 8), (hall, 'B', 18, landing, 'F', 6), (landing, 'B', 9, nursery, 'F', 5),
         (landing, 'R', 0, bedroom, 'L', 0), (bedroom, 'B', 7, nursery, 'F', 25), (landing, 'F', 21, bathroom, 'B', 17)]
ORDER = [laundry, kitchen, living, dining, hall, study, games, garden, landing, bedroom, nursery, bathroom]

for a, wa, ca, b, wb, cb in DOORS:
    for p, w1, c1, q, w2, c2 in ((a, wa, ca, b, wb, cb), (b, wb, cb, a, wa, ca)):
        here, x, z = door_cells(p, w1, c1)
        there = door_cells(q, w2, c2)[0]
        for (c, rw), (tc, tr) in zip(here, there):
            old = p.cell.get((c, rw))
            if old and old[0] & ~0x80:
                print('door over something', p.name, c, rw, hex(old[0]))
            p.cell[c, rw] = [1, 0, ('rec', struct.pack('<HHhh', ORDER.index(q), tr * q.w + tc, x, z)), 0]

# where weapons and items lie, and each room's special spot
SPOTS = dict(living=([(8, 2), (19, 1), (26, 3), (37, 1)], (2, 1)), hall=([(8, 1), (22, 3), (26, 1)], (12, 1)),
             laundry=([(3, 2), (14, 1), (22, 3)], (9, 1)), kitchen=([(9, 3), (14, 4), (26, 2), (32, 1)], (20, 1)),
             dining=([(3, 1), (11, 2), (24, 1)], (30, 1)), study=([(4, 1), (14, 2), (24, 1)], (19, 0)),
             games=([(3, 2), (11, 6), (21, 1), (31, 2)], (26, 2)),
             garden=([(4, 2), (12, 2), (19, 8), (23, 7), (38, 6), (52, 2)], (40, 9)),
             landing=([(3, 1), (14, 3), (25, 2), (32, 1)], (18, 3)), bedroom=([(4, 1), (11, 3), (29, 1), (32, 3)], (14, 0)),
             nursery=([(8, 2), (14, 1), (20, 1), (28, 1)], (2, 2)), bathroom=([(3, 1), (11, 1), (15, 3), (21, 1)], (19, 2)))
for n, (a, b) in SPOTS.items():
    rooms[n].spot(*a)
    rooms[n].spot(b, special=True)

ITEMS = [('living', 22), ('living', 27), ('living', 15), ('hall', 11), ('hall', 36), ('laundry', 9), ('laundry', 17), ('laundry', 44),
         ('kitchen', 10), ('kitchen', 18), ('kitchen', 2), ('kitchen', 69), ('dining', 4), ('dining', 14), ('dining', 73),
         ('study', 26), ('study', 24), ('study', 27), ('games', 41), ('games', 37), ('games', 12), ('games', 3),
         ('garden', 20), ('garden', 47), ('garden', 39), ('garden', 51), ('garden', 7), ('landing', 45), ('landing', 42),
         ('landing', 15), ('bedroom', 16), ('bedroom', 36), ('bedroom', 35), ('nursery', 71), ('nursery', 40), ('nursery', 50),
         ('nursery', 34), ('bathroom', 38), ('bathroom', 44), ('bathroom', 1)]


def level_text():
    names, out, body = {}, [], []
    def label(m):
        names[m] = names.get(m, 0) + 1
        l = m.lower() + (':%d' % names[m] if names[m] > 1 else '')
        out.append('model ' + l)
        return l
    for r in ORDER:
        body.append('\nroom %d\nsize %d %d' % (r.kind, r.w, r.d))
        body.append('object %s 0 0 0 0 0' % label('VL_' + r.name[:5].upper()))
        for o in r.obj:
            body.append('object %s %d %d %d %d %d' % (label(o[0]), *o[1:]))
        data, where = bytearray(), {}
        for c in sorted((v for v in r.cell.values()), key=lambda v: not v[0] & 1):    # doors first (8 bytes each)
            for f in (1, 2, 3):
                if isinstance(c[f], tuple) and c[f][1] not in where:
                    where[c[f][1]] = len(data)
                    data += c[f][1]
        for z in range(r.d):
            row = []
            for x in range(r.w):
                v = r.cell.get((x, z))
                if not v:
                    row.append('.')
                    continue
                f = [where[q[1]] + 8 * r.w * r.d - 8 * (z * r.w + x) if isinstance(q, tuple) else 0 for q in v[1:]]
                row.append('%04x:%04x:%04x:%04x' % (v[0], *f))
            body.append('row ' + ' '.join(row))
        for i in range(0, len(data), 32):
            body.append('data ' + data[i:i + 32].hex())
    return ('# Tom and Jerry in House Trap - level %s, a new house (tools/levels/villa.py)\n'
            '# The game builds the level from this file: see LEVELS/BOOK.txt.\n\n' % NAME + '\n'.join(out) + '\n' + '\n'.join(body) + '\n')


def pieces_text():
    out = ['# Tom and Jerry in House Trap - free pieces of %s (see a LEVELn/PIECES.txt saved by tjedit)' % NAME]
    for r in ORDER:
        out.append('tiles %d %s %s' % (r.kind, *r.look['floor']))
        for a, b, *q in r.tiles:
            out.append('tiles %d %s %s  %d %d %d %d' % (r.kind, a, b, *q))
        out += r.pieces
        for c0, z0, c1, z1 in r.low:
            out.append('wall %d  230 0 30 %d 0x%04x 0x%04x %d %d %d %d  2  %d %d  %d %d' % (r.kind, *TILES, r.X(c0), z0, r.X(c1), z1))
    return '\n'.join(out) + '\n'


if __name__ == '__main__':
    d = os.path.join(LEVELS, NAME)
    os.makedirs(d, exist_ok=True)
    for r in ORDER:
        f = 'VL_' + r.name[:5].upper()
        print('%-9s %2dx%-2d %3d objects, shell: %d points, %d+%d faces, %d bytes' % (r.name, r.w, r.d, len(r.obj), *write(os.path.join(d, f + '.S3D'), r.shell)))
    open(os.path.join(d, NAME + '.txt'), 'w', newline='\n').write(level_text())
    open(os.path.join(d, 'PIECES.txt'), 'w', newline='\n').write(pieces_text())
    open(os.path.join(d, 'ITEMS.txt'), 'w', newline='\n').write(
        '# what lies about in the rooms of %s: item ROOM TYPE MOST (types: see LEVEL1/ITEMS.txt)\n' % NAME +
        ''.join('item %d %d 1\n' % (KIND[a], b) for a, b in ITEMS))
    if '--preview' in sys.argv:
        from s3dlib import render
        from PIL import Image
        W, H = 1500, 330
        im = Image.new('RGB', (W, H * len(ORDER)))
        for i, r in enumerate(ORDER):
            it = []
            for m, x, y, z, a, _ in [['VL_' + r.name[:5], 0, 0, 0, 0, 0]] + r.obj:
                fs = []
                P = []
                for p, u, tp, cl in (r.shell if m.startswith('VL_') else faces(m)):
                    n = len(P)
                    P += p
                    w = [int(min(255, max(0, round(a_)))) | int(min(255, max(0, round(b_)))) << 8 for a_, b_ in u]
                    for t in ([(0, 1, 2)] if len(p) == 3 else [(0, 1, 2), (1, 3, 2)]):
                        fs.append(([n + k for k in t], [w[k] for k in t], tp, cl))
                it.append((np.array(P, float), fs, (x, y, z), a))
            fl = floor(-r.hw, r.hw, -r.hd, r.hd, r.look['floor'])
            P, fs = [], []
            for p, u, tp, cl in fl:
                n = len(P)
                P += p
                w = [int(a_) | int(b_) << 8 for a_, b_ in u]
                fs += [([n, n + 1, n + 2], [w[0], w[1], w[2]], tp, cl), ([n + 1, n + 3, n + 2], [w[1], w[3], w[2]], tp, cl)]
            it.append((np.array(P, float), fs, (0, 3, 0), 0))
            dist = r.hw * 1.15 + r.hd
            a = render(it, W, H, 0, 0, persp=(0, -300, -dist, W / 2 / 1.02 / 1.0))
            im.paste(Image.fromarray(a), (0, i * H))
        im.save(os.path.join(HERE, 'villa_preview.png'))
