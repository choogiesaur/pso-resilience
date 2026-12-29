# Item Creator v2 — changes

Built from `ChoogieItemCreator.pasm` with `tools/qstpatch`. New files:

* `ChoogieItemCreator_v2.pasm` — the edited script (UTF-16, same format as the original).
* `ChoogieItemCreator_v2.qst` — assembled, with the original `.dat` kept as-is.

Rebuild after editing the pasm:

```
python ../../tools/qstpatch/qstpatch.py patch ChoogieItemCreator.qst ChoogieItemCreator_v2.pasm ChoogieItemCreator_v2.qst
```

The original quest, menus and flows are untouched; everything below is **added**
(new quest-board options + helper subroutines), so the parts you already rely on
still behave exactly as before.

---

## 1. Faster byte entry — "Byte Editor" (quest board option 6)

The old flow makes you tap through 16 hex values per page. The Byte Editor is a
**random-access** editor instead:

* It shows all 12 current bytes live (`Bytes: xx xx xx …`).
* A menu lets you jump to **any** byte and change just that one.
* Each byte is set with the two-step "dial": pick the high nibble (`0X`–`FX`),
  then the low nibble (`X0`–`XF`) — 2 taps, no paging. (This reuses your existing
  `620`/`621` nibble routines.)
* Pick **CREATE ITEM** when done, or **Cancel**. You can fix a mistake on one byte
  without redoing the rest.

> Note on "typing it in": the quest VM has no opcode that returns a typed
> number/string into a register (only `list` menus and message boxes). A real
> text field isn't possible; the nibble dial is the closest in-game equivalent
> and is what this editor uses.

New labels: `910` (entry), `912` (main loop), `930`–`941` (per-byte edit),
`918`/`919` (confirm + create).

---

## 2. MAG photon blasts

### Why they were lost

A mag's state is split across its 20-byte item data:

* `data1[0..11]` — type, level, **photon-blast slot assignments (`data1[3]`)**,
  and DEF/POW/DEX/MIND.
* `data2[0..3]` — **synchro, IQ, photon-blast active-flags (`data2[2]`), colour.**

`get_item_info` only reads `data1[0..11]`, and `item_create2` only writes
`data1[0..11]` (after zeroing the rest). So on a duplicate the slot assignments
survive but the **active-flag byte is zeroed** → the mag shows no photon blasts
(synchro/IQ/colour are lost too). No quest opcode reads or writes `data2`, so this
can't be fixed with the normal item opcodes.

### How v2 fixes it

The VM *does* have raw memory opcodes (`read4`/`write1`/…). v2 finds the live mag
object in RAM and copies/sets the missing fields directly on it:

* **Duplicate Item** now, after creating the copy, locates both the source and the
  new mag and copies synchro, IQ, photon-blast flags and colour from one to the
  other. (Slot assignments already carry via `data1[3]`.) Non-mag items duplicate
  exactly as before.
* **Set Mag Bytes (PB)** (new quest-board option 5) — select a mag, then dial in
  its two photon-blast bytes:
  * **FLAGS** (`data2[2]`): bits 0‑2 = which of the 3 slots are active (`07` = all three).
  * **SLOTS** (`data1[3]`): slot 0 = bits 0‑2, slot 1 = bits 3‑5, centre-slot rank = bits 6‑7.

  Re-equip the mag (or reload the character) to see the change.

The reliable path for "give this mag the blasts of that one" is just **Duplicate**.
Set Mag Bytes is the manual escape hatch for arbitrary values.

New labels: `800`/`801`/`807`/`808`/`809` (find-item-by-id in RAM), `820`/`821`
(duplicate's PB copy), `950`/`951`/`952` (Set Mag Bytes).

### How the RAM poke works (and how to make it safe on your build)

`find_item` (label `800`) reimplements the engine's own `find_item_by_id`: it
reads the global item registry, scans it for the selected item's id, and returns
the object's address. Then the code reads/writes the mag's `MagStats` on that
object. It validates the object is a mag (`data1[0] == 0x02`) before writing, and
bounds-checks the registry so a wrong configuration **fails cleanly (does
nothing) instead of crashing**.

> ⚠️ **Version-specific — this is set for USA v1.02 (`GPOE8P`).** The two global
> addresses below are baked into label `800` (as `arg_pushl` values). If your game
> is a different region/revision, change them or the poke will quietly do nothing
> (or, worst case, mis-target). The struct offsets are very stable across GC
> revisions but worth confirming.

| What | Where in the pasm | USA v1.02 value |
|---|---|---|
| `item_registry_count` (global) | `800`: first `arg_pushl` | `805D53F0` |
| `item_registry_sorted_entries` (global `TItem**`) | `800`: second `arg_pushl` | `805D53F4` |
| `TItem.item_id` | `addi R187, …` | `+0xD8` |
| `TItem.item_type` (= `data1[0]`) | `addi R189, …000000EC` | `+0xEC` |
| `TItemMag.stats` → IQ (s16) | `addi R189, …00000198` | `+0x198` |
| … synchro (s16) | `…0000019A` | `+0x19A` |
| … photon-blast FLAGS (u8) | `…000001A4` | `+0x1A4` |
| … photon-blast SLOTS (u8) | `…000001A5` | `+0x1A5` |
| … colour (u8) | `…000001A6` | `+0x1A6` |
| GC MEM1 bounds used for pointer sanity | `ujmpi_< / ujmpi_>=` in `800` | `80000000`–`81800000` |

Finding the globals for another version: they're named in
`../../../pso-decomp/config/<GAMEID>/psov3/symbols.txt`
(`item_registry_count`, `item_registry_sorted_entries`). The field offsets come
from `TItem.h` / `TItemMag.h` / `MagStats.h` in that decomp.

> This memory-poke feature is **experimental** and can't be unit-tested off-console.
> It's isolated to the new menu options; the core item maker doesn't use it. Test
> on a copy / with a backup save first. If the globals are wrong for your build the
> worst expected outcome is "nothing happens," thanks to the bounds/type checks —
> but verify before trusting it with a save you care about.
