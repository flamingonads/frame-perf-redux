// Loading the settings (~/.config/frame-perf-overlay/config.json) and watching for changes.
#pragma once

#include "i18n.h"
#include "json.h"
#include "layout.h"      // the widget grid (core/)
#include "thresholds.h"  // in core/, so the widgets share it

#include <ctime>
#include <string>
#include <vector>

/** What the performance panel is attached to. */
enum class Attachment {
    Head,        ///< the head (HMD)
    LeftWrist,   ///< the left hand's controller
    RightWrist,  ///< the right hand's controller
    Detached,    ///< pinned in the room (standing space, Config::detachedPose)
};

/** Where the panel sits in the room: a 3x4 matrix in standing space. Not valid until it has been placed. */
struct DetachedPose {
    bool valid = false;
    double m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

    bool operator==(const DetachedPose& o) const {
        if (valid != o.valid) return false;
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 4; ++c) {
                if (m[r][c] != o.m[r][c]) return false;
            }
        }
        return true;
    }
    bool operator!=(const DetachedPose& o) const { return !(*this == o); }
};

/**
 * Position and facing on a wrist (controller). Each hand has its own.
 * The position is in the controller's coordinates (the axes of the pose SteamVR reports, m). The settings panel's
 * nudge buttons move it along the panel's own axes (right, up and out of the panel as it faces now).
 * Facing works as for the head's panel (yaw, pitch, roll about the panel's own axes, positive: right, up, counterclockwise
 * seen from the front), and lying flat on the wrist counts as pitch -90 (see wristTransform's comment).
 */
struct WristPose {
    double x = 0.0;       ///< the controller's x (m, -0.5 to 0.5)
    double y = 0.05;      ///< the controller's y (m, -0.5 to 0.5)
    double z = 0.08;      ///< the controller's z (m, -0.5 to 0.5)
    double pitch = -90.0; ///< tilt up and down (degrees, -180 to 0). -90 lies flat on the wrist. More turns the front to the panel's upper side
    double yaw = 0.0;     ///< turn left and right (degrees, -180 to 180). Positive turns the front to the panel's right
    double roll = 0.0;    ///< turn in the plane (degrees, -180 to 180). Positive is counterclockwise seen from the front

    /**
     * Does anything differ?
     * @param other what to compare with
     * @return true if it differs
     */
    bool operator!=(const WristPose& other) const {
        return x != other.x || y != other.y || z != other.z || pitch != other.pitch || yaw != other.yaw ||
               roll != other.roll;
    }
};

/**
 * All the app's settings. Without a file it runs on these defaults.
 */
