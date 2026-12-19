"""MANOR: the house of a mad inventor, 15 rooms built from the walls and the
things of Tom and Jerry in House Trap and of Tiny Toon Adventures: Plucky's
Big Adventure.

  tjedit --import-tiny IMAGE   first: Tiny Toon's models, from your own disc
  python manor.py              writes tj_data/RESOURCE/LEVELS/MANOR/
  tjedit --bake MANOR          then: the free pieces

  ground floor, a ring: out of the garden's gate one is in the alley
    alley -- garage -- HALL -- salon -- garden -- alley ...
      hall: gallery behind it, theatre in front of it, stairs to the landing
      gallery: library behind it, kitchen beside it; the kitchen opens on the salon
      theatre: its stage door is in the alley
  upstairs: bedroom -- landing -- playroom, the bathroom opens on the first two
  below: laboratory -- boiler room
  ladders: laboratory > garage, boiler room > garden, library > playroom

Every room has at least two ways out (check() makes sure of it)."""
import os, struct
from roomkit import *
from roomkit import _cache
import villa as W

HERE = os.path.dirname(os.path.abspath(__file__))
LEVELS = os.path.join(HERE, '..', '..', 'tj_data', 'RESOURCE', 'LEVELS')
NAME = 'MANOR'
T = 87
# not a door from the alley (8) to the attic (14): the game lets nobody walk through it
KIND = dict(hall=0, kitchen=1, salon=2, gallery=3, garage=4, boiler=14, library=6, garden=7, alley=8, lab=9, landing=10,
            bedroom=11, playroom=12, bathroom=13, theatre=5)
TTW = 'RM_TT_'
W.SHELL.update({TTW + k: (30, z) for k, z in dict(
    CORIDOR1=339, CORIDOR4=339, CORIDOR5=339, CORIDOR6=339, MUSIC1=509, LAB1=509, LIBRARY1=516, BOILER1=509, MUSEUM1=636,
    DRAMA1=652, TENWALL1=757, CANTEEN1=652, HISTORY1=539, IMPERSM1=509, BIKEWLL1=878).items()})
W.SHELL['ALLEY06'] = (30, 256)
DOOR_H = 600
_cache['LABIN'] = faces(TTW + 'LAB1')           # the laboratory's inner wall, behind its machine
W.SHELL['LABIN'] = (30, 628)


def pass_by(m):
    """no body: as custom_class in plugins/tomjerry_memory.c"""
    return m.startswith('NB_') or any(m.startswith('TT_' + k) for k in (
        'LADDER', 'POSTER', 'NTICEBD', 'DOOR', 'LASER', 'COURT', 'TOWEL', 'LABCOAT', 'BLKBRD02', 'TOFHAM', 'EYE', 'WHIZ', 'STEAM',
        'MSHOLE', 'RIG', 'BKDROP', 'MIRROR2', 'MENU1', 'FIREEX2', 'BELL1'))


