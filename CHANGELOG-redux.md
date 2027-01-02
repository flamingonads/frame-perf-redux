# frame-perf-redux changelog

Changes this fork makes on top of [frame-perf-overlay](https://github.com/sasaken1102r/frame-perf-overlay). The original's own history is in [its changelog](https://github.com/sasaken1102r/frame-perf-overlay/blob/main/CHANGELOG.md).

## 1.2.0 (not released yet)

Update both the panel and the PC helper: the benchmark, the top ten lists and the PC microphone need both.

### New

- **Touch indicator:** a small ball floats just ahead of each controller when it comes near the panel. Touch the panel with it to use the tools below, in a game too. No laser and no button press.
- **Side panel** with tools, opened from the arrows beside the panel. Any tool can also be placed on the main panel (Layout page).
  - **Benchmark:** 60 seconds of average fps, reprojection, and CPU and GPU times. While streaming it measures the PC.
  - **Countdown** (with a sound at the end, its volume and switch are on the Alerts page) and **stopwatch**.
  - **Volume:** level, mute and switching between audio outputs.
  - **Frame mic** and **Game mic:** level and mute for the whole headset, or for the game alone. While streaming the second one is the PC mic, so you can mute the PC and still talk in an app on the Frame. Five small bars show when a mic picks up your voice.
- **Pop-outs:** hold the touch indicator over a reading for more detail.
  - Top ten apps by CPU, memory and estimated power, for the Frame and for the PC.
  - Three minute graphs of CPU, GPU, latency, bitrate, network, Wi-Fi signal and power.
- **Pin the panel in the room:** Attach to Room keeps it in one spot in your playspace. Ported from [frame-perf-hud](https://github.com/finaea/frame-perf-hud).
- **Your own colors** for CPU, GPU, Frame and the touch indicator (Options page).
- **Profiles** also remember where the panel is attached, its position, size and opacity.
- **Fade on tilt** has its own start and end angle.

### Changed

- New, slimmer panel design. The overview is now separate cards: Time/Game, FPS/Resolution, Frame and PC.
- Resolution shows the final size, with SteamVR's global multiplier and the game's own on lines of their own.
- The Layout page has two sides, Always visible and Side panel, and offers this fork's own cards only.
- The PC performance card, the PC's memory bars and the Streaming card show only while a game runs on the PC. They go a few seconds after the game closes.
- When the PC's numbers drop out for a moment while streaming, its cards and pop-outs stay and the graphs show a gap. They now close a few seconds after the stream ends, not half a minute later.
- The Game mic card hides when there is nothing to control, and comes back by itself.
- Graphs show a gap for the time the headset was off.
- While streaming without the PC helper, the benchmark asks for it.
- The tools rest while the headset is off. A running countdown keeps its time.
- The panel is in English only. The Japanese texts and documents are in the [original project](https://github.com/sasaken1102r/frame-perf-overlay).

### Fixed

- Dragging a slider saves the settings once, when you let go.
- Impossible frame times no longer spoil the graphs and averages.
- Download and upload no longer count the same traffic twice.
- PC helper:
  - PC GPU times read far too low in some games. They are now worked out from the game's share of the graphics card where SteamVR gives none.
  - Frames dropped leaves out loading screens and standby.

## 1.1.4 (2026-12-28)

Update both the panel and the PC helper: play time and the longer game titles need both.

### New

- **Play time counts from the game's own start,** not from the first time you look at the panel. A streamed game keeps counting while the headset is off or asleep; a game on the Frame leaves the sleep out.
- **Flat (non-VR) Steam games** on the virtual screen show their title and play time.
- **Low position for the battery alerts:** On, Low or Off. Low speaks the headset battery from 20 % and the controllers from 10 % (NiMH: only at red).

### Changed

- Long game titles show in full, and a 12-hour clock stays inside its tile.
- Clock Off now hides the time and gives the title the whole tile.
- PC temperatures warn at desktop limits (GPU 80 / 87 °C, CPU 85 / 95 °C).
- Memory amounts no longer turn yellow or red.

### Fixed

- Starting the app at 21 or 22 % no longer skips the 20 % battery warning.
- Time in standby no longer counts towards a warning's delay, and a short dip can't skip a NiMH segment.
- A stuck sound player or audio tool can't hold up later alerts or the panel.
- A profile file that can't be read is never overwritten, and Reset leaves the center marker alone.
- No old PC numbers after a pause.
- PC helper:
  - Latency is back much sooner after a long break from the headset.
  - Fewer latency dropouts while the game's load changes.
  - A slow address lookup no longer stalls it.
  - Updating keeps your SteamVR autostart and shortcut choices, and uninstall removes everything.
  - The tray icon comes back after Windows Explorer restarts.
- Lighter on the Frame's CPU while the "no PC helper" notice is on.

## 1.1.3 (2026-12-19)

### New

- **Options page** in the settings, with the controller battery type, center marker, autostart and language. The bottom bar keeps only Quit app.
- **Rechargeable (NiMH) controller batteries:** pick NiMH on the Options page. The battery icon then shows four segments instead of a %, and the voice says "battery medium" and "battery low" as it turns yellow and red. NiMH voltage barely changes for most of a charge, so FPR uses its own curve and won't match SteamOS, which assumes regular batteries.
- **PC helper update banner:** the helper checks GitHub at start and once a day, and shows an Update banner with a Download button when a newer version is out.
- **PC helper GPU load on AMD and Intel cards,** read from Windows' own GPU counters when the NVIDIA driver isn't there. Untested on real AMD and Intel cards. GPU temperature, fan and VRAM stay NVIDIA only.

### Fixed

- The install command works from the Frame's Desktop Mode. Before, it stopped halfway with "Failed to connect to user scope bus", and it now checks that before copying anything.
- Charger alerts and standby:
  - Taking the headset off and putting it back on says nothing.
  - Waking it with the power button says "charger connected" after 15 seconds if it's plugged in, and no longer says "charger disconnected" first.
- The Streaming card keeps its place through a short latency dropout and shows the gap, instead of vanishing.
- The PC helper gets the latency reading back sooner after a dropout (retries after 2 seconds instead of 10).

### Changed

- The separate PC card is gone from the Layout page, because the Overview already shows the same numbers. A layout that already has it keeps it.

## 1.1.2 (2026-12-16)

### Voice alerts

- Each alert has its own volume slider, 20 to 100 % in steps of 20, beside its On / Off switch. The slider greys out while the alert is off, and Test plays at the chosen level.

### Panel

- While streaming, a yellow "PC helper not connected" notice shows in the PC box when a stream has run for 30 seconds with nothing from the PC helper. Turn it off with **PC helper warning** on the Alerts page.
- Streaming without the PC helper, the pill after the fps reads PC instead of Frame.
- Fixed: while streaming, Steam Link's own stream client was counted as the game, so reprojected read 100 %.
- While streaming, the play time follows the PC game by its name. It starts again when the game changes, or after a minute without one.

### PC helper

- Keeps sending the PC's stats for 30 seconds when SteamVR's stream data drops out for a moment, so the PC lanes no longer blank for about 10 seconds at a time. Only the latency waits.

## 1.1.1 (2026-12-12)

### Voice alerts

- Charger connected, disconnected and unstable are now spoken while the headset is in standby too, under the same switches. Battery, controller and heat alerts still wait until it is worn.

## 1.1.0 (2026-12-10)

### Voice alerts (new)

- Spoken warnings through the headset's audio output, each with its own switch and a Test button on the new **Alerts** page of the settings tab.
- Headset battery at 50, 20, 10 and 5 %, only while it runs down; controller batteries at 20, 10 and 5 %.
- Charger connected and disconnected, based on whether power reaches the USB-C port, not on whether the battery is taking charge.
- Charger unstable: a charger that keeps cutting out is named at once and then once a minute, and connected / disconnected stay quiet while it does.
- Charger too weak: the battery still drops on a steady charger (checked over a minute after it settles). Repeated every 5 minutes while it goes on.
- Thermal limit: heat has been holding the Frame back for 15 seconds.
- A different USB-C PD charger starts its warnings fresh. Restarting the app or waking a sleeping controller doesn't repeat a level that was already said.

### Panel

- Streaming card: the stream's bitrate under the latency, in Steam's own unit (Mibit/s), so it matches Steam's overlay.
- The charger tile's yellow warning follows the voice alert's check, which runs every second, so it shows as soon as you look at the panel.
- The Wi-Fi link and USB-C charger tiles are centered.
- The headset battery % always comes from SteamVR, so it no longer jumps between SteamVR's and the kernel's figure.
- No time-to-full estimate from 95 %, where it overshot.

### App

- The program is now `fp-redux` (service `fp-redux.service`), and it's called FPR in the SteamVR dashboard with the helper's icon. Updating removes the old `frame-perf-overlay` program and service; settings are kept in `~/.config/frame-perf-overlay/`.
- The settings tab is about 70 % of its old size in the headset.

### PC helper

- The bitrate in its window reads Mibit/s.
- It now tells the headset its version. While streaming, the PC box shows a yellow "Update PC helper" when the helper is older than FPR on the Frame (or is 1.0.x, which sends no version), and "Update FPR on the Frame" when the helper is newer. Only the first two numbers count, so a 1.1.1 on one side alone doesn't ask for anything.

## 1.0.2 (2026-12-09)

### Overview

- One box per device: a Frame box (CPU, then GPU) and, while streaming, a PC box below it. Each box shows its fan speed in its title line, so the separate fan line is gone. Without a stream the same Frame box is used.
- Four small boxes under the fps: reprojected and frames dropped on the left; render resolution with SteamVR's resolution % (or Auto), and the game's own multiplier, on the right. The multiplier turns turquoise when the game has its own setting. The boxes hide when no game runs.
- A PC or Frame pill after the fps says where the game runs.
- Long game titles wrap onto up to three lines instead of scrolling.

### Wi-Fi/Audio and Power

- Both cards use the same three tiles, so their edges line up: upload and download, the Wi-Fi link and signal, and audio; then Power with the draw, the charger, and the batteries.
- The charger reads "9.2W out of 30W offered", and turns yellow when it gives less than the headset draws.
- All batteries are the same size, and the time reads in minutes ("67m to full", "124m left").
- Live / Muted sits right after the microphone's name.
- Both cards are shorter: Power 124 to 78 px, Wi-Fi/Audio 100 to 78 px.
- Card titles and contents share one left edge across all cards.

### PC helper

- Sends the render resolution, SteamVR's resolution % and the game's multiplier.
- Keeps sending the PC's stats while the stream's link is up but its latency can't be read for a moment (after the headset wakes from standby, for example). Only the latency waits.

## 1.0.1 (2026-12-09)

- The fan line starts with a grey "Fans" label, like the Memory and Power titles, followed by each device's icon and fan speed (the fan symbol is gone).
- Cards and the tiles inside them are 5 % lighter, so the dark boxes inside them stand out more.

## 1.0.0 (2026-12-09)

The fork now has its own version numbers, starting at 1.0.0, because it has grown apart from the original (0.4.x).

### PC streaming

- A small helper on the PC sends its stats to the headset while you stream: PC CPU and GPU load, GPU temperature, frame times, RAM and VRAM, GPU fan speed, and the stream's latency. Everything PC-related stays hidden when you are not streaming.
- The helper (`fpr-helper.exe`) installs with `fpr-helper-installer.exe`, needs no admin rights, runs in the tray, can start and stop with SteamVR, and removes cleanly from Windows' Installed apps. Its window shows the same cards and icons as the panel.
- Overview shows a PC lane above the headset's lane in the CPU and GPU strips, and a slim fan line under them (the headset's fan, plus the PC graphics card's fan while streaming).
- Memory adds PC RAM and VRAM as two thin bars under the headset's bar. Bar labels sit inside the bars and show their amount when it fits.
- New Streaming card: latency, a graph, and a bar splitting the delay into PC, Wi-Fi and headset, in a compact card beside its title. It records in the background like the frame-time graphs.
- The CPU and GPU frame-time graphs show two small numbers to their right: the frame budget (the dashed line) and the latest frame time, in ms.
- Cards added by this fork carry a small R tag in the Layout page, and "Redux" in the Layout list.

### Layout

- A new install starts with the redux panel (Overview, Memory, Streaming, Wi-Fi/Audio, Batteries) instead of the original's two columns, and the Profiles page's **Reset to default** brings it back. Saved layouts and profiles are kept.

### Install

- `install-redux.sh` can install a release downloaded by hand: `FRAME_REDUX_FILE=<path to the tar.gz>` (its `SHA256SUMS` next to it).

### Fixes

- Reprojected and Dropped no longer show the last game's totals after it quits.
- The headset battery % now matches SteamVR's (the kernel's figure could be several points off).
- A plain (non-PD) USB-C charger reads "USB-C", not "USB-C C".

## 0.4.1 (2026-11-27)

First release of the fork, based on the original's 0.4.0 plus its unreleased changes up to commit 066a5c8.

### Install and updates

- New installer for the fork: `install-redux.sh` (see [Install this fork](README.md#install-this-fork)). It downloads the latest release, checks it against `SHA256SUMS`, checks the archive, and runs the release's `install.sh`. `uninstall` removes the app.
- The **Update** button in the Perf tab now checks this fork's releases instead of the original's.

### Background graphs

- While the headset is worn and the panel is hidden or faded, the frame-time graphs keep recording, so the last 60 seconds are there when you look. Only the frame timing is read and nothing is drawn. Measured cost: the same as off, within measuring error. `"background_graphs": false` in `config.json` turns it off. Taking the headset off (standby) still stops everything.

### Panel

- One column of four cards (Overview, Memory, Wi-Fi/Audio, Batteries) instead of the two-column grid.
- Overview: fps against the refresh rate, session reprojected % and dropped frames, clock, game title and play time (long titles scroll), CPU and GPU load with temperature, and filled 60-second frame-time graphs with the frame budget.
- Memory: RAM use with the GPU share split out.
- Wi-Fi/Audio: signal, speeds, output device and microphone, and whether the microphone is live or muted (audio devices read every 5 s).
- Batteries: power draw, USB-C charger state (with a steadier warning near full), headset battery with time remaining or to full, and both controller batteries.

### Center marker

- An optional white ring on the floor at the center of the playspace (40 cm, 10 % opacity), with a Center marker On/Off toggle in the settings footer (`floor_ring` in `config.json`).
