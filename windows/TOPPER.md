# Topper Trainer for larp and vodka (Windows build)

This folder is the Windows trainer that runs under larp and vodka (through Wine/Proton): the
[gta6master](https://github.com/oakboat/gta6master) source by oakboat (MIT), at upstream commit `2df0062`, with the changes listed in
`changes-from-upstream.patch`. The PengVIn (native Linux) mod built from the same game code is in the root of this repository.

## What was changed

- **Money.** The wallet holds at most $20,000 (the game's own limit), so *Add cash* and *Set cash* are limited to it and report it. *Set cash*
  with an empty wallet, where there is no cash item to write to, now pays the amount in. A new row, **Add to BuckMe account (bank)**, deposits
  any amount into the bank account through the game's own transaction code (`src/bank_cash.cpp`; method and byte checks for title 1.0.2.1 follow
  [Kerosene](https://github.com/ACDevkit/Kerosene), MIT). The wallet HUD is refreshed after a change.
- **Armour.** *Refill body armour* asks for the player's armour profile first when the character has no armour capacity, then tries again.
- **Name.** The menu title is "Topper Trainer".
- Spanish language entries, and the small portability changes (`TITLE_ABI`, settings keys) that let the same code also build for PengVIn.

The in-game language and the accents already worked here (the Windows overlay has a full font), so none of the text-folding done for PengVIn is in
this folder.

## Build

MinGW from Linux, as the original does:

```sh
cmake -S . -B build -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc
cmake --build build --target gta6master_module
```

The result is `build/bin/gta6master.dll`. Put it in the mods folder of larp or vodka (the file is kept as `gta6master.dll.disabled` while the trainer is off).
Binary builds are attached to the releases, not kept in the repository.
