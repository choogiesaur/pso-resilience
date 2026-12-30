# Source mods

Atomic, source-level (DOL) mods for *Phantasy Star Online Episodes I & II Plus*
(GameCube, USA v1.02, `GPOE8P`). Each sub-folder is one self-contained mod that
changes the game executable by overriding files in the decompilation.

Each mod mirrors the decomp / mod-suite layout — the files sit under `include/`
and `src/` at the same paths they occupy in the decomp, e.g.:

```
CrossCharacterBank/
  include/pso/ui/city/TCheckRoomSequence.h
  src/pso/ui/city/TCheckRoomSequence.cpp
```

## Installing a mod

For each mod you want in your build, drop **its contents** (the `include/` and
`src/` trees inside the mod's folder, not the mod folder itself) into the
`overrides/` folder of [pso-mod-suite](https://github.com/choogiesaur/pso-mod-suite):

```
cp -R mods/CrossCharacterBank/* /path/to/pso-mod-suite/overrides/
```

The mod suite overlays `overrides/` onto the decomp before building, so each
file here replaces the decomp's file at the same path (whole-file replacement).
Then build as usual from the mod suite:

```
python build.py --iso
```

Mods are independent — install any subset. If two mods override the *same* file,
they conflict and must be merged by hand.
