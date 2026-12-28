#!/usr/bin/env python3
"""Second translation step: the recompiler's C, instruction by instruction with
the console's clock beside each one, into plain C.

  registers        locals, written back where somebody else may look
  the clock        one addition a block (one cycle an instruction)
  loads, stores    straight into the memory array; pages that hold code, and
                   everything that is not memory, by the runtime's own way
  calls            real calls when the callee is this program's and its code in
                   memory is still the one it was made from; otherwise back to
                   the dispatcher, as before
  interrupt checks only when a device has something due (port_due)

The input's grammar is small and regular (some fifty shapes of statement); a
line this script does not know stops it.

  port.py --game generated --stem SLES_031.81 --overlays DIR --out DIR
"""
import argparse, collections, glob, os, re, sys

ap = argparse.ArgumentParser()
ap.add_argument('--game', required=True)
ap.add_argument('--stem', required=True)
ap.add_argument('--overlays', required=True)
ap.add_argument('--out', required=True)
A = ap.parse_args()

DROP_MACROS = {'PSX_ENABLE_BLOCK_CYCLES': True, 'PSX_COSIM': False}
FUNC = re.compile(r'^(?:static )?void (\w+)\(CPUState\* cpu(, uint32_t entry)?\)$')


def preprocess(lines):
    """Resolve the generated conditionals: release build, clock on, no oracle."""
    out, stack = [], []
    for l in lines:
        s = l.strip()
        if s.startswith('#'):
            if s.startswith('#ifdef PSX_ENABLE_BLOCK_CYCLES') or s.startswith('#if defined(PSX_ENABLE_BLOCK_CYCLES)'):
                stack.append(True)
            elif s.startswith('#ifdef PSX_COSIM') or s.startswith('#ifndef PSX_NO_DEBUG_TOOLS'):
                stack.append(False)
            elif s.startswith('#endif'):
                stack.pop()
            else:
                raise SystemExit('conditional not known: ' + s)
            continue
        if all(stack):
            out.append(l)
    return out


PGXP = re.compile(r'\bPGXP_\w+\((?:[^()]|\((?:[^()]|\([^()]*\))*\))*\);')
COMMENT = re.compile(r'/\*(.*?)\*/')
R = r'cpu->gpr\[(\d+)\]'


def branch_blocks(body):
    """[(label or None, [lines])]"""
    blocks, cur = [], (None, [])
    for l in body:
        m = re.match(r'^(block_([0-9A-F]{8})):$', l.strip())
        if m:
            blocks.append(cur)
            cur = (m.group(1), [])
        else:
            cur[1].append(l)
    blocks.append(cur)
    return blocks


class Unknown(Exception):
    pass


OKCALL = re.compile(r'\b([A-Za-z_]\w*)\s*\(')
KNOWN = {'if', 'switch', 'uint32_t', 'int32_t', 'port_lw', 'port_lh', 'port_lb', 'port_sw', 'port_sh', 'port_sb',
         'port_lwl', 'port_lwr', 'port_swl', 'port_swr', 'gte_write_data', 'gte_read_data', 'gte_write_ctrl',
         'gte_read_ctrl', 'gte_execute', 'gte_precision_store_word', 'psx_ws_x_margin'}