class Room(W.Room):
    """panel: (shell, from x, to x) the wall repeated all round; high: Tiny
    Toon's walls (690), else the other game's; tjdoor: its doorway then"""
    def __init__(self, name, w, d, panel, floor, high=True, tjdoor=None):
        self.name, self.w, self.d, self.kind, self.panel, self.high = name, w, d, KIND[name], panel, high
        self.look = dict(back=panel[0], fill=panel[1:], floor=floor, door=None)
        self.tjdoor = tjdoor
        self.hw, self.hd = w * T / 2, d * T / 2
        self.ox, self.oz = (w * T) >> 1, (d * T) >> 1
        self.zb = self.hd - 4
        self.obj, self.cell, self.shell = [], {}, []
        self.mods, self.pieces, self.tiles, self.low = [], [], [], []

    def _block(self, m, x, z, a):
        P = [q for f in turn(faces(m), a) for q in f[0]]
        if pass_by(m) or max(p[1] for p in P) + self.obj[-1][2] < -90:
            return
        W.Room._block(self, m, x, z, a)

    def mid(self, i):
        """x of the middle of column i"""
        return i * T - self.ox + 43

    def run(self, width):
        """the panel repeated over a width, from x 0, its face at z 0"""
        s, a, b = self.panel
        fs, x = [], 0
        while x < width - 1:
            w = min(b - a, width - x)
            fs += move(W.slab(s, a, a + w), x)
            x += w
        return fs

    def feature(self, col, shell, a, b, deep=35, front=12):
        """a special stretch of wall, its left end at column col"""
        self.wall(self.X(col), W.slab(shell, a, b, deep, None, front), b - a)

    def recess(self, x0, x1, top):
        """a hole in the wall up to a height, the panel above it"""
        self.wall(x0, clip(self.run(x1 - x0), 1, -9999, -top), x1 - x0)

    def door(self, col, up=0):
        """a doorway in the back wall, its middle at the middle of column col"""
        x = self.mid(col)
        if self.high:
            self.wall(x - 165, frame() + clip(self.run(330), 1, -9999, -DOOR_H), 330)
        else:
            s, a, b = self.tjdoor
            self.wall(x - (b - a) / 2, move(W.slab(s, a, b), 0, -up), b - a)

    def flank(self, s, row=None, post=None):
        """a side wall of the room's panel, with a doorway in the middle of a
        row: Tiny Toon's frame, or a post (shell, from x, to x) on each side"""
        n, w = 2 * self.zb, 165
        fs = self.run(n)
        if row is not None:
            z = row * T - self.oz + 43
            at = self.zb + z if s == 'L' else self.zb - z       # along the wall, left to right as one faces it
            wall = fs
            fs = clip(wall, 0, 0, at - w) + clip(wall, 0, at + w, n)
            if post:
                for x in (at - w, at + w - (post[2] - post[1])):
                    fs += move(W.slab(*post), x)
            else:
                fs += move(frame(), at - w) + clip(clip(wall, 0, at - w, at + w), 1, -9999, -DOOR_H)
            fs = clip(fs, 0, 0, n)
        fs = turn(move(fs, -self.zb), -90 if s == 'L' else 90)
        self.shell += move(fs, (-1 if s == 'L' else 1) * (self.hw - (33 if self.high else 12)))
        self.shell += (brick if self.high else W.brick)(s, self.hw, self.hd)


_frame = []


def frame():
    """Tiny Toon's wooden door frame, 330 wide, from x 0"""
    if not _frame:
        _frame.extend(clip(W.slab(TTW + 'CORIDOR5', -800, -470, 60), 1, -604, 10))
    return _frame


def brick(s, hw, hd):
    """the cut end of a side wall, in front (Tiny Toon's corridor's)"""
    fs = [f for f in faces('RM_TT_CORIDOR5') if max(q[2] for q in f[0]) < -330 and min(q[0] for q in f[0]) > 1265]
    fs = move(fs, -1272, 0, 338 - hd)
    return move(mirror(fs) if s == 'L' else fs, (-1 if s == 'L' else 1) * (hw - 33))


def plain(q, colour):
    tp, cl, u, v = solid(hexrgb(colour))
    return q, [(float(u), float(v))] * 4, tp, cl


def sky(hw, z):
    """blue behind an outdoor room, lighter low down"""
    out = []
    for i, c in enumerate(('6f8ae8', '7f9cf0', '98b4f4', 'a8b0f0')):
        y0, y1 = -1700 + 350 * i, -1350 + 350 * i
        x = -hw - 1200
        while x < hw + 1200:
            out.append(plain([(x, y0, z), (x + 400, y0, z), (x, y1, z), (x + 400, y1, z)], c))
            x += 400
    return out


def hatch():
    """the end of a ladder coming out of a hole in the floor"""
    out = []

    def flat(x0, x1, z0, z1, y, c):
        out.append(plain([(x0, y, z0), (x1, y, z0), (x0, y, z1), (x1, y, z1)], c))
    flat(-115, 115, -45, 45, -2, '080810')
    for q in ((-135, 135, 45, 62), (-135, 135, -62, -45), (-135, -115, -45, 45), (115, 135, -45, 45)):
        flat(*q, -10, 'c88848')
    out.append(plain([(-135, -10, -62), (135, -10, -62), (-135, 0, -62), (135, 0, -62)], '9f6e40'))
    return out + move(turn(clip(faces('TT_LADDER'), 1, -989, -818), 270), 0, 818)


# textures of the free pieces, (tile, tpage, clut, u0, v0, u1, v1): Tiny Toon's have bit 15 in the palette
PLANK = (85, 0x2c0b, 0xab3d, 16, 168, 39, 198)         # its stage

