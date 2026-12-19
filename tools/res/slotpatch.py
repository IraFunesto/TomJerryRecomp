"""Patches for feature big-memory: the per-object model slot table of GAME.OVL
(0x8006B890, 239 entries of {s16 class, u32 model}) moves to 0x80700000 in the
8 MB RAM with SLOTS entries. Prints the manifest [[patch]] entries.
GAME.OVL is at LBA 155 (disc_user offset 317440), loaded at 0x8003BD40."""
import struct, sys
OVL, BASE, DISC = 'tj_data/RESOURCE/GAME.OVL', 0x8003BD40, 155 * 2048
NEW, SLOTS = 0x80700000, 4096
d = open(OVL, 'rb').read()
W = lambda a: struct.unpack_from('<I', d, a - BASE)[0]
out = []
def patch(a, new, what):
    old = W(a)
    out.append('[[patch]]\nfeature = "big-memory"\ntarget = "disc_user"\n'
               f'offset = {DISC + a - BASE:<22} # {a:#010x} {what}\n'
               f'expected = "{struct.pack("<I", old).hex(" ")}"\n'
               f'replace = "{struct.pack("<I", new).hex(" ")}"\n')
hi, lo = NEW >> 16, NEW & 0xFFFF
for a in range(BASE, BASE + len(d) - 3, 4):
    w = W(a); op = w >> 26; imm = w & 0xFFFF; rs = (w >> 21) & 31
    if op not in (0x09, 0x21, 0x23, 0x25, 0x29, 0x2B) or imm not in (0xB890, 0xB894) or not rs: continue
    for k in range(1, 6):
        v = W(a - 4 * k)
        if v >> 26 == 0x0F and (v >> 16) & 31 == rs: break
    else: sys.exit(f'no lui for {a:#x}')
    assert v & 0xFFFF == 0x8007, hex(a)
    patch(a - 4 * k, (v & 0xFFFF0000) | hi, 'lui hi of the slot table')
    patch(a, (w & 0xFFFF0000) | (lo + imm - 0xB890), 'slot table +%d' % (imm - 0xB890))
for a in (0x8003FDA8, 0x800400E0, 0x8004059C):
    w = W(a); assert w & 0xFFFF == 239, hex(a)
    patch(a, (w & 0xFFFF0000) | SLOTS, f'{SLOTS} slots instead of 239')
for a in range(0x8003F4D0, 0x8003F500, 4):
    if W(a) == 0x3C040001: patch(a, 0x3C040004, "lui hi of a packet buffer's size")
print('\n'.join(out))
print(f'# {len(out)} patches', file=sys.stderr)
