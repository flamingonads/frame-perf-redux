# FPR - Frame Perf Redux
## A VR Performance Overlay for Steam Frame

![[fpr-demo.mp4]]

**Feature overview**

- Performance metrics & tools in an intuitive interface 
- Steam Frame native app with optional Windows helper app
- Switches metrics automatically between standalone and streaming usage
- Fully customizable interface with widgets, interactive tools and expanding pop-outs
- Playspace center marker
- Voice warnings (H.E.V.)
## Create your own panel layout

Frame standalone panel (default)

<img src="docs/images/redux/panel-frame.png" alt="Playing on the Frame" width="488">

Frame streaming panel (default)

<img src="docs/images/redux/panel-streaming.png" alt="Streaming from a PC with the PC helper" width="489">

Minimalist panel (customized)

<img src="docs/images/redux/panel-minimalist.png" alt="Minimalist panel" width="492">

## All features

#### Main panel vs side panel

The main panel is always visible, while the side panel is opened by touching the white arrows. How the side panel closes is configurable (automatically on lowering the wrist or manually by touching the arrows).

![Touching the arrow opens and closes the side panel](docs/images/redux/panel-side-open.gif)

#### Pop-outs

Pop-outs activate when hovering over a panel that provides additional information. How they close is configurable (when the hover ends or by tapping again).

![Pop-outs show only while the touch ball is over the widget](docs/images/redux/popout-hover.gif)

#### Widgets

- **Time, game title, playtime**

![Time and game](docs/images/redux/module-time-game.png)

- **FPS, resolution, multipliers, dropped frames**

![FPS and resolution](docs/images/redux/module-fps-resolution.png)

- **Frame CPU and GPU performance, temperature and fan speed:** Two hover pop-outs with additional performance information, like expanded graphs and top ten CPU and RAM usage

| Widget (main panel) | Pop-outs |
| --- | --- |
| ![Frame performance](docs/images/redux/module-frame.png) | Top ten apps<br>![Frame performance pop-out, top ten apps](docs/images/redux/popout-frame-top-ten.png)<br><br>Three-minute graphs<br>![Frame performance pop-out, three-minute graphs](docs/images/redux/popout-frame-graphs.png) |

- **PC CPU and GPU performance, GPU temperature and fan speed:** Two hover pop-outs with additional performance information, like expanded graphs and top ten CPU and RAM usage

| Widget (main panel) | Pop-outs |
| --- | --- |
| ![PC performance](docs/images/redux/module-pc.png) | Top ten apps<br>![PC performance pop-out, top ten apps](docs/images/redux/popout-pc-top-ten.png)<br><br>Three-minute graphs<br>![PC performance pop-out, three-minute graphs](docs/images/redux/popout-pc-graphs.png) |

- **Frame and PC memory usage:** Auto-switching, with a hover pop-out for top ten RAM usage

| Widget (main panel) | Pop-out |
| --- | --- |
| ![Memory](docs/images/redux/module-memory.png) | Top ten RAM usage<br>![Memory pop-out, top ten RAM usage](docs/images/redux/popout-memory.png) |

- **Streaming latency:** Hover pop-out with additional information

| Widget (main panel) | Pop-out |
| --- | --- |
| ![Streaming latency](docs/images/redux/module-streaming.png) | Latency and bitrate<br>![Streaming latency pop-out, latency and bitrate](docs/images/redux/popout-streaming.png) |

- **Upload/download, Wi-Fi reception, audio device summary:** Two hover pop-outs with additional network information

| Widget (main panel) | Pop-outs |
| --- | --- |
| ![Wi-Fi and audio](docs/images/redux/module-wifi-audio.png) | Upload and download<br>![Wi-Fi and audio pop-out, upload and download](docs/images/redux/popout-network.png)<br><br>Signal strength<br>![Wi-Fi and audio pop-out, signal strength](docs/images/redux/popout-signal.png) |

- **Power draw, charging stats, battery levels:** Hover pop-out with additional information

| Widget (main panel) | Pop-out |
| --- | --- |
| ![Power](docs/images/redux/module-power.png) | Power use and top ten apps<br>![Power pop-out, power use and top ten apps](docs/images/redux/popout-power.png) |

#### Tools

- **60-second benchmark**

![Benchmark](docs/images/redux/module-benchmark.png)

- **Configurable countdown:** Beeps, vibrates and flashes when finished

![Countdown](docs/images/redux/module-countdown.png)

- **Stopwatch**

![Stopwatch](docs/images/redux/module-stopwatch.png)

- **Audio:** Volume slider, device switch, mute button

![Audio volume](docs/images/redux/module-volume.png)

- **Frame mic:** Volume slider, voice activity indicator, mute button

![Frame mic](docs/images/redux/module-frame-mic.png)

- **Game/PC mic:** Volume slider, voice activity indicator, mute button. Hidden when PC or game are not connected

![Game mic](docs/images/redux/module-game-mic.png)

#### Dual microphone mute function

- **Standalone:** Game and system can be muted independently, allowing the in-game microphone to be muted while background voice chats (Discord in a browser) remain active.
- **Streaming:** PC and Frame mics can be muted independently, allowing all mic traffic from the PC to be muted while all mic traffic from the Frame remains active. Allows game chats on the PC to be muted while background voice chats on Frame (Discord in a browser) remain active.

