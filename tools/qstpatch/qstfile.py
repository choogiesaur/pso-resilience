"""Parse / rebuild the PSO GC 'online' .qst container.

Layout:
  [file header 0x3C]*  (one per embedded file: bin then dat)
  [data chunk 0x418]*  (all chunks of file0, then file1, ...)

File header (0x3C):
  +0x00 u32   marker (0x003CF544: cmd 0x44, flags 0xF5, size 0x003C)
  +0x04 char  name[0x24]      quest display name ("PSO/...")
  +0x28 char  filename[0x10]  ("quest501.bin")
  +0x38 u32le size            compressed file size (bytes)

Data chunk (0x418):
  +0x00 u8    cmd (0x13)
  +0x01 u8    flags
  +0x02 u16le size (0x0418)
  +0x04 char  filename[0x10]
  +0x14 u8    data[0x400]     (zero padded in last chunk)
  +0x414 u32le valid          valid bytes of data in this chunk
"""
import struct

HDR = 0x3C
CHUNK = 0x418
DATA = 0x400


def parse(buf: bytes):
    files = []          # list of dicts: name, filename, size
    off = 0
    while off + HDR <= len(buf):
        marker = struct.unpack_from('<I', buf, off)[0]
        if marker != 0x003CF544:
            break
        name = buf[off + 0x04:off + 0x28]
        filename = buf[off + 0x28:off + 0x38]
        size = struct.unpack_from('<I', buf, off + 0x38)[0]
        files.append({'name': name, 'filename': filename, 'size': size,
                      'fname': filename.split(b'\0', 1)[0].decode('ascii')})
        off += HDR

    # chunks
    streams = {f['fname']: bytearray() for f in files}
    while off + 4 <= len(buf):
        cmd = buf[off]
        if cmd != 0x13:
            break
        size = struct.unpack_from('<H', buf, off + 2)[0]
        fn = buf[off + 0x04:off + 0x14].split(b'\0', 1)[0].decode('ascii')
        data = buf[off + 0x14:off + 0x14 + DATA]
        valid = struct.unpack_from('<I', buf, off + 0x414)[0]
        streams.setdefault(fn, bytearray()).extend(data[:valid])
        off += CHUNK
    for f in files:
        f['compressed'] = bytes(streams[f['fname']])
    return files, off


def build(files):
    """files: list of dicts with keys name(0x24 bytes), filename(0x10 bytes),
    fname(str), compressed(bytes). Rebuilds the container exactly."""
    out = bytearray()
    for f in files:
        out += struct.pack('<I', 0x003CF544)
        out += f['name'].ljust(0x24, b'\0')[:0x24]
        out += f['filename'].ljust(0x10, b'\0')[:0x10]
        out += struct.pack('<I', len(f['compressed']))
    # split each file into 0x400 data chunks
    perfile = []
    for f in files:
        comp = f['compressed']
        fnfield = f['filename'].ljust(0x10, b'\0')[:0x10]
        chunks = []
        pos = 0
        while pos < len(comp):
            chunks.append((fnfield, comp[pos:pos + DATA]))
            pos += DATA
        perfile.append(chunks)
    # emit round-robin across files (matches Qedit/online-download layout)
    maxn = max((len(c) for c in perfile), default=0)
    for i in range(maxn):
        for chunks in perfile:
            if i < len(chunks):
                fnfield, piece = chunks[i]
                valid = len(piece)
                out += struct.pack('<BBH', 0x13, i & 0xFF, CHUNK)
                out += fnfield
                out += piece.ljust(DATA, b'\0')
                out += struct.pack('<I', valid)
    return bytes(out)
