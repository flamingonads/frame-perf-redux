// Loading the settings and watching for changes.
#include "layout_edit.h"
#include "config.h"

#include "json.h"

#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iterator>
#include <string_view>

namespace {

/**
 * Adds an object's unknown keys to warnings.
 * @param object the object to check
 * @param known the known keys
 * @param prefix goes before the key in the message (such as "thresholds.")
 * @param warnings where they are added
 */
void warnUnknownKeys(const JsonValue& object, std::initializer_list<std::string_view> known, const std::string& prefix,
                     std::vector<std::string>& warnings) {
    for (const auto& member : object.members) {
        if (std::find(known.begin(), known.end(), member.first) == known.end()) {
            warnings.push_back("unknown key: " + prefix + member.first);
        }
    }
}

/**
 * Reads a number and keeps it in range. Does nothing without the key.
 * @param object the object to read
 * @param key the key
 * @param minValue the smallest value
 * @param maxValue the largest value
 * @param target where it goes
 * @param warnings gets a note about a wrong type or a value out of range
 */
void readNumber(const JsonValue& object, const char* key, double minValue, double maxValue, double& target,
                std::vector<std::string>& warnings) {
    const JsonValue* value = object.get(key);
    if (value == nullptr) return;
    if (!value->isNumber()) {
        warnings.push_back(std::string(key) + ": use a number");
        return;
    }
    const double clamped = std::clamp(value->number, minValue, maxValue);
    if (clamped != value->number) {
        char text[32];
        std::snprintf(text, sizeof(text), "%g", clamped);
        warnings.push_back(std::string(key) + " is out of range, using " + text);
    }
    target = clamped;
}

/**
 * Reads a whole number and keeps it in range. Does nothing without the key.
 * @param object the object to read
 * @param key the key
 * @param minValue the smallest value
 * @param maxValue the largest value
 * @param target where it goes
 * @param warnings gets a note about a wrong type or a value out of range
 */
void readInt(const JsonValue& object, const char* key, int minValue, int maxValue, int& target,
             std::vector<std::string>& warnings) {
    double value = target;
    readNumber(object, key, minValue, maxValue, value, warnings);
    target = static_cast<int>(value);
}

/**
 * Reads a boolean. Does nothing without the key.
 * @param object the object to read
 * @param key the key
 * @param target where it goes
 * @param warnings gets a note about a wrong type
 */
void readBool(const JsonValue& object, const char* key, bool& target, std::vector<std::string>& warnings) {
    const JsonValue* value = object.get(key);
    if (value == nullptr) return;
    if (!value->isBool()) {
        warnings.push_back(std::string(key) + ": use true or false");
        return;
    }
    target = value->boolean;
}

/**
 * Reads a string. Does nothing without the key.
 * @param object the object to read
 * @param key the key
 * @param target where it goes
 * @param warnings gets a note about a wrong type
 */
void readString(const JsonValue& object, const char* key, std::string& target, std::vector<std::string>& warnings) {
    const JsonValue* value = object.get(key);
    if (value == nullptr) return;
    if (!value->isString()) {
        warnings.push_back(std::string(key) + ": use text in quotes");
        return;
    }
    target = value->text;
}

/**
 * Reads the thresholds object.
 * @param object what is in thresholds
 * @param th where it goes
 * @param warnings where they are added
 */
struct ThresholdField {
    const char* key;
    double Thresholds::*member;
    double min, max;
};

constexpr ThresholdField kThresholdFields[] = {
    {"fps_warn_ratio", &Thresholds::fpsWarnRatio, 0, 1}, {"fps_crit_ratio", &Thresholds::fpsCritRatio, 0, 1},
    {"frame_warn_ratio", &Thresholds::frameWarnRatio, 0.1, 10}, {"frame_crit_ratio", &Thresholds::frameCritRatio, 0.1, 10},
    {"reproj_warn_pct", &Thresholds::reprojWarnPct, 0, 100}, {"reproj_crit_pct", &Thresholds::reprojCritPct, 0, 100},
    {"temp_warn_c", &Thresholds::tempWarnC, 0, 150}, {"temp_crit_c", &Thresholds::tempCritC, 0, 150},
    {"battery_warn_pct", &Thresholds::batteryWarnPct, 0, 100}, {"battery_crit_pct", &Thresholds::batteryCritPct, 0, 100},
    {"power_warn_w", &Thresholds::powerWarnW, 0, 100}, {"power_crit_w", &Thresholds::powerCritW, 0, 100},
    {"cpu_warn_pct", &Thresholds::cpuWarnPct, 0, 100}, {"cpu_crit_pct", &Thresholds::cpuCritPct, 0, 100},
    {"gpu_warn_pct", &Thresholds::gpuWarnPct, 0, 100}, {"gpu_crit_pct", &Thresholds::gpuCritPct, 0, 100},
    {"wifi_warn_dbm", &Thresholds::wifiWarnDbm, -120, 0}, {"wifi_crit_dbm", &Thresholds::wifiCritDbm, -120, 0},
    {"controller_warn_pct", &Thresholds::controllerWarnPct, 0, 100},
    {"controller_crit_pct", &Thresholds::controllerCritPct, 0, 100},
};

void readThresholds(const JsonValue& object, Thresholds& th, std::vector<std::string>& warnings) {
    for (const auto& member : object.members) {
        const auto known = std::find_if(std::begin(kThresholdFields), std::end(kThresholdFields),
                                      [&](const ThresholdField& field) { return member.first == field.key; });
        if (known == std::end(kThresholdFields)) warnings.push_back("unknown key: thresholds." + member.first);
    }
    for (const auto& field : kThresholdFields) readNumber(object, field.key, field.min, field.max, th.*field.member, warnings);
}

/**
 * Reads a wrist's position and facing (left_wrist / right_wrist). Does nothing without the key.
 * @param root the settings file's outermost object
 * @param key "left_wrist" or "right_wrist"
 * @param pose where it goes
 * @param warnings where they are added
 */
void readWristPose(const JsonValue& root, const char* key, WristPose& pose, std::vector<std::string>& warnings) {
    const JsonValue* object = root.get(key);
    if (object == nullptr) return;
    if (!object->isObject()) {
        warnings.push_back(std::string(key) + ": use {\"x\":..,\"y\":..,\"z\":..,\"pitch\":..,\"yaw\":..,\"roll\":..}");
        return;
    }
    warnUnknownKeys(*object, {"x", "y", "z", "pitch", "yaw", "roll"}, std::string(key) + ".", warnings);
    readNumber(*object, "x", -0.5, 0.5, pose.x, warnings);
    readNumber(*object, "y", -0.5, 0.5, pose.y, warnings);
    readNumber(*object, "z", -0.5, 0.5, pose.z, warnings);
    readNumber(*object, "pitch", -180.0, 0.0, pose.pitch, warnings);
    readNumber(*object, "yaw", -180.0, 180.0, pose.yaw, warnings);
    readNumber(*object, "roll", -180.0, 180.0, pose.roll, warnings);
}


/** The placement keys, shared by config.json and a layout profile. */
void readPlacementKeys(const JsonValue& root, Config& config, std::vector<std::string>& warnings) {
    std::string attachment = attachmentName(config.attachment);
    readString(root, "attachment", attachment, warnings);
    if (attachment == "left_wrist") {
        config.attachment = Attachment::LeftWrist;
    } else if (attachment == "right_wrist") {
        config.attachment = Attachment::RightWrist;
    } else if (attachment == "detached") {
        config.attachment = Attachment::Detached;
    } else if (attachment != "head") {
        warnings.push_back("attachment: use \"head\", \"left_wrist\", \"right_wrist\" or \"detached\"");
    }
    if (const JsonValue* pose = root.get("detached_pose")) {
        bool ok = pose->type == JsonValue::Type::Array && pose->items.size() == 12;
        for (size_t i = 0; ok && i < 12; ++i) ok = pose->items[i].isNumber() && std::isfinite(pose->items[i].number);
        if (ok) {
            for (size_t i = 0; i < 12; ++i) config.detachedPose.m[i / 4][i % 4] = pose->items[i].number;
            config.detachedPose.valid = true;
        } else {
            warnings.push_back("detached_pose must be 12 numbers (a 3x4 matrix, row by row); it will be placed again");
        }
    }
    if (const JsonValue* position = root.get("position")) {
        if (position->isObject()) {
            warnUnknownKeys(*position, {"x", "y", "z"}, "position.", warnings);
            readNumber(*position, "x", -5.0, 5.0, config.posX, warnings);
            readNumber(*position, "y", -5.0, 5.0, config.posY, warnings);
            readNumber(*position, "z", -5.0, 5.0, config.posZ, warnings);
        } else {
            warnings.push_back("position: use {\"x\":..,\"y\":..,\"z\":..}");
        }
    }
    if (const JsonValue* rotation = root.get("rotation")) {
        if (rotation->isObject()) {
            warnUnknownKeys(*rotation, {"yaw", "pitch", "roll"}, "rotation.", warnings);
            readNumber(*rotation, "yaw", -180.0, 180.0, config.yawDeg, warnings);
            readNumber(*rotation, "pitch", -90.0, 90.0, config.pitchDeg, warnings);
            readNumber(*rotation, "roll", -180.0, 180.0, config.rollDeg, warnings);
        } else {
            warnings.push_back("rotation: use {\"yaw\":..,\"pitch\":..,\"roll\":..} (degrees)");
        }
    }
    readWristPose(root, "left_wrist", config.leftWrist, warnings);
    readWristPose(root, "right_wrist", config.rightWrist, warnings);
    readBool(root, "wrist_fade", config.wristFade, warnings);
    readNumber(root, "wrist_fade_end_deg", kFadeGapDeg, 90.0, config.wristFadeEndDeg, warnings);
    // Files from before the start had its own key: the fade began 30 degrees before the end
    if (root.get("wrist_fade_end_deg") != nullptr) config.wristFadeStartDeg = std::max(0.0, config.wristFadeEndDeg - 30.0);
    readNumber(root, "wrist_fade_start_deg", 0.0, 90.0 - kFadeGapDeg, config.wristFadeStartDeg, warnings);
    config.wristFadeStartDeg = std::min(config.wristFadeStartDeg, config.wristFadeEndDeg - kFadeGapDeg);
    readNumber(root, "width_m", 0.03, 2.0, config.widthM, warnings);
    readNumber(root, "alpha", 0.0, 1.0, config.alpha, warnings);
}

}  // namespace

