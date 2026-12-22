"""ARM instructions as small operations on expressions, for draft.py.

Expressions are tuples: ('r', n) register, ('c', v) constant, ('sp', off) stack address, (op, a, b), ('neg'|'not', a),
('ld', size, addr) with sizes u8 s8 u16 s16 w d, ('lo'|'hi', signed, a, b) of a long product.
Operations: ('set', [(reg, expr)]), ('st', size, addr, value), ('fl', kind, a, b), ('call', target), ('jump', target),
('ret',), ('sp', delta) and ('raw', text, uses, defs).
"""
SHIFT = ['<<', '>>u', '>>', 'ror']
CONDS = ['eq', 'ne', 'cs', 'cc', 'mi', 'pl', 'vs', 'vc', 'hi', 'ls', 'ge', 'lt', 'gt', 'le', 'al', 'nv']
M32 = 0xFFFFFFFF


def R(n, pc):
    return ('c', pc + 8) if n == 15 else ('r', n)


def shifted(w, pc):
    rm = R(w & 15, pc)
    kind = w >> 5 & 3
    if w & 0x10:
        return (SHIFT[kind], rm, ('r', w >> 8 & 15))
    n = w >> 7 & 31
    if n == 0:
        if kind == 0:
            return rm
        if kind == 3:
            return ('rrx', rm)
        n = 32
    return (SHIFT[kind], rm, ('c', n))


