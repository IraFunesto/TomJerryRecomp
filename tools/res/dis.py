"""MIPS R3000 disassembler for the game's code images.

  python dis.py IMAGE [START END]     IMAGE = exe | frontend | game
  python dis.py IMAGE --all > out.txt

exe      = tj_data/SLES_031.81 loaded at 0x80010000 (data after the 0x800 header)
frontend = tj_data/RESOURCE/FRONTEND.OVL loaded at 0x8003BD40
game     = tj_data/RESOURCE/GAME.OVL     loaded at 0x8003BD40
Calls are annotated with the names in tools/res/symbols.txt (address name).
"""
import os, struct, sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
IMAGES = {
    'exe': ('tj_data/SLES_031.81', 0x800, 0x80010000),
    'frontend': ('tj_data/RESOURCE/FRONTEND.OVL', 0, 0x8003BD40),
    'game': ('tj_data/RESOURCE/GAME.OVL', 0, 0x8003BD40),
}
R = ['zero', 'at', 'v0', 'v1', 'a0', 'a1', 'a2', 'a3', 't0', 't1', 't2', 't3', 't4', 't5', 't6', 't7',
     's0', 's1', 's2', 's3', 's4', 's5', 's6', 's7', 't8', 't9', 'k0', 'k1', 'gp', 'sp', 'fp', 'ra']


def load(name):
    path, skip, base = IMAGES[name]
    data = open(os.path.join(ROOT, path), 'rb').read()[skip:]
    return data, base


def symbols():
    syms = {}
    p = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'symbols.txt')
    if os.path.exists(p):
        for line in open(p, encoding='utf-8'):
            line = line.split('#')[0].split()
            if len(line) >= 2:
                syms[int(line[0], 16)] = line[1]
    return syms


def s16(x):
    return x - 0x10000 if x & 0x8000 else x


def dis(a, w, syms={}):
    op = w >> 26; rs = (w >> 21) & 31; rt = (w >> 16) & 31; rd = (w >> 11) & 31
    sh = (w >> 6) & 31; fn = w & 63; imm = w & 0xFFFF
    if w == 0:
        return 'nop'
    if op == 0:
        n = {0x20: 'add', 0x21: 'addu', 0x22: 'sub', 0x23: 'subu', 0x24: 'and', 0x25: 'or',
             0x26: 'xor', 0x27: 'nor', 0x2A: 'slt', 0x2B: 'sltu'}
        if fn in n: return f'{n[fn]} {R[rd]},{R[rs]},{R[rt]}'
        if fn in (0, 2, 3): return f"{['sll', '', 'srl', 'sra'][fn]} {R[rd]},{R[rt]},{sh}"
        if fn in (4, 6, 7): return f"{['sllv', '', 'srlv', 'srav'][fn - 4]} {R[rd]},{R[rt]},{R[rs]}"
        if fn == 8: return f'jr {R[rs]}'
        if fn == 9: return f'jalr {R[rd]},{R[rs]}'
        if fn == 12: return 'syscall'
        if fn == 13: return 'break'
        if fn in (16, 18): return f"{'mfhi' if fn == 16 else 'mflo'} {R[rd]}"
        if fn in (17, 19): return f"{'mthi' if fn == 17 else 'mtlo'} {R[rs]}"
        if fn in (24, 25, 26, 27): return f"{['mult', 'multu', 'div', 'divu'][fn - 24]} {R[rs]},{R[rt]}"
        return f'special {fn:#x}'
    if op == 1:
        n = {0: 'bltz', 1: 'bgez', 16: 'bltzal', 17: 'bgezal'}.get(rt, 'regimm')
        return f'{n} {R[rs]},{a + 4 + 4 * s16(imm):#x}'
    if op in (4, 5):
        return f"{'beq' if op == 4 else 'bne'} {R[rs]},{R[rt]},{a + 4 + 4 * s16(imm):#x}"
    if op in (6, 7):
        return f"{'blez' if op == 6 else 'bgtz'} {R[rs]},{a + 4 + 4 * s16(imm):#x}"
    if op in (2, 3):
        t = (a & 0xF0000000) | ((w & 0x3FFFFFF) << 2)
        nm = syms.get(t)
        return f"{'j' if op == 2 else 'jal'} {t:#x}" + (f'  <{nm}>' if nm else '')
    ops = {8: 'addi', 9: 'addiu', 10: 'slti', 11: 'sltiu', 12: 'andi', 13: 'ori', 14: 'xori'}
    if op in ops:
        v = s16(imm) if op in (8, 9, 10, 11) else hex(imm)
        return f'{ops[op]} {R[rt]},{R[rs]},{v}'
    if op == 15: return f'lui {R[rt]},{imm:#x}'
    mem = {0x20: 'lb', 0x21: 'lh', 0x22: 'lwl', 0x23: 'lw', 0x24: 'lbu', 0x25: 'lhu', 0x26: 'lwr',
           0x28: 'sb', 0x29: 'sh', 0x2A: 'swl', 0x2B: 'sw', 0x2E: 'swr'}
    if op in mem: return f'{mem[op]} {R[rt]},{s16(imm)}({R[rs]})'
    if op == 0x10:
        return {0: 'mfc0', 4: 'mtc0'}.get(rs, 'cop0') + f' {R[rt]},{rd}' if rs in (0, 4) else 'rfe'
    if op == 0x12:
        if w & 0x02000000: return f'gte {w & 0x1FFFFFF:#x}'
        return {0: 'mfc2', 2: 'cfc2', 4: 'mtc2', 6: 'ctc2'}.get(rs, 'cop2') + f' {R[rt]},{rd}'
    if op in (0x32, 0x3A):
        return ('lwc2' if op == 0x32 else 'swc2') + f' {rt},{s16(imm)}({R[rs]})'
    return f'op {op:#x}'


def main():
    name = sys.argv[1]
    data, base = load(name)
    syms = symbols()
    if len(sys.argv) > 2 and sys.argv[2] == '--all':
        a0, a1 = base, base + len(data) // 4 * 4
    else:
        a0, a1 = int(sys.argv[2], 0) & ~3, int(sys.argv[3], 0)
    for a in range(a0, a1, 4):
        o = a - base
        if o < 0 or o + 4 > len(data): break
        w = struct.unpack_from('<I', data, o)[0]
        lab = syms.get(a)
        if lab: print(f'\n{lab}:')
        print(f'{a:08x}  {w:08x}  {dis(a, w, syms)}')


if __name__ == '__main__':
    main()