const char* attachmentName(Attachment attachment) {
    switch (attachment) {
        case Attachment::LeftWrist: return "left_wrist";
        case Attachment::RightWrist: return "right_wrist";
        case Attachment::Detached: return "detached";
        case Attachment::Head: break;
    }
    return "head";
}

WristPose& selectedWrist(Config& config) {
    return config.attachment == Attachment::RightWrist ? config.rightWrist : config.leftWrist;
}

const WristPose& selectedWrist(const Config& config) {
    return config.attachment == Attachment::RightWrist ? config.rightWrist : config.leftWrist;
}

Placement placementOf(const Config& c) {
    return {c.attachment, c.posX, c.posY, c.posZ, c.yawDeg, c.pitchDeg, c.rollDeg, c.detachedPose, c.leftWrist,
            c.rightWrist, c.wristFade, c.wristFadeStartDeg, c.wristFadeEndDeg, c.widthM, c.alpha};
}

void applyPlacement(const Placement& p, Config& c) {
    c.attachment = p.attachment;
    c.posX = p.posX;
    c.posY = p.posY;
    c.posZ = p.posZ;
    c.yawDeg = p.yawDeg;
    c.pitchDeg = p.pitchDeg;
    c.rollDeg = p.rollDeg;
    c.detachedPose = p.detachedPose;
    c.leftWrist = p.leftWrist;
    c.rightWrist = p.rightWrist;
    c.wristFade = p.wristFade;
    c.wristFadeStartDeg = p.wristFadeStartDeg;
    c.wristFadeEndDeg = p.wristFadeEndDeg;
    c.widthM = p.widthM;
    c.alpha = p.alpha;
}

