"""PSO GameCube quest .bin (dis)assembler.

Opcode semantics come from a matching decompilation of the retail interpreter
(pso-decomp, GPOE8P / USA v1.02): data/optable.json maps every opcode index to
its (argument-decoder, handler). data/names.json maps opcode index -> the qedit
mnemonic used in .pasm; data/sig.json gives, for each stack-argument opcode, the
fixed sequence of arg_push kinds its operands use.

Byte format (all verified byte-exact against a real quest):
  * header QuestBinHeader (0x1D4 bytes): code_offset, function_table_offset,
    size (all little-endian u32), then language/number/name/descriptions kept
    verbatim.
  * code: a stream of 1-byte opcodes; 0xF8/0xF9 are two-byte "page" prefixes
    (index = 0x100/0x200 + next byte).
  * function table: u32 (little-endian) per label index = that label's offset
    from code start; 0xFFFFFFFF for an unused index.
  * multi-byte immediates are little-endian; quest text is single-byte,
    NUL-terminated, with <cr> meaning newline (0x0A).
  * "stack" opcodes take their operands from preceding arg_push* opcodes
    (qedit prints them merged onto the opcode line).
"""
import json, os, re, struct

_D = os.path.join(os.path.dirname(__file__), 'data')
OPT = json.load(open(os.path.join(_D, 'optable.json')))
GETARGS = [g for g, h in OPT]
NAMES = {int(k): v for k, v in json.load(open(os.path.join(_D, 'names.json'))).items()}
SIG = {int(k): v for k, v in json.load(open(os.path.join(_D, 'sig.json'))).items()}
MNEM2OP = {v: k for k, v in NAMES.items()}

INLINE = {
    'qst_getargs_void': [], 'qst_getargs_void_reset': [],
    'qst_getargs_u8': ['B'], 'qst_getargs_u8_u8': ['B', 'B'],
    'qst_getargs_u8_s32': ['B', 'L'], 'qst_getargs_s32': ['L'],
    'qst_getargs_u16_2': ['W'], 'qst_getargs_u16': ['W'],
    'qst_getargs_u8_u16': ['B', 'W'], 'qst_getargs_u8_u8_u16': ['B', 'B', 'W'],
    'qst_getargs_u8_s32_u16': ['B', 'L', 'W'], 'qst_getargs_u16_u8': ['W', 'B'],
    'qst_getargs_u16_u8_u8ptr': ['J'], 'qst_getargs_u8_u8_u16ptr': ['K'],
    'qst_getargs_cstring': ['S'],
}
ARGPUSH = {0x48: 'pushr', 0x49: 'pushl', 0x4A: 'pushb', 0x4B: 'pushw',
           0x4C: 'pusha', 0x4D: 'pusho', 0x4E: 'pushs'}
PUSHOP = {v: k for k, v in ARGPUSH.items()}
HDR_SIZE = 0x1D4


# ---------------------------------------------------------------- bin parse
def parse_bin(dec):
    code_off, ft_off, size = struct.unpack_from('<III', dec, 0)
    rest = dec[12:HDR_SIZE]
    code = dec[code_off:ft_off]
    nft = (len(dec) - ft_off) // 4
    ft = [struct.unpack_from('<I', dec, ft_off + 4 * i)[0] for i in range(nft)]
    return rest, code, ft


def _read_str(code, p):
    s = p
    while p < len(code) and code[p] != 0:
        p += 1
    return code[s:p].decode('latin-1'), p + 1


