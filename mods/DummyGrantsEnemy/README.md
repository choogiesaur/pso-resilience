# DummyGrantsEnemy

> **Status: in development.** The feature compiles and builds a working DOL, but
> is not yet finished or fully play-tested. Expect it to change.

A test enemy that reuses the Hildebear/Moja behaviour but casts **Grants**
instead of its usual techniques. Intended as a cheap, obvious marker enemy for
mod development — no new art or animation assets.

## What it does

- Adds `ENEMY_TYPE_DUMMY` (`0x66`), registered on **Forest 1** via
  `TObjEneMoja::create_dummy`.
- The factory maps the type to an ordinary Moja flagged to cast Grants in place
  of the usual Megid / Gibarta / Foie.
- Placed with **variant 1** in a set file, it wears the blue Hildeblue /
  Hildetorr skin and name, so there is a clear visual difference at no asset
  cost.

The Grants flag reuses the Moja class's always-zero unused `0x37C` slot (renamed
`casts_grants`), so `sizeof(TObjEneMoja)` is unchanged and `MojaSize` still
holds.

## Files

- `include/pso/enemy/EnemyFactoryTables.h`
- `include/pso/enemy/moja/TObjEneMoja.h`
- `src/pso/enemy/EnemyFactoryTables.cpp`
- `src/pso/enemy/moja/TObjEneMoja.cpp`

See [`../README.md`](../README.md) for how to install.