bool samePlacement(const Placement& a, const Placement& b) {
    // config.json keeps 4 significant digits, so a value read back can differ a little from the live one
    const auto m = [](double x, double y) { return std::abs(x - y) < 0.001; };
    const auto deg = [](double x, double y) { return std::abs(x - y) < 0.06; };
    const auto wrist = [&](const WristPose& x, const WristPose& y) {
        return m(x.x, y.x) && m(x.y, y.y) && m(x.z, y.z) && deg(x.pitch, y.pitch) && deg(x.yaw, y.yaw) &&
               deg(x.roll, y.roll);
    };
    if (a.detachedPose.valid != b.detachedPose.valid) return false;
    if (a.detachedPose.valid) {
        for (int i = 0; i < 12; ++i) {
            if (!m(a.detachedPose.m[i / 4][i % 4], b.detachedPose.m[i / 4][i % 4])) return false;
        }
    }
    return a.attachment == b.attachment && m(a.posX, b.posX) && m(a.posY, b.posY) && m(a.posZ, b.posZ) &&
           deg(a.yawDeg, b.yawDeg) && deg(a.pitchDeg, b.pitchDeg) && deg(a.rollDeg, b.rollDeg) &&
           wrist(a.leftWrist, b.leftWrist) && wrist(a.rightWrist, b.rightWrist) && a.wristFade == b.wristFade &&
           deg(a.wristFadeStartDeg, b.wristFadeStartDeg) && deg(a.wristFadeEndDeg, b.wristFadeEndDeg) && m(a.widthM, b.widthM) && m(a.alpha, b.alpha);
}

