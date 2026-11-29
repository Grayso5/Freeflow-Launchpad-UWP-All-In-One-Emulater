# FreeFlow Launchpad — Xbox install and test (0.6.0.0)

**New in 0.6:** six more consoles — NES, SNES, Game Boy, Game Boy Color, Game Boy Advance and Nintendo DS — each with its own controller
settings and emulator options in the in-game menu. The 3DS controller page now keeps the button you pick.
The library shows one tab per console you have games for (LB / RB scroll through them).

## 1. Install

1. Xbox in **Developer Mode**, open **Device Portal** in a browser (address shown in Dev Home).
2. If the console has never installed FreeFlow: *Apps → Add* is not enough for a self-signed
   package. First install the certificate once: copy `tools\certs\FreeFlowLaunchpad.cer` along with
   the package (Device Portal asks for it under *Choose certificate* when adding the app).
3. *Apps → Add* → select `build\msix\FreeFlowLaunchpad.msix`.
   On the next page add the dependency `build\msix\Microsoft.VCLibs.x64.14.00.appx` (only needed on a
   console that does not have it yet — it is what fixed 0x80070002 earlier).
4. In Dev Home, set FreeFlow Launchpad to **Game** (gives ~5 GB of memory; Wii U needs it).

## 2. Games and system files

Upload with Device Portal's *File explorer* to
`LocalAppData\FreeFlow.Launchpad_fcyj9n61g9ycw\LocalState\ROMs\` (a folder per console is created on
first launch), or put them on a USB drive under `FreeFlow\ROMs\<same names>`.
Then press **Y / Rescan** in the library. Games must be unzipped (`.zip` is not read). Cartridge games are recognised by their file in any folder;
disc images (`.iso`) need the right folder.

| Console | Folder | Files | Notes |
| --- | --- | --- | --- |
| GameCube / Wii | `GameCube`, `Wii` | `.iso .gcm .rvz .wbfs .ciso .gcz .wia` | nothing else needed |
| Wii U | `WiiU` | `.wua` (recommended), `.wud/.wux`, installed title folders | decrypted dumps; for `.wud/.wux` put `keys.txt` in `LocalState\Cores\wiiu\` |
| 3DS | `3DS` | `.3ds .cci .cxi .3dsx .app .cia` (decrypted) | system files (if a game needs them) go in `LocalState\Cores\3ds\nand` / `sysdata` |
| NES / Famicom | `NES` | `.nes .fds .unf` | Famicom Disk System games need `disksys.rom` in `LocalState\Cores\retro\system\Mesen\Firmware\` |
| SNES | `SNES` | `.sfc .smc` | nothing else needed |
| Game Boy / Color | `GB`, `GBC` | `.gb .gbc` | nothing else needed |
| Game Boy Advance | `GBA` | `.gba` | a BIOS is optional (`gba_bios.bin` in `LocalState\Cores\retro\system\`) |
| Nintendo DS | `NDS` | `.nds` | runs without BIOS; real dumps are optional: `bios7.bin`, `bios9.bin`, `firmware.bin` in `LocalState\Cores\retro\system\melonDS\` |
| Nintendo 64 | `N64` | `.z64` `.n64` `.v64` | no BIOS needed; early port, only tested with a homebrew ROM so far |

Each emulator keeps its saves, shader caches and config in `LocalState\Cores\<dolphin|wiiu|3ds|retro>`
(the new consoles: game saves in `Cores\retro\saves\`, Mesen's own in `Cores\retro\system\Mesen\Saves\`)
and save states in `LocalState\States\`. App updates never touch them.

## 3. What to test (and what to send back)

1. Start a **3DS** game, View + Menu → **Controllers**, pick a button, press **A**, then the Xbox button you
   want. The row must now show it, and it must still be there after closing and reopening the menu.
2. Start a game on each new console you have. For each:
   - Does the picture look right and fill the screen sensibly? (Graphics tab: *Scaling* fit / integer /
     stretch, *Aspect ratio*, *Smooth the picture*.)
   - Is there **sound**? Is it smooth (no crackling) and at the right speed?
   - Do all buttons work? Defaults sit where the Nintendo buttons sit on a real pad (Nintendo A = Xbox B,
     B = Xbox A). Change one in **Controllers** and check it.
   - Hold **LT** for fast-forward.
   - **Game → Save State**, play a little, **Load State**.
   - The console's own tab (for example *Game Boy Advance*) lists the emulator's options.
3. **Nintendo DS**: the right stick moves a cursor over the touch screen, **RT** touches, clicking the left
   stick swaps the screens. *Nintendo DS* tab → *Screen layout* (top and bottom / side by side / one at a
   time). Please say whether 3D games run at full speed — the DS emulator runs without its JIT on Xbox for now.
4. Switch between old and new consoles a few times without restarting the app (GBA → GameCube → DS → 3DS).

Send back `LocalState\Logs\launchpad.log` (Device Portal → File explorer), and
`LocalState\Logs\retro-crash.txt` if it exists (written only when a classic console crashes). For a Wii U
problem also `LocalState\Cores\wiiu\log.txt`; for 3DS `LocalState\Cores\3ds\log\azahar_log.txt` (or the
newest file in that folder); for Dolphin `LocalState\Cores\dolphin\Logs\dolphin.log`. Every classic console
game writes `emulator:`, `video:` and `audio:` lines to the launcher log at start.
