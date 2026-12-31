# PC helper (fpr-helper)

The Windows side of frame-perf-redux, for streaming PC VR games to the Steam Frame. While a stream runs it sends this PC's CPU and GPU load, GPU temperature, frame times, RAM and VRAM, GPU fan speed and the stream's latency to the headset's panel over UDP (port 27871, `frame.local` by default). Every other second it adds the names of the ten apps using the most CPU and memory. While a mic card shows on the panel it also listens to the headset's microphone on this PC and sends how loud it is (never the sound itself). It sends nothing while no stream runs.

To install it, use `fpr-helper-installer.exe` from the [releases](https://github.com/flamingonads/frame-perf-redux/releases); see [PC helper](../README.md#pc-helper-for-streaming-from-a-pc) in the main README.

## What is in this folder

- `src/main.cpp`: the helper (tray icon, window, sampling, sending). Reads SteamVR's frame timing through OpenVR and the graphics card through NVIDIA's NVML (loaded at run time, if present).
- `src/ui.cpp`, `src/ui.h`: the window, drawn with Direct2D in the panel's colors and icons.
- `src/installer.cpp`, `src/installer.h`: install and uninstall, in the same exe. Run under a name containing "installer" (as released), the exe installs itself to `%LOCALAPPDATA%\Programs\Frame Perf Redux`, adds a Start menu shortcut and an entry in Windows' Installed apps, and can register it to start with SteamVR. `--uninstall` removes all of that.
- `src/redux_hook.*`, `patched/service.cpp`: a one-line hook into frame-perf-hud's streaming service, so the helper reads SteamVR inside that service's OpenVR session.
- `patched/reader.cpp`: frame-perf-hud's streaming reader with one change: a failed cross-check is retried after 2 s instead of 10 s, so the latency comes back sooner after a dropout. It also passes on the raw frame records, for the GPU times. Failed checks are written to `reader-fails.log` next to the helper (kept under 1 MB).
- `third_party/frame-perf-hud`: the files used, unchanged, from [frame-perf-hud](https://github.com/finaea/frame-perf-hud) by finaea (MIT, see its `LICENSE`), at commit `f1fc14a` (0.4.5): its read-only reader of SteamVR's streaming statistics and the helpers it needs. It finds that data by known offsets in SteamVR's process, so a SteamVR update can stop the latency numbers until the reader is updated.
- `res`: the icon (`make-icon.ps1` draws it) and `licenses.txt`, built into the exe and written next to it on install.

The helper writes `connect.log` next to itself (what decides whether it sends; the previous run is kept as `connect.previous.log`). Its checks are in `tests`: run `tests\run.cmd`.

## Build

Needs Visual Studio 2022 or its Build Tools with "Desktop development with C++". Then run `build.cmd`. It makes `build\fpr-helper.exe` and the same exe as `build\fpr-helper-installer.exe`.

Setting without a switch in the window: `headset_mic=1` under `[helper]` in `%APPDATA%\frame-perf-redux\pc-helper.ini` keeps the headset's microphone the Windows default while streaming. Off unless you add it.

Options when running the helper by hand: `--to HOST` sends to another address, `--tray` starts in the tray, `--steamvr` is what SteamVR's autostart uses (quits when SteamVR does).
