#!/usr/bin/env python3
"""qstpatch - assemble PSO GameCube quest .pasm and inject it into a .qst,
the way Qedit does, without Qedit.

It reuses the container and the .dat from an existing .qst (produced by Qedit
or the server), so only the script (.bin) changes. The .bin is reassembled
from .pasm, PRS-recompressed, and the .qst is rebuilt chunk-for-chunk.

Commands:
  disasm  IN.qst  OUT.pasm            dump the quest's script as .pasm
  unpack  IN.qst  OUTDIR              write quest501.bin / .dat (decompressed)
  patch   IN.qst  SCRIPT.pasm OUT.qst reassemble the script, keep .dat, write a new .qst
  verify  IN.qst                      round-trip check: disassemble, reassemble, compare

The retail interpreter is big-endian at runtime but quest files store immediates
little-endian; this tool matches the bytes of a real quest exactly (see README).
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import prs, qstfile, questasm


def _load(path):
    files, _ = qstfile.parse(open(path, 'rb').read())
    binf = next(f for f in files if f['fname'].endswith('.bin'))
    dec = prs.decompress(binf['compressed'])
    return files, binf, dec


def cmd_disasm(qstpath, outpath):
    _, _, dec = _load(qstpath)
    rest, code, ft = questasm.parse_bin(dec)
    text = questasm.disassemble(code, ft)
    with open(outpath, 'w', encoding='utf-16') as f:   # Qedit uses UTF-16
        f.write(text)
    print('wrote %s (%d bytes of script, %d labels)' % (outpath, len(code), len(ft)))


def cmd_unpack(qstpath, outdir):
    files, _, _ = _load(qstpath)
    os.makedirs(outdir, exist_ok=True)
    for f in files:
        dec = prs.decompress(f['compressed'])
        p = os.path.join(outdir, f['fname'])
        open(p, 'wb').write(dec)
        print('wrote %s (%d bytes)' % (p, len(dec)))


def cmd_patch(qstpath, pasmpath, outpath):
    files, binf, dec = _load(qstpath)
    rest, code, ft = questasm.parse_bin(dec)
    pasm_text = open(pasmpath, encoding=_detect(pasmpath)).read()
    newbin = questasm.build_bin(pasm_text, rest, min_labels=len(ft))
    # sanity: the new bin must round-trip through our own decoder
    r2, c2, f2 = questasm.parse_bin(newbin)
    back, _ = questasm.assemble(questasm.disassemble(c2, f2))
    if back != c2:
        print('WARNING: reassembled script did not round-trip; aborting', file=sys.stderr)
        sys.exit(2)
    binf['compressed'] = prs.compress(newbin)
    out = qstfile.build(files)
    open(outpath, 'wb').write(out)
    # confirm it decompresses back to exactly what we assembled
    chk, _ = qstfile.parse(out)
    cb = next(f for f in chk if f['fname'].endswith('.bin'))
    assert prs.decompress(cb['compressed']) == newbin, 'repack verification failed'
    print('wrote %s  (script %d bytes, %d labels; .dat kept as-is)' %
          (outpath, len(c2), len(f2)))


def cmd_verify(qstpath):
    _, _, dec = _load(qstpath)
    rest, code, ft = questasm.parse_bin(dec)
    text = questasm.disassemble(code, ft)
    code2, label_off = questasm.assemble(text)
    ok = code2 == code
    print('script round-trip: %s (%d bytes)' % ('OK' if ok else 'MISMATCH', len(code)))
    if not ok:
        for i in range(min(len(code), len(code2))):
            if code[i] != code2[i]:
                print('  first diff at 0x%X: orig %02x mine %02x' % (i, code[i], code2[i]))
                break
        sys.exit(1)


def _detect(path):
    head = open(path, 'rb').read(2)
    return 'utf-16' if head in (b'\xff\xfe', b'\xfe\xff') else 'utf-8'


def main(argv):
    if len(argv) < 2:
        print(__doc__); return 1
    cmd = argv[1]
    try:
        if cmd == 'disasm' and len(argv) == 4:
            cmd_disasm(argv[2], argv[3])
        elif cmd == 'unpack' and len(argv) == 4:
            cmd_unpack(argv[2], argv[3])
        elif cmd == 'patch' and len(argv) == 5:
            cmd_patch(argv[2], argv[3], argv[4])
        elif cmd == 'verify' and len(argv) == 3:
            cmd_verify(argv[2])
        else:
            print(__doc__); return 1
    except (ValueError, FileNotFoundError, StopIteration) as e:
        print('error:', e, file=sys.stderr); return 1
    return 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
