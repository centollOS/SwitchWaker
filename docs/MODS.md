# File mods

SwitchWaker can replace or add disc files without a new disc image. Translations, model swaps and
other asset mods made for Dolphin work this way. Texture packs use the separate HD texture support
(`docs/HD_TEXTURES.md`).

## Where mods go

```
<user>/mods/<mod name>/files/<disc path>
```

- `<user>` is `sdmc:/switch/switchwaker/native/user` on the Switch, and the `user` folder next to the
  executable on a computer.
- `files/` has the same layout as the `files` folder of Dolphin's **Extract Entire Disc**. For example,
  `mods/Ukrainian/files/res/Msg/bmgres.arc` replaces the disc's `/res/Msg/bmgres.arc`.
- A mod without a `files/` folder is read from its own root. A `sys/` folder there (Dolphin's
  `main.dol`, `boot.bin`) is ignored: the port's code is native, so DOL patches and Gecko or Action
  Replay codes do not apply.
- Mods load in name order. If two mods hold the same file, the later name wins.
- A folder whose name starts with `.` or `_` is skipped. Rename a mod to `_<name>` to switch it off.
- In the game: options menu, Sistema tab, one "Mod: <name>" row per mod. A switches it on or off (the
  same rename); the change applies at the next start.

## How it works

`pc_mods.cpp` (`loadMods`, right after `aurora_dvd_open`, before `loadAssets`) lists the files and
registers them with Aurora's overlay files (`aurora_dvd_overlay_files`). Every disc read (the
game's `DVDOpen`, JKR archives, `pc_assets.cpp`) then gets the mod's copy. Paths compare without
case. The log shows `[cos] mods: ...` for each mod and the total. After the boot logo, the game
shows "Mods loaded: N" once.

A mod that changes `main.dol` data or a REL is played too: `pc_assets.cpp` logs the SHA-1 mismatch
and the game shows "Modified disc (<file>): playing anyway" instead of exiting. The same holds for
a modified disc image.

## Making a mod from a modified disc

Compare the modified image with the original and keep the files that differ, under `files/`.
A translated disc usually changes `res/Msg/*.arc`, a few `res/Object/*.arc` and `opening.bnr`.