def decode(w, pc, word):
    """(condition, [operations]) of one instruction; word(addr) reads the literal pool."""
    cond = CONDS[w >> 28]
    op = w >> 25 & 7
    rn, rd, rs, rm = w >> 16 & 15, w >> 12 & 15, w >> 8 & 15, w & 15
    if w >> 28 == 15:
        if op == 5:
            t = pc + 8 + (((w & 0xFFFFFF) ^ 0x800000) - 0x800000) * 4 + (w >> 23 & 2)
            return 'al', [('call', ('c', t))]
        return 'al', []                                                     # pld
    if op == 5:
        t = (pc + 8 + (((w & 0xFFFFFF) ^ 0x800000) - 0x800000) * 4) & M32
        return cond, [('call', ('c', t)) if w >> 24 & 1 else ('jump', ('c', t))]
    if op == 4:
        regs = [i for i in range(16) if w >> i & 1]
        load, wb, up, pre = w >> 20 & 1, w >> 21 & 1, w >> 23 & 1, w >> 24 & 1
        n = 4 * len(regs)
        start = (0 if up else -n) + (4 if pre == up else 0)
        delta = n if up else -n
        if rn == 13 and wb:
            if not load:
                return cond, [('sp', delta, regs)]
            out = [('sp', delta, regs)]
            low = [r for r in regs if r < 4 or r == 12]
            if low and 15 not in regs:
                out = [('set', [(r, ('ld', 'w', ('+', ('r', 13), ('c', 4 * regs.index(r))))) for r in low])] + out
            return cond, out + ([('ret',)] if 15 in regs else [])
        base = R(rn, pc)
        at = [(r, ('+', base, ('c', start + 4 * i)) if start + 4 * i else base) for i, r in enumerate(regs)]
        out = []
        if load:
            out.append(('set', [(r, ('ld', 'w', a)) for r, a in at if r != 15]))
            if any(r == 15 for r, a in at):
                out.append(('ret',))
        else:
            out += [('st', 'w', a, R(r, pc)) for r, a in at]
        if wb and not (load and rn in regs):
            out.append(('set', [(rn, ('+', base, ('c', delta)))]))
        return cond, out
    if op in (2, 3) or (op == 0 and w & 0x90 == 0x90 and w & 0x60):
        up, pre, wb = w >> 23 & 1, w >> 24 & 1, w >> 21 & 1
        load = w >> 20 & 1
        if op in (2, 3):
            if op == 3 and w & 0x10:
                return cond, [('raw', f'undefined {w:08x}', [], [])]
            size = 'u8' if w >> 22 & 1 else 'w'
            off = shifted(w, pc) if op == 3 else ('c', w & 0xFFF)
        else:
            sh = w >> 5 & 3
            off = ('c', (w >> 4 & 0xF0) | w & 15) if w >> 22 & 1 else R(rm, pc)
            if not load and sh > 1:
                size, load = 'd', sh == 2
            else:
                size = ['', 'u16', 's8', 's16'][sh] if load else 'u16'
        base = R(rn, pc)
        moved = base if off == ('c', 0) else ('+' if up else '-', base, off)
        addr = moved if pre else base
        out = []
        if load and rn == 15 and off[0] == 'c':
            v = word((pc + 8 + (off[1] if up else -off[1])) & M32) if size == 'w' else None
            if v is not None:
                return cond, [('set', [(rd, ('c', v))])] if rd != 15 else [('jump', ('c', v))]
        if load:
            if size == 'd':
                out.append(('set', [(rd, ('ld', 'w', addr)), (rd + 1, ('ld', 'w', ('+', addr, ('c', 4))))]))
            elif rd == 15:
                out.append(('jump', ('ld', 'w', addr)))
            else:
                out.append(('set', [(rd, ('ld', size, addr))]))
        elif size == 'd':
            out += [('st', 'w', addr, R(rd, pc)), ('st', 'w', ('+', addr, ('c', 4)), R(rd + 1, pc))]
        else:
            out.append(('st', size, addr, R(rd, pc)))
        if (not pre or wb) and not (load and rn == rd):
            if rn == 13:
                d = off[1] if up else -off[1]
                if load and rd == 15:
                    return cond, [('sp', d, [15]), ('ret',)]
                if rd >= 4 and rd != 12:
                    return cond, [('sp', d, [rd])]
                return cond, ([('sp', d, [])] + [('st', 'w', ('r', 13), R(rd, pc))] if not load else out + [('sp', d, [])])
            out.append(('set', [(rn, moved)]))
        return cond, out
    if op == 0 and w & 0xF0 == 0x90:
        if w >> 24 & 1:
            return cond, [('set', [(rd, ('swp', R(rn, pc), R(rm, pc)))])]
        s = w >> 20 & 1
        if w >> 23 & 1:
            signed = w >> 22 & 1
            lo, hi = ('lo', signed, R(rm, pc), R(rs, pc)), ('hi', signed, R(rm, pc), R(rs, pc))
            if w >> 21 & 1:
                lo2 = ('+', ('r', rd), lo)
                hi = ('adc', ('r', rn), hi, ('carry', ('r', rd), lo))
                lo = lo2
            out = [('set', [(rd, lo), (rn, hi)])]
            return cond, out + ([('fl', 's', ('r', rn), ('c', 0))] if s else [])
        e = ('*', R(rm, pc), R(rs, pc))
        if w >> 21 & 1:
            e = ('+', e, R(rd, pc))
        return cond, [('set', [(rn, e)])] + ([('fl', 's', ('r', rn), ('c', 0))] if s else [])
    if op == 0 and w >> 23 & 3 == 2 and not w >> 20 & 1:
        k, lowbits = w >> 21 & 3, w >> 4 & 15
        if lowbits == 1 and k == 1:
            return cond, [('jump', R(rm, pc))] if rm != 14 else [('ret',)]
        if lowbits == 3 and k == 1:
            return cond, [('call', R(rm, pc))]
        if lowbits == 1 and k == 3:
            return cond, [('set', [(rd, ('clz', R(rm, pc)))])]
        if lowbits == 0 and not k & 1:
            return cond, [('set', [(rd, ('psr',))])]
        if lowbits == 0:
            return cond, [('raw', 'psr = {0}', [R(rm, pc)], [])]
        if lowbits == 5:
            return cond, [('set', [(rd, ('q' + ['add', 'sub', 'dadd', 'dsub'][k], R(rm, pc), R(rn, pc)))])]
        if lowbits & 9 == 8:
            half = lambda r, top: ('>>', R(r, pc), ('c', 16)) if top else ('s16', R(r, pc))
            y = half(rs, lowbits & 4)
            if k == 1:
                e = ('>>', ('*', R(rm, pc), y), ('c', 16))
                return cond, [('set', [(rn, e if lowbits & 2 else ('+', e, R(rd, pc)))])]
            e = ('*', half(rm, lowbits & 2), y)
            if k == 0:
                e = ('+', e, R(rd, pc))
            if k == 2:
                return cond, [('raw', '{0}:{1} += {2}', [R(rn, pc), R(rd, pc), e], [rn, rd])]
            return cond, [('set', [(rn, e)])]
        return cond, [('raw', f'unknown {w:08x}', [], [])]
    if op in (0, 1):
        code, s = w >> 21 & 15, w >> 20 & 1
        if op == 1:
            r = w >> 7 & 30
            v = w & 0xFF
            b = ('c', (v >> r | v << (32 - r)) & M32 if r else v)
            if w >> 23 & 3 == 2 and not s:
                return cond, [('raw', 'psr = {0}', [b], [])]
        else:
            b = shifted(w, pc)
        a = R(rn, pc)
        if code in (8, 9, 10, 11):
            return cond, [('fl', ['tst', 'teq', 'cmp', 'cmn'][code - 8], a, b)]
        if code == 13 and rd == 15 and b == ('r', 14):
            return cond, [('ret',)]
        carry = ('cy',)
        e = [('&', a, b), ('^', a, b), ('-', a, b), ('-', b, a), ('+', a, b), ('adc', a, b, carry), ('sbc', a, b, carry), ('sbc', b, a, carry),
             0, 0, 0, 0, ('|', a, b), b, ('&', a, ('not', b)), ('not', b)][code]
        if rd == 15:
            return cond, [('jump', e)]
        if rd == 13:
            if rn == 13 and b[0] == 'c' and code in (2, 4):
                return cond, [('sp', b[1] if code == 4 else -b[1], [])]
            return cond, [('raw', 'sp = {0}', [e], [])]
        out = []
        if s:
            if code in (2, 3):
                out.append(('fl', 'cmp', *((a, b) if code == 2 else (b, a))))
            elif code in (4, 5, 6, 7):
                out.append(('fl', ['adds', 'adcs', 'sbcs', 'sbcs'][code - 4], *((a, b) if code != 7 else (b, a))))
            else:
                out.append(('fl', 's', e, ('c', 0)))
        return cond, out + [('set', [(rd, e)])]
    if op == 7 and w >> 24 & 15 == 14:
        crn, crm, o1, o2 = rn, rm, w >> 21 & 7, w >> 5 & 7
        if w >> 20 & 1:
            return cond, [('set', [(rd, ('cp15', ('c', crn), ('c', crm), ('c', o1 * 8 + o2)))])]
        return cond, [('raw', f'cp15({crn}, {crm}, {o1 * 8 + o2}) = {{0}}', [R(rd, pc)], [])]
    return cond, [('raw', f'swi/unknown {w:08x}', [('r', 0), ('r', 1)], [0])]