rooms = {}


def room(name, *a, **k):
    rooms[name] = Room(name, *a, **k)
    return rooms[name]


def hatch_at(r, col):
    r.obj.append(['NB_HATCH', r.mid(col), 0, 43 - r.oz, 0, 0])


def ladder_at(r, col):
    r.obj.append(['TT_LADDER', r.mid(col), 0, r.oz - 45, 270, 0])


HALLDOOR = ('HALL06', 478, 797)
WHITEPOST = ('HALL06', 478, 520)

# ============================ the ground floor =======================================
hall = r = room('hall', 32, 7, ('HALL06', 169, 339), ('b8986e', 'af9069'), False, HALLDOOR)
UP = 110                                # how high the stairs go
r.door(7)
r.door(20, UP)
r.fill()
r.flank('L', 3, WHITEPOST)
r.flank('R', 3, WHITEPOST)
r.put('HALLRUG', 14.5, -60, block=False)
W.box('stairs', r, 11.5, 17.5, 120, 296, 0, UP, W.LAVENDER)
W.box('block', r, 17.5, 23, 120, 296, UP, UP, W.LAVENDER)
r.put('GRANDCLK', 10.1, 262).put('PHONETAB', 3, 215).put('TT_NTICEBD2', 3.2, 298, -140)
# nothing close to the stairs' end: the CPU would be caught between the two
r.put('TT_POSTER2', 26.6, 365, -180).put('COAT', 28.6, 285, -294, block=False).put('TT_BAG', 28.5, 235).put('TT_FOUNT', 30.9, 235)

salon = r = room('salon', 38, 8, (TTW + 'MUSIC1', -276, 270), ('7899b5', '5c82a2'))
fx = r.X(9.5)
r.recess(fx - 268, fx + 268, 425)
r.feature(1, TTW + 'MUSIC1', -635, -279, 145, 60)
r.feature(14.6, TTW + 'MUSIC1', 278, 625, 40, 60)
r.door(31)
r.fill()
r.flank('L', 3)
r.flank('R', 3)
r.at_wall('FIRE07', fx, r.zb - 45)
r.put('COFTABLE', 9.5, 60).put('RUG02', 9.5, 80, block=False).put('SOFA', 4, 130, a=270).put('BIGLAMP', 13.4, 250)
r.put('TT_PIANO2', 22, 60, a=30).put('TT_SAX01', 19.4, 210, a=330).put('TT_CLARINET', 25.4, 235).put('TT_TRUMPET', 21.4, 260)
r.put('TT_BLKBRD02', 24.8, 335, -101).put('SOFA', 35, 220).put('PLANT1', 28.4, 260)

garden = r = room('garden', 50, 12, ('GARDEN06', -136, 33), ('00c800', '00b400'), False)
r.feature(0, TTW + 'TENWALL1', -1270, -430, 220, 330)     # the house, with its windows and flowers
r.feature(23, 'GARDEN06', -1272, -930)
r.feature(40, 'GARDEN06', 376, 679)
r.fill()
r.flank('L', 5, ('GARDEN06', 679, 765))
r.flank('R', 5, ('GARDEN06', 679, 765))
r.shell += sky(r.hw, r.zb + 60)
r.put('KENNEL_1', 13.5, 400).put('TREE_1', 18.6, 410).put('TT_HICHAIR1', 26.3, 330).put('TT_NET', 26.3, 60)
r.put('TT_LAUNCH', 32.8, 110, a=96).put('TT_BENCH1', 22, 440, a=90).put('HAMMOCKT', 38, 330).put('TREE3', 45.5, 430)
r.put('POND2', 41, -300).put('FIRTREE', 47.6, 300).put('TREE_1', 47.5, -330).put('GRDNTABL', 5, 200)
r.stamp(11, 'MOWER', 16)
for i, (c, z) in enumerate(((2.2, -20), (5.4, -70), (8.8, -90), (12.2, -60), (15.6, -90), (36.4, -60), (40, -40), (43.6, -70), (47, -40))):
    r.put('STONE0%d' % (i % 3 + 1), c, z, block=False)

