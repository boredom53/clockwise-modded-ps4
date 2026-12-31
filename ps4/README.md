# Clockwise for PS4

A homebrew build of Clockwise for jailbroken PS4s. It runs as its own full-screen app and uses the same pet engine as the desktop version (`src/core.h`). Tested on firmware 14.05 with GoldHEN.

It does **not** draw over the home menu or games.

## Files

| File | Purpose |
|---|---|
| `ps4/main.c` | PS4 front end: video, controller, menus, scenes, sound, saving |
| `ps4/font.h` | 5x7 bitmap font (ASCII 32–126) |
| `ps4/setjmp.S` | `setjmp`/`longjmp`, which failed to link from the toolchain |
| `ps4/icon0.png` | App icon, 512x512 |
| `ps4/Makefile` | Compiles and packages the .pkg |
| `.github/workflows/ps4.yml` | GitHub Actions build |

The build also uses `src/core.h`, `frames_data.c`, `art_blobs.c`, `puff.c` and `lua_all.c`.

## Building

**On GitHub (easiest):** open **Actions → PS4 pkg → Run workflow** (it also runs on every push). Download the `clockwise-ps4` artifact. It holds the `.pkg` and `app.elf`, which is used for debugging crashes.

**Locally (Linux):** install clang, lld and the [OpenOrbis toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain), then run this from the repository root:

```sh
export OO_PS4_TOOLCHAIN=/path/to/PS4Toolchain
make -f ps4/Makefile
```

`PkgTool.Core` may need `DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1` and OpenSSL 1.1. The workflow avoids this by building inside the `openorbisofficial/toolchain` Docker image, using the latest toolchain release.

## Installing

Copy the `.pkg` to a USB drive (FAT32 or exFAT), load GoldHEN, and install it with **Package Installer**. If an old version or icon sticks around, delete the app first.

## Controls

| Input | Action |
|---|---|
| Left stick | Move the cursor |
| Cross | Grab and throw, or shoot in gun mode |
| Triangle | Character menu |
| Options | Actions menu |
| D-pad | Move through menus |
| Circle | Close a menu |
| Square | Add a character |
| R1 | Change background |

## Editing

All of these are in `ps4/main.c`.

- **Backgrounds:** edit `paint_scene()`. Colours are `0xAARRGGBB`, the screen is 1280x720 and the floor is at `FLOOR`. To add a scene, add a branch and change `% 3` in both the R1 handler and `load()`.
- **Ledges:** edit the `shelf` array (`left, top, right, bottom`). It sets both the drawing and the collision. The count of 2 is also hard-coded in `win_rect`, `refresh_plats` and `paint_scene`.
- **Actions menu:** add a row to `ACT[]`. A positive value is an `IDM_*` command passed to `handle_cmd()`. Negative values are PS4-only actions handled in `act()`.
- **Characters:** the menu is built from the engine's `CHARS` table, so new characters in the shared code appear automatically once their art is included. It shows 80 per page.
- **Buttons:** edit the main loop in `run()`.
- **Icon:** replace `ps4/icon0.png` with another 512x512 PNG.
- **App name, ID, version:** edit the `ID`, `TITLE`, `TITLE_ID` and `VERSION` entries in the Makefile.

Settings are saved to `/data/clockwise.sav` as text: scene, size, sound, then the IDs of the characters on screen.

## Do not remove these fixes

| Fix | Without it |
|---|---|
| `-fshort-wchar` | Text stops after the first letter |
| `__wrap_realloc` and `--wrap=realloc` | Crashes when a large buffer shrinks, such as picking up a dancing pet |
| 8 MB engine thread | Risk of stack overflow in the physics |
| `ps4/setjmp.S` | Linking fails |

## Debugging crashes

1. Turn on the klog server in GoldHEN's server settings.
2. Run `nc PS4_IP 3232` on a computer on the same network, then reproduce the crash.
3. Find the `rip` value, subtract the `eboot.bin` text base (usually `0x400000`), and look that offset up in `app.elf` from the **same build**, for example with `addr2line -f -e app.elf 0xOFFSET`. Without debug info this gives little, so use `nm -n app.elf` to find the nearest function.

## Not ported

Accessories, custom images, rope and physics toys, "hang out with", other gun types, mods, the character creator and Pet AI.

## Notes for gigachadtrey (ignore this if you're not gigachadtrey)
I allow you to implement this into your main Clockwise Modded repository (gigachadtrey/clockwise-modded/) and modify it and update it as long as you credit me as @mcfurrying on Discord.
If you need to test an in-dev Clockwise PS4 build, message me in Discord DMs or ping me in the websim bot home server.
### ALSO VERY IMPORTANT
Add a note on your report for PS4 users to NOT click the "Bring all friends" button. It INSTANTLY crashes your game.

Alright, that's it. Hope you have fun with this build LOL