std::string placementToJson(const Placement& p) {
    char buffer[256];
    std::string out = std::string("{ \"attachment\": \"") + attachmentName(p.attachment) + "\"";
    std::snprintf(buffer, sizeof(buffer),
                  ", \"position\": { \"x\": %.6g, \"y\": %.6g, \"z\": %.6g }"
                  ", \"rotation\": { \"yaw\": %.6g, \"pitch\": %.6g, \"roll\": %.6g }",
                  p.posX, p.posY, p.posZ, p.yawDeg, p.pitchDeg, p.rollDeg);
    out += buffer;
    if (p.detachedPose.valid) {
        out += ", \"detached_pose\": [";
        for (int i = 0; i < 12; ++i) {
            std::snprintf(buffer, sizeof(buffer), "%s%.6g", i == 0 ? "" : ", ", p.detachedPose.m[i / 4][i % 4]);
            out += buffer;
        }
        out += "]";
    }
    for (const char* key : {"left_wrist", "right_wrist"}) {
        const WristPose& w = key[0] == 'l' ? p.leftWrist : p.rightWrist;
        std::snprintf(buffer, sizeof(buffer),
                      ", \"%s\": { \"x\": %.6g, \"y\": %.6g, \"z\": %.6g, \"pitch\": %.6g, \"yaw\": %.6g, \"roll\": %.6g }",
                      key, w.x, w.y, w.z, w.pitch, w.yaw, w.roll);
        out += buffer;
    }
    std::snprintf(buffer, sizeof(buffer),
                  ", \"wrist_fade\": %s, \"wrist_fade_start_deg\": %.6g, \"wrist_fade_end_deg\": %.6g, \"width_m\": %.6g, \"alpha\": %.6g }",
                  p.wristFade ? "true" : "false", p.wristFadeStartDeg, p.wristFadeEndDeg, p.widthM, p.alpha);
    return out + buffer;
}

Placement placementFromJson(const JsonValue& object, std::vector<std::string>& warnings) {
    Config config;
    readPlacementKeys(object, config, warnings);
    return placementOf(config);
}

std::string defaultConfigPath() {
    const char* xdg = std::getenv("XDG_CONFIG_HOME");
    std::string base;
    if (xdg != nullptr && xdg[0] != '\0') {
        base = xdg;
    } else {
        const char* home = std::getenv("HOME");
        base = std::string(home != nullptr ? home : ".") + "/.config";
    }
    return base + "/frame-perf-overlay/config.json";
}

