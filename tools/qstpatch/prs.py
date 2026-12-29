"""PSO PRS (LZ) codec. Standard Sega variant used by PSO quests/archives."""
import struct

def decompress(src: bytes) -> bytes:
    out = bytearray()
    sp = 0
    ctrl = 0
    nbits = 0

    def getbit():
        nonlocal ctrl, nbits, sp
        if nbits == 0:
            ctrl = src[sp]; sp += 1
            nbits = 8
        b = ctrl & 1
        ctrl >>= 1
        nbits -= 1
        return b

    while sp < len(src):
        if getbit():                       # 1 -> literal
            out.append(src[sp]); sp += 1
            continue
        if getbit():                       # 0 1 -> long copy
            lo = src[sp]; hi = src[sp+1]; sp += 2
            u16 = lo | (hi << 8)
            if u16 == 0:
                break                      # end marker
            offset = (u16 >> 3) - 0x2000
            size = lo & 7
            if size == 0:
                size = src[sp] + 1; sp += 1
            else:
                size += 2
        else:                              # 0 0 -> short copy
            size = (getbit() << 1) | getbit()
            size += 2
            offset = src[sp] - 0x100; sp += 1
        start = len(out) + offset
        for i in range(size):
            out.append(out[start + i])
    return bytes(out)


def compress(data: bytes) -> bytes:
    """Correct, simple PRS encoder (greedy). Output is valid PRS; it need not
    match any particular encoder byte-for-byte, only round-trip."""
    out = bytearray()
    ctrl = 0
    nbits = 0
    ctrl_pos = [0]

    def flush_ctrl():
        out[ctrl_pos[0]] = ctrl

    def putctrl():
        nonlocal ctrl, nbits
        flush_ctrl()
        ctrl = 0; nbits = 0
        ctrl_pos[0] = len(out)
        out.append(0)

    def putbit(b):
        nonlocal ctrl, nbits
        if nbits == 8:
            putctrl()
        ctrl |= (b & 1) << nbits
        nbits += 1

    # first control byte slot
    ctrl_pos[0] = len(out); out.append(0)

    def put_literal(byte):
        putbit(1)
        out.append(byte)

    def put_short(offset, size):           # offset in [-256,-1], size 2..5
        putbit(0); putbit(0)
        s = size - 2
        putbit((s >> 1) & 1); putbit(s & 1)
        out.append(offset & 0xFF)

    def put_long(offset, size):            # offset in [-0x2000,-1]
        putbit(0); putbit(1)
        val = (offset + 0x2000) << 3
        if size <= 9:
            val |= (size - 2)
            out.append(val & 0xFF); out.append((val >> 8) & 0xFF)
        else:
            out.append(val & 0xFF); out.append((val >> 8) & 0xFF)
            out.append(size - 1)

    n = len(data)
    i = 0
    MAXW = 0x1FFF
    while i < n:
        best_len = 0; best_off = 0
        lo = max(0, i - MAXW)
        # search window for longest match (bounded, correctness over speed)
        # limit match length to 256 for long-form
        max_match = min(255 + 1, n - i)
        j = lo
        while j < i:
            k = 0
            while k < max_match and data[j + k] == data[i + k]:
                k += 1
            if k > best_len:
                best_len = k; best_off = j - i   # negative
                if k >= max_match:
                    break
            j += 1
        if best_len >= 3 or (best_len == 2 and best_off >= -256):
            if best_len <= 5 and best_off >= -256:
                put_short(best_off, best_len)
            else:
                if best_len > 256:
                    best_len = 256
                put_long(best_off, best_len)
            i += best_len
        else:
            put_literal(data[i]); i += 1

    # end marker: 0 1 then offset bits == 0
    putbit(0); putbit(1)
    out.append(0); out.append(0)
    flush_ctrl()
    return bytes(out)


if __name__ == '__main__':
    import sys
    d = open(sys.argv[1], 'rb').read()
    dec = decompress(d)
    print('decompressed', len(dec))
    re = compress(dec)
    print('recompressed', len(re), 'roundtrip', decompress(re) == dec)