alley = r = room('alley', 34, 7, ('ALLEY06', -1080, -700), ('b09f83', 'a39377'), False, HALLDOOR)
r.feature(3, 'ALLEY06', -650, -150, 40, 60)
r.feature(12, 'ALLEY06', -650, -150, 40, 60)
r.door(20)
r.feature(26, 'ALLEY06', 335, 1030)
r.fill()
r.flank('L', 3, ('ALLEY06', 335, 420))
r.flank('R', 3, ('ALLEY06', 335, 420))
r.shell += sky(r.hw, r.zb + 80)
r.put('TT_BIKE03', 2.2, 215, a=90).put('TT_CYCLE04', 5, 200, a=90).put('TT_SCOOT', 7.8, 220, a=90)
r.put('TRASHCAN', 11.4, 235).put('TRASHCAN', 13, 225).put('TRASHCAN', 14.8, 240).put('CRATE', 16.6, 235)
r.put('TT_TYRES', 23.6, 225).put('TT_CRATE02', 27.6, 220).put('TT_BOXES', 30.2, 200)
r.put('TT_POSTER3', 17.2, 372, -180).put('TT_POSTER1', 23.6, 372, -180)

garage = r = room('garage', 32, 8, (TTW + 'HISTORY1', 300, 600), ('8c8c8c', '9a9a98'))
r.fill()
r.flank('L', 3)
r.flank('R', 3)
r.put('TT_TOOLBOX2', 3.6, 265).put('TT_TOOLBOX1', 7, 275).put('TT_TYRES', 10.2, 265).put('TT_TYRES', 12.6, 265)
r.put('WASHMACH', 15.6, 262).put('WASHMACH', 17.9, 262).put('LBASKET', 20, 270).put('WSHELFFI', 22.2, 265).put('WSHELFFI', 23.8, 265)
r.put('TT_WDCHST1', 26.6, 265).put('TT_ANVIL02', 29.4, 245)
r.put('TT_CYCLE01', 9.5, 20, a=60).put('TT_CYCLE02', 12.5, 20, a=60).put('WASHLINE', 18.6, 40, -311, 0, False)
hatch_at(r, 22)

kitchen = r = room('kitchen', 36, 9, (TTW + 'CANTEEN1', 805, 1270), ('e8b56d', 'daa75e'))
r.feature(6, TTW + 'CANTEEN1', -890, 805, 900, 110)          # the counter, and the kitchen behind it
x = r.X(6)
r.shell.append(plain([(x, -690, r.zb + 880), (x + 1695, -690, r.zb + 880), (x, 0, r.zb + 880), (x + 1695, 0, r.zb + 880)], '4a5f78'))
r.fill()
r.flank('L', 4)
r.flank('R')
r.stamp(2, 'FRIMAIN', 28.6)
r.put('KITSHELV', 31, 320).put('KITSHELV', 33.4, 320).put('TT_MENU1', 2.8, 380, -80).put('SWBIN', 26.4, 320)
for c in (9, 17, 25):
    r.put('TT_TABLE01', c, -20).put('TT_BENCH1', c - 2.1, -20).put('TT_BENCH1', c + 2.1, -20)
r.put('TT_TRAYS1', 4.4, 330).put('TT_TRAYS2', 4.4, 330, -58, block=False).put('PLANT1', 34.4, -40)

gallery = r = room('gallery', 36, 9, (TTW + 'MUSEUM1', -680, 236), ('5a7b97', '7899b5'))
r.door(18)
r.fill()
r.flank('L')
r.flank('R', 4)
r.put('TT_CASEHELM', 4, 300).put('TT_CASEHAT', 8, 300).put('TT_CASECARO', 12, 300).put('TT_CASETNT', 24, 300).put('TT_CASE01', 28, 300)
r.put('OSCARSHE', 32.4, 300, -1).put('TT_CASEINFO', 14.6, -40).put('GUMBALL', 21.4, 320)
r.put('TT_ROCKET', 26, 40, -452, 66, False).put('TT_IRON01', 1.6, -60, a=90).put('TT_BENCH1', 8, -20, a=90).put('TT_CRATE', 28.2, -20)

library = r = room('library', 28, 8, (TTW + 'LIBRARY1', -635, -285), ('be475a', 'c85164'))
r.feature(10.5, TTW + 'LIBRARY1', -285, 300)
r.fill()
r.flank('L')
r.flank('R')
r.put('TT_LIBRDSK1', 14, 130, a=179).put('SOFA', 5, 150).put('BIGLAMP', 8.6, 220).put('RUG02', 5, -60, block=False)
r.put('TT_LIBLAD01', 19, 262, a=90).put('STUDYDES', 23.4, -10).put('TT_WDCHST2', 1.8, 250)
ladder_at(r, 23)

