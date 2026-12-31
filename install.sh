#!/usr/bin/env bash
# Installs, updates or removes Frame Perf Overlay on the Steam Frame. Run it on the headset as the normal user (no sudo).
#   ./install.sh                 installs or updates. Turns autostart on, and (re)starts it at once if SteamVR is running
#   ./install.sh --no-autostart  installs or updates. Turns autostart off (start it from the dashboard's + button)
#   ./install.sh --uninstall     removes it (the settings file stays)
# Works both from an unpacked release tar.gz and from a built repository (the program in build/).
set -euo pipefail

# The program, service, launcher entry and icons (fp-redux since 1.1.0; 15 characters at most, so process
# lists show the whole name)
name="fp-redux"
# Settings, data and the lock keep the old name, so settings carry over
data_name="frame-perf-overlay"
old_names="frame-perf-overlay frame-perf-redux"
here="$(cd "$(dirname "$0")" && pwd)"
config_home="${XDG_CONFIG_HOME:-$HOME/.config}"
data_home="${XDG_DATA_HOME:-$HOME/.local/share}"
bin="$HOME/.local/bin/$name"
unit="$name.service"
unit_dir="$config_home/systemd/user"
desktop="$data_home/applications/$name.desktop"
icons="$data_home/icons/hicolor"
icon_sizes="48 128 256"
config_dir="$config_home/$data_name"

usage() {
    cat <<'EOF'
Usage: ./install.sh [--no-autostart | --uninstall]
  (no option)     install or update, turn on autostart, and (re)start it if SteamVR is running
  --no-autostart  install or update with autostart off (start it from the + button in the dashboard)
  --uninstall     remove it (your settings in ~/.config/frame-perf-overlay/ are kept)
EOF
}

uninstall=0
autostart=1
for arg in "$@"; do
    case "$arg" in
        --uninstall) uninstall=1 ;;
        --no-autostart) autostart=0 ;;
        -h|--help) usage; exit 0 ;;
        *) echo "Unknown option: $arg" >&2; usage >&2; exit 2 ;;
    esac
done

# Stops one that was started by hand from the + button (running outside the service) with SIGTERM.
# On SIGTERM the app shuts down as usual (destroys its overlays, then VR_Shutdown).
stop_manual_instance() {
    local lock="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}/$data_name.lock"
    [[ -r "$lock" ]] || return 0
    local pid
    pid="$(head -n 1 "$lock" 2>/dev/null | tr -dc '0-9')"
    [[ -n "$pid" ]] || return 0
    # The lock file's PID can be old and reused by another process, so the name is checked
    # (/proc/<pid>/comm is cut at 15 characters, so the program name in cmdline is compared)
    # The lock file stays after exit, so its PID may have no process any more (right after stopping the service, for example).
    # Then nothing is done (opening an unreadable file with < would end all of install.sh through set -e)
    [[ -r "/proc/$pid/cmdline" ]] || return 0
    local argv0
    argv0="$( { tr '\0' '\n' < "/proc/$pid/cmdline"; } 2>/dev/null | head -n 1 || true)"
    local argv0name
    argv0name="$(basename -- "${argv0:-x}")"
    [[ "$argv0name" == "$name" || " $old_names " == *" $argv0name "* ]] || return 0
    local service_pid
    service_pid="$(systemctl --user show -p MainPID --value "$unit" 2>/dev/null || echo 0)"
    [[ "$pid" != "$service_pid" ]] || return 0
    echo "Stopping the running $name (PID $pid) that was started outside the service..."
    kill -TERM "$pid" 2>/dev/null || return 0
    for _ in $(seq 1 50); do
        [[ -d "/proc/$pid" ]] || return 0
        sleep 0.1
    done
    echo "Warning: PID $pid is still running. Close it from the SteamVR dashboard (FPR icon > Close)." >&2
}

# Before 1.1.0 the program, service, launcher entry and icons were called frame-perf-overlay: remove those
remove_old_name() {
    local old
    for old in $old_names; do
        [[ -f "$unit_dir/$old.service" || -f "$HOME/.local/bin/$old" || -f "$data_home/applications/$old.desktop" ]] || continue
        echo "Removing the old $old program and service (renamed $name; settings are kept)..."
        systemctl --user disable --now "$old.service" 2>/dev/null || true
        rm -f "$unit_dir/$old.service" "$HOME/.local/bin/$old" "$data_home/applications/$old.desktop"
        for size in $icon_sizes; do
            rm -f "$icons/${size}x${size}/apps/$old.png"
        done
        systemctl --user daemon-reload || true
    done
}

# Refreshes the lists of .desktop files and icons (does nothing without the commands)
refresh_caches() {
    if command -v update-desktop-database >/dev/null 2>&1 && [[ -d "$data_home/applications" ]]; then
        update-desktop-database "$data_home/applications" || true
    fi
    if command -v gtk-update-icon-cache >/dev/null 2>&1 && [[ -f "$icons/index.theme" ]]; then
        gtk-update-icon-cache -q "$icons" || true
    fi
}

