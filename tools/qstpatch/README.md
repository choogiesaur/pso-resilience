# qstpatch

A small, dependency-free Python tool that assembles PSO Episode I&II (GameCube)
quest scripts from `.pasm` and injects them into a `.qst` — the job Qedit does,
but scriptable and diff-friendly.

It keeps the container and the `.dat` from an existing `.qst` and only rebuilds
the script (`.bin`), so you can hand-edit the disassembly and re-inject it without
touching the map/object data.

## Requirements

Python 3.8+. No third-party packages.

## Commands

```
python qstpatch.py verify  IN.qst                       # round-trip self-check
python qstpatch.py disasm  IN.qst  OUT.pasm             # qst -> editable .pasm (UTF-16)
python qstpatch.py unpack  IN.qst  OUTDIR               # write decompressed quest501.bin / .dat
python qstpatch.py patch   IN.qst  SCRIPT.pasm OUT.qst  # assemble SCRIPT.pasm, keep .dat, write OUT.qst
```

Typical workflow (matches how this repo's Item Creator v2 was built):

```
python qstpatch.py disasm  MyQuest.qst  MyQuest.pasm
#   ...edit MyQuest.pasm...
python qstpatch.py patch   MyQuest.qst  MyQuest.pasm  MyQuest_new.qst
```

`patch` refuses to write unless the reassembled script round-trips through the
tool's own decoder, so a malformed edit fails loudly instead of shipping a broken
quest.

## How it works / what's verified

* **Container** — the GC "online" `.qst`: two `0x3C`-byte file headers (bin, dat)
  then `0x418`-byte data chunks (`cmd 0x13`, per-file chunk index, `0x400` payload,
  valid-length trailer), interleaved round-robin. Rebuilt byte-for-byte.
* **PRS** — the Sega LZ codec. The decompressor is validated against real quest
  data; the compressor emits valid PRS (the game/Qedit accept any valid stream —
  output need not match Qedit's bytes, only decompress to the same script).
* **Script** — `QuestBinHeader` (0x1D4) + code + a little-endian `u32` function
  table (label index → offset from code start; `0xFFFFFFFF` = unused). Multi-byte
  immediates are **little-endian** in the file; quest text is single-byte,
  NUL-terminated, with `<cr>` = newline. Jump/call/switch targets are **label
  indices**, not offsets, so assembly is single-pass.
* **Opcodes** — `data/optable.json` is the opcode→(arg-decoder, handler) table
  lifted from a matching decompilation of the retail interpreter
  (`../../../pso-decomp`, target `GPOE8P` / USA v1.02). `data/names.json` maps
  opcodes to the qedit mnemonics used in `.pasm`; `data/sig.json` records, per
  stack-argument opcode, the fixed `arg_push*` kinds its operands use.

`verify` on this repo's original `ChoogieItemCreator.qst` reproduces the script
**byte-for-byte**, which is the correctness guarantee the rest of the tool rests on.

## Writing new code

Extended opcodes (`0xF8`/`0xF9`, e.g. `read4`, `write1`, `get_item_info`) take
their operands from preceding `arg_push*` opcodes. For opcodes this tool knows a
signature for, you can write the operands merged on one line (qedit style). For
others — including the memory opcodes — push explicitly, then the bare opcode:

```
arg_pushb 186          ; read4 dest register INDEX
arg_pushr R185         ; source address (value of R185)
read4                  ; R186 = *(u32*)R185
```

`arg_pushr Rn` pushes the **value** of register n; `arg_pushl NNNN` pushes a
32-bit literal (hex); `arg_pushb N` pushes a byte literal (decimal). `read*`
takes `(destRegIndex, address)`; `write*` takes `(address, value)`.

## Limits / notes

* `disasm` renders register-*index* operands (a register number pushed as a
  literal, e.g. `get_item_info … R130`, or `list R32`) as a bare number in some
  spots; it reassembles to identical bytes either way.
* Only tested against GC Episode I&II quests. Other PSO versions use different
  opcode tables — regenerate `data/*.json` from the matching decomp if needed.
