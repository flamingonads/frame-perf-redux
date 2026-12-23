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

**Credits:**  
FPR is based on [frame-perf-overlay](https://github.com/sasaken1102r/frame-perf-overlay) by sasaken1102r and its fork [frame-perf-hud](https://github.com/finaea/frame-perf-hud) by finaea. This fork is not affiliated with the original project.

## Reporting issues

Please report issues with FPR [here in frame-perf-redux](https://github.com/flamingonads/frame-perf-redux/issues), not in the original frame-perf-overlay (FPO) project. FPO's author doesn't maintain this fork.

**Obligatory AI disclaimer:**  
This is a personal project to meet my own overlay needs. I am not a dev. This project was entirely created with AI and tested on one single system. 

## Changes in this release (1.1.3)

- Rechargeable (NiMH) controller batteries with a custom voltage curve, on a new Options page
- PC helper tells you when an update is out
- PC helper GPU load on AMD and Intel cards (untested)
- Install command works from Desktop Mode
- Better charger alerts around standby
- Streaming card stays through short latency dropouts

All earlier changes: [CHANGELOG-redux.md](CHANGELOG-redux.md).

## All features

- Frame rate, reprojection and frame times
- CPU, GPU, temperatures and fans
- Memory use
- Stream latency and bitrate
- Wi-Fi signal and audio devices
- Battery and charger status, visual and voice
- Rechargeable controller battery mode
- Thermal throttling warnings, visual and voice
- PC helper application for streaming
- Playspace center marker
- Updates from this fork's releases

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

Only needed if you stream PC VR games to the Frame. It sends the PC's CPU and GPU load, GPU temperature, frame times, memory, GPU fan speed and the stream's latency to the panel. Without it the panel works as before, and everything PC-related stays hidden.

1. On the Windows PC, download `fpr-helper-installer.exe` from [this fork's releases](https://github.com/flamingonads/frame-perf-redux/releases) and run it. No admin rights needed.
2. Choose the folder and whether it starts with SteamVR (on by default), then **Install**. It sits in the tray and sends only while a stream runs.
3. Its window (tray icon, or the Start menu) shows what it sends and lets you change the headset's address (default `frame.local`).

Remove it in Windows Settings > Apps > Installed apps (close SteamVR first). The helper's stream-latency reading comes from [frame-perf-hud](https://github.com/finaea/frame-perf-hud) (MIT); a SteamVR update can stop the latency numbers until the helper is updated.

What changed in each version of the fork: [CHANGELOG-redux.md](CHANGELOG-redux.md).

## The panel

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

## Settings

The settings tab in the SteamVR dashboard has five pages: Placement, Layout, Profiles, Alerts and Options. Options holds the controller battery type, center marker, autostart and language.

![Layout page](docs/images/redux/settings-layout.png)

![Alerts page](docs/images/redux/settings-alerts.png)

![Options page](docs/images/redux/settings-options.png)

## Voice alerts

Short spoken warnings through the headset's audio output, each with its own switch and a Test button on the Alerts page:

- **Headset battery** at 50, 20, 10 and 5 %, only while it runs down (never while charging).
- **Controller batteries** at 20, 10 and 5 %, either controller. With NiMH chosen on the Options page: "battery medium" and "battery low" as the icon turns yellow and red.
- **Charger** connected and disconnected, based on whether power reaches the USB-C port at all, so a full battery that stops taking charge doesn't count as unplugged.
- **Charger unstable**: the charger keeps cutting out and reconnecting. Said at once, then once a minute while it goes on; connected and disconnected stay quiet meanwhile.
- All three charger alerts above (connected, disconnected, unstable) are also spoken while the headset is in standby. The others wait until you wear it. Taking the headset off and putting it back on says nothing. Waking it with the power button says "charger connected" after 15 seconds if it's plugged in.
- **Charger too weak**: the charger stays connected, but the battery still drops (checked over a minute once the charger has settled, below 90 %). Said every 5 minutes while it goes on.
- **Thermal limit**: heat has been holding the Frame's CPU or GPU back for 15 seconds.

Plugging in a different USB-C PD charger starts its warnings fresh. Basic chargers that don't identify themselves are told apart by 10 seconds without power.

## Power Usage 

- In my tests the overlay used about 0.4W when viewed in standalone mode, and about 0.65W when streaming from PC.
- While hidden it uses almost nothing. The graphs that keep recording in the background add no measurable load.
- These come from single short test runs, so treat them as approximate.