struct Config {
    bool visible = true;            ///< false hides the panel (and stops reading and drawing)
    bool floorRing = true;          ///< white ring on the floor at the playspace center (redux)
    bool controllerNimh = false;    ///< "controller_battery": "nimh" (four levels) or "alkaline" (%)
    bool toolsStay = true;          ///< "side_panel": "stay" (still open when the panel comes back) or "close" (with the panel)
    bool popoutsStay = false;       ///< "popouts": "hover" (gone when the ball leaves) or "stay" (until tapped again)
    unsigned colorCpu = 0xe27dfd;   ///< "color_cpu" and so on: "#rrggbb". The muted versions are made from these
    unsigned colorGpu = 0x58a6ff;
    unsigned colorFrame = 0x39c5bb;
    unsigned colorBall = 0x58a6ff;  ///< the touch ball
    int touchBallMm = 10;           ///< "touch_ball_mm": how far it is from the controller, 10 to 50 in steps of 10
    // Voice alerts (redux), the Alerts page
    bool alertHeadsetBattery = true;     ///< 50 / 20 / 10 / 5 % while it runs down
    bool alertControllerBattery = true;  ///< 20 / 10 / 5 %, either controller
    // "Low" on the Alerts page: only the later warnings (headset from 20 %, controllers from 10 % or NiMH red)
    bool alertHeadsetBatteryLowOnly = false;
    bool alertControllerBatteryLowOnly = false;
    bool alertCharger = true;            ///< connected / disconnected
    bool alertThermal = true;            ///< the thermal limit held for 15 s
    bool alertWeakCharger = true;        ///< charger too weak: the battery still drops on a steady charger
    bool alertUnstableCharger = true;    ///< charger unstable: it keeps cutting out
    bool alertCountdown = true;          ///< the beep when the countdown reaches zero
    bool pcHelperWarning = true;    ///< panel notice: streaming with no PC helper (redux)
    // How loud each voice alert is while it's on: 20 to 100 % in steps of 20
    int alertHeadsetBatteryVolume = 100;
    int alertControllerBatteryVolume = 100;
    int alertChargerVolume = 100;
    int alertThermalVolume = 100;
    int alertWeakChargerVolume = 100;
    int alertUnstableChargerVolume = 100;
    int alertCountdownVolume = 80;
    bool backgroundGraphs = true;   ///< keep the frame-time graphs filling while the panel is hidden (redux)
    bool updateCheck = true;        ///< false stops the automatic update check (the check button always works)
    Attachment attachment = Attachment::Head;  ///< what the panel is attached to (head, left hand, right hand)
    double posX = -0.15;            ///< position from the HMD (m). Right is +x
    double posY = -0.12;            ///< up is +y
    double posZ = -0.50;            ///< forward is -z
    double yawDeg = 0.0;            ///< turn left and right (degrees). Positive faces right (+x) (-180 to 180)
    double pitchDeg = 0.0;          ///< tilt up and down (degrees). Positive faces up (+y) (-90 to 90)
    double rollDeg = 0.0;           ///< turn in the plane (degrees). Positive is counterclockwise seen from the front (-180 to 180)
    DetachedPose detachedPose;      ///< room pin: "detached_pose"
    WristPose leftWrist;            ///< position and facing on the left hand
    WristPose rightWrist;           ///< position and facing on the right hand
    bool wristFade = true;          ///< on a wrist: fades the panel out as it turns away from the eyes
    double wristFadeStartDeg = 45.0;  ///< tilt where the fade begins (0 to 85, at least kFadeGapDeg before the end)
    double wristFadeEndDeg = 75.0;    ///< tilt where the panel is gone (5 to 90)
    int clockFormat = 24;           ///< the performance panel's clock (0 = none, 12 = 12 hour, 24 = 24 hour. The headset's time)
    double widthM = 0.20;           ///< the width (m) of one column (512 px). The panel is this times its columns (one in the default layout)
    double alpha = 0.9;             ///< the whole panel's opacity (0 to 1)
    int updateIntervalMs = 500;     ///< update interval (ms)
    int graphSeconds = 30;          ///< the seconds a graph shows
    std::string fontPath = "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc";
    std::string boldFontPath = "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc";
    Thresholds thresholds;
    frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();  ///< the widget grid ("layout" key)
    bool layoutInFile = false;  ///< the file had a usable "layout" (false: first run, from before the grid, unreadable)
    bool layoutRejected = false;  ///< the file had an unusable "layout" (the next save keeps the file as .bad)
    std::string activeProfile;  ///< the profile last used / saved ("active_profile", e.g. "profile-2"); "" = none
};

constexpr double kFadeGapDeg = 5.0;  ///< the fade's start and end stay at least this far apart

/** Where the panel is and how big: what a layout profile remembers besides the layout. */
struct Placement {
    Attachment attachment = Attachment::Head;
    double posX = 0, posY = 0, posZ = 0, yawDeg = 0, pitchDeg = 0, rollDeg = 0;
    DetachedPose detachedPose;
    WristPose leftWrist, rightWrist;
    bool wristFade = true;
    double wristFadeStartDeg = 45.0, wristFadeEndDeg = 75.0, widthM = 0.20, alpha = 0.9;
};

/** @return the config's placement */
Placement placementOf(const Config& config);
/** Puts a placement into the config (nothing else changes). */
void applyPlacement(const Placement& placement, Config& config);
/** @return true if both look the same (within what a file's rounding changes) */
bool samePlacement(const Placement& a, const Placement& b);
/** @return the placement as a JSON object with config.json's keys */
std::string placementToJson(const Placement& placement);
/** Reads placementToJson's object. A missing or bad key keeps the default. */
Placement placementFromJson(const JsonValue& object, std::vector<std::string>& warnings);

/**
 * The default place of the settings file (under $XDG_CONFIG_HOME or ~/.config).
 * @return the settings file's path
 */
std::string defaultConfigPath();

/**
 * The name an attachment has in the settings file.
 * @param attachment the attachment
 * @return "head" / "left_wrist" / "right_wrist"
 */
const char* attachmentName(Attachment attachment);

/**
 * The wrist pose of the current attachment (the left hand's when it is the head: the caller checks for that).
 * @param config the settings
 * @return the left or right hand's WristPose
 */
WristPose& selectedWrist(Config& config);

/**
 * The wrist pose of the current attachment (read only).
 * @param config the settings
 * @return the left or right hand's WristPose
 */
const WristPose& selectedWrist(const Config& config);

/**
 * Reads the settings file. A missing file counts as success and gives the defaults.
 * Values out of range are clamped, unknown keys go to warnings.
 * @param path the settings file's path
 * @param out where the settings go (unchanged on failure)
 * @param warnings gets what was noticed (unknown keys, values out of range and so on)
 * @param error why it couldn't be read
 * @return true on success (or without a file)
 */
bool loadConfig(const std::string& path, Config& out, std::vector<std::string>& warnings, std::string& error);

