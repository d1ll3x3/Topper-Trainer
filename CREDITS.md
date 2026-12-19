# Credits and source provenance

Topper Trainer is a PengVIn port of gta6master, the work of **oakboat** and the gta6master contributors, distributed under the **MIT** license (see `LICENSE`, copyright 2026 gta6master contributors). Its source is at <https://github.com/oakboat/gta6master>.

| Part | Author | Notes |
| --- | --- | --- |
| `port/original/` (trainer features, catalogs, settings, translations) | oakboat and gta6master contributors | Copied from the upstream repository. English and Simplified Chinese are the upstream's; the Spanish translation (`translations_es.inc`) and its language entry were added for this port. |
| `port/*.cpp`, `port/*.hpp`, `port/menu_pages.inc`, `port/windows.h` | PengVIn port | The layer that runs the trainer on PengVIn's mod ABI: native invoker, log, host memory access, overlay menu, entry point. `menu_pages.inc` is generated from the upstream `src/app.cpp`. |
| `port/bank_cash.cpp`, `port/bank_cash.hpp`, the wallet cap and the armour profile call | [Kerosene](https://github.com/ACDevkit/Kerosene) (ACDevkit and contributors, MIT), KillianG/gta6-mod-sdk and VISE (MIT) | The way to pay a character's inventory and bank account through the game's own transaction code, the addresses and the byte checks for title 1.0.2.1, the $20,000 wallet limit, and the player armour profile native were worked out by those projects. The code here is written for this mod's own structure. |
| `port/pv_guard.cpp` | PengVIn port | The fault guard behind `PV_TRY`. |
| `port/include/pengvin_mod.h`, `pengvin_mod.hpp` | PengVIn | The mod SDK headers. |

GTA VI and its assets belong to their respective owners. This folder contains only the mod's source, build script and documentation.