theatre = r = room('theatre', 38, 10, (TTW + 'DRAMA1', 290, 975), ('b7804c', 'c7915e'))
r.door(7)
r.feature(22, TTW + 'DRAMA1', 985, 1258, 40, 200)
r.feature(34.8, TTW + 'DRAMA1', 985, 1258, 40, 200)
r.fill()
r.flank('L')
r.flank('R')
ST = 80                                # the stage, with steps at its side
W.box('block', r, 24.5, 37.6, 60, 435, ST, ST, PLANK)
W.box('stairs', r, 21.5, 24.5, 130, 330, 0, ST, PLANK)
r.put('TT_BKDROP', 30.2, 330, -ST, block=False).put('TT_PIANO1', 35.4, 250, -ST).put('TT_PROPS', 26.6, 330, -ST)
r.put('TT_RIG', 30, 60, -620, 90, False)
for c in (12.2, 16.4):
    for z in (250, 20):
        r.put('TT_SEATS', c, z)
r.put('TT_POSTER4', 3, 462, -180).put('TT_POSTER2', 11, 462, -180).put('TT_FIREEX', 1.6, 330).put('GUMBALL', 3.4, 340)
r.put('TT_PROJECT', 14.3, -190, a=209)

# ============================ below the house ========================================
lab = r = room('lab', 30, 8, ('LABIN', -16, 190), ('75847e', '889891'))
r.feature(4, 'LABIN', -515, -146, 35, 125)
r.feature(22, 'LABIN', -515, -146, 35, 125)
r.fill()
r.flank('L')
r.flank('R', 3)
r.put('TT_EXPRMNT1', 14, -50).put('TT_LABCOAT1', 11.5, 330, -187).put('TT_TORCH', 10.4, 265, a=324).put('TT_MSHOLE11', 2.2, 330)
r.put('TRUNKF', 2.4, 100, a=36).put('TT_COMP01', 21, 255).put('TT_BLKBRD01', 27.6, 235, a=20).put('TT_BEAKER02', 8.6, -120)
r.put('TT_CABINET', 24, -90).put('TT_FIREEX2', 18.6, 345, -202)
ladder_at(r, 17)

boiler = r = room('boiler', 30, 8, (TTW + 'BOILER1', -400, -70), ('b6a68c', 'a3937a'))
r.feature(3, TTW + 'BOILER1', 285, 636, 175, 60)
r.feature(20, TTW + 'BOILER1', 285, 636, 175, 60)
r.fill()
r.flank('L', 3)
r.flank('R')
r.put('TT_BOILER', 9.6, 250).put('TT_PIPE', 14.4, 290).put('TT_TOOLBOX3', 12.6, 290).put('TT_CRATE', 18.4, -20).put('TT_TORCH', 26.6, 240)
r.put('CRATE', 27.6, 100).put('TT_TOOLBOX1', 2.4, 270).put('WSHELFFI', 25, 270).put('TT_FENCE1', 10.2, -10)
ladder_at(r, 17)

# ============================ upstairs ==============================================
landing = r = room('landing', 34, 8, (TTW + 'CORIDOR1', -420, 330), ('b8986e', 'af9069'))
r.door(25)
r.fill()
r.flank('L', 3)
r.flank('R', 3)
r.put('TT_LOCKER5', 3.6, 330).put('PHONETAB', 7.4, 265).put('TT_LOCKER13', 12, 330).put('TT_MIRROR1', 16.8, 265).put('DRESSER2', 19.4, 270)
r.put('SOFA', 30.4, 220).put('LANDRUG', 13, -60, block=False).put('PLANT1', 22.2, 275)

