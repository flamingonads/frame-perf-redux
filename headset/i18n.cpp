// The texts on screen
#include "i18n.h"

namespace {

const UiText kEnglish = {
    // Settings panel
    "FPR Settings", "Panel", ". ", "Panel shown", "Panel hidden",
    "Show", "Position", "Nudge", "Size", "Opacity",
    "Autostart", "Center marker", "Autostart changes apply from the next SteamVR start",
    "The autostart unit is not installed, so it can't be switched (see \"Autostart\" in the README)",
    "Switching autostart…", "Failed to switch autostart (see the log)",
    "On", "Off",
    "Bottom L", "Bottom C", "Bottom R", "Top L", "Top R",
    "← Left", "Right →", "↑ Up", "↓ Down", "Closer", "Farther",
    "Reset", "Quit app", "Press again to quit",
    "Now", "x", "y", "z",
    "Facing", "← Left", "Right →", "↑ Up", "↓ Down", "Rotate L", "Rotate R", "Face me", "Face ahead", "By 1°", "By 5°",
    "Now", "yaw", "pitch", "roll",
    "Changes apply instantly and are saved",
    // Updates
    "Check for updates",
    "Up to date (%s)", "Checking for updates…", "Version %s is available",
    "Update", "This version can't be installed from here. Update by hand from GitHub", "Release page:",
    "Update to %s?", "It downloads and installs the new version. This panel may close and reopen meanwhile",
    "Update", "Cancel",
    "Updating: %s", "%s is installed. Reopen to use it",
    "Update failed:", "Couldn't check for updates:",
    "Check now", "Try again", "Close",
    "Details: ~/.cache/frame-perf-overlay/update.log",
    // Attachment, wrist and clock
    "Attach to", "Head", "L hand", "R hand", "Room", "Bring it in front of me",
    "Open the dashboard, point the laser at the panel and hold the trigger to move it", "Not placed yet", "Default wrist position", "%.0f cm from default",
    "Fade on tilt", "Fade starts at %.0f°", "Fade ends at %.0f°",
    "Clock", "12h", "24h", "Local time",
    // Dashboard pages and the layout editor
    "Layout", "Placement",
    "Layout", "Drag a widget to move it, tap it to change its settings", "New column", "Drop here to remove",
    "Widgets", "Tools", "Always visible", "Side panel", "Network",
    "Tap a widget on the left to change it", "No settings", "Remove",
    "Saved", "Changed meanwhile, try again", "Couldn't save the layout",
    "Compact",
    // The Profiles page
    "Profiles", "Profiles", "%zu / %zu", "No profiles yet. New profile saves the layout you have now",
    "Active", "unsaved changes",
    "Use", "Save", "Rename", "Delete", "New profile", "Reset to default",
    "Tap again: unsaved changes are lost", "Tap again to delete",
    "What you have now isn't saved in a profile",
    "A profile is the layout and the panel's position and size. Alerts and options aren't part of it",
    "Profile name",
    // The layout editor's widget settings
    "Rows", "One row per name", "Hide system",
    // The Alerts page
    "Alerts", "Voice alerts", "Spoken through the headset's audio output",
    "Headset battery", "50, 20, 10 and 5 %, only while it runs down",
    "Controller batteries", "20, 10 and 5 %, either controller",
    "Charger", "Connected and disconnected",
    "Thermal limit", "Heat has been holding the Frame back for 15 s",
    "Charger too weak", "Steady, but the battery still drops (every 5 min)",
    "Charger unstable", "Keeps cutting out (once a minute)",
    "Countdown", "A beep when the time is up",
    "PC helper warning", "On the panel while streaming (not spoken)",
    "▶ Test",
    // The Options page
    "Options", "Options", "Controller battery charge",
    "NiMH shows four levels, Alkaline a percentage.\n"
    "NiMH will not match SteamOS.",
    "Alkaline", "A ring on the floor at the center of your playspace",
    "Starts with SteamVR.",
    "When it turns yellow, then red, either controller",
    "Low", "20, 10 and 5 %, only while it runs down", "10 and 5 %, either controller",
    "When it turns red, either controller",
    "Pop-outs", "Hover", "Stay open", "Select if pop-outs close automatically\nor stay open",
    "Side panel", "Close", "Stay open", "Select if side panel closes or stays\nopen when wrist is lowered",
    "Colors", "Interface colors",
    {"CPU color", "GPU color", "Frame color", "Touch ball color"}, "On the panel", "Reset to default", "Done",
    "Touch ball distance", "From the controller",
};

}  // namespace

const UiText& uiText() { return kEnglish; }

std::string updateStepText(const std::string& step) {
    if (step == "start") return "Preparing";
    if (step == "download") return "Downloading";
    if (step == "verify") return "Verifying";
    if (step == "extract") return "Unpacking";
    if (step == "install") return "Installing";
    return step;
}

std::string profileStatusText(const std::string& what, const std::string& name,
                              const std::string& error) {
    if (what == "saved-as") return "Saved as " + name;
    if (what == "new-failed") return std::string("Couldn't save a new profile: ") + error;
    if (what == "using") return "Using " + name;
    if (what == "use-failed") return "Couldn't use " + name + ": " + error;
    if (what == "saved-to") return "Saved to " + name;
    if (what == "save-failed") return "Couldn't save " + name + ": " + error;
    if (what == "keyboard-failed") return std::string("The keyboard didn't open: ") + error;
    if (what == "deleted") return "Deleted " + name;
    if (what == "delete-failed") return "Couldn't delete " + name + ": " + error;
    if (what == "reset") return "Layout reset to the default";
    if (what == "reset-failed") return std::string("Couldn't reset: ") + error;
    if (what == "renamed") return "Renamed to " + name;
    if (what == "rename-failed") return std::string("Couldn't rename: ") + error;
    return "That profile isn't there any more";
}

std::string updateErrorText(const std::string& error) {
    if (error == "network") return "Can't reach GitHub";
    if (error == "rate-limited") {
        return "GitHub's rate limit was hit. Try again in an hour";
    }
    if (error == "not-found") return "No published release";
    if (error == "bad-response") return "Couldn't read GitHub's answer";
    if (error == "bad-version") return "Couldn't read the version number";
    if (error == "bad-url") return "Stopped: the download led outside GitHub";
    if (error == "missing-tool") return "A required command (python3) is missing";
    if (error == "no-checksums") return "This release has no SHA256SUMS. Update by hand";
    if (error == "no-asset") return "This release has no file to install";
    if (error == "checksum-mismatch") return "The download is corrupt (checksum mismatch)";
    if (error == "unsafe-archive") return "Stopped: the archive has unsafe contents";
    if (error == "no-installer") return "The archive has no install.sh";
    if (error == "install-failed") return "install.sh failed";
    if (error == "bad-args") return "The saved install options are invalid";
    if (error == "busy") return "Another update is running";
    if (error == "not-newer") return "Already up to date";
    if (error == "detach-failed") return "Couldn't start the update (systemd-run)";
    if (error == "interrupted") return "The update was interrupted";
    if (error == "io") return "Couldn't write files";
    if (error == "usage" || error == "script-failed" || error == "spawn-failed") {
        return "The updater didn't run";
    }
    return "Something went wrong";
}