bool loadConfig(const std::string& path, Config& out, std::vector<std::string>& warnings, std::string& error) {
    FILE* file = std::fopen(path.c_str(), "rb");
    if (file == nullptr) {
        out = Config();  // Defaults when there is no file
        return true;
    }
    std::string source;
    char buffer[4096];
    size_t count;
    while ((count = std::fread(buffer, 1, sizeof(buffer), file)) != 0) source.append(buffer, count);
    const bool readFailed = std::ferror(file) != 0;
    std::fclose(file);
    if (readFailed) {
        error = "couldn't read " + path;
        return false;
    }

    JsonValue root;
    if (!parseJson(source, root, error)) return false;
    if (!root.isObject()) {
        error = "the outermost value must be { ... }";
        return false;
    }

    Config config;  // Anything not in the file keeps its default
    warnUnknownKeys(root,
                    {"visible", "floor_ring", "controller_battery", "popouts", "side_panel", "color_cpu", "color_gpu", "color_frame", "color_ball", "touch_ball_mm", "voice_alerts", "alert_headset_battery", "alert_controller_battery", "alert_headset_battery_low_only", "alert_controller_battery_low_only", "alert_charger", "alert_thermal", "alert_weak_charger", "alert_unstable_charger", "alert_countdown", "pc_helper_warning", "alert_headset_battery_volume", "alert_controller_battery_volume", "alert_charger_volume", "alert_thermal_volume", "alert_weak_charger_volume", "alert_unstable_charger_volume", "alert_countdown_volume", "background_graphs", "update_check", "language", "attachment", "detached_pose", "position", "rotation", "left_wrist",
                     "right_wrist", "wrist_fade", "wrist_fade_start_deg", "wrist_fade_end_deg", "clock_format", "width_m", "alpha",
                     "update_interval_ms", "graph_seconds", "font", "font_bold", "thresholds", "layout",
                     "active_profile"},
                    "", warnings);
    readBool(root, "visible", config.visible, warnings);
    readBool(root, "floor_ring", config.floorRing, warnings);
    std::string battery = "alkaline";
    readString(root, "controller_battery", battery, warnings);
    config.controllerNimh = battery == "nimh";
    if (!config.controllerNimh && battery != "alkaline") warnings.push_back("controller_battery: use \"nimh\" or \"alkaline\"");
    std::string popouts = "hover";
    readString(root, "popouts", popouts, warnings);
    config.popoutsStay = popouts == "stay";
    if (!config.popoutsStay && popouts != "hover") warnings.push_back("popouts: use \"hover\" or \"stay\"");
    std::string tools = "stay";
    readString(root, "side_panel", tools, warnings);
    config.toolsStay = tools != "close";
    if (config.toolsStay && tools != "stay") warnings.push_back("side_panel: use \"stay\" or \"close\"");
    const std::pair<const char*, unsigned*> colors[] = {
        {"color_cpu", &config.colorCpu}, {"color_gpu", &config.colorGpu}, {"color_frame", &config.colorFrame},
        {"color_ball", &config.colorBall}};
    for (const auto& [key, color] : colors) {
        std::string text;
        readString(root, key, text, warnings);
        if (text.empty()) continue;
        if (text.size() == 7 && text[0] == '#' && text.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos) {
            *color = static_cast<unsigned>(std::strtoul(text.c_str() + 1, nullptr, 16));
        } else {
            warnings.push_back(std::string(key) + ": use \"#rrggbb\"");
        }
    }
    readInt(root, "touch_ball_mm", 10, 50, config.touchBallMm, warnings);
    config.touchBallMm = (config.touchBallMm + 5) / 10 * 10;
    readBool(root, "alert_headset_battery", config.alertHeadsetBattery, warnings);
    readBool(root, "alert_controller_battery", config.alertControllerBattery, warnings);
    readBool(root, "alert_headset_battery_low_only", config.alertHeadsetBatteryLowOnly, warnings);
    readBool(root, "alert_controller_battery_low_only", config.alertControllerBatteryLowOnly, warnings);
    readBool(root, "alert_charger", config.alertCharger, warnings);
    readBool(root, "alert_thermal", config.alertThermal, warnings);
    readBool(root, "alert_weak_charger", config.alertWeakCharger, warnings);
    readBool(root, "alert_unstable_charger", config.alertUnstableCharger, warnings);
    readBool(root, "alert_countdown", config.alertCountdown, warnings);
    readBool(root, "pc_helper_warning", config.pcHelperWarning, warnings);
    readInt(root, "alert_headset_battery_volume", 20, 100, config.alertHeadsetBatteryVolume, warnings);
    config.alertHeadsetBatteryVolume = (config.alertHeadsetBatteryVolume + 10) / 20 * 20;
    readInt(root, "alert_controller_battery_volume", 20, 100, config.alertControllerBatteryVolume, warnings);
    config.alertControllerBatteryVolume = (config.alertControllerBatteryVolume + 10) / 20 * 20;
    readInt(root, "alert_charger_volume", 20, 100, config.alertChargerVolume, warnings);
    config.alertChargerVolume = (config.alertChargerVolume + 10) / 20 * 20;
    readInt(root, "alert_thermal_volume", 20, 100, config.alertThermalVolume, warnings);
    config.alertThermalVolume = (config.alertThermalVolume + 10) / 20 * 20;
    readInt(root, "alert_weak_charger_volume", 20, 100, config.alertWeakChargerVolume, warnings);
    config.alertWeakChargerVolume = (config.alertWeakChargerVolume + 10) / 20 * 20;
    readInt(root, "alert_unstable_charger_volume", 20, 100, config.alertUnstableChargerVolume, warnings);
    config.alertUnstableChargerVolume = (config.alertUnstableChargerVolume + 10) / 20 * 20;
    readInt(root, "alert_countdown_volume", 20, 100, config.alertCountdownVolume, warnings);
    config.alertCountdownVolume = (config.alertCountdownVolume + 10) / 20 * 20;
    readBool(root, "background_graphs", config.backgroundGraphs, warnings);
    readBool(root, "update_check", config.updateCheck, warnings);
    readString(root, "active_profile", config.activeProfile, warnings);
    readPlacementKeys(root, config, warnings);
    if (const JsonValue* clock = root.get("clock_format")) {
        if (clock->isNumber() && (clock->number == 0 || clock->number == 12 || clock->number == 24)) {
            config.clockFormat = static_cast<int>(clock->number);
        } else {
            warnings.push_back("clock_format: use 0 (hidden), 12 or 24");
        }
    }
    readInt(root, "update_interval_ms", 100, 5000, config.updateIntervalMs, warnings);
    readInt(root, "graph_seconds", 5, 300, config.graphSeconds, warnings);
    readString(root, "font", config.fontPath, warnings);
    readString(root, "font_bold", config.boldFontPath, warnings);
    if (const JsonValue* thresholds = root.get("thresholds")) {
        if (thresholds->isObject()) {
            readThresholds(*thresholds, config.thresholds, warnings);
        } else {
            warnings.push_back("thresholds: use { ... }");
        }
    }
    // The widget grid. A broken layout falls back to the default one; the rest of the file still counts. A file
    // without one (from before the grid) gets the default too: two columns, the fixed panel's readings
    if (const JsonValue* layout = root.get("layout")) {
        std::string layoutError;
        if (frame_perf_overlay::layoutFromJson(*layout, config.layout, warnings, layoutError)) {
            config.layoutInFile = true;
            frame_perf_overlay::keepOwnWidgets(config.layout);
        } else {
            config.layoutRejected = true;
            warnings.push_back(layoutError + ": using the default layout");
        }
    }
    out = config;
    return true;
}

