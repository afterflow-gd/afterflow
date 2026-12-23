 <p align="center">
  <img src="./logo.png" alt="Afterflow logo" width="160">
</p>

<h1 align="center">
 <a href="https://afterflow-gd.github.io/">Afterflow</a>
</h1>

<p align="center">
  A predictive input cheat that fixes your early clicks and makes them accurate.
</p>

<p align="center">
  <a href="#-donate"><img src="https://img.shields.io/badge/donate-Monero%20(XMR)-FF6600?style=for-the-badge&logo=monero&logoColor=white&labelColor=0D1B2A" alt="Donate with Monero"></a>
  <a href="#-donate"><img src="https://img.shields.io/badge/donate-Solana%20(SOL)-9945FF?style=for-the-badge&logo=solana&logoColor=white&labelColor=0D1B2A" alt="Donate with Solana"></a>
</p>

<p align="center">
  <sub>by prsevend</sub>
</p>

---

Built for **Geometry Dash 2.2** (GD 2.2091, Geode 6.0.0) on Windows, macOS, Android and iOS. **F6** cycles stages anywhere. **F9** opens a custom in-game control panel with stage controls, a live log, copy log and a terminal shortcut. On mobile, a draggable **AF** button opens the same panel. Both desktop keys are Geode keybinds, so you can rebind them in mod settings or the keybinds popup.

## What It Does

Geometry Dash runs physics at a fixed **240 ticks per second**. Afterflow keeps a hidden ghost player and for every press or release it tests the input at its current tick and at delays of 1..n ticks. If pressing now would kill you but a delayed version survives, the input is held back and delivered on the surviving tick. The same check runs for releases so early clicks and early let-gos can both be corrected.

The prediction understands cube, ball, UFO, spider, swing, wave, robot and ship movement plus orbs, pads, gravity portals, size portals, speed portals and Click Between Frames' mid-tick clicks. It never changes the real level state since ghosts are simulated in a detached layer and every object they touch is restored afterwards.

## Controls