# ---------------------------------------------------------------- disassemble
def decode_stream(code):
    p, out, pending, pstart = 0, [], [], None
    while p < len(code):
        off = p
        b = code[p]; p += 1
        op = 0x100 + code[p] if b == 0xF8 else (0x200 + code[p] if b == 0xF9 else b)
        if b in (0xF8, 0xF9):
            p += 1
        if op in ARGPUSH:
            k = ARGPUSH[op]
            if k in ('pushr', 'pushb', 'pusha'):
                v = code[p]; p += 1
            elif k == 'pushl':
                v = struct.unpack_from('<I', code, p)[0]; p += 4
            elif k in ('pushw', 'pusho'):
                v = struct.unpack_from('<H', code, p)[0]; p += 2
            else:
                v, p = _read_str(code, p)
            if not pending:
                pstart = off
            pending.append((k, v))
            continue
        inline = []
        for t in INLINE[GETARGS[op]]:
            if t == 'B':
                inline.append(('B', code[p])); p += 1
            elif t == 'L':
                inline.append(('L', struct.unpack_from('<I', code, p)[0])); p += 4
            elif t == 'W':
                inline.append(('W', struct.unpack_from('<H', code, p)[0])); p += 2
            elif t == 'S':
                v, p = _read_str(code, p); inline.append(('S', v))
            elif t == 'J':
                lbl = struct.unpack_from('<H', code, p)[0]; p += 2
                n = code[p]; p += 1
                inline.append(('J', (lbl, [code[p + i] for i in range(n)]))); p += n
            elif t == 'K':
                first = code[p]; n = code[p + 1]; p += 2
                labs = [struct.unpack_from('<H', code, p + 2 * i)[0] for i in range(n)]; p += 2 * n
                inline.append(('K', (first, labs)))
        out.append({'start': pstart if pending else off, 'op': op,
                    'inline': inline, 'pushes': pending})
        pending, pstart = [], None
    return out


def _fmt_push(kind, val):
    if kind in ('pushr', 'pusha'):
        return 'R%d' % val
    if kind == 'pushl':
        return '%08X' % (val & 0xFFFFFFFF)
    if kind in ('pushw', 'pusho', 'pushb'):
        return str(val)
    return "'%s'" % val.replace('\n', '<cr>')


def _fmt_inline(kind, val):
    if kind == 'B':
        return 'R%d' % val
    if kind == 'L':
        return '%08X' % (val & 0xFFFFFFFF)
    if kind == 'W':
        return str(val)
    if kind == 'S':
        return "'%s'" % val.replace('\n', '<cr>')
    if kind == 'K':
        first, labs = val
        return 'R%d, %s' % (first, ':'.join([str(len(labs))] + [str(x) for x in labs]))
    if kind == 'J':
        lbl, regs = val
        return '%d, %s' % (lbl, ':'.join('R%d' % r for r in regs))


def disassemble(code, ft):
    """Return qedit-style .pasm text (labels + mnemonics)."""
    instrs = decode_stream(code)
    off2lbls = {}
    for lbl, off in enumerate(ft):
        if off != 0xFFFFFFFF:
            off2lbls.setdefault(off, []).append(lbl)
    lines = []
    for ins in instrs:
        mn = NAMES.get(ins['op'], 'op_%X' % ins['op'])
        label_prefix = ''
        for lbl in off2lbls.get(ins['start'], []):
            label_prefix += '%d:\n' % lbl
        if ins['pushes'] and ins['op'] in SIG:
            # qedit-style merged operands (signature known)
            args = ', '.join(_fmt_push(k, v) for k, v in ins['pushes'])
            lines.append(label_prefix + '\t' + mn + (' ' + args if args else ''))
        elif ins['pushes']:
            # unknown signature: emit explicit arg_push* then the bare opcode
            prefix = label_prefix
            for k, v in ins['pushes']:
                lines.append(prefix + '\targ_%s %s' % (k, _fmt_push(k, v)))
                prefix = ''
            lines.append('\t' + mn)
        else:
            args = ', '.join(_fmt_inline(k, v) for k, v in ins['inline'])
            lines.append(label_prefix + '\t' + mn + (' ' + args if args else ''))
    return '\n'.join(lines) + '\n'


# ---------------------------------------------------------------- assemble
def _reg(t):
    return int(t.lstrip('Rr'))


def _num(t, base):
    return int(t.lstrip('Rr'), base)


def _split_ops(s):
    out, cur, inq = [], '', False
    for ch in s:
        if ch == "'":
            inq = not inq; cur += ch
        elif ch == ',' and not inq:
            out.append(cur.strip()); cur = ''
        else:
            cur += ch
    if cur.strip() or out:
        out.append(cur.strip())
    return [o for o in out if o != '']