namespace {

/**
 * Makes a folder and its parents (like mkdir -p).
 * @param dir the folder
 * @return true if it was made (or was there already)
 */
bool makeDirectories(const std::string& dir) {
    for (size_t pos = 1; pos <= dir.size(); ++pos) {
        if (pos != dir.size() && dir[pos] != '/') continue;
        const std::string part = dir.substr(0, pos);
        if (::mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) return false;
    }
    return true;
}

}  // namespace

bool saveConfig(const std::string& path, const Config& config, std::string& error) {
    const size_t slash = path.find_last_of('/');
    if (slash != std::string::npos && !makeDirectories(path.substr(0, slash))) {
        error = "couldn't create the folder: " + std::string(std::strerror(errno));
        return false;
    }
    // Writes straight to a temporary file, with no copy of the whole text and no stream locale.
    const std::string temp = path + ".tmp";
    FILE* file = std::fopen(temp.c_str(), "wb");
    if (file == nullptr) {
        error = "can't write " + temp;
        return false;
    }
    const auto boolean = [](bool value) { return value ? "true" : "false"; };
    std::fprintf(file,
        "{\n"
        "  \"visible\": %s,\n"
        "  \"floor_ring\": %s,\n"
        "  \"alert_headset_battery\": %s,\n"
        "  \"alert_controller_battery\": %s,\n"
        "  \"alert_headset_battery_low_only\": %s,\n"
        "  \"alert_controller_battery_low_only\": %s,\n"
        "  \"alert_charger\": %s,\n"
        "  \"alert_thermal\": %s,\n"
        "  \"alert_weak_charger\": %s,\n"
        "  \"alert_unstable_charger\": %s,\n"
        "  \"alert_countdown\": %s,\n"
        "  \"pc_helper_warning\": %s,\n"
        "  \"alert_headset_battery_volume\": %d,\n"
        "  \"alert_controller_battery_volume\": %d,\n"
        "  \"alert_charger_volume\": %d,\n"
        "  \"alert_thermal_volume\": %d,\n"
        "  \"alert_weak_charger_volume\": %d,\n"
        "  \"alert_unstable_charger_volume\": %d,\n"
        "  \"alert_countdown_volume\": %d,\n"
        "  \"background_graphs\": %s,\n"
        "  \"update_check\": %s,\n"
        "  \"attachment\": \"%s\",\n"
        "  \"position\": { \"x\": %.4g, \"y\": %.4g, \"z\": %.4g },\n"
        "  \"rotation\": { \"yaw\": %.4g, \"pitch\": %.4g, \"roll\": %.4g },\n",
        boolean(config.visible), boolean(config.floorRing), boolean(config.alertHeadsetBattery), boolean(config.alertControllerBattery), boolean(config.alertHeadsetBatteryLowOnly), boolean(config.alertControllerBatteryLowOnly), boolean(config.alertCharger), boolean(config.alertThermal), boolean(config.alertWeakCharger), boolean(config.alertUnstableCharger), boolean(config.alertCountdown), boolean(config.pcHelperWarning), config.alertHeadsetBatteryVolume, config.alertControllerBatteryVolume, config.alertChargerVolume, config.alertThermalVolume, config.alertWeakChargerVolume, config.alertUnstableChargerVolume, config.alertCountdownVolume, boolean(config.backgroundGraphs), boolean(config.updateCheck), attachmentName(config.attachment),
        config.posX, config.posY, config.posZ, config.yawDeg, config.pitchDeg, config.rollDeg);
    if (config.detachedPose.valid) {  // left out until the panel has been placed in the room
        std::fprintf(file, "  \"detached_pose\": [");
        for (int i = 0; i < 12; ++i) {
            std::fprintf(file, "%s%.6g", i == 0 ? "" : ", ", config.detachedPose.m[i / 4][i % 4]);
        }
        std::fprintf(file, "],\n");
    }
    std::fprintf(file, "  \"controller_battery\": \"%s\",\n", config.controllerNimh ? "nimh" : "alkaline");
    std::fprintf(file, "  \"popouts\": \"%s\",\n", config.popoutsStay ? "stay" : "hover");
    std::fprintf(file, "  \"side_panel\": \"%s\",\n", config.toolsStay ? "stay" : "close");
    std::fprintf(file, "  \"color_cpu\": \"#%06x\",\n  \"color_gpu\": \"#%06x\",\n  \"color_frame\": \"#%06x\",\n", config.colorCpu,
                 config.colorGpu, config.colorFrame);
    std::fprintf(file, "  \"color_ball\": \"#%06x\",\n  \"touch_ball_mm\": %d,\n", config.colorBall, config.touchBallMm);
    for (const char* key : {"left_wrist", "right_wrist"}) {
        const WristPose& p = key[0] == 'l' ? config.leftWrist : config.rightWrist;
        std::fprintf(file, "  \"%s\": { \"x\": %.4g, \"y\": %.4g, \"z\": %.4g, \"pitch\": %.4g, \"yaw\": %.4g, \"roll\": %.4g },\n",
                     key, p.x, p.y, p.z, p.pitch, p.yaw, p.roll);
    }
    std::fprintf(file,
        "  \"wrist_fade\": %s,\n"
        "  \"wrist_fade_start_deg\": %.4g,\n"
        "  \"wrist_fade_end_deg\": %.4g,\n"
        "  \"clock_format\": %d,\n"
        "  \"width_m\": %.4g,\n"
        "  \"alpha\": %.4g,\n"
        "  \"update_interval_ms\": %d,\n"
        "  \"graph_seconds\": %d,\n"
        "  \"font\": %s,\n"
        "  \"font_bold\": %s,\n"
        "  \"thresholds\": {\n",
        boolean(config.wristFade), config.wristFadeStartDeg, config.wristFadeEndDeg, config.clockFormat, config.widthM, config.alpha,
        config.updateIntervalMs, config.graphSeconds, jsonString(config.fontPath).c_str(), jsonString(config.boldFontPath).c_str());
    const auto* last = std::end(kThresholdFields) - 1;
    for (const auto& field : kThresholdFields) {
        std::fprintf(file, "    \"%s\": %.4g%s\n", field.key, config.thresholds.*field.member, &field == last ? "" : ",");
    }
    std::fprintf(file, "  },\n  \"active_profile\": %s,\n  \"layout\": %s\n}\n", jsonString(config.activeProfile).c_str(),
                 frame_perf_overlay::layoutToJson(config.layout, 2).c_str());
    // The data must be on disk before the rename makes it the config (a power cut right after could leave an
    // empty file otherwise)
    const bool writeFailed = std::ferror(file) != 0 || std::fflush(file) != 0 || ::fsync(::fileno(file)) != 0;
    const bool closeFailed = std::fclose(file) != 0;
    if (writeFailed || closeFailed) {
        error = "writing failed: " + temp;
        ::unlink(temp.c_str());
        return false;
    }
    if (std::rename(temp.c_str(), path.c_str()) != 0) {
        error = "replacing the file failed: " + std::string(std::strerror(errno));
        ::unlink(temp.c_str());
        return false;
    }
    return true;
}