bedroom = r = room('bedroom', 34, 7, ('BEDRM08', -974, -804), ('eb93b2', 'e888aa'), False, ('BEDRM08', -663, -344))
r.door(6)
dx = r.stamp(8, 'BED', 18)
r.wall(dx - 344, W.slab('BEDRM08', -344, 892, 70), 1236)
r.fill()
r.flank('L')
r.flank('R', 3, ('BEDRM08', -663, -621))
r.at_wall('BEDSIDET', dx - 124, 190)
r.at_wall('BEDSIDET', dx + 728, 190)
r.put('TT_RACK', 10.6, 225).put('DRESSER2', 29.2, 225).put('TT_WDCHST1', 2, 215).put('TT_SPYCSE01', 25.6, -150)
r.put('WARDROBE', 1.2, -60, a=180).put('TT_MIRROR1', 26.8, 235)
r.at_wall('RUG01', dx - 124, -66, block=False)
r.at_wall('RUG01', dx + 728, -66, block=False)

playroom = r = room('playroom', 36, 7, ('NURSERY8', -678, -406), ('7cb7d5', '72a9c5'), False)
r.wall(r.X(17) - 254, W.slab('NURSERY8', -237, 271, 30, (-520, 560, 230)), 508)
r.fill()
r.flank('L', 3, ('BEDRM08', -663, -621))
r.flank('R')
r.put('COT', 17, 150, -2).put('DRAWERS', 5.6, 240).put('TRUNKF', 11.8, 190, a=24)
r.stamp(8, 'JACKOPEN', 8.6)
r.put('TRUCK', 8, -60, a=24).put('DOLLSHSE', 33.6, 200, a=42).put('TT_SKATES', 20.2, -90).put('TT_HAT', 2.4, 250).put('TT_CYCLE03', 27, -70, a=60)
S = 130                                # the slide
W.box('stairs', r, 21, 23.8, 120, 290, 0, S, W.ABC[0])
W.box('block', r, 23.8, 25.8, 120, 290, S, S, W.ABC[1])
W.box('ramp', r, 25.8, 30.4, 120, 290, S, 0, W.YELLOW)
hatch_at(r, 14)

bathroom = r = room('bathroom', 30, 7, ('BATHRM07', 357, 527), ('72cbb7', '8af6de'), False)
for i in range(3):
    r.wall(-r.hw + 170 * i, W.slab('BATHRM07', -763, -593), 170)
r.wall(-r.hw + 510, W.slab('BATHRM07', -424, -113), 311)
r.fill()
r.flank('L')
r.flank('R')
r.put('BATH', 4.6, 160).put('TT_TOILET02', 12.6, 235).put('TT_TOILET01', 17.4, 235).put('TT_CUBICL01', 14.9, 130)
r.put('TT_SINK02', 21, 250).put('TT_SINK02', 23.2, 250).put('TT_SINK03', 25.4, 250).put('TT_TOWEL', 27.4, 290, -230)
r.put('LBASKET', 9.4, 240).put('PLANT1', 28.8, 235).put('RUG01', 5, -60, block=False)
hatch_at(garden, 9)

# carpets: (colours, first column, row, last column, row)
theatre.tiles += [('ae3246', 'a32f42', 6, 2, 20, 3), ('ae3246', 'a32f42', 6, 4, 8, 9)]
gallery.tiles += [('c85164', 'ae3246', 17, 0, 19, 8), ('c85164', 'ae3246', 2, 2, 16, 3), ('c85164', 'ae3246', 20, 2, 35, 3)]
garden.tiles.append(('3ec96d', '2fb85e', 21, 4, 31, 9))        # the tennis court
kitchen.tiles.append(('f4f4f4', 'c8c8d4', 5, 7, 26, 8))
alley.tiles.append(('8ba4b3', '77909f', 0, 5, 10, 6))
lab.tiles.append(('6a7a73', '5c6b66', 9, 2, 18, 5))
boiler.tiles.append(('938266', '86765c', 6, 4, 14, 7))

