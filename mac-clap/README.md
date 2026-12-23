# hdslave Mystik — macOS (and Windows) Desktop CLAP Plug-in

Separate desktop CLAP build of **hdslave Mystik** for **FL Studio** (2024+) and any other CLAP host on macOS (Apple Silicon / Intel) and Windows (x64).

![Mystik percussion voices and sequencer during playback](assets/desktop-preview.webp)

- **Multi-Screen MPC Dashboard:** displays all of hdslave Mystik's native MPC screens simultaneously on one resizable Retina/HiDPI panel (with the hardware `K1`–`K3` footer panels removed) and direct mouse, trackpad, and touch control over every parameter, plot, sequencer, and pad.
- **Standalone from the MPC Sample build:** this directory is completely separate from the MPC Sample build in the repository root (`../src`, `../build.sh`). GitHub releases remain MPC Sample-only for now while the desktop builds are being finalized.

## hdslave plug-in license

You may use these plug-ins to make, perform, record and sell music, including paid client work, without royalties or credit to hdslave. You may share complete, unchanged official releases for free with their notices intact. Selling the software, including it in a paid product or subscription, or distributing a modified version requires prior written permission from hdslave. Third-party components keep their own licenses. [Full plug-in license](../LICENSE.txt).

## Build & Install (macOS)

Requires Xcode Command Line Tools and CMake 3.20+ (Ninja optional):

```bash
cd mac-clap
./build-macos.sh
./install-macos.sh
```

`build-macos.sh` runs two tests after the build: `tests/host_test.cpp` (a strict CLAP host loading the bundle: parameters, state, every preset, the panel, and Regenerate's release and new Seed sent again once after the host refuses them (a kept release first in the next call, before that call's own presses, one release a press; a kept Seed after the call's own events, so a Seed the host sends there is answered with itself), a press flushed while inactive reporting its release, an inactive flush with no output queue asking for no flush, a state load telling the host its values moved, and the tail) and `tests/hold_test.cpp` (the inner plug-in as the bundle runs it: Hold following the key that struck the drum last, no older strike's gate end cutting a step's Hold, a gate end never lost from a full queue, Stop taking the sequence's queued hits, a block's first-frame events in the MPC build's order: settings, transport, notes, then the page's presses; a pre-roll's steps with their gate ends; a late wrap's step as told on time, Turing and Brownian moving once; a step dropping the audition's roll; a page value the host refuses asking to be run again; another Seq Mode ending Bounce's ball, its hits and its Hold; a value the host sends standing over the page's older one; the page's text in its place; `clap.tail` as long as Echo and Space ring, so a render to a file keeps the last repeats).

`install-macos.sh` builds, ad-hoc signs, tests, and installs `Mystik.clap` to `/Library/Audio/Plug-Ins/CLAP/` (pass `--user` to install to `~/Library/Audio/Plug-Ins/CLAP/`). Quit and reopen FL Studio after reinstalling so macOS reloads the updated bundle.

## Build (Windows x64)

```powershell
cd mac-clap
.\build-windows.ps1
```

Copy `build\windows\clap\Release\Mystik.clap` to `C:\Program Files\Common Files\CLAP\`.