void resetDisplaySettings(Config& config) {
    const Config defaults;
    config.visible = defaults.visible;
    config.attachment = defaults.attachment;
    config.detachedPose = defaults.detachedPose;
    config.posX = defaults.posX;
    config.posY = defaults.posY;
    config.posZ = defaults.posZ;
    config.yawDeg = defaults.yawDeg;
    config.pitchDeg = defaults.pitchDeg;
    config.rollDeg = defaults.rollDeg;
    config.leftWrist = defaults.leftWrist;
    config.rightWrist = defaults.rightWrist;
    config.wristFade = defaults.wristFade;
    config.wristFadeStartDeg = defaults.wristFadeStartDeg;
    config.wristFadeEndDeg = defaults.wristFadeEndDeg;
    config.clockFormat = defaults.clockFormat;
    config.widthM = defaults.widthM;
    config.alpha = defaults.alpha;
}

namespace {

constexpr double kDegToRad = M_PI / 180.0;

/**
 * Rounds to 0.1 degrees (no fraction errors in the settings file).
 * @param degrees the angle (degrees)
 * @return the rounded value
 */
double roundTenthDegree(double degrees) {
    return std::round(degrees * 10.0) / 10.0 + 0.0;  // + 0.0 turns -0 into 0 (no "-0" in the file)
}

/**
 * Works out faceHead()'s yaw and pitch (before rounding).
 * @param config the settings (only the position is used)
 * @param yaw where the yaw goes (degrees)
 * @param pitch where the pitch goes (degrees)
 */
void headFacingAngles(const Config& config, double& yaw, double& pitch) {
    // At the origin itself atan2(0, 0) = 0, so it keeps facing forward
    yaw = std::atan2(-config.posX, -config.posZ) / kDegToRad;
    pitch = std::atan2(-config.posY, std::hypot(config.posX, config.posZ)) / kDegToRad;
}

}  // namespace