if [[ "$uninstall" == 1 ]]; then
    # --now stops it with SIGTERM, so the app shuts down as usual
    systemctl --user disable --now "$unit" 2>/dev/null || true
    stop_manual_instance
    remove_old_name
    rm -f "$unit_dir/$unit" "$bin" "$desktop" "$data_home/$data_name/frame-update.sh"
    rm -rf "$data_home/$data_name/sounds"
    rmdir "$data_home/$data_name" 2>/dev/null || true  # Removed if empty (kept if anything else is in it)
    for size in $icon_sizes; do
        rm -f "$icons/${size}x${size}/apps/$name.png"
    done
    systemctl --user daemon-reload || true
    refresh_caches
    echo "Removed $name."
    if [[ -d "$config_dir" ]]; then
        echo "Your settings are kept in $config_dir. To delete them too: rm -r \"$config_dir\""
    fi
    exit 0
fi

if [[ "$(uname -m)" != "aarch64" ]]; then
    echo "This build is for the Steam Frame (aarch64), but this machine is $(uname -m)." >&2
    exit 1
fi

# The program: in the same folder in a tar.gz, in build/ in a repository
if [[ -f "$here/$name" ]]; then
    src_bin="$here/$name"
elif [[ -f "$here/build/$name" ]]; then
    src_bin="$here/build/$name"
else
    echo "Cannot find the $name binary next to install.sh or in build/. Build it first (see README)." >&2
    exit 1
fi
for f in "contrib/$unit" "contrib/$name.desktop"; do
    if [[ ! -f "$here/$f" ]]; then
        echo "Missing $here/$f" >&2
        exit 1
    fi
done

remove_old_name

# The program (written to a temporary file, then swapped in, so a running one isn't broken)
install -Dm755 "$src_bin" "$bin.new"
mv -f "$bin.new" "$bin"

# Icons (Steam looks in hicolor's <size>/apps. It didn't find 256x256 alone, so three sizes go in)
for size in $icon_sizes; do
    install -Dm644 "$here/contrib/icons/$name-$size.png" "$icons/${size}x${size}/apps/$name.png"
done

# Voice alerts (redux): the sound files, if the package has them
if [[ -d "$here/contrib/sounds" ]]; then
    mkdir -p "$data_home/$data_name/sounds"
    install -m644 "$here"/contrib/sounds/*.mp3 "$data_home/$data_name/sounds/"
fi

# .desktop (shown in the dashboard's + list). Exec holds the program's full path,
# since PATH may lack ~/.local/bin when Steam starts it
mkdir -p "$(dirname "$desktop")"
sed "s|@BINARY@|$bin|" "$here/contrib/$name.desktop" > "$desktop.tmp"
chmod 644 "$desktop.tmp"
mv -f "$desktop.tmp" "$desktop"
if command -v desktop-file-validate >/dev/null 2>&1; then
    desktop-file-validate "$desktop" || true
fi
refresh_caches

# The systemd user service
install -Dm644 "$here/contrib/$unit" "$unit_dir/$unit"
systemctl --user daemon-reload

# Updating (puts vendor/frame-updater/frame-update.sh in ~/.local/share/<name>/. Without it this version is
# installed all the same, only the update button doesn't work)
update_script="$here/vendor/frame-updater/frame-update.sh"
if [[ -f "$update_script" ]]; then
    install -Dm755 "$update_script" "$data_home/$data_name/frame-update.sh"
else
    echo "Warning: $update_script not found. Update from the dashboard won't work until you install a release that includes it." >&2
fi

# Writes down the options for the next update (frame-update.sh install), without --uninstall. One per line, # is a comment
mkdir -p "$config_dir"
install_args="$config_dir/install-args"
: >"$install_args.new"
[[ "$autostart" == 0 ]] && echo "--no-autostart" >>"$install_args.new"
mv -f "$install_args.new" "$install_args"

steamvr_running=0
if systemctl --user is-active --quiet steamvr.service; then
    steamvr_running=1
fi

if [[ "$autostart" == 1 ]]; then
    systemctl --user enable "$unit"
    if [[ "$steamvr_running" == 1 ]]; then
        stop_manual_instance
        # restart stops with SIGTERM too, so the old one shuts down properly before the new one takes over
        systemctl --user restart "$unit"
        sleep 2
        systemctl --user --no-pager status "$unit" | head -n 5 || true
    fi
else
    systemctl --user disable "$unit" 2>/dev/null || true
    # If it runs as a service, restarts it with the new program (it won't start by itself with the next SteamVR)
    if systemctl --user is-active --quiet "$unit"; then
        systemctl --user restart "$unit"
    fi
fi

echo
echo "$name $("$bin" --version 2>/dev/null | awk '{print $2}') is installed."
if [[ "$autostart" == 1 ]]; then
    if [[ "$steamvr_running" == 1 ]]; then
        echo "  It is running now and starts together with SteamVR from now on."
    else
        echo "  It starts together with SteamVR from the next SteamVR start."
    fi
else
    echo "  Autostart is off. Start it from the + button in the SteamVR dashboard (FPR)."
fi
cat <<EOF
  Settings: SteamVR dashboard > FPR, or $config_dir/config.json
  Updates:  the FPR tab shows the version and checks GitHub for a newer one (at start and at most once a day; "update_check": false in config.json turns that off, "Check now" still works)
  Logs:     journalctl --user -u $name -f
  Remove:   ./install.sh --uninstall
EOF