def _emit_op(out, op):
    if op < 0x100:
        out.append(op)
    elif op < 0x200:
        out += bytes([0xF8, op - 0x100])
    else:
        out += bytes([0xF9, op - 0x200])


def _emit_push(out, kind, t):
    out.append(PUSHOP[kind])
    if kind in ('pushr', 'pusha'):
        out.append(_reg(t) & 0xFF)
    elif kind == 'pushb':
        out.append(_num(t, 10) & 0xFF)
    elif kind == 'pushl':
        out += struct.pack('<I', _num(t, 16) & 0xFFFFFFFF)
    elif kind in ('pushw', 'pusho'):
        out += struct.pack('<H', _num(t, 10) & 0xFFFF)
    elif kind == 'pushs':
        body = t[t.index("'") + 1:t.rindex("'")].replace('<cr>', '\n')
        out += body.encode('latin-1') + b'\x00'


def assemble(pasm_text):
    out = bytearray()
    label_off = {}
    for lineno, raw in enumerate(pasm_text.splitlines(), 1):
        s = raw.rstrip()
        m = re.match(r'^\s*(\d+):\s*(.*)$', s)
        if m:
            label_off[int(m.group(1))] = len(out)
            s = m.group(2)
        s = s.strip()
        if not s or s.startswith('//') or s.startswith('#'):
            continue
        parts = s.split(None, 1)
        mn = parts[0]
        arg = parts[1].strip() if len(parts) > 1 else ''
        if mn not in MNEM2OP:
            raise ValueError('line %d: unknown mnemonic %r' % (lineno, mn))
        op = MNEM2OP[mn]
        getargs = GETARGS[op]
        ops = _split_ops(arg)
        if getargs == 'qst_getargs_void_reset':
            kinds = SIG.get(op)
            if kinds is None and ops:
                raise ValueError('line %d: %s takes stack args; push them with '
                                 'arg_push* first (no signature known)' % (lineno, mn))
            for i, t in enumerate(ops):
                _emit_push(out, kinds[i], t)
            _emit_op(out, op)
        elif getargs == 'qst_getargs_void':
            _emit_op(out, op)
        else:
            _emit_op(out, op)
            oi = 0
            for t in INLINE[getargs]:
                if t == 'B':
                    x = ops[oi]; oi += 1
                    out.append((_reg(x) if x[:1] in 'Rr' else int(x, 0)) & 0xFF)
                elif t == 'L':
                    out += struct.pack('<I', int(ops[oi], 16) & 0xFFFFFFFF); oi += 1
                elif t == 'W':
                    out += struct.pack('<H', int(ops[oi]) & 0xFFFF); oi += 1
                elif t == 'S':
                    x = ops[oi]; oi += 1
                    out += x[x.index("'") + 1:x.rindex("'")].replace('<cr>', '\n').encode('latin-1') + b'\x00'
                elif t == 'K':
                    rg = ops[oi]; nums = [int(z) for z in ops[oi + 1].split(':')]; oi += 2
                    out.append(_reg(rg) & 0xFF); out.append(nums[0] & 0xFF)
                    for L in nums[1:]:
                        out += struct.pack('<H', L & 0xFFFF)
                elif t == 'J':
                    lbl = int(ops[oi]); rs = [_reg(z) for z in ops[oi + 1].split(':')]; oi += 2
                    out += struct.pack('<H', lbl & 0xFFFF); out.append(len(rs))
                    for R in rs:
                        out.append(R & 0xFF)
    return bytes(out), label_off


def build_bin(pasm_text, hdr_rest, min_labels=0):
    code, label_off = assemble(pasm_text)
    n = max([min_labels] + [l + 1 for l in label_off]) if (label_off or min_labels) else 0
    ft = bytearray()
    for i in range(n):
        ft += struct.pack('<I', label_off.get(i, 0xFFFFFFFF))
    code_off = HDR_SIZE
    ft_off = code_off + len(code)
    size = ft_off + len(ft)
    return struct.pack('<III', code_off, ft_off, size) + hdr_rest + code + bytes(ft)