/**
 * Saves the settings (writes a temporary file in the same folder, then replaces the old one).
 * Makes the folder if needed. Writes nothing but this settings file.
 * @param path the settings file's path
 * @param config the settings to save
 * @param error the reason for a failure
 * @return true if saved
 */
bool saveConfig(const std::string& path, const Config& config, std::string& error);

/**
 * Resets only the display settings (shown, attachment, position, facing, both wrists, tilt fade, clock, width, opacity).
 * Thresholds and fonts stay. The Options page's switches (the center marker) stay as they are too.
 * @param config the settings to change
 */
void resetDisplaySettings(Config& config);

/**
 * Makes a rotation matrix. Turns about the panel's own axes: yaw, then pitch, then roll (intrinsic Y-X-Z).
 * As matrices R = Ry(yaw) · Rx(-pitch) · Rz(roll) (right-handed, column vectors). Only pitch has its sign flipped,
 * so that positive pitch faces up (a right-handed turn about X would face it down).
 * Without rotation the panel's front (+z) faces its parent's +z. Used for the head's panel and the wrist's (wristTransform).
 * @param yawDeg turn left and right (degrees). Positive faces +x
 * @param pitchDeg tilt up and down (degrees). Positive faces +y
 * @param rollDeg turn in the plane (degrees). Positive is counterclockwise seen from the front
 * @param r where it goes (r[row][column])
 */
void panelRotation(double yawDeg, double pitchDeg, double rollDeg, double r[3][3]);

/**
 * Makes the rotation matrix of the head's panel (from the HMD). The panel's transform is "position x this rotation".
 * Without rotation the panel's front (+z) faces the head (the HMD's +z = backward).
 * @param config the settings (uses yawDeg / pitchDeg / rollDeg)
 * @param r where it goes (r[row][column])
 */
void panelRotation(const Config& config, double r[3][3]);

/**
 * Keeps the position and picks yaw and pitch so that the front faces the head (the HMD's origin). Roll stays
 * (the user's tilt isn't lost: Rz(roll) doesn't move (0,0,1), so roll never changes where the front faces).
 * The front's direction (normal) is R·(0,0,1) = (sin yaw·cos pitch, sin pitch, cos yaw·cos pitch).
 * To match the way from the panel to the origin, -pos / |pos|,
 * yaw = atan2(-x, -z) and pitch = atan2(-y, sqrt(x² + z²)) (rounded to 0.1 degrees).
 * @param config the settings to change
 */
void faceHead(Config& config);

/**
 * Is the facing about what faceHead() would give (for the settings panel's check mark)?
 * @param config the settings
 * @return true if yaw and pitch are within 0.25 degrees (roll doesn't matter)
 */
bool isFacingHead(const Config& config);

/**
 * Watches the settings file's modification time and reads it again when it changed.
 */
class ConfigWatcher {
public:
    /**
     * @param path the settings file to watch
     */
    explicit ConfigWatcher(std::string path);

    /**
     * The first load. Uses the defaults if the file is missing or broken.
     * @return the settings
     */
    Config loadInitial();

    /**
     * Reads the file again if its modification time changed. Only one stat, so it can be called every time.
     * @param config the current settings, changed only if the file did
     * @return true if the settings were read again and changed
     */
    bool reloadIfChanged(Config& config);

    /**
     * Called right after writing the settings file ourselves. Remembers its state, so the next reloadIfChanged doesn't read it.
     */
    void noteSaved();

    /** @return the watched path */
    const std::string& path() const { return path_; }

    /** @return true if the file exists but the last load couldn't parse it (so don't overwrite it) */
    bool lastLoadFailed() const { return loadFailed_; }

    /**
     * Saves the config (saveConfig) and notes it (noteSaved). If the file on disk couldn't be parsed, or its "layout"
     * was rejected (the default layout replaced it), it's first renamed to `<path>.bad` (replacing an older one), so
     * the user's text survives and the save still persists.
     * Every save of the running app goes through here.
     * @param config what to save
     * @param error why it failed
     * @return true if saved
     */
    bool save(const Config& config, std::string& error);

private:
    std::string path_;
    bool existed_ = false;
    struct timespec mtime_ {};
    off_t size_ = 0;
    mutable bool loadFailed_ = false;
    mutable bool layoutRejected_ = false;  ///< the last load had a "layout" key that couldn't be used

    /**
     * Gets the file's state (exists, modification time, size).
     * @param exists whether the file exists
     * @param mtime the modification time
     * @param size the size
     */
    void statFile(bool& exists, struct timespec& mtime, off_t& size) const;

    /**
     * The shared part: loads and writes to the log.
     * @param config where it goes (unchanged on failure)
     * @return true if it was read
     */
    bool loadAndLog(Config& config) const;
};
