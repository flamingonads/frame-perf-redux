#!/usr/bin/env bash
# Makes the release tar.gz. Run it on the Steam Frame (it links against the headset's cairo, libnl and SteamVR's OpenVR).
#   scripts/package.sh   makes dist/<name>-<version>.tar.gz and dist/SHA256SUMS
# Contents: the program, install.sh, contrib (unit, .desktop, icons, example settings), LICENSE,
#       vendor/frame-updater/frame-update.sh (for updating from the dashboard) and so on.
set -euo pipefail
cd "$(dirname "$0")/.."

# The release file and its folder keep the old name: 1.0.x updaters and install-redux.sh look for it
name="frame-perf-overlay"
bin="fp-redux"
build_dir="build-release"

if [[ "$(uname -m)" != "aarch64" ]]; then
    echo "Run this on the Steam Frame (aarch64). This machine is $(uname -m)." >&2
    exit 1
fi

# Checks that nobody edited vendor/frame-updater/ by hand (and compares it with the original if frame-updater is next to it)
sh vendor/frame-updater/verify.sh

# Builds a Release in a folder of its own, apart from the development build/ (run ctest there, no tests are built here)
cmake -G Ninja -S . -B "$build_dir" -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build "$build_dir" --clean-first

version="$("$build_dir/$bin" --version | awk '{print $2}')"
if [[ -z "$version" || "$version" == "unknown" ]]; then
    echo "Could not read the version from $build_dir/$bin --version" >&2
    exit 1
fi

stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT
root="$stage/$name"
mkdir -p "$root/contrib/icons" "$root/vendor/frame-updater"
install -m755 "$build_dir/$bin" "$root/$bin"
strip "$root/$bin"
install -m755 install.sh "$root/"
install -m644 LICENSE THIRD_PARTY_LICENSES.md README.md CHANGELOG-redux.md "$root/"
install -m644 "contrib/$bin.service" "contrib/$bin.desktop" contrib/config.example.json "$root/contrib/"
install -m644 contrib/icons/*.png "$root/contrib/icons/"
install -Dm644 -t "$root/contrib/sounds" contrib/sounds/*.mp3
install -Dm644 licenses/LGPL-2.1.txt "$root/licenses/LGPL-2.1.txt"
# The update script install.sh puts in ~/.local/share/<name>/ (cpp, python, strings.md and verify.sh
# are either built into the program or needed only for development, so the release leaves them out)
install -m755 vendor/frame-updater/frame-update.sh "$root/vendor/frame-updater/"

mkdir -p dist
out="dist/$name-$version.tar.gz"
# No owner names (all uid 0)
tar -C "$stage" --owner=0 --group=0 --numeric-owner --sort=name -czf "$out" "$name"
echo
tar -tzvf "$out"

(cd dist && sha256sum "$(basename "$out")" >SHA256SUMS)
echo
cat "dist/SHA256SUMS"

echo
echo "To publish (this script does not do it):"
echo "  gh release create v$version $out dist/SHA256SUMS --title v$version --generate-notes"
