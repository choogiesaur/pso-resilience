# Full-item quest opcodes (DOL patch)

Two custom quest opcodes for a **recompiled** PSO Ep I&II DOL. They make the quest
VM able to read and write an item's *full* 16-byte payload (`data1[12]` + `data2[4]`)
through the engine's own per-class (de)serialiser — so copying an item carries
**every** byte for **every** item class, with **no hardcoded RAM addresses**.

This replaces the address-based memory poke used by `ChoogieItemCreator_v2`. Because
the quest now references the engine only by opcode number (resolved at link time),
**recompiling the DOL no longer breaks the quest** — opcode numbers are fixed in
the source; the moving `.data`/`.sbss` addresses never appear in the quest.

## The opcodes

| Opcode | Enc. | Form | Behaviour |
|---|---|---|---|
| `item_get_full` | `F8 … ` → index `0x24E` (`F9 4E`) | `void_reset`: `(item_id, dst_reg)` | `find_item_by_id` + `copy_to_item_data`; writes `dst_reg[0..11]=data1`, `dst_reg[12..15]=data2`. `dst_reg[0] = -1` if the id wasn't found. |
| `item_create_full` | index `0x24F` (`F9 4F`) | `u8_u8`: `(regs, dst)` | Builds a `TItemData` from `regs[0..11]→data1`, `regs[12..15]→data2`, assigns a fresh id, `request_inventory_item`; `dst` = new id (`-1` on failure). |

They are modelled byte-for-byte on the stock `qst_op_get_item_info` and
`qst_op_pl_add_item2` handlers, only extended from 12 to 16 bytes, so they reuse
the same already-in-scope engine calls (`find_item_by_id`, `copy_to_item_data`,
`advance_item_id_counter`, `can_inventory_accept_item`, `request_inventory_item`).

The opcode slots `0x24E`/`0x24F` are two of the `{ 0, 0 }` unused entries that
immediately follow the last real opcode (`0x24D`, `has_ep3_save_file`), so nothing
else in the table moves.

## Applying the patch

From the root of your decomp checkout (the matching PSOGC USA v1.02 / `GPOE8P`
tree, same commit the patch was cut from, or any tree where the two files still
match):

```
git apply /path/to/pso-resilience/tools/dol-quest-opcodes/full-item-opcodes.patch
```

Then rebuild the DOL as usual and boot that build. The patch touches exactly:

* `include/pso/quest/QuestOpcodeTables.h` — two forward declarations.
* `src/pso/quest/QuestOpcodeHandlers.cpp` — the two handler bodies + two table
  entries (replacing two `{ 0, 0 }` fillers at indices `0x24E`/`0x24F`).

If `git apply` reports an offset/fuzz (because your tree has drifted), apply by
hand — the additions are small and self-contained; see the patch file for the
exact code, or search the handlers file for the comment banner
`Resilience mod opcodes: full item copy`.

> This makes the DOL **non-matching** (expected — it's a mod). Nothing in the stock
> opcode set changes, so existing/vanilla quests are unaffected.

## Using them from a quest

`ChoogieItemCreator_v3.pasm` already uses them. The `qstpatch` tool knows the
mnemonics (opcodes 590/591 in `tools/qstpatch/data/*.json`), so you can assemble:

```
item_get_full    R111, R130      ; R111 = item id; R130..R145 = its 16 bytes
item_create_full R130, R76       ; create from R130..R145; R76 = new id
```

A faithful duplicate of any item (mag photon blasts included) is then just:

```
get_item_id R111
item_get_full    R111, R130
item_create_full R130, R76
```

## Relationship to v2

* **v2** (`ChoogieItemCreator_v2`) — quest-only memory poke. Works on a **stock**
  v1.02 DOL with no rebuild, but is mag-only and tied to v1.02 addresses (it
  safe-fails if those move). Keep it for an unmodified DOL.
* **v3** (`ChoogieItemCreator_v3`) — requires this DOL patch. Address-free,
  recompile-proof, and unifies **all** item classes. Preferred once you ship a
  custom DOL.