# ---- the doors (room, wall, column or row, room, wall, column or row) ----------------
# B back, F front (open towards us), L, R. A ladder is a door too: its foot at
# the back of the room below, its hatch at the front of the one above
DOORS = [
    (alley, 'R', 3, garage, 'L', 3), (garage, 'R', 3, hall, 'L', 3), (hall, 'R', 3, salon, 'L', 3), (salon, 'R', 3, garden, 'L', 5),
    (garden, 'R', 5, alley, 'L', 3),                                                     # the ring closes
    (hall, 'B', 7, gallery, 'F', 18), (gallery, 'R', 4, kitchen, 'L', 4), (salon, 'B', 31, kitchen, 'F', 21),
    (gallery, 'B', 18, library, 'F', 14), (theatre, 'B', 7, hall, 'F', 26), (alley, 'B', 20, theatre, 'F', 12),
    (hall, 'B', 20, landing, 'F', 10), (landing, 'L', 3, bedroom, 'R', 3), (landing, 'R', 3, playroom, 'L', 3),
    (landing, 'B', 25, bathroom, 'F', 22), (bedroom, 'B', 6, bathroom, 'F', 8), (lab, 'R', 3, boiler, 'L', 3),
    (library, 'B', 23, playroom, 'F', 14), (lab, 'B', 17, garage, 'F', 22), (boiler, 'B', 17, garden, 'F', 9)]
# a door mat shows where one can go out at the front
MATS = {('hall', 26): ('c85164', 'ae3246'), ('kitchen', 21): ('c85164', 'ae3246'), ('library', 14): ('b7804c', 'a36c38'),
        ('theatre', 12): ('808080', '8c8c8c'), ('landing', 10): ('c85164', 'ae3246'), ('bathroom', 22): ('eb93b2', 'e888aa'),
        ('bathroom', 8): ('eb93b2', 'e888aa')}
for (n, c), (a, b) in MATS.items():
    rooms[n].tiles.append((a, b, c - 1, 0, c + 1, 0))
ORDER = [alley, garage, hall, salon, garden, gallery, kitchen, library, theatre, lab, boiler, landing, bedroom, playroom, bathroom]


def door_cells(r, s, at):
    if s in 'LR':
        c = 0 if s == 'L' else r.w - 1
        return [(c, at + k) for k in (-1, 0, 1)], (-1 if s == 'L' else 1) * (r.ox - 1), at * T - r.oz + 43
    q = r.d - 1 if s == 'B' else 0
    return [(at + k, q) for k in (-1, 0, 1)], r.mid(at), (1 if s == 'B' else -1) * (r.oz - 1)


WAYS = []                                # (room, (x, z, cells), room, (x, z, cells)): also for the tests
for a, wa, ca, b, wb, cb in DOORS:
    ea, eb = door_cells(a, wa, ca), door_cells(b, wb, cb)
    WAYS.append((a.name, (ea[1], ea[2], ea[0]), b.name, (eb[1], eb[2], eb[0])))
    for p, (here, x, z), q, there in ((a, ea, b, eb[0]), (b, eb, a, ea[0])):
        for k, t in zip(here, there):
            old = p.cell.get(k)
            if old and old[0] & ~0x80:
                print('door over something', p.name, k, hex(old[0]))
            p.cell[k] = [1, 0, ('rec', struct.pack('<HHhh', ORDER.index(q), t[1] * q.w + t[0], x, z)), 0]


def spots(r, n):
    """n floor spots for weapons, spread out, and the room's special one"""
    free = [(c, q) for c in range(1, r.w - 1) for q in range(1, r.d - 1) if (c, q) not in r.cell]
    doors = [k for k, v in r.cell.items() if v[0] & 1]
    got = []
    for _ in range(n + 1):
        got.append(max(free, key=lambda q: min([(q[0] - k[0]) ** 2 + 2 * (q[1] - k[1]) ** 2 for k in got] +
                                               [4 * ((q[0] - k[0]) ** 2 + (q[1] - k[1]) ** 2) for k in doors])))
    for i, k in enumerate(got):
        r.cell[k] = [0x8004 if i == n else 4, 0, 0, 0]


ITEMS = dict(alley=(47, 19, 20, 41), garage=(35, 31, 48, 9, 21), hall=(11, 36, 15, 42), salon=(27, 15, 16, 22, 12), garden=(47, 3, 37, 39, 51, 20),
             gallery=(33, 30, 28, 15, 7), kitchen=(10, 18, 2, 69, 14, 13), library=(27, 24, 26, 4), theatre=(50, 12, 72, 34, 2),
             lab=(28, 43, 32, 73), boiler=(21, 45, 38, 35), landing=(17, 42, 9, 1), bedroom=(16, 36, 44, 15), playroom=(71, 40, 50, 5, 51),
             bathroom=(38, 44, 1, 43))

