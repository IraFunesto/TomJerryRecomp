"""Patches for feature big-memory: 3 and 4 players (plugins/tomjerry_four.c).
GAME.OVL's table of the rooms in use (0x8006D588, 3 slots of 832 bytes, one for
each character) moves to 0x806F0000 in the 8 MB RAM with 5 slots of 1664 bytes;
the list of who is in the room (+826, two entries) moves to +840, eight. Who
threw or holds an object (+246) and who is in a room are told by the
characters' byte +715 (the plugin's) instead of their kind (+237), so that two
players may be the same character. Prints the manifest [[patch]] entries.
GAME.OVL is at LBA 155 (disc_user offset 317440), loaded at 0x8003BD40."""
import struct, sys
OVL, BASE, DISC = 'tj_data/RESOURCE/GAME.OVL', 0x8003BD40, 155 * 2048
NEW, SLOTS, OLD = 0x806F0000, 5, 0x8006D588
d = open(OVL, 'rb').read()
W = lambda a: struct.unpack_from('<I', d, a - BASE)[0]
seen = {}
def patch(a, new, what):
    old = W(a)
    if seen.get(a, new) != new: sys.exit(f'two patches at {a:#x}')
    if a in seen: return
    seen[a] = new
    print('[[patch]]\nfeature = "big-memory"\ntarget = "disc_user"\n'
          f'offset = {DISC + a - BASE:<22} # {a:#010x} {what}\n'
          f'expected = "{struct.pack("<I", old).hex(" ")}"\n'
          f'replace = "{struct.pack("<I", new).hex(" ")}"\n')
FUNCS = [(0x8003E770, 0x8003E7C4), (0x80040664, 0x80040854), (0x80045318, 0x80045468), (0x80045D24, 0x80045DF4),
         (0x8004B938, 0x8004BA44), (0x8004FA2C, 0x8004FA9C), (0x8004FA9C, 0x8004FB24), (0x80053E34, 0x80053F30)]
for lo, hi in FUNCS:
    n = 0
    for a in range(lo, hi, 4):                       # the address: lui + offset
        w = W(a); op = w >> 26; imm = w & 0xFFFF; rs = (w >> 21) & 31
        if op in (0x09, 0x20, 0x24, 0x28) and imm in ((OLD + o) & 0xFFFF for o in (0, 830, 831)):
            for k in range(1, 4):
                v = W(a - 4 * k)
                if v >> 26 == 0x0F and (v >> 16) & 31 == rs: break
            else: sys.exit(f'no lui for {a:#x}')
            assert v & 0xFFFF == 0x8007
            patch(a - 4 * k, (v & 0xFFFF0000) | NEW >> 16, 'lui hi of the rooms in use')
            patch(a, (w & 0xFFFF0000) | (NEW & 0xFFFF) + (imm - (OLD & 0xFFFF)), 'rooms in use +%d' % (imm - (OLD & 0xFFFF)))
            n += 1
    assert n, hex(lo)
    sh = [a for a in range(lo, hi, 4) if W(a) & 0xFFE007FF == 0x00000180]        # sll x,x,6: 13 * 64
    assert len(sh) == 1, (hex(lo), len(sh))
    patch(sh[0], W(sh[0]) + 0x40, '1664 bytes a slot')
    lim = [a for a in range(sh[0], hi, 4) if W(a) >> 26 in (0x0A, 0x0B) and W(a) & 0xFFFF == 3]
    patch(lim[0], (W(lim[0]) & 0xFFFF0000) | SLOTS, f'{SLOTS} slots')
for a, o in ((0x800411A0, 840), (0x8004F5A4, 840), (0x8004F730, 840), (0x8004FEC0, 840), (0x8004FEE0, 840), (0x8004FF0C, 842), (0x8004FF1C, 840)):
    assert W(a) & 0xFFFF == o - 14, hex(a)
    patch(a, (W(a) & 0xFFFF0000) | o, 'who is in the room')
KIND = lambda a: a
for a in range(0x8004F594, 0x8004F5A8, 4):
    if W(a) >> 26 == 0x24 and W(a) & 0xFFFF == 237: patch(a, W(a) - 237 + 715, 'by its tag')
for a in (0x80042FF4, 0x80043070, 0x80044750, 0x80044800, 0x800449A8, 0x80044B94, 0x8004F724, 0x8004FEBC,
          0x8004E4E8, 0x8004E808,                            # who set a thing of the room going (telly, radio..), who walked into it
          0x800484F0, 0x80051F3C, 0x8005D7E8, 0x8005D820):   # who laid a trap, whose stars, whose blow (for the CPU)
    assert W(a) >> 26 == 0x24 and W(a) & 0xFFFF == 237, hex(a)
    patch(a, W(a) - 237 + 715, 'by its tag')
# "Jerry if its owner is Jerry's kind, else Tom" -> asked to 0x80042E5C, as elsewhere
JAL = 0x0C000000 | (0x80042E5C & 0x0FFFFFFF) >> 2
def ask(lo, hi, obj, reg, first=()):
    code = list(first) + [0x90000000 | obj << 21 | 4 << 16 | 246, 0, JAL, 0, 2 << 21 | reg << 11 | 0x21,
                          4 << 21 | 3 << 11 | 0x21]          # v1: the owner, compared again further on
    n = (hi - lo) // 4
    assert len(code) <= n
    for i, w in enumerate(code + [0] * (n - len(code))): patch(lo + 4 * i, w, 'whose it is: ask')
ask(0x8003F69C, 0x8003F6C0, 18, 16)                          # what is in hand: s2 -> s0
ask(0x800442F4, 0x80044318, 17, 21, [W(0x80044310)])         # a hit: s1 -> s5
ask(0x800451E0, 0x80045204, 17, 4)                           # stars: s1 -> a0
ask(0x8004BEC8, 0x8004BEEC, 16, 18)                          # a missile: s0 -> s2
print(f'# {len(seen)} patches', file=sys.stderr)
