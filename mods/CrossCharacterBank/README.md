# CrossCharacterBank

Access the banks of your other memory-card characters from the Check Room,
offline. Normally the Check Room only ever shows the bank of the character you
are playing; this lets one character deposit into, withdraw from, and view the
banks of the save's other three character slots.

## How to use

At the Check Room's **Deposit / Take** menu:

- **Tap L / R / L+R** to switch the active bank to the 1st / 2nd / 3rd *other*
  character slot (in ascending slot order). The clerk greets you with that
  character's name, and the meseta box updates to that bank.
- **Tap the same combo again** to return to your own bank.
- Then pick **Deposit** or **Take** as usual — it acts on the selected bank, and
  both Meseta and Item work. The bank stays selected until you change it, so you
  can do several operations without re-selecting.

Changes to another character's bank are written to the memory card when you
leave the Check Room.

## Scope and safety

- **Offline, single-screen only.** The feature is disabled online and in split
  screen, where the other characters' save data is not resident.
- Empty slots are rejected with "There's no character saved in that slot."

## Files

- `include/pso/ui/city/TCheckRoomSequence.h`
- `src/pso/ui/city/TCheckRoomSequence.cpp`

See [`../README.md`](../README.md) for how to install.
