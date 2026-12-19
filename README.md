<p align="center">
  <img src="branding/banner.png" alt="Topper Trainer: a trainer for GTA VI. PengVIn, larp, vodka" width="720">
</p>

<p align="center">
  <b>A trainer for GTA VI that comes out on top.</b><br>
  Native <a href="#pengvin">PengVIn</a> mod, and builds for <a href="#larp-and-vodka">larp and vodka</a>.<br>
  Player, vehicle, weapon, world and teleport options, with spawn catalogs, favorites and saved locations.
</p>

<p align="center">
  <a href="https://github.com/d1ll3x3/Topper-Trainer/releases"><b>Downloads</b></a> ·
  <a href="#install">Install</a> ·
  <a href="#features">Features</a> ·
  <a href="#money">Money</a> ·
  <a href="#build-from-source">Build</a> ·
  <a href="#credits">Credits</a>
</p>

---

## Downloads

| Build | For | Release | File |
|---|---|---|---|
| **PengVIn** | native Linux, PengVIn unstable (mod ABI 1.4) | [`pengvin-v0.1.0`](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/pengvin-v0.1.0) | `libtopper_trainer.so` |
| **larp** | larp (Windows build, runs under Wine or Proton) | [`larp-v0.1.0`](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/larp-v0.1.0) | `gta6master.dll` |
| **vodka** | vodka (Windows build, runs under Wine or Proton) | [`vodka-v0.1.0`](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/vodka-v0.1.0) | `gta6master.dll` |

Each release lists the SHA-256 of its file. The larp and vodka files are the same build.

## Features

<table>
<tr>
<td width="50%">

**Player**
Invincibility, auto-heal, wanted level and police options, ragdoll, invisibility, run speed, super jump, noclip, armour refill.

**Vehicles**
Spawn catalog, repair, nitro, tyres, fuel, speed tools.

**Weapons**
Weapon catalog and ammo options.

</td>
<td width="50%">

**World**
Time of day and weather.

**Teleport**
Teleport to the waypoint, and to saved locations that you name and reuse.

**Menu**
Favorites, searchable pages, saved settings, menu scale and position. English by default, Spanish built in. On a gamepad as well as keyboard and mouse.

</td>
</tr>
</table>

<p align="center">
  <img src="images/menu-player.png" alt="The Player page" width="46%">
  &nbsp;
  <img src="images/menu-money.png" alt="The Money rows" width="46%">
</p>
<p align="center"><sub>Menu previews, drawn offline by the mod's own overlay code, so rows that need the game show as unavailable.</sub></p>

## Install

### PengVIn

1. Use PengVIn's **unstable** branch: the stable one has no mod system.
2. Download `libtopper_trainer.so` from the [PengVIn release](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/pengvin-v0.1.0) and `mod.toml` from this repository. Put both in a folder, for example `topper-trainer/`, inside your mods folder.
3. In the PengVIn launcher open **Mods** and switch **Topper Trainer** on. Your mods folder is the `title.mods` setting of the PengVIn config (`[title] mods = "/path/to/mods"`).
4. In the game press **F9**, or **L3 + R3** on a gamepad, to open the menu. Both can be changed in **Settings → Controls**.

| | Keyboard and mouse | Gamepad |
|---|---|---|
| Move | arrows, wheel | D-Pad, left stick |
| Change a value | left/right | D-Pad left/right |
| Accept | Enter, Space, click | A |
| Back / close | Esc, Backspace | B, Menu, View |
| Favorite | F | X |
| Sections | Tab / Shift+Tab | LB / RB |
| Pages | Page Up / Page Down | LT / RT |

### larp and vodka

1. Download `gta6master.dll` from the [larp](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/larp-v0.1.0) or [vodka](https://github.com/d1ll3x3/Topper-Trainer/releases/tag/vodka-v0.1.0) release.
2. Put it in the `mods` folder of larp or vodka (it is kept as `gta6master.dll.disabled` while the trainer is off).
3. In the game press **Insert** to open the menu. Insert or Esc closes it.

## Money

The wallet (pocket cash) holds at most **$20,000**: that limit is the game's own, and shops reject purchases above it. So:

- **Set cash** puts the wallet at the amount, between $1 and $20,000. With an empty wallet there is no cash item to write to, so the amount is paid in instead.
- **Add cash to the wallet** pays the amount in through the game's own transaction code, never past the cap.
- **Add to BuckMe account (bank)** deposits any amount, up to $999,999,999, into your BuckMe bank account as a real deposit. The game's own account limit, which grows with the story, applies first.

## Notes

- **Compatibility:** made for the title 1.0.2.1. On another version some options may not work.
- **What has been tried in game:** the bank deposit has. Not every option has been tried on every build yet; if something does not work, open an issue and say what and where.
- **Accents on PengVIn:** PengVIn's overlay font has no accented letters, so Spanish is shown without accents and the n with a tilde as a plain n.
- **Stability on PengVIn:** calls into the title's code run under a fault guard, so a bad pointer fails the action instead of closing the game.

## Repository layout

| Path | What it is |
|---|---|
| `Cargo.toml`, `build.rs`, `port/`, `src/` | the PengVIn mod. The C++ sources are in `port/`: `port/original/` is the trainer's own code, and the files beside it hold it up on PengVIn. |
| `windows/` | the Windows trainer for larp and vodka, with the notes in `windows/TOPPER.md` and the changes against upstream in `windows/changes-from-upstream.patch`. |
| `branding/` | logo, banner and gallery images. |
| `mod.toml`, `icon.svg`, `images/` | the PengVIn mod package files. |

## Build from source

PengVIn mod (needs a Rust toolchain and a C++ compiler):

```sh
cargo build --profile quick
```

The result is `target/quick/libtopper_trainer.so`.

Windows build, with MinGW from Linux:

```sh
cd windows
cmake -S . -B build -DCMAKE_SYSTEM_NAME=Windows \
  -DCMAKE_CXX_COMPILER=x86_64-w64-mingw32-g++ -DCMAKE_C_COMPILER=x86_64-w64-mingw32-gcc
cmake --build build --target gta6master_module
```

The result is `windows/build/bin/gta6master.dll`.

## Credits

- **[gta6master](https://github.com/oakboat/gta6master)** by oakboat and contributors: the trainer, whose game code is compiled here unchanged. MIT.
- **[Kerosene](https://github.com/ACDevkit/Kerosene)** (ACDevkit and contributors), **KillianG/gta6-mod-sdk** and **VISE**: how the money and bank transactions and the armour profile are done, with the addresses for title 1.0.2.1. MIT.
- **PengVIn** for the mod ABI and the SDK headers in `port/include/`.

Full notes and provenance are in [`CREDITS.md`](CREDITS.md). GTA VI and its assets belong to their respective owners.

## License

MIT, as the original. See [`LICENSE`](LICENSE).
