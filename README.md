# Frame-Perf-Redux (FPR)
## A VR Performance Overlay for Steam Frame

**Features:**  

-  All performance metrics required by the average gamer
-  Steam Frame native app with optional Windows helper app
-  Switches metrics automatically between standalone and streaming usage
-  Presented in a minimalist GUI
-  Playspace center marker
-  Voice warnings for battery levels, charger issues and thermal throttling (H.E.V. style)
-  All other settings from the original frame-perf are still available


<img width="1920" height="1080" alt="20261209185138_1" src="https://github.com/user-attachments/assets/13d4d0a6-ebab-489e-a942-52ae653bb835" />

<br><br>

**Standalone panel:**

https://github.com/user-attachments/assets/98da871a-c817-45ae-9d2a-7d461a0337bf

<br><br>

**Streaming panel with Windows helper app:**

https://github.com/user-attachments/assets/2ec6eb87-1a88-45a6-91b5-7bc8b3bc0548

<br><br>

**Voice warnings (sound on):**

https://github.com/user-attachments/assets/771bd8d5-a019-4460-b628-06ede77b4cd8

<br><br>

**Playspace marker:**

<img width="1920" height="1080" alt="The playspace center marker on the floor" src="docs/images/redux/in-headset-center-ring.jpg" />  

<br>

## All features

### The panel

- **Time/Game:** the clock, the game's title and how long it has been running, for VR and flat games
- **FPS/Resolution:** frame rate against the display's refresh rate, render resolution, SteamVR's global multiplier, the game's own multiplier, reprojection and frames dropped
- **Frame:** CPU and GPU load, temperature, frame time graphs, fan speed and thermal throttling
- **PC** (while streaming): the same for the PC
- **Memory:** what the GPU and the apps use on the Frame, and RAM and VRAM on the PC
- **Streaming:** latency and where it comes from (PC, Wi-Fi, Frame)
- **Wi-Fi/Audio:** upload and download, signal strength, audio output and microphone
- **Power:** power draw, what the charger offers and delivers, headset battery with time left, both controller batteries

It switches between standalone and streaming by itself. PC readings stay hidden until a stream runs.

Written out by the app itself (`--dump-png`) with sample values.

| Playing on the Frame | Streaming from a PC |
|---|---|
| ![Playing on the Frame](docs/images/redux/panel-frame.png) | ![Streaming from a PC with the PC helper](docs/images/redux/panel-streaming.png) |

| Half rate, thermal limit, weak signal, low batteries | Charger too weak |
|---|---|
| ![Warnings](docs/images/redux/panel-warnings.png) | ![Charger too weak](docs/images/redux/panel-weak-charger.png) |

| Streaming without the PC helper |
|---|
| ![PC helper not connected](docs/images/redux/panel-no-helper.png) |

### Touch ball, side panel and pop-outs

A small ball floats just ahead of each controller when it comes near the panel. Touch the panel with the ball, no laser or button press needed.

- **Side panel**, opened from the arrows beside the panel:
  - Benchmark: 60 seconds of average fps, reprojection, and CPU and GPU times. While streaming it measures the PC
  - Countdown and stopwatch
  - Volume: level, mute and switching between audio outputs
  - Frame mic and Game mic: level and mute for the whole headset, or for the game alone. While streaming the second one mutes the PC only
- **Pop-outs**, shown when you hold the ball over a reading:
  - Top ten apps by CPU, memory and estimated power
  - Three minute graphs of CPU, GPU, latency, bitrate, network, Wi-Fi signal and power

![Side panel](docs/images/redux/side-panel.png)

### Placement and looks

- Attach the panel to your head, either hand, or a fixed spot in the room
- Position, angle, size, opacity and fade on tilt
- Drag and drop layout, with cards always visible or in the side panel
- Profiles that remember layout and placement
- Your own colors
- Playspace center marker on the floor

### Settings

The settings tab in the SteamVR dashboard has five pages: Placement, Layout, Profiles, Alerts and Options. Options holds the controller battery type, center marker, autostart, pop-outs, side panel, colors and touch ball distance.

![Layout page](docs/images/redux/settings-layout.png)

![Alerts page](docs/images/redux/settings-alerts.png)

![Options page](docs/images/redux/settings-options.png)

### Voice alerts

Short spoken warnings through the headset's audio output, each with its own switch and a Test button on the Alerts page:

- **Headset battery** at 50, 20, 10 and 5 %, only while it runs down (never while charging).
- **Controller batteries** at 20, 10 and 5 %, either controller. With NiMH chosen on the Options page: "battery medium" and "battery low" as the icon turns yellow and red.
- **Charger** connected and disconnected, based on whether power reaches the USB-C port at all, so a full battery that stops taking charge doesn't count as unplugged.
- **Charger unstable**: the charger keeps cutting out and reconnecting. Said at once, then once a minute while it goes on; connected and disconnected stay quiet meanwhile.
- All three charger alerts above (connected, disconnected, unstable) are also spoken while the headset is in standby. The others wait until you wear it. Taking the headset off and putting it back on says nothing. Waking it with the power button says "charger connected" after 15 seconds if it's plugged in.
- **Charger too weak**: the charger stays connected, but the battery still drops (checked over a minute once the charger has settled, below 90 %). Said every 5 minutes while it goes on.
- **Thermal limit**: heat has been holding the Frame's CPU or GPU back for 15 seconds.