# where a match may begin (column, z): Jerry beside something to hide behind, Tom at a door
STARTS = dict(
    jerry=[(hall, 8.4, -100), (salon, 5, -60), (kitchen, 13, 120), (library, 9, -130), (garden, 35, -150), (alley, 18.5, 60), (garage, 5, -60),
           (gallery, 10, 120), (playroom, 5, 0), (bedroom, 8.5, -60), (theatre, 19.5, -200), (lab, 7, -60)],
    tom=[(hall, 29, 0), (salon, 34, -100), (kitchen, 3, 0), (gallery, 33, 0), (garden, 4, 20), (alley, 31, -60), (garage, 29, 0),
         (landing, 25, 60), (theatre, 4.5, 100), (bathroom, 11, 0), (boiler, 4, 0), (library, 20, -100)])


def free_at(r, col, z):
    """the middle of the free floor cell nearest to a place"""
    q0 = (z + r.oz) / T
    c, q = min(((c, q) for c in range(1, r.w - 1) for q in range(1, r.d - 1) if not r.cell.get((c, q), [0])[0] & 0x81),
               key=lambda k: (k[0] + .5 - col) ** 2 + (k[1] + .5 - q0) ** 2)
    return r.mid(c), q * T - r.oz + 43


def check():
    """two ways out of every room, no door that is the only way to a part of
    the house, and all the free floor of every room in reach"""
    names = [r.name for r in ORDER]
    edges = [(a, b) for a, _, b, _ in WAYS]

    def reach(es):
        seen, todo = {names[0]}, [names[0]]
        while todo:
            n = todo.pop()
            for e in es:
                if n in e:
                    q = e[e[0] == n]
                    if q not in seen:
                        seen.add(q)
                        todo.append(q)
        return seen
    for n in names:
        if sum(n in e for e in edges) < 2:
            print('only one way out of', n)
    for i, e in enumerate(edges):
        if len(reach(edges[:i] + edges[i + 1:])) < len(names):
            print('the only way:', e)
    for r in ORDER:
        free = {(c, q) for c in range(r.w) for q in range(r.d) if not r.cell.get((c, q), [0])[0] & 0x80}
        first = next(k for k, v in r.cell.items() if v[0] & 1)
        seen, todo = {first}, [first]
        while todo:
            c, q = todo.pop()
            for k in ((c + 1, q), (c - 1, q), (c, q + 1), (c, q - 1)):
                if k in free and k not in seen:
                    seen.add(k)
                    todo.append(k)
        if free - seen:
            print('%s: out of reach %s' % (r.name, sorted(free - seen)[:12]))
            for k in free - seen:
                r.cell[k] = [0x80, 0, 0, 0]


check()
for n, t in ITEMS.items():
    spots(rooms[n], len(t))

if __name__ == '__main__':
    d = os.path.join(LEVELS, NAME)
    os.makedirs(d, exist_ok=True)
    write(os.path.join(d, 'NB_HATCH.S3D'), hatch())
    for r in ORDER:
        f = 'VL_' + r.name[:5].upper()
        print('%-9s %2dx%-2d %3d objects, shell: %d points, %d+%d faces, %d bytes' % (r.name, r.w, r.d, len(r.obj), *write(os.path.join(d, f + '.S3D'), r.shell)))
    W.ORDER = ORDER
    open(os.path.join(d, NAME + '.txt'), 'w', newline='\n').write(
        W.level_text().replace('level VILLA, a new house (tools/levels/villa.py)', 'level %s (tools/levels/manor.py)' % NAME))
    P = W.pieces_text().replace('of VILLA', 'of ' + NAME)
    for who, l in STARTS.items():
        for r, c, z in l:
            P += 'start %s %d %d %d\n' % (who, r.kind, *free_at(r, c, z))
    open(os.path.join(d, 'PIECES.txt'), 'w', newline='\n').write(P)
    open(os.path.join(d, 'ITEMS.txt'), 'w', newline='\n').write(
        '# what lies about in the rooms of %s: item ROOM TYPE MOST (types: see LEVEL1/ITEMS.txt)\n' % NAME +
        ''.join('item %d %d 1\n' % (KIND[n], t) for n, l in ITEMS.items() for t in l))
    p = os.path.join(d, 'PAGE.txt')
    if not os.path.exists(p):
        open(p, 'w', newline='\n').write('# the page of %s in the level book\ntitle The Toon|Manor\nlike 2\n' % NAME)