Afterflow uses Geode keybind settings. Open **mod settings → Afterflow** (or Geode's **keybinds** popup) to change them.

| Setting | Default | Where |
| ------- | ------- | ----- |
| Cycle Stage | F6 | anywhere |
| Control Panel | F9 | everywhere |

The first launch shows a one-time note with the current bindings and a shortcut to mod settings. A saved flag records that it was seen so it doesn't come back.

On mobile the panel is opened from the pause menu's **AF** button (on by default). A draggable floating **AF** button during play is available too, but off by default; both have their own switch in mod settings. Drag the floating button anywhere to move it; tap it to open the panel. The position is remembered between sessions.

## Control Panel

Press **F9** (or your bound panel key) to open the panel. While it is open the game pauses so you can change settings without dying. Press **F9** again, click **CLOSE**, click the **X**, or click outside the panel to resume.

The panel shows:

- The current stage with previous/next arrows and numbered stage pills for direct selection
- A live log of recent predictions, saved inputs and stage changes
- **COPY** to copy the recent log to the clipboard
- **TERMINAL** to open or close the Afterflow log window (desktop only, when **enable terminal** is on)
- **CLOSE** to dismiss the panel

## UI Customization

Open **mod settings → Afterflow → UI customization** to change the panel appearance. Changes apply live while the panel is open.

| Setting | Default | Range |
| ------- | ------- | ----- |
| Primary Color | `#A855F7` | any color |
| Secondary Color | `#D5B4FF` | any color |
| Surface Color | `#17131F` | any color |
| Text Color | `#EFE7F7` | any color |
| Panel Scale | `0.7` | `0.4` - `1.2` |
| Font Scale | `1.2` | `0.8` - `1.2` |

The panel uses bundled Sora fonts. If the font files are missing it falls back to Geometry Dash's `bigFont.fnt`.

## Stages

Press **F6** (or your bound cycle stage key) anywhere to cycle. The stage is remembered across sessions. Outside a level the selected stage is written to the terminal log. The key also works while the panel or terminal is open.

| Stage | All modes | Wave |
| ----- | --------- | ---- |
| 1 | 2 ticks | 2 ticks |
| 2 | 4 ticks | 4 ticks |
| 3 | 8 ticks | 8 ticks |
| 4 | 16 ticks | 8 ticks |
| 5 | 24 ticks | 12 ticks |
| 6 | 32 ticks | 16 ticks |
| 7 | 40 ticks | 20 ticks |
| 8 | off - 100% raw input | off |

At 60 fps one frame is 4 ticks so 4 ticks is `1.0f @ 60fps` and 16 ticks is `4.0f @ 60fps`.

## Terminal

The **TERMINAL** button in the control panel opens the Afterflow log window. The **enable terminal** setting shows or hides that button; it defaults to on. The terminal isn't available on mobile.

The game runs as a Windows process under Proton so it can't start a Linux program directly. Afterflow writes a live log to `/dev/shm/afterflow-<user>/terminal.log` (where `<user>` is your Linux username) and drops a trigger file at `/dev/shm/afterflow-<user>/open-kitty`. `/dev/shm` is memory-backed, so the log and runtime files disappear on reboot; if `/dev/shm` is unavailable Afterflow falls back to `/tmp/afterflow-<user>`. A small systemd user service watches the trigger and toggles the real **kitty** window on the host while tailing that log.

On native Windows the terminal button launches **PowerShell** directly with a small WinForms log viewer (title `Afterflow`). The log is a transient `%TEMP%\afterflow-terminal-<pid>.log` opened with delete-on-close, so Windows removes it when the game exits. The viewer stays on top and tails the log. The systemd/kitty path is only used under Proton.

If the viewer doesn't appear, Afterflow writes the PowerShell error to the terminal log and the Geode console. If the game is in exclusive fullscreen, switch to borderless or windowed so the viewer can be raised above it.

On native macOS the terminal button opens **Terminal.app** with a Bash log viewer (title `Afterflow`) that tails `$TMPDIR/afterflow-<user>/terminal.log`. The runtime directory is per-user and temporary, and no service or extra dependency is needed.

The terminal captures **F6** and **F9** so key escape sequences aren't echoed. F6 forwards a stage cycle request to the game and F9 closes the terminal window. On Linux the kitty window maps F6 directly to a cycle helper, and on Windows the log viewer handles F6 itself. If you rebind the settings the in-game keys change but the terminal's capture keys stay F6/F9. The same capture works in the native Windows and macOS terminals.

The service is included as `afterflow-terminal-watch.sh` + `afterflow-terminal.service`:

```sh
install -Dm755 afterflow-terminal-watch.sh ~/.local/bin/afterflow-terminal-watch.sh
mkdir -p ~/.config/systemd/user
cp afterflow-terminal.service ~/.config/systemd/user/
systemctl --user daemon-reload
systemctl --user enable --now afterflow-terminal.service
```

The service starts with your user session and reads the running compositor environment itself (Hyprland, Sway, Niri, KDE, GNOME, or X11), so you don't need to import Wayland variables manually. After updating, re-copy both the script and the unit, then run `systemctl --user daemon-reload`, `systemctl --user enable afterflow-terminal.service`, and `systemctl --user restart afterflow-terminal.service`. If the terminal button does nothing, check `/dev/shm/afterflow-<user>/watch.log`, `/dev/shm/afterflow-<user>/kitty.log`, and `journalctl --user -u afterflow-terminal.service`; `watch.log` records the detected Wayland and display values.

Requires `kitty` on Linux/Proton. Native Windows uses PowerShell and needs no service. On Hyprland the service also applies a floating centered window rule and raises the window above the game. On other compositors the log window still opens but placement is left to the window manager.

## Build

You need Geode SDK 6.0.0 or newer, CMake 3.29+ and the 2.2091 bindings. On Windows, use clang-cl (the Visual Studio clang toolset or LLVM) and Ninja for large translation units. If `build/` was previously configured with MSVC, delete it first so CMake picks up clang-cl.

```sh
# Linux cross compiling a Windows mod
export GEODE_SDK=/path/to/geode-sdk
export GEODE_BINDINGS_REPO_PATH=/path/to/geode-bindings   # only needed to use your own bindings checkout
geode build -p windows

# Windows (clang-cl + ninja)
set GEODE_SDK=C:\path\to\geode-sdk
set CC=clang-cl
set CXX=clang-cl
geode build --ninja

# macOS (native, builds arm64 and x86_64 by default)
export GEODE_SDK=/path/to/geode-sdk
geode build

# Android (requires the Android NDK)
export GEODE_SDK=/path/to/geode-sdk
geode build -p android
```

The packaged mod ends up in `build-win/` when cross compiling from Linux (`build/` on Windows and macOS) and it also gets copied into the game's `geode/mods` folder automatically.

## Installation

Copy the resulting `.geode` file into Geometry Dash's Geode/mods folder and restart the game. Enable **Afterflow** in the Geode mod list. The defaults work out of the box so you can rebind the keys in mod settings if you want different ones.

## 💜 Donate

If you enjoy Afterflow and want to support its development, donations are appreciated!

### Monero (XMR)

`7RAZXVDjHTjXD8UPimfGwz7HzvBYgkmCZSe2tTxEsMEx`

### Solana (SOL)

`7RAZXVDjHTjXD8UPimfGwz7HzvBYgkmCZSe2tTxEsMEx`

## Credits

- Sevend (@pr7d)
- Dynamic mod
- Whitechocolate
- Click before frames
- Lucide.dev for icons

## Warnings

This is a cheat. It changes input timing so your runs aren't legit. Don't use it on rated levels or leaderboard submissions or anything you want to claim as legit. Some levels and lists have input buffer or macro detectors so you can get flagged.