def translate(name, lines, ns, calls, stats):
    """One function's lines (between the braces) to the new C."""
    lines = preprocess(lines)
    text = []
    for l in lines:
        l = PGXP.sub('', l)
        text.append(l.rstrip())
    # head: entry switch and hooks, up to the first block
    blocks = branch_blocks(text)
    head = blocks[0][1]
    blocks = blocks[1:]
    labels = {b[0] for b in blocks}
    conts = {}
    bad = None
    hook = None
    entry_pc = None
    for l in head:
        s = COMMENT.sub('', l).strip()
        m = re.match(r'case 0x([0-9A-F]{8})u: goto (block_[0-9A-F]{8});', s)
        if m:
            conts[m.group(1)] = m.group(2)
            continue
        m = re.match(r'case 0x([0-9A-F]{8})u: break;', s)
        if m:
            entry_pc = m.group(1)
            continue
        m = re.match(r'default: cpu->pc = _cont; psx_native_bad_entry\(cpu, 0x([0-9A-F]{8})u, _cont\); return;', s)
        if m:
            bad = m.group(1)
            continue
        m = re.match(r'if \(psx_mod_function_entry\(cpu, 0x([0-9A-F]{8})u\)\) return;', s)
        if m:
            hook = m.group(1)
            continue
        if s in ('', '}', 'default: break;', 'if (cpu->pc != 0u) {', 'switch (_cont) {',
                 'uint32_t _cont = cpu->pc; cpu->pc = 0;', 'psx_cyc_bb_defer_begin();',
                 '__attribute__((cleanup(psx_cyc_bb_defer_cleanup))) int _psx_cyc_bb_guard = 1;') or \
           s.startswith('debug_server_log_call_entry('):
            continue
        raise Unknown('head: ' + s)

    used, modded = set(), set()
    out_blocks = []      # (label, [ (kind, text...) ])
    info = {}            # label -> dict(store, load, call, succ)
    for label, body in blocks:
        out = []
        st = dict(stores=0, loads=0, calls=0, succ=[])
        link = None
        falls = True
        for l in body:
            comments = COMMENT.findall(l)
            s = COMMENT.sub('', l)
            s = re.sub(r'//.*', '', s).strip()
            if not s or s == ';':
                continue
            # ---- the clock and what goes with it
            m = re.match(r'if \(psx_slice_block\(cpu, 0x[0-9A-F]{8}u, (\d+)u, \d+\)\) return;$', s)
            if m:
                out.append(('cyc', int(m.group(1))))
                continue
            if re.match(r'(psx_cyc_step|psx_icache_fetch|psx_gte_stall|psx_muldiv_stall|psx_gte_read|psx_cyc_bb_defer_flush)\([^;]*\);$', s):
                continue
            if re.match(r'psx_muldiv_set\(cpu, [^;]*\);$', s):
                continue
            if re.match(r'cpu->ld_absorb = \d+u; cpu->ld_which_t = \d+u;$', s):
                continue
            # ---- interrupt checks are joined to the transfer that follows them
            m = re.match(r'psx_check_interrupts_at\(cpu, (0x[0-9A-F]{8}u|_jt_[0-9A-F]{8})\);$', s)
            if m:
                out.append(('check', m.group(1)))
                continue
            m = re.match(r'goto (block_[0-9A-F]{8});$', s)
            if m:
                out.append(('goto', m.group(1)))
                st['succ'].append(m.group(1))
                continue
            m = re.match(r'cpu->pc = (0x[0-9A-F]{8}u|_jt_[0-9A-F]{8}); return;$', s)
            if m:
                out.append(('exit', m.group(1), link, ' '.join(comments)))
                st['calls'] += 1
                continue
            m = re.match(r'if \(!psx_game_text_native_ok\((0x[0-9A-F]{8}u)\)\) \{ cpu->pc = (0x[0-9A-F]{8}u); return; \}$', s)
            if m:
                out.append(('guard', m.group(1)))
                st['calls'] += 1
                continue
            m = re.match(r'((?:\w+_)?func_[0-9A-F]{8}|\w*psx_alias_body_[0-9A-F]{8}|\w+_alias_body_[0-9A-F]{8})\(cpu(, 0x[0-9A-F]{8}u)?\);( return;)?$', s)
            if m:
                out.append(('tail', m.group(1), m.group(2) or '', bool(m.group(3))))
                st['calls'] += 1
                continue
            m = re.match(r'(if \()?psx_syscall\(cpu, (\w+)\)(\) return)?;$', s)
            if m:
                out.append(('syscall', m.group(2), bool(m.group(1))))
                st['calls'] += 1
                continue
            m = re.match(r'if \(psx_mod_function_entry\(cpu, (0x[0-9A-F]{8}u)\)\) return;$', s)
            if m:
                out.append(('hook', m.group(1)))
                st['calls'] += 1
                continue
            # ---- plain statements
            s = re.sub(r'g_debug_last_store_pc = 0x[0-9A-F]{8}u; ?', '', s)
            s = s.replace('psx_store_cycle_barrier(); ', '')
            n = len(re.findall(r'cpu->write_(?:word|half|byte)\(|_swl\(cpu|_swr\(cpu|\bpsx_sw[lr]\(cpu', s))
            st['stores'] += n
            st['loads'] += len(re.findall(r'psx_cyc_load_\w+\(|psx_cyc_lwc2_read\(|lw[lr]\(cpu', s))
            s = re.sub(r'cpu->write_word\(', 'PSW(', s)
            s = re.sub(r'cpu->write_half\(', 'PSH(', s)
            s = re.sub(r'cpu->write_byte\(', 'PSB(', s)
            s = re.sub(r'psx_cyc_load_(word|half|byte)\(cpu, (.*?), \d+, 0x[0-9A-F]+u\)',
                       lambda m: {'word': 'PLW', 'half': 'PLH', 'byte': 'PLB'}[m.group(1)] + '(' + m.group(2) + ')', s)
            s = re.sub(r'psx_cyc_lwc2_read\(cpu, (\w+)\)', r'PLW(\1)', s)
            s = re.sub(r'\b\w*psx_lw([lr])\(cpu, (.*?), (cpu->gpr\[\d+\]), \d+, 0x[0-9A-F]+u\)', r'PLW\1(\2, \3)', s)
            s = re.sub(r'\b\w*psx_sw([lr])\(cpu, (.*?), (cpu->gpr\[\d+\])\)', r'PSW\1(\2, \3)', s)
            m = re.search(r'cpu->cop0\[\d+\] = ', s)
            if m:
                s += ' g_port_hint = 1;'
            m = re.match(r'cpu->gpr\[31\] = (0x[0-9A-F]{8}u);$', s)
            if m and any('link before delay slot' in c for c in comments):
                link = m.group(1)
            # registers
            for m in re.finditer(R + r'( = )?', s):
                k = int(m.group(1))
                if k == 0:
                    if m.group(2):
                        raise Unknown('write to r0: ' + s)
                    continue
                used.add(k)
                if m.group(2):
                    modded.add(k)
            for h in ('hi', 'lo'):
                if 'cpu->' + h in s:
                    used.add(h)
                    if re.search(r'cpu->%s = ' % h, s):
                        modded.add(h)
            s = re.sub(R, lambda m: '0u' if m.group(1) == '0' else 'r' + m.group(1), s)
            s = s.replace('cpu->hi', 'hi').replace('cpu->lo', 'lo')
            for c in OKCALL.findall(s):
                if c not in KNOWN and c not in ('PSW', 'PSH', 'PSB', 'PLW', 'PLH', 'PLB', 'PLWl', 'PLWr', 'PSWl', 'PSWr'):
                    raise Unknown('call: ' + s)
            if re.search(r'cpu->(?!gte_data|gte_ctrl|cop0)', s):
                raise Unknown('cpu: ' + s)
            out.append(('raw', s))
        out_blocks.append((label, out))
        info[label] = st

    # ---- loops that only wait: every check counts there (the idle skip)
    order = [b[0] for b in out_blocks]
    pos = {l: i for i, l in enumerate(order)}
    waits = set()
    for i, l in enumerate(order):
        for t in info[l]['succ']:
            if t in pos and pos[t] <= i:
                body = order[pos[t]:i + 1]
                if i - pos[t] <= 6 and not any(info[x]['stores'] or info[x]['calls'] for x in body) and \
                        any(info[x]['loads'] for x in body):
                    waits.add((l, t))

    # ---- which registers may differ from the CPUState at each point
    def regs_written(s):
        r = {int(k) for k in re.findall(r'\br(\d+) = ', s)}
        r |= {h for h in ('hi', 'lo') if re.search(r'\b%s = ' % h, s)}
        return r
    dirty_in = {l: set() for l in order}
    changed = True
    while changed:
        changed = False
        for i, l in enumerate(order):
            d = set(dirty_in[l])
            last = None
            for op in out_blocks[i][1]:
                if op[0] == 'raw':
                    d |= regs_written(op[1])
                elif op[0] in ('syscall', 'hook', 'guard'):
                    pass
                elif op[0] == 'goto':
                    if not d <= dirty_in[op[1]]:
                        dirty_in[op[1]] |= d
                        changed = True
                last = op[0]
            # falling through to the next label
            if last not in ('goto', 'exit', 'tail') and i + 1 < len(order):
                n = order[i + 1]
                if not d <= dirty_in[n]:
                    dirty_in[n] |= d
                    changed = True
            elif i + 1 < len(order) and last in ('goto',) and out_blocks[i][1][-1][0] == 'raw':
                pass

    key = lambda k: (isinstance(k, str), k)
    names = lambda ks: sorted(ks, key=key)
    var = lambda k: k if isinstance(k, str) else 'r%d' % k
    cpu = lambda k: 'cpu->' + k if isinstance(k, str) else 'cpu->gpr[%d]' % k
    allregs = names(used | modded)
    O = []
    w = O.append
    load_all = ' '.join('%s = %s;' % (var(k), cpu(k)) for k in allregs)
    store = lambda ks: ' '.join('%s = %s;' % (cpu(k), var(k)) for k in names(ks))
    w('PORT_FN void %s(CPUState* cpu)' % name)
    w('{')
    if allregs:
        w('    uint32_t %s;' % ', '.join(var(k) for k in allregs))
    w('    uint32_t _ep; (void)_ep;')
    w('    PORT_MEM;')
    w('#define RELOAD do { %s } while (0)' % load_all)
    w('    RELOAD;')
    if conts or bad:
        w('    if (cpu->pc != 0u) {')
        w('        _ep = cpu->pc; cpu->pc = 0;')
        w('        goto port_enter;')
        w('    }')
    if hook:
        w('    if (psx_mod_function_entry(cpu, 0x%su)) return;' % hook)
        w('    RELOAD;')
    edges = set()
    for i, (label, ops) in enumerate(out_blocks):
        w('%s:;' % label)
        d = set(dirty_in[label])
        st = info[label]
        pending = None
        depth = '    '
        for op in ops:
            k = op[0]
            if k == 'cyc':
                w(depth + 'PORT_BLOCK(%d, %d);' % (op[1], st['stores']))
            elif k == 'raw':
                w(depth + op[1])
                d |= regs_written(op[1])
            elif k == 'check':
                pending = op[1]
            elif k == 'goto':
                t = op[1]
                if pending is not None:
                    edges.add(t)
                    w(depth + '%s(0x%su)' % ('PORT_EDGE_WAIT' if (label, t) in waits else 'PORT_EDGE', t[6:]))
                    pending = None
                w(depth + 'goto %s;' % t)
            elif k == 'exit':
                t, link = op[1], op[2]
                w(depth + store(d))
                if pending is not None:
                    w(depth + 'if (PORT_DUE()) { psx_check_interrupts_at(cpu, %s); cpu->pc = %s; return; }' % (pending, t))
                    pending = None
                done = False
                if 'CPS jal ' in op[3] + ' ' and link and t.startswith('0x'):
                    c = calls(t[2:10])
                    cont = 'block_' + link[2:10]
                    if c and cont in labels:
                        w(depth + 'PORT_CALL(%s, %s, %s, %s)' % (c[0], c[1], link, cont))
                        stats['direct'] += 1
                        done = True
                if not done and t.startswith('0x'):
                    stats['far'] += 1
                if not done and not t.startswith('0x'):
                    # a jump table inside this function
                    if 'jr cpu->gpr' in op[3] and conts:
                        w(depth + '_ep = %s; goto port_jump;' % t)
                        stats['table'] += 1
                        done = 'jump'
                    elif 'jalr' in op[3]:
                        stats['jalr'] += 1
                if done != 'jump':
                    w(depth + 'cpu->pc = %s; return;' % t)
            elif k == 'guard':
                w(depth + 'if (!psx_game_text_native_ok(%s)) { %s cpu->pc = %s; return; }' % (op[1], store(d), op[1]))
            elif k == 'tail':
                # (a piece the next one follows: whatever comes after it in C is never reached)
                w(depth + '%s %s(cpu%s); return;' % (store(d), op[1], op[2]))
            elif k == 'syscall':
                if op[2]:
                    w(depth + '%s if (psx_syscall(cpu, %s)) return; RELOAD; g_port_hint = 1;' % (store(d), op[1]))
                else:
                    w(depth + '%s psx_syscall(cpu, %s); RELOAD; g_port_hint = 1;' % (store(d), op[1]))
            elif k == 'hook':
                w(depth + '%s if (psx_mod_function_entry(cpu, %s)) return; RELOAD;' % (store(d), op[1]))
    if not ops or ops[-1][0] in ('raw', 'cyc') :
        w('    %s return;' % store(set(modded)))
    tj = stats['table_here'] = any('goto port_jump' in l for l in O)
    if edges:
        w('port_edge:')
        w('    %s' % store(modded))
        w('    psx_check_interrupts_at(cpu, _ep);')
        w('    RELOAD;')
        w('    switch (_ep) {')
        for t in sorted(edges):
            w('        case 0x%su: goto %s;' % (t[6:], t))
        w('        default: __builtin_unreachable();')
        w('    }')
    if tj:
        w('port_jump:')
        w('    switch (_ep) {')
        for a, b in sorted(conts.items()):
            w('        case 0x%su: goto %s;' % (a, b))
        w('        default: cpu->pc = _ep; return;')
        w('    }')
    if conts or bad:
        w('port_enter:')
        w('    switch (_ep) {')
        for a, b in sorted(conts.items()):
            w('        case 0x%su: goto %s;' % (a, b))
        if bad:
            if entry_pc:
                first = order[0]
                if hook:
                    w('        case 0x%su: if (psx_mod_function_entry(cpu, 0x%su)) return; RELOAD; goto %s;' % (entry_pc, hook, first))
                else:
                    w('        case 0x%su: goto %s;' % (entry_pc, first))
            w('        default: cpu->pc = _ep; psx_native_bad_entry(cpu, 0x%su, _ep); return;' % bad)
        else:
            if hook:
                w('        default: if (psx_mod_function_entry(cpu, 0x%su)) return; RELOAD; goto %s;' % (hook, order[0]))
            else:
                w('        default: goto %s;' % order[0])
        w('    }')
    w('#undef RELOAD')
    w('}')
    return O


