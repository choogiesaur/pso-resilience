# Item Creator v3 — custom-opcode edition

Requires the DOL patch in `tools/dol-quest-opcodes/` (opcodes `item_get_full` /
`item_create_full`). **Boot a DOL built with that patch, or these menu options
will hit undefined opcodes.** For a stock DOL, use `v2` instead.

Rebuild after editing the pasm:

```
python ../../tools/qstpatch/qstpatch.py patch ChoogieItemCreator.qst ChoogieItemCreator_v3.pasm ChoogieItemCreator_v3.qst
```

## Why v3

v3 carries no RAM addresses, so **recompiling the DOL doesn't break it**, and it
copies all 16 payload bytes (`data1[12]` + `data2[4]`) for **every** item class —
not just mags. See `tools/dol-quest-opcodes/README.md`.

## Changes vs the original (all additive)

* **Duplicate Item** (board option 3) now does
  `item_get_full R111,R130` → `item_create_full R130,R76` — a byte-exact clone of
  any item, mag photon blasts/synchro/IQ/colour included. No poke, no addresses.
* **RAW Item Maker** (board option 0) now opens the full **16-byte** Byte Editor
  (label `910`) instead of the old 16-values-per-page pager: shows all bytes live,
  lets you change any one with the 2-tap nibble dial, then CREATE via
  `item_create_full`. The `Data2 1..4` entries are the bytes the old 12-byte maker
  couldn't reach (e.g. a mag's photon-blast FLAGS = Data2 3). (The old pager code
  at label `12` is left in place but is no longer reachable from the menu.)
* **Mag: set photon blasts** (new board option 5) — select a mag, dial its SLOTS
  (`data1[3]`) and FLAGS (`data2[2]`) bytes; creates a corrected copy of the mag
  with those photon blasts. (Creates a new item; the original is untouched.)

The stock makers (`Recreate last Item`, `Read Itemdata`, `Manual Item Creation`,
`RAW Item Maker`) are unchanged and still use the 12-byte opcodes.

New labels: `910`/`912`/`918`/`919`/`930`–`945` (16-byte editor), `960`/`961`
(mag PB clone); `666` rewritten.

## Photon-blast byte reference

* **SLOTS** (`data1[3]`): slot 0 = bits 0‑2, slot 1 = bits 3‑5, centre-slot rank =
  bits 6‑7. Each 3-bit field is the photon-blast number in that slot.
* **FLAGS** (`data2[2]`): bits 0‑2 = which of the 3 slots are active (`07` = all).

For an exact copy of a known-good mag, just use **Duplicate**.