Plugging in a different USB-C PD charger starts its warnings fresh. Basic chargers that don't identify themselves are told apart by 10 seconds without power.

### PC helper

An optional Windows app for streaming. It sends the PC's CPU and GPU load, GPU temperature, frame times, memory, GPU fan speed, top ten apps and the stream's latency to the panel. While a mic card shows, it also sends how loud your microphone arrives, never the sound itself. Without it the panel works as before, and everything PC-related stays hidden.

### Power usage

- Hidden: nothing measurable. The graphs that keep recording in the background are included in that.
- Main panel, standalone: about 0.2 to 0.3 W.
- Side panel open: about 0.3 W more. Pop-outs: about 0.1 W more.
- Streaming hasn't been measured since version 1.1. It was about 0.65 W then.
- These come from short test runs on one headset, so treat them as approximate.

## Changelog for 1.2.0

**New**

- Touch ball: use the panel by touching it with a controller
- Side panel with benchmark, countdown, stopwatch, volume and mic controls
- Pop-outs with top ten apps and three minute graphs
- Attach the panel to a fixed spot in the room
- Your own colors
- Profiles remember the panel's placement too

**Changed**

- Slimmer design, with the overview split into separate cards
- The Streaming card shows only while a game runs on the PC
- English only

**Fixed**

- PC GPU times that read far too low in some games
- Frames dropped no longer counts loading screens and standby
- Impossible frame times no longer spoil the graphs

Update both the panel and the PC helper. All versions: [CHANGELOG-redux.md](CHANGELOG-redux.md).

## Install FPR

Open Konsole on the Steam Frame and run:

```sh
curl -fsSL https://raw.githubusercontent.com/flamingonads/frame-perf-redux/redux/install-redux.sh | sh
```

The script ([install-redux.sh](install-redux.sh)) downloads the latest release of this fork from GitHub, checks it against the release's `SHA256SUMS`, makes sure the archive holds only plain files, and runs the release's own `install.sh`. No sudo; everything goes into your home folder, so SteamOS updates don't remove it. Run the same command again to update.

- Uninstall: `curl -fsSL https://raw.githubusercontent.com/flamingonads/frame-perf-redux/redux/install-redux.sh | sh -s -- uninstall`
- Install without autostart: add `-s -- --no-autostart` the same way.
- By hand: download `frame-perf-overlay-<version>.tar.gz` from [this fork's releases](https://github.com/flamingonads/frame-perf-redux/releases), copy it to the headset, extract it and run `./install.sh`.
- After installing, the **Update** button in the FPR tab follows this fork's releases.
- Since 1.1.0 the program is called `fp-redux` (its service is `fp-redux.service`, logs: `journalctl --user -u fp-redux -f`). Updating from 1.0.x removes the old `frame-perf-overlay` program and service and keeps your settings, which stay in `~/.config/frame-perf-overlay/`.
- Offline: copy `frame-perf-overlay-<version>.tar.gz` and `SHA256SUMS` into one folder on the headset, then run `FRAME_REDUX_FILE=<that folder>/frame-perf-overlay-<version>.tar.gz sh install-redux.sh`. The same checks run.

The original's one-line installer (`frame.sasaken1102s.net`) and releases page install the **original** app, not this fork.

### PC helper (for streaming from a PC)

Only needed if you stream PC VR games to the Frame.

1. On the Windows PC, download `fpr-helper-installer.exe` from [this fork's releases](https://github.com/flamingonads/frame-perf-redux/releases) and run it. No admin rights needed.
2. Choose the folder and whether it starts with SteamVR (on by default), then **Install**. It sits in the tray and sends only while a stream runs.
3. Its window (tray icon, or the Start menu) shows what it sends and lets you change the headset's address (default `frame.local`).

Remove it in Windows Settings > Apps > Installed apps (close SteamVR first). The helper's stream-latency reading comes from [frame-perf-hud](https://github.com/finaea/frame-perf-hud) (MIT); a SteamVR update can stop the latency numbers until the helper is updated.

### Reporting issues

Please report issues with FPR [here in frame-perf-redux](https://github.com/flamingonads/frame-perf-redux/issues), not in the original frame-perf-overlay (FPO) project. FPO's author doesn't maintain this fork.

## Credits
FPR is based on [frame-perf-overlay](https://github.com/sasaken1102r/frame-perf-overlay) by sasaken1102r and its fork [frame-perf-hud](https://github.com/finaea/frame-perf-hud) by finaea. This fork is not affiliated with the original project.

## Obligatory AI disclaimer:
This is a personal project to meet my own overlay needs. I am not a dev. This project was entirely created with AI and tested on one single system.