void panelRotation(double yawDeg, double pitchDeg, double rollDeg, double r[3][3]) {
    const double cy = std::cos(yawDeg * kDegToRad), sy = std::sin(yawDeg * kDegToRad);
    const double cp = std::cos(pitchDeg * kDegToRad), sp = std::sin(pitchDeg * kDegToRad);
    const double cr = std::cos(rollDeg * kDegToRad), sr = std::sin(rollDeg * kDegToRad);
    // Ry(yaw) = [cy 0 sy; 0 1 0; −sy 0 cy], Rx(−pitch) = [1 0 0; 0 cp sp; 0 −sp cp], Rz(roll) = [cr −sr 0; sr cr 0; 0 0 1]
    // gives R = Ry · Rx(-pitch) · Rz. Its 3rd column (the way the panel's front faces) is (sy·cp, sp, cy·cp)
    r[0][0] = cy * cr - sy * sp * sr;
    r[0][1] = -cy * sr - sy * sp * cr;
    r[0][2] = sy * cp;
    r[1][0] = cp * sr;
    r[1][1] = cp * cr;
    r[1][2] = sp;
    r[2][0] = -sy * cr - cy * sp * sr;
    r[2][1] = sy * sr - cy * sp * cr;
    r[2][2] = cy * cp;
}

void panelRotation(const Config& config, double r[3][3]) {
    panelRotation(config.yawDeg, config.pitchDeg, config.rollDeg, r);
}

void faceHead(Config& config) {
    double yaw = 0.0;
    double pitch = 0.0;
    headFacingAngles(config, yaw, pitch);
    config.yawDeg = roundTenthDegree(yaw);
    config.pitchDeg = roundTenthDegree(pitch);
}

bool isFacingHead(const Config& config) {
    double yaw = 0.0;
    double pitch = 0.0;
    headFacingAngles(config, yaw, pitch);
    return std::fabs(config.yawDeg - yaw) < 0.25 && std::fabs(config.pitchDeg - pitch) < 0.25;
}

bool ConfigWatcher::save(const Config& config, std::string& error) {
    if (loadFailed_ || layoutRejected_) {
        const std::string bad = path_ + ".bad";
        if (std::rename(path_.c_str(), bad.c_str()) == 0) {
            std::fprintf(stderr, "[config] %s %s: kept as %s, saving a new one\n", path_.c_str(),
                         loadFailed_ ? "could not be read" : "has a layout that can't be used", bad.c_str());
        } else if (errno != ENOENT) {
            error = "couldn't keep the unreadable settings as " + bad + ": " + std::strerror(errno);
            return false;
        }
        loadFailed_ = false;
        layoutRejected_ = false;
    }
    if (!saveConfig(path_, config, error)) return false;
    noteSaved();
    return true;
}

void ConfigWatcher::noteSaved() {
    statFile(existed_, mtime_, size_);
}

ConfigWatcher::ConfigWatcher(std::string path) : path_(std::move(path)) {}

void ConfigWatcher::statFile(bool& exists, struct timespec& mtime, off_t& size) const {
    struct stat st {};
    exists = ::stat(path_.c_str(), &st) == 0;
    mtime = exists ? st.st_mtim : timespec{};
    size = exists ? st.st_size : 0;
}

bool ConfigWatcher::loadAndLog(Config& config) const {
    std::vector<std::string> warnings;
    std::string error;
    Config loaded;
    loadFailed_ = false;
    if (!loadConfig(path_, loaded, warnings, error)) {
        loadFailed_ = true;
        std::fprintf(stderr, "[config] couldn't read %s: %s (keeping the previous settings)\n", path_.c_str(), error.c_str());
        return false;
    }
    for (const auto& warning : warnings) std::fprintf(stderr, "[config] %s\n", warning.c_str());
    layoutRejected_ = loaded.layoutRejected;
    config = loaded;
    return true;
}

Config ConfigWatcher::loadInitial() {
    statFile(existed_, mtime_, size_);
    Config config;
    if (existed_) {
        if (loadAndLog(config)) std::fprintf(stderr, "[config] read %s\n", path_.c_str());
    } else {
        std::fprintf(stderr, "[config] no %s, using the defaults\n", path_.c_str());
    }
    return config;
}

bool ConfigWatcher::reloadIfChanged(Config& config) {
    bool exists = false;
    struct timespec mtime {};
    off_t size = 0;
    statFile(exists, mtime, size);
    const bool changed = exists != existed_ || size != size_ || mtime.tv_sec != mtime_.tv_sec ||
                         mtime.tv_nsec != mtime_.tv_nsec;
    if (!changed) return false;
    existed_ = exists;
    mtime_ = mtime;
    size_ = size;
    if (!exists) {
        std::fprintf(stderr, "[config] %s is gone, back to the defaults\n", path_.c_str());
        config = Config();
        return true;
    }
    if (!loadAndLog(config)) return false;
    std::fprintf(stderr, "[config] read the changes\n");
    return true;
}
