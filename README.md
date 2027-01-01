# Frame-Perf-Redux (FPR)
## A VR Performance Overlay for Steam Frame

**Feature Overview**  

-  All performance metrics required by the average gamer
-  Steam Frame native app with optional Windows helper app
-  Switches metrics automatically between standalone and streaming usage
-  Fully customizable interface with widgets, interactive tools and expanding pop-outs
-  Playspace center marker
-  Voice warnings (H.E.V. style)

## All features

### Panels

**Widgets**
- **Time, game title, playtime**
- **FPS, resolution, multipliers, dropped frames**
- **Frame CPU and GPU performance, temperature and fan speed** - Two hover pop-outs with additional performance information like expanded graphs and top ten CPU and RAM usage.
- **PC CPU and GPU performance, GPU temperature and fan speed** - Two hover pop-outs with additional performance information like expanded graphs and top ten CPU and RAM usage.
- **Memory usage Frame and PC** - Auto-switching. Hover pop-out with top 10 RAM usage.
- **Streaming latency** - With hover-pop out offering additional information.
- **Upload/download, Wifi reception, audio device summary** - With two hover-pops out offering additional network information.
- **Power** - Power draw, charging stats, battery levels** - With hover-pop out offering additional information.

**Tools**
- **60 second benchmark tool**
- **Configurable countdown**
- **Stopwatch**
- **Audio volume slider, device switch and mute buttons**
- **Frame mic** - volume slider, voice activity indicator, mute button
- **Game/PC mic** - volume slider, voice activity indicator, mute button

**How the mic mute function works**
- **Standalone** - Game and system can be muted independently, allowing the in-game microphone to be muted while background voice chats (Discord in a browser) remain active
- **Streaming** - PC and Frame mics can be muted independently, allowing all mic traffic from the PC to be muted while all mic traffic from the Frame remains active. Allows game chats on the PC to be muted while background voice chats (Discord in a browser) remain active

 **Main panel vs side panel**
 - The main panel is always visible, while the side panel is opened by touching the white arrows. How the side panel closes is configurable (automatically on lowering the wrist or manually by clicking the arrows).

**Pop-outs**
- Pop-outs activate when hovering over a panel that provides additional activation. How they close is configurable (when hover ends or by tapping again)

- 


It switches between standalone and streaming by itself. PC readings stay hidden until a stream runs.

Written out by the app itself (`--dump-png`) with sample values.

| Playing on the Frame | Streaming from a PC |
|---|---|
| ![Playing on the Frame](docs/images/redux/panel-frame.png) | ![Streaming from a PC with the PC helper](docs/images/redux/panel-streaming.png) |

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