### Other features

- **Playspace center marker:** Can be turned off
- **Configurable touch ball:** Touch-only interactions prevent accidental click interactions with games running behind the overlays
- **Drag-and-drop layout menu**
- **Customizable accent colors**
- **Customizable panel attachment:** World, wrist or head, with profile system
- **Customizable voice alerts**: Volume, thresholds, on/off, sound test function

![Layout page](docs/images/redux/settings-layout.png)

![Alerts page](docs/images/redux/settings-alerts.png)

![Options page](docs/images/redux/settings-options.png)

### Power usage

Power usage of all panels has been tested and optimized.

- **All panels hidden:** No measurable power draw when no panels are visible, about 1% of one CPU core
- **Main panel with all widgets visible:** About 0.2 W or 3% of one CPU core. Please note usage might spike for a moment during the wrist-raise movement.
- **Main panel with all widgets and side panel with all tools visible:** About 0.5 W or 4% of one CPU core.
- **Main panel with all widgets, tools and pop-outs visible:** Under 1 W or about 7% of one CPU core. Testing with all panels was noisy and results were inconsistent.

## Changelog for 1.2.0

**New**

- Touch ball interactions to open pop-outs and the side panel
- Side panel with benchmark, countdown, stopwatch, volume and mic controls
- Pop-outs with top ten apps and three-minute graphs
- Attach the panel to a fixed spot in the room
- Custom accent colors
- Profiles remember placement

**Changed**

- Slimmer design, with the overview split into separate cards
- The Streaming card shows only while a game runs on the PC
- Game mic card hides when there is nothing to control
- English only, since I cannot proof-read the Japanese wording from the original project.

**Fixed**

- PC GPU time when streaming
- Frames dropped no longer counts loading screens and standby
- Infinite frame-time spikes no longer show as numerical values
- Download and upload no longer count the same traffic twice

Make sure to update both the panel and the PC helper. 

Past changes: [CHANGELOG-redux.md](CHANGELOG-redux.md).

## Install FPR

Open Konsole on the Steam Frame or SSH in:

```sh
curl -fsSL https://raw.githubusercontent.com/flamingonads/frame-perf-redux/redux/install-redux.sh | sh
```

The script ([install-redux.sh](install-redux.sh)) downloads the latest release of this fork from GitHub, checks it against the release's `SHA256SUMS`, makes sure the archive holds only plain files, and runs the release's own `install.sh`. No sudo required, everything goes into your home folder, so SteamOS updates don't remove it. Run the same command again to update.

- Uninstall: `curl -fsSL https://raw.githubusercontent.com/flamingonads/frame-perf-redux/redux/install-redux.sh | sh -s -- uninstall`
- Install without autostart: add `-s -- --no-autostart` the same way.
- By hand: download `frame-perf-overlay-<version>.tar.gz` from [this fork's releases](https://github.com/flamingonads/frame-perf-redux/releases), copy it to the headset, extract it and run `./install.sh`.
- After installing, the **Update** button in the FPR tab follows this fork's releases.
- Since 1.1.0 the program is called `fp-redux` (its service is `fp-redux.service`, logs: `journalctl --user -u fp-redux -f`). Updating from 1.0.x removes the old `frame-perf-overlay` program and service and keeps your settings, which stay in `~/.config/frame-perf-overlay/`.
- Offline: copy `frame-perf-overlay-<version>.tar.gz` and `SHA256SUMS` into one folder on the headset, then run `FRAME_REDUX_FILE=<that folder>/frame-perf-overlay-<version>.tar.gz sh install-redux.sh`. The same checks run.

The original's one-line installer (`frame.sasaken1102s.net`) and releases page install the **original** app, not this fork.

### PC helper (for streaming games from a PC)

1. On the Windows PC, download `fpr-helper-installer.exe` from [this fork's releases](https://github.com/flamingonads/frame-perf-redux/releases) and run it. No admin rights needed.
2. Choose the installation folder and whether the helper starts with SteamVR (on by default), then **Install**. The helper sits in the tray and sends only while a stream runs.
3. The main helper window shows what it sends and lets you change the headset's address (default `frame.local`).

Uninstall from Windows Settings > Apps > Installed apps (close SteamVR first). The helper's stream-latency reading comes from [frame-perf-hud](https://github.com/finaea/frame-perf-hud) (MIT); a SteamVR update can stop the latency numbers until the helper is updated.

### Reporting issues

Please report issues with FPR [here in frame-perf-redux](https://github.com/flamingonads/frame-perf-redux/issues), not in the original frame-perf-overlay (FPO) project. FPO's author doesn't maintain this fork.

## Credits

FPR is based on [frame-perf-overlay](https://github.com/sasaken1102r/frame-perf-overlay) by sasaken1102r and its fork [frame-perf-hud](https://github.com/finaea/frame-perf-hud) by finaea. This fork is not affiliated with the original project. Praised be their names. 

## AI disclaimer

This is a personal project to meet my own overlay needs. I invested a lot of time designing, testing and revising FPR. Sadly, I do not have a dev skill-set, and had to rely on AI for the coding work. I fully understand if that's not your thing!