def split_functions(text):
    """[('text', str) | ('fn', name, has_entry, [body lines])]"""
    out, lines, i = [], text.split('\n'), 0
    keep = []
    while i < len(lines):
        m = FUNC.match(lines[i])
        if m and i + 1 < len(lines) and lines[i + 1] == '{':
            j = i + 2
            while lines[j] != '}':
                j += 1
            if keep:
                out.append(('text', '\n'.join(keep)))
                keep = []
            out.append(('fn', m.group(1), bool(m.group(2)), lines[i + 2:j], lines[i:j + 1]))
            i = j + 1
        else:
            keep.append(lines[i])
            i += 1
    if keep:
        out.append(('text', '\n'.join(keep)))
    return out


def main():
    os.makedirs(A.out, exist_ok=True)
    stats = collections.Counter()
    pf = []                                # (id, kind, ranges, crc)
    # ---- the main program
    ranges, cur = {}, None
    for l in open(os.path.join(A.game, A.stem + '_full.ranges')):
        t = l.split()
        if t and t[0] == 'F':
            cur = ranges.setdefault(t[1].upper(), [])
            fresh = not cur
        elif t and t[0] == 'R' and fresh:
            cur.append((int(t[1], 16) & 0x1fffffff, int(t[2], 16)))
    game_files = sorted(glob.glob(os.path.join(A.game, A.stem + '_full_0*.c')))
    game_src = {f: split_functions(open(f, encoding='utf-8').read()) for f in game_files}
    game = {}
    for f, parts in game_src.items():
        for p in parts:
            if p[0] == 'fn' and re.match(r'^func_[0-9A-F]{8}$', p[1]) and p[1][5:] in ranges:
                game[p[1][5:]] = p[1]
    for a in sorted(game):
        pf.append(('PF_G_' + a, 0, ranges[a], 0))
    # ---- the code from the disc
    disp = open(os.path.join(A.overlays, 'overlays_static.c'), encoding='utf-8').read()
    rng = {}
    for m in re.finditer(r'static const uint32_t (psx_ov_static_ranges_\d+)\[\] = \{([^}]*)\};', disp):
        v = [int(x.strip().rstrip('u'), 0) for x in m.group(2).split(',') if x.strip()]
        rng[m.group(1)] = list(zip(v[::2], v[1::2]))
    var = {}
    for m in re.finditer(r'\{ (psx_ov_static_ranges_\d+), (\d+)u, 0x([0-9A-F]+)u, (\w+) \}', disp):
        var[m.group(4)] = (rng[m.group(1)], int(m.group(3), 16))
    ov_files = sorted(glob.glob(os.path.join(A.overlays, 'overlays_static_0*.c')))

    def emit(path, parts, calls, head):
        out = [head]
        for p in parts:
            if p[0] == 'text':
                out.append(p[1])
                continue
            _, name, has_entry, body, whole = p
            if has_entry or not any(l.startswith('block_') for l in body):
                out.append('\n'.join(whole))      # shared alias bodies and resume entries stay
                stats['kept'] += 1
                continue
            try:
                out.append('\n'.join(translate(name, body, None, calls, stats)))
                stats['done'] += 1
            except Unknown as e:
                out.append('\n'.join(whole))
                stats['unknown'] += 1
                print('kept as it is:', name, '-', str(e)[:150])
        with open(path, 'w', encoding='utf-8', newline='\n') as fh:
            fh.write('\n'.join(out) + '\n')

    head = '/* Made by tools/port/port.py - do not edit. */\n#include "psx_port.h"\n#include "port_fns.h"\n'
    gcall = lambda a: (game[a], 'PF_G_' + a) if a in game else None
    ov_parts = []
    low = {}        # functions of the main program made from memory (changed, or not in its own list)
    for n, f in enumerate(ov_files):
        parts = split_functions(open(f, encoding='utf-8').read())
        mine = {}
        for p in parts:
            if p[0] == 'fn' and not p[2]:
                m = re.match(r'^(ov_\w+)_func_([0-9A-F]{8})$', p[1])
                if m and p[1] in var and any(l.startswith('block_') for l in p[3]):
                    mine[m.group(2)] = p[1]
        if 'ov_frag_' in f or not mine:
            mine = {}
        for a, s in sorted(mine.items()):
            pf.append(('PF_%d_%s' % (n, a), 1, var[s][0], var[s][1]))

        ov_parts.append((n, f, parts, mine))
        if mine and max(mine) < '80030000':
            for a, s in mine.items():
                low[a] = (s, 'PF_%d_%s' % (n, a))
    for n, f, parts, mine in ov_parts:
        def call(a, mine=mine, n=n):
            if a in mine:
                return (mine[a], 'PF_%d_%s' % (n, a))
            return low.get(a) or gcall(a)
        emit(os.path.join(A.out, os.path.basename(f)), parts, call, head)
    for f, parts in game_src.items():
        emit(os.path.join(A.out, os.path.basename(f)), parts, lambda a: low.get(a) or gcall(a), head)
    with open(os.path.join(A.out, 'overlays_static.c'), 'w', encoding='utf-8', newline='\n') as fh:
        fh.write(disp)
    # ---- what each function's code is made of
    with open(os.path.join(A.out, 'port_fns.h'), 'w', newline='\n') as fh:
        fh.write('/* Made by tools/port/port.py - do not edit. */\n#pragma once\n#include "psx_port.h"\n')
        for a in sorted(game):
            fh.write('void %s(CPUState* cpu);\n' % game[a])
        for a in sorted(low):
            fh.write('void %s(CPUState* cpu);\n' % low[a][0])
        for i, k, r, c in pf:
            fh.write('extern PortFn %s;\n' % i)
    with open(os.path.join(A.out, 'port_fns.c'), 'w', newline='\n') as fh:
        fh.write('/* Made by tools/port/port.py - do not edit. */\n#include "psx_port.h"\n#include "port_fns.h"\n')
        for i, k, r, c in pf:
            fh.write('static const uint32_t R_%s[] = { %s };\n' % (i, ', '.join('0x%08Xu, %du' % x for x in r)))
            fh.write('PortFn %s = { 0xFFFFFFFFu, 0, R_%s, %du, 0x%08Xu, %d };\n' % (i, i, len(r), c, k))
        fh.write('PortFn* const g_port_fns[] = { %s };\n' % ', '.join('&' + x[0] for x in pf))
        fh.write('const unsigned g_port_fn_count = %du;\n' % len(pf))
    print(dict(stats))


main()
