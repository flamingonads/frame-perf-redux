// The settings panel.
#include "settings_panel.h"
#include "detached.h"
#include "touch_ball.h"

#include "draw.h"
#include "i18n.h"
#include "placement.h"
#include "theme.h"

#include "fake_noise.h"
#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {

// 1600x738. One px is as big as before (1200px over 2.8m). vr_overlay.cpp works out the width from the px.
// The header row holds the update bar, with the panel, position and facing cards side by side below.
// All three cards have 5 rows of the same height (68px buttons + 11px gaps)
constexpr int kWidth = 1600;
constexpr double kPad = 28;          // margin around the panel
constexpr double kButtonH = 68;      // button height (easy to hit with the laser, as before)
constexpr double kHeaderY = 20;      // top of the header row (title, update bar, status pill)
constexpr double kHeaderH = kButtonH + 16;  // the bar's buttons are 68px too, with 8px above and below
constexpr double kCardGap = 24;      // between cards
constexpr double kCardY = kHeaderY + kHeaderH + 20;  // top of the three cards
constexpr double kCardPad = 20;      // margin inside a card
constexpr double kGap = 11;          // between buttons (both ways)
constexpr int kRows = 5;             // rows in a card
constexpr double kRowY0 = kCardY + 64;         // top of the first row's buttons (the heading is above)
constexpr double kRowStep = kButtonH + kGap;   // row spacing
constexpr double kCardH = 64 + kRows * kButtonH + (kRows - 1) * kGap + kCardPad;
// The left card, "Panel": row labels (left) and buttons (right)
constexpr double kLeftCardX = kPad;
constexpr double kLeftCardW = 448;
constexpr double kRowControlX = kLeftCardX + 140;  // the buttons' left edge (row labels are left of it)
constexpr double kSegmentW = 260;                  // width of a two-way switch
constexpr double kStepButtonW = 84;                // − / +
constexpr double kValueW = 120;                    // the value between - and +
constexpr double kControlW = kStepButtonW * 2 + kValueW;  // width of - value + (the three-way clock and Reset are as wide)
// The middle card, "Position"
constexpr double kPosCardX = kLeftCardX + kLeftCardW + kCardGap;
constexpr double kPosCardW = 560;
constexpr double kPosInnerX = kPosCardX + kCardPad;
constexpr double kPosInnerW = kPosCardW - kCardPad * 2;
constexpr double kAttachLabelW = 110;              // width of the "Attach to" label
constexpr double kPresetW = (kPosInnerW - 2 * kGap) / 3;  // one position button (3 columns)
constexpr double kArrowW = 106;                    // one arrow of the nudge cross
constexpr double kDepthW = 170;                    // Closer / Farther
constexpr double kDepthX = kPosCardX + kPosCardW - kCardPad - kDepthW;
// The right card, "Facing": the cross on top (rotate, up and down, left and right), then the 1° / 5° step. The last rows depend on the attachment
constexpr double kFacingCardX = kPosCardX + kPosCardW + kCardGap;
constexpr double kFacingCardW = kWidth - kPad - kFacingCardX;
constexpr double kFacingInnerX = kFacingCardX + kCardPad;
constexpr double kFacingInnerW = kFacingCardW - kCardPad * 2;
constexpr int kFadeNotches = 18;  // 0 to 90 degrees
constexpr double kFadeTrackX = kFacingInnerX + 18, kFadeNotchW = (kFacingInnerW - 36) / kFadeNotches;  // the fade slider
constexpr double kFacingArrowW = (kFacingInnerW - 2 * kGap) / 3;  // one button of the cross
// the bottom row
constexpr double kFooterY = kCardY + kCardH + kCardGap;
constexpr int kHeight = static_cast<int>(kFooterY + kButtonH + 54);  // one line of notes below
constexpr double kQuitW = 230;
// The Layout page: the lanes on the left, the palette on the right (same height as the placement cards)
constexpr double kEditorCardW = 1000;
constexpr double kPaletteCardX = kPad + kEditorCardW + kCardGap;
constexpr double kPageSwitchW = 700;  // five pages
// The Profiles page: the list (left), the selected profile's actions (right)
constexpr double kProfListW = 640;
constexpr double kProfRowH = 44;
constexpr double kProfRowGap = 4;
constexpr double kProfRowY0 = kCardY + 64;
constexpr double kProfCard2X = kPad + kProfListW + kCardGap;
constexpr double kProfCard2W = kWidth - kPad - kProfCard2X;

constexpr double kNudgeM = 0.02;       // head: nudge sideways and up (m)
constexpr double kDepthStepM = 0.05;   // head: nudge closer and farther (m)
constexpr double kPresetDistance = 0.5;  // head: the presets' coordinates are for this distance
constexpr double kWristNudgeM = 0.01;  // wrist: nudge in every direction (m)
constexpr double kWristOffsetLimitM = 0.5;  // wrist: how far it can be from the controller (±m)
constexpr double kFadeAngleStepDeg = 5;     // the fade slider: degrees a notch

/**
 * A row's top.
 * @param row the row (from 0)
 * @return y (px)
 */
constexpr double rowY(int row) {
    return kRowY0 + row * kRowStep;
}

/** A position preset (x and y at a distance of 0.5m). */
struct Preset {
    SettingsAction action;
    double x, y;
};
constexpr Preset kPresets[] = {
    {SettingsAction::PresetLeftBottom, -0.15, -0.12},  {SettingsAction::PresetCenterBottom, 0.0, -0.16},
    {SettingsAction::PresetRightBottom, 0.15, -0.12},  {SettingsAction::PresetLeftTop, -0.15, 0.12},
    {SettingsAction::PresetRightTop, 0.15, 0.12},
};

/**
 * Rounds to 1mm (no fraction errors in the settings file).
 * @param meters the value (m)
 * @return the rounded value
 */
double roundMm(double meters) {
    return std::round(meters * 1000.0) / 1000.0;
}

/**
 * Moves a wrist position one way (rounded to 1mm, kept within ±50cm).
 * @param meters the value now (m)
 * @param delta how far to move (m)
 * @return the new value (m)
 */
double nudgeWrist(double meters, double delta) {
    return std::clamp(roundMm(meters + delta), -kWristOffsetLimitM, kWristOffsetLimitM);
}

/**
 * Moves the wrist panel along its own axes (right, up and out of the panel as it is turned now). The settings file
 * keeps controller coordinates, so one step along a panel axis goes through the rotation matrix (wristTransform's left
 * 3 columns) and is added as a controller coordinate difference. Each axis is rounded to 1mm and kept within ±50cm.
 * @param pose the wrist pose to change
 * @param axis the panel's axis (0 = right, 1 = up, 2 = out of the panel, toward the viewer)
 * @param direction +1 along the axis, -1 against it
 */
void nudgeWristAlongPanel(WristPose& pose, int axis, int direction) {
    const vr::HmdMatrix34_t m = wristTransform(pose);
    const double step = direction * kWristNudgeM;
    pose.x = nudgeWrist(pose.x, m.m[0][axis] * step);
    pose.y = nudgeWrist(pose.y, m.m[1][axis] * step);
    pose.z = nudgeWrist(pose.z, m.m[2][axis] * step);
}

/**
 * How far a wrist position is from the default (a distance, whatever the direction).
 * @param pose the wrist position and facing
 * @return the distance (m)
 */
double wristDistanceFromStandard(const WristPose& pose) {
    const WristPose standard;
    return std::sqrt((pose.x - standard.x) * (pose.x - standard.x) + (pose.y - standard.y) * (pose.y - standard.y) +
                     (pose.z - standard.z) * (pose.z - standard.z));
}

/**
 * The factor that scales the presets' coordinates to the panel's distance.
 * @param config the settings
 * @return the factor (1 at z = -0.5m)
 */
double distanceScale(const Config& config) {
    return std::max(0.1, -config.posZ) / kPresetDistance;
}

/**
 * Is the position now the preset's?
 * @param preset the preset
 * @param config the settings
 * @return true if it is
 */
bool matchesPreset(const Preset& preset, const Config& config) {
    const double scale = distanceScale(config);
    return std::fabs(config.posX - preset.x * scale) < 0.004 && std::fabs(config.posY - preset.y * scale) < 0.004;
}

/**
 * Are the wrist's position and facing still the default (WristPose)?
 * @param pose the wrist position and facing
 * @return true if they are about the same (less than 0.5mm and 0.05° apart)
 */
bool matchesWristPreset(const WristPose& pose) {
    const WristPose standard;
    return std::fabs(pose.x - standard.x) < 0.0005 && std::fabs(pose.y - standard.y) < 0.0005 &&
           std::fabs(pose.z - standard.z) < 0.0005 && std::fabs(pose.pitch - standard.pitch) < 0.05 &&
           std::fabs(pose.yaw - standard.yaw) < 0.05 && std::fabs(pose.roll - standard.roll) < 0.05;
}

/**
 * Writes cm with a sign (such as −15).
 * @param meters the value (m)
 * @return the text
 */
std::string signedCm(double meters) {
    char text[32];
    const long cm = std::lround(meters * 100.0);
    std::snprintf(text, sizeof(text), "%s%ld", cm < 0 ? "−" : "", std::labs(cm));
    return text;
}

/**
 * Moves an angle to the step's next mark (from 16.7°, in steps of 1° up gives 17° and down gives 16°,
 * in steps of 5° up gives 20° and down gives 15°). Never leaves the range.
 * @param degrees the angle now (degrees)
 * @param direction +1 up, -1 down
 * @param limit the range (±limit)
 * @param step the step (degrees)
 * @return the new angle (degrees)
 */
double stepAngle(double degrees, int direction, double limit, double step) {
    const double steps = degrees / step;
    const double next = direction > 0 ? std::floor(steps + 1e-6) + 1 : std::ceil(steps - 1e-6) - 1;
    return std::clamp(next * step, -limit, limit);
}

/**
 * Moves a wrist's pitch to the step's next mark. It runs from -180 to 0 around -90 (lying flat),
 * so it is turned into the angle from that middle (±90, as the head's pitch) and moved with stepAngle.
 * @param degrees the pitch now (degrees)
 * @param direction +1 up (the front faces up), -1 down
 * @param step the step (degrees)
 * @return the new pitch (degrees)
 */
double stepWristPitch(double degrees, int direction, double step) {
    return stepAngle(degrees + 90.0, direction, 90.0, step) - 90.0;
}

/**
 * Writes degrees with a sign (such as −17°).
 * @param degrees the value (degrees)
 * @return the text
 */
std::string signedDegrees(double degrees) {
    char text[32];
    const long whole = std::lround(degrees);
    std::snprintf(text, sizeof(text), "%s%ld°", whole < 0 ? "−" : "", std::labs(whole));
    return text;
}

/**
 * Draws the rotate icon with lines (an arc open at the top + an arrowhead): ⟲ counterclockwise on screen, ⟳ clockwise.
 * @param cr cairo
 * @param cx center x
 * @param cy center y
 * @param r the radius
 * @param counterclockwise true for counterclockwise (⟲)
 * @param c the color
 */
void drawRotateArrow(cairo_t* cr, double cx, double cy, double r, bool counterclockwise, Color c) {
    const double deg = M_PI / 180.0;
    // On screen y points down, so growing angles (cairo_arc) run clockwise.
    // ⟲: from the upper left (240°) counterclockwise by the left, bottom and right to the upper right (300° = -60°). ⟳ is its mirror image
    const double start = counterclockwise ? 240 * deg : 300 * deg;
    const double end = counterclockwise ? -60 * deg : 600 * deg;
    cairo_save(cr);
    cairo_set_source_rgb(cr, c.r, c.g, c.b);
    cairo_set_line_width(cr, r * 0.3);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_new_path(cr);
    if (counterclockwise) {
        cairo_arc_negative(cr, cx, cy, r, start, end);
    } else {
        cairo_arc(cr, cx, cy, r, start, end);
    }
    cairo_stroke(cr);
    // Arrowhead: at the end point, pointing the way it goes (the circle's tangent)
    const double px = cx + r * std::cos(end);
    const double py = cy + r * std::sin(end);
    const double dx = counterclockwise ? std::sin(end) : -std::sin(end);
    const double dy = counterclockwise ? -std::cos(end) : std::cos(end);
    const double head = r * 0.9;
    cairo_move_to(cr, px + dx * head, py + dy * head);
    cairo_line_to(cr, px - dx * head * 0.35 - dy * head * 0.75, py - dy * head * 0.35 + dx * head * 0.75);
    cairo_line_to(cr, px - dx * head * 0.35 + dy * head * 0.75, py - dy * head * 0.35 - dx * head * 0.75);
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_restore(cr);
}

/**
 * Is there no rotation (0, 0, 0)?
 * @param config the settings
 * @return true if all three are 0
 */
bool isFacingForward(const Config& config) {
    return config.yawDeg == 0.0 && config.pitchDeg == 0.0 && config.rollDeg == 0.0;
}

/**
 * Are the settings that the panel can change (display settings) the same?
 * @param a settings
 * @param b settings
 * @return true if it is
 */
bool sameDisplaySettings(const Config& a, const Config& b) {
    return a.visible == b.visible && a.floorRing == b.floorRing && a.controllerNimh == b.controllerNimh && a.popoutsStay == b.popoutsStay && a.toolsStay == b.toolsStay && a.attachment == b.attachment && !(a.detachedPose != b.detachedPose) && a.posX == b.posX &&
           a.posY == b.posY && a.posZ == b.posZ && a.yawDeg == b.yawDeg && a.pitchDeg == b.pitchDeg &&
           a.rollDeg == b.rollDeg && !(a.leftWrist != b.leftWrist) && !(a.rightWrist != b.rightWrist) &&
           a.wristFade == b.wristFade && a.wristFadeStartDeg == b.wristFadeStartDeg && a.wristFadeEndDeg == b.wristFadeEndDeg && a.clockFormat == b.clockFormat &&
           a.widthM == b.widthM && a.alpha == b.alpha && a.alertHeadsetBattery == b.alertHeadsetBattery &&
           a.alertControllerBattery == b.alertControllerBattery &&
           a.alertHeadsetBatteryLowOnly == b.alertHeadsetBatteryLowOnly &&
           a.alertControllerBatteryLowOnly == b.alertControllerBatteryLowOnly && a.alertCharger == b.alertCharger &&
           a.alertThermal == b.alertThermal && a.alertWeakCharger == b.alertWeakCharger &&
           a.alertUnstableCharger == b.alertUnstableCharger &&
           a.alertCountdown == b.alertCountdown && a.alertCountdownVolume == b.alertCountdownVolume &&
           a.pcHelperWarning == b.pcHelperWarning &&
           a.alertHeadsetBatteryVolume == b.alertHeadsetBatteryVolume &&
           a.alertControllerBatteryVolume == b.alertControllerBatteryVolume &&
           a.alertChargerVolume == b.alertChargerVolume &&
           a.alertThermalVolume == b.alertThermalVolume &&
           a.alertWeakChargerVolume == b.alertWeakChargerVolume &&
           a.alertUnstableChargerVolume == b.alertUnstableChargerVolume;
}

/** Splits text into lines no wider than maxW (greedy, at spaces). */
std::vector<std::string> wrapText(const Pen& pen, const std::string& text, double size, double maxW, bool bold) {
    std::vector<std::string> lines;
    std::string line;
    size_t pos = 0;
    while (pos < text.size()) {
        size_t space = text.find(' ', pos);
        if (space == std::string::npos) space = text.size();
        const std::string word = text.substr(pos, space - pos);
        const std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && pen.measure(candidate, size, bold) > maxW) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        pos = space + 1;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

/** Shortens a line until it and a trailing "…" fit in maxW (whole UTF-8 characters, trailing spaces dropped). */
std::string withEllipsis(const Pen& pen, std::string line, double size, double maxW, bool bold) {
    while (!line.empty() && pen.measure(line + "…", size, bold) > maxW) {
        while (!line.empty() && (static_cast<unsigned char>(line.back()) & 0xC0) == 0x80) line.pop_back();
        if (!line.empty()) line.pop_back();
        while (!line.empty() && line.back() == ' ') line.pop_back();
    }
    return line + "…";
}

}  // namespace

bool applySettingsAction(SettingsAction action, Config& config, double angleStepDeg) {
    const Config before = config;
    if (action >= SettingsAction::AlertLevel0 && action <= SettingsAction::AlertLevelLast) {
        // The greyed slider of a switched-off alert does nothing
        const int index = static_cast<int>(action) - static_cast<int>(SettingsAction::AlertLevel0);
        const bool on[] = {config.alertHeadsetBattery, config.alertControllerBattery, config.alertCharger, config.alertThermal, config.alertWeakCharger, config.alertUnstableCharger, config.alertCountdown};
        int* const volume[] = {&config.alertHeadsetBatteryVolume, &config.alertControllerBatteryVolume, &config.alertChargerVolume, &config.alertThermalVolume, &config.alertWeakChargerVolume, &config.alertUnstableChargerVolume, &config.alertCountdownVolume};
        if (on[index / 5]) *volume[index / 5] = (index % 5 + 1) * 20;
        return !sameDisplaySettings(before, config);
    }
    if (action >= SettingsAction::BallDistance0 && action <= SettingsAction::BallDistanceLast) {
        const int notch = static_cast<int>(action) - static_cast<int>(SettingsAction::BallDistance0);
        config.touchBallMm = kBallMinMm + notch * kBallStepMm;
        return config.touchBallMm != before.touchBallMm;
    }
    if (action >= SettingsAction::FadeStart0 && action <= SettingsAction::FadeEndLast) {
        if (!config.wristFade) return false;  // dimmed
        // A knob stops one gap short of the other
        if (action <= SettingsAction::FadeStartLast) {
            const int notch = static_cast<int>(action) - static_cast<int>(SettingsAction::FadeStart0);
            config.wristFadeStartDeg = std::clamp(notch * kFadeAngleStepDeg, 0.0, config.wristFadeEndDeg - kFadeGapDeg);
        } else {
            const int notch = static_cast<int>(action) - static_cast<int>(SettingsAction::FadeEnd0);
            config.wristFadeEndDeg = std::clamp(notch * kFadeAngleStepDeg, config.wristFadeStartDeg + kFadeGapDeg, 90.0);
        }
        return !sameDisplaySettings(before, config);
    }
    // The position and facing buttons change the current attachment's values (the head's posX and so on, a wrist's own WristPose)
    const bool wrist = config.attachment == Attachment::LeftWrist || config.attachment == Attachment::RightWrist;
    WristPose& pose = selectedWrist(config);
    // Pinned in the room: move / turn buttons act on the room pose, along the panel's own axes
    if (config.attachment == Attachment::Detached) {
        DetachedPose& room = config.detachedPose;
        bool moves = true;  // a move / turn button never falls through to the head's pose below
        switch (action) {
            case SettingsAction::MoveLeft: room = nudgeDetached(room, 0, -kDetachedNudgeM); break;
            case SettingsAction::MoveRight: room = nudgeDetached(room, 0, kDetachedNudgeM); break;
            case SettingsAction::MoveUp: room = nudgeDetached(room, 1, kDetachedNudgeM); break;
            case SettingsAction::MoveDown: room = nudgeDetached(room, 1, -kDetachedNudgeM); break;
            case SettingsAction::MoveNear: room = nudgeDetached(room, 2, kDetachedDepthStepM); break;
            case SettingsAction::MoveFar: room = nudgeDetached(room, 2, -kDetachedDepthStepM); break;
            case SettingsAction::PitchUp: room = rotateDetached(room, 0, angleStepDeg); break;
            case SettingsAction::PitchDown: room = rotateDetached(room, 0, -angleStepDeg); break;
            case SettingsAction::YawLeft: room = rotateDetached(room, 1, -angleStepDeg); break;
            case SettingsAction::YawRight: room = rotateDetached(room, 1, angleStepDeg); break;
            case SettingsAction::RollLeft: room = rotateDetached(room, 2, angleStepDeg); break;
            case SettingsAction::RollRight: room = rotateDetached(room, 2, -angleStepDeg); break;
            case SettingsAction::FaceMe:  // the caller turns it with the headset pose
            case SettingsAction::FaceForward:
            case SettingsAction::PresetLeftBottom:
            case SettingsAction::PresetCenterBottom:
            case SettingsAction::PresetRightBottom:
            case SettingsAction::PresetLeftTop:
            case SettingsAction::PresetRightTop:
            case SettingsAction::PresetWrist: break;
            default: moves = false; break;
        }
        if (moves) {
            if (!before.detachedPose.valid) config.detachedPose = before.detachedPose;  // nothing to move yet
            return config.detachedPose != before.detachedPose;
        }
    }
    switch (action) {
        case SettingsAction::AlertLevel0:  // sliders: handled above
        case SettingsAction::AlertLevelLast:
        case SettingsAction::BallDistance0:
        case SettingsAction::BallDistanceLast:
        case SettingsAction::FadeStart0:
        case SettingsAction::FadeStartLast:
        case SettingsAction::FadeEnd0:
        case SettingsAction::FadeEndLast: break;
        case SettingsAction::ShowOn: config.visible = true; break;
        case SettingsAction::ShowOff: config.visible = false; break;
        case SettingsAction::AttachHead: config.attachment = Attachment::Head; break;
        case SettingsAction::AttachLeft: config.attachment = Attachment::LeftWrist; break;
        case SettingsAction::AttachRight: config.attachment = Attachment::RightWrist; break;
        case SettingsAction::AttachDetached: config.attachment = Attachment::Detached; break;
        case SettingsAction::BringInFront: break;  // the caller places it
        case SettingsAction::PresetLeftBottom:
        case SettingsAction::PresetCenterBottom:
        case SettingsAction::PresetRightBottom:
        case SettingsAction::PresetLeftTop:
        case SettingsAction::PresetRightTop:
            for (const auto& preset : kPresets) {
                if (preset.action != action) continue;
                // Scaled to the distance now, so it stays in the same direction as seen
                const double scale = distanceScale(config);
                config.posX = roundMm(preset.x * scale);
                config.posY = roundMm(preset.y * scale);
                // In a corner it would be seen at an angle, so the front is turned to the head where it is placed
                faceHead(config);
            }
            break;
        case SettingsAction::PresetWrist:
            if (wrist) pose = WristPose();
            break;
        // Nudging. On a wrist, 1cm along the panel's own axes (right, up and out of the panel as it faces now). Along the controller's
        // axes it was hard to tell where it would go, depending on how it was turned on the hand (tried on the headset)
        case SettingsAction::MoveLeft:
            if (wrist) nudgeWristAlongPanel(pose, 0, -1); else config.posX = roundMm(config.posX - kNudgeM);
            break;
        case SettingsAction::MoveRight:
            if (wrist) nudgeWristAlongPanel(pose, 0, +1); else config.posX = roundMm(config.posX + kNudgeM);
            break;
        case SettingsAction::MoveUp:
            if (wrist) nudgeWristAlongPanel(pose, 1, +1); else config.posY = roundMm(config.posY + kNudgeM);
            break;
        case SettingsAction::MoveDown:
            if (wrist) nudgeWristAlongPanel(pose, 1, -1); else config.posY = roundMm(config.posY - kNudgeM);
            break;
        case SettingsAction::MoveNear:
        case SettingsAction::MoveFar: {
            const bool nearer = action == SettingsAction::MoveNear;
            if (wrist) {
                // wrist: Closer goes out of the panel (toward the viewer), Farther the other way
                nudgeWristAlongPanel(pose, 2, nearer ? +1 : -1);
                break;
            }
            // head: only the distance changes, the direction seen (x/z and y/z) stays
            const double oldZ = config.posZ;
            const double step = nearer ? kDepthStepM : -kDepthStepM;
            const double newZ = std::clamp(roundMm(oldZ + step), -3.0, -0.2);
            if (oldZ < 0) {
                config.posX = roundMm(config.posX * newZ / oldZ);
                config.posY = roundMm(config.posY * newZ / oldZ);
            }
            config.posZ = newZ;
            break;
        }
        // Facing (the position stays). Head and wrists work the same (positive: right, up, counterclockwise seen from the front)
        case SettingsAction::YawLeft:
            if (wrist) pose.yaw = stepAngle(pose.yaw, -1, 180.0, angleStepDeg);
            else config.yawDeg = stepAngle(config.yawDeg, -1, 180.0, angleStepDeg);
            break;
        case SettingsAction::YawRight:
            if (wrist) pose.yaw = stepAngle(pose.yaw, +1, 180.0, angleStepDeg);
            else config.yawDeg = stepAngle(config.yawDeg, +1, 180.0, angleStepDeg);
            break;
        case SettingsAction::PitchUp:
            if (wrist) pose.pitch = stepWristPitch(pose.pitch, +1, angleStepDeg);
            else config.pitchDeg = stepAngle(config.pitchDeg, +1, 90.0, angleStepDeg);
            break;
        case SettingsAction::PitchDown:
            if (wrist) pose.pitch = stepWristPitch(pose.pitch, -1, angleStepDeg);
            else config.pitchDeg = stepAngle(config.pitchDeg, -1, 90.0, angleStepDeg);
            break;
        // positive roll is counterclockwise seen from the front (⟲)
        case SettingsAction::RollLeft:
            if (wrist) pose.roll = stepAngle(pose.roll, +1, 180.0, angleStepDeg);
            else config.rollDeg = stepAngle(config.rollDeg, +1, 180.0, angleStepDeg);
            break;
        case SettingsAction::RollRight:
            if (wrist) pose.roll = stepAngle(pose.roll, -1, 180.0, angleStepDeg);
            else config.rollDeg = stepAngle(config.rollDeg, -1, 180.0, angleStepDeg);
            break;
        case SettingsAction::FaceMe: faceHead(config); break;
        case SettingsAction::FaceForward:
            config.yawDeg = 0.0;
            config.pitchDeg = 0.0;
            config.rollDeg = 0.0;
            break;
        case SettingsAction::FadeOn: config.wristFade = true; break;
        case SettingsAction::FadeOff: config.wristFade = false; break;
        case SettingsAction::SizeDown: config.widthM = std::clamp(roundMm(config.widthM - 0.02), 0.06, 1.0); break;
        case SettingsAction::SizeUp: config.widthM = std::clamp(roundMm(config.widthM + 0.02), 0.06, 1.0); break;
        case SettingsAction::AlphaDown:
            config.alpha = std::clamp(std::round((config.alpha - 0.1) * 20.0) / 20.0, 0.2, 1.0);
            break;
        case SettingsAction::AlphaUp:
            config.alpha = std::clamp(std::round((config.alpha + 0.1) * 20.0) / 20.0, 0.2, 1.0);
            break;
        case SettingsAction::ClockOff: config.clockFormat = 0; break;
        case SettingsAction::Clock12: config.clockFormat = 12; break;
        case SettingsAction::Clock24: config.clockFormat = 24; break;
        case SettingsAction::Reset: resetDisplaySettings(config); break;
        case SettingsAction::BatteryNimh: config.controllerNimh = true; break;
        case SettingsAction::BatteryAlkaline: config.controllerNimh = false; break;
        case SettingsAction::PopoutsHover: config.popoutsStay = false; break;
        case SettingsAction::PopoutsStay: config.popoutsStay = true; break;
        case SettingsAction::ToolsClose: config.toolsStay = false; break;
        case SettingsAction::ToolsStay: config.toolsStay = true; break;
        case SettingsAction::ColorCpu:  // the color box is the panel's own state, its colors come through takeColor()
        case SettingsAction::ColorGpu:
        case SettingsAction::ColorFrame:
        case SettingsAction::ColorBall:
        case SettingsAction::ColorField:
        case SettingsAction::ColorReset:
        case SettingsAction::ColorDone: break;
        case SettingsAction::PageOptions: break;  // the page is the panel's own state
        case SettingsAction::RingOn: config.floorRing = true; break;
        case SettingsAction::RingOff: config.floorRing = false; break;
        case SettingsAction::AlertHeadsetOn:
        case SettingsAction::AlertHeadsetLow:
        case SettingsAction::AlertHeadsetOff:
            config.alertHeadsetBattery = action != SettingsAction::AlertHeadsetOff;
            config.alertHeadsetBatteryLowOnly = action == SettingsAction::AlertHeadsetLow;
            break;
        case SettingsAction::AlertControllersOn:
        case SettingsAction::AlertControllersLow:
        case SettingsAction::AlertControllersOff:
            config.alertControllerBattery = action != SettingsAction::AlertControllersOff;
            config.alertControllerBatteryLowOnly = action == SettingsAction::AlertControllersLow;
            break;
        case SettingsAction::AlertChargerOn: config.alertCharger = true; break;
        case SettingsAction::AlertChargerOff: config.alertCharger = false; break;
        case SettingsAction::AlertThermalOn: config.alertThermal = true; break;
        case SettingsAction::AlertThermalOff: config.alertThermal = false; break;
        case SettingsAction::AlertWeakOn: config.alertWeakCharger = true; break;
        case SettingsAction::AlertWeakOff: config.alertWeakCharger = false; break;
        case SettingsAction::AlertUnstableOn: config.alertUnstableCharger = true; break;
        case SettingsAction::AlertUnstableOff: config.alertUnstableCharger = false; break;
        case SettingsAction::AlertCountdownOn: config.alertCountdown = true; break;
        case SettingsAction::AlertCountdownOff: config.alertCountdown = false; break;
        case SettingsAction::AlertPcHelperOn: config.pcHelperWarning = true; break;
        case SettingsAction::AlertPcHelperOff: config.pcHelperWarning = false; break;
        case SettingsAction::PageAlerts:  // the page is the panel's own state; tests are played by the caller
        case SettingsAction::AlertTestHeadset:
        case SettingsAction::AlertTestControllers:
        case SettingsAction::AlertTestCharger:
        case SettingsAction::AlertTestThermal:
        case SettingsAction::AlertTestWeak:
        case SettingsAction::AlertTestUnstable:
        case SettingsAction::AlertTestCountdown: break;
        case SettingsAction::AutostartOn:   // autostart is systemd's, not in the settings file, so the caller handles it
        case SettingsAction::AutostartOff:
        case SettingsAction::Quit:  // the caller handles quitting
        case SettingsAction::UpdateCheckNow:    // updating never changes the settings file. The caller handles it
        case SettingsAction::UpdateInstall:
        case SettingsAction::UpdateConfirmYes:
        case SettingsAction::UpdateConfirmNo:
        case SettingsAction::UpdateRetry:
        case SettingsAction::UpdateDismiss:
        case SettingsAction::AngleStep1:  // the step is remembered only in the settings panel (the settings file stays)
        case SettingsAction::AngleStep5:
        case SettingsAction::PageLayout:  // the page is the panel's own state
        case SettingsAction::PagePlacement:
        case SettingsAction::PageProfiles:  // profiles change the layout through the caller (LayoutAuthority)
        case SettingsAction::ProfileRow0:
        case SettingsAction::ProfileRow1:
        case SettingsAction::ProfileRow2:
        case SettingsAction::ProfileRow3:
        case SettingsAction::ProfileRow4:
        case SettingsAction::ProfileRow5:
        case SettingsAction::ProfileRow6:
        case SettingsAction::ProfileRow7:
        case SettingsAction::ProfileNew:
        case SettingsAction::ProfileUse:
        case SettingsAction::ProfileSave:
        case SettingsAction::ProfileRename:
        case SettingsAction::ProfileDelete:
        case SettingsAction::ProfileReset:
        case SettingsAction::None: break;
    }
    return !sameDisplaySettings(config, before);
}

SettingsPanel::SettingsPanel(const FontSet& fonts)
    : fonts_(fonts),
      editor_({kPad, kCardY, kEditorCardW, kCardH}, {kPaletteCardX, kCardY, kWidth - kPad - kPaletteCardX, kCardH}) {
    surface_ = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kWidth, kHeight);
    cr_ = cairo_create(surface_);
    cairo_font_options_t* options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
    cairo_set_font_options(cr_, options);
    cairo_font_options_destroy(options);
    layoutButtons();
}

SettingsPanel::~SettingsPanel() {
    cairo_destroy(cr_);
    cairo_surface_destroy(surface_);
    if (colorField_ != nullptr) cairo_surface_destroy(colorField_);
}

void SettingsPanel::layoutButtons() {
    buttons_.clear();
    /**
     * Adds one button.
     */
    const auto add = [this](SettingsAction action, double x, double y, double w, double h) {
        buttons_.push_back({action, x, y, w, h});
    };
    /**
     * Adds each part of a switch as a button (the pill's full height, its width split evenly).
     */
    const auto segmented = [&add](double x, double y, double w, std::initializer_list<SettingsAction> actions) {
        const double part = w / static_cast<double>(actions.size());
        double left = x;
        for (const SettingsAction action : actions) {
            add(action, left, y, part, kButtonH);
            left += part;
        }
    };

    // The Layout page's cards are the editor's; only the header and the footer have buttons here
    if (mode_ == ButtonMode::Layout) return;
    if (mode_ == ButtonMode::Profiles) return;  // its rows and buttons are placed as they're drawn
    if (mode_ == ButtonMode::Alerts) return;    // so are the Alerts page's
    if (mode_ == ButtonMode::Options) return;   // and the Options page's
    const bool wristLayout = mode_ == ButtonMode::Wrist;
    const bool roomLayout = mode_ == ButtonMode::Room;

    // The left card, "Panel": show, size, opacity, clock, reset
    segmented(kRowControlX, rowY(0), kSegmentW, {SettingsAction::ShowOn, SettingsAction::ShowOff});
    add(SettingsAction::SizeDown, kRowControlX, rowY(1), kStepButtonW, kButtonH);
    add(SettingsAction::SizeUp, kRowControlX + kStepButtonW + kValueW, rowY(1), kStepButtonW, kButtonH);
    add(SettingsAction::AlphaDown, kRowControlX, rowY(2), kStepButtonW, kButtonH);
    add(SettingsAction::AlphaUp, kRowControlX + kStepButtonW + kValueW, rowY(2), kStepButtonW, kButtonH);
    segmented(kRowControlX, rowY(3), kControlW,
              {SettingsAction::ClockOff, SettingsAction::Clock12, SettingsAction::Clock24});
    add(SettingsAction::Reset, kRowControlX, rowY(4), kControlW, kButtonH);

    // The middle card, "Position": the attachment comes first
    segmented(kPosInnerX + kAttachLabelW, rowY(0), kPosInnerW - kAttachLabelW,
              {SettingsAction::AttachHead, SettingsAction::AttachLeft, SettingsAction::AttachRight,
               SettingsAction::AttachDetached});
    const double col[3] = {kPosInnerX, kPosInnerX + kPresetW + kGap, kPosInnerX + 2 * (kPresetW + kGap)};
    if (roomLayout) {
        add(SettingsAction::BringInFront, kPosInnerX, rowY(1), kPosInnerW, kButtonH);
    } else if (wristLayout) {
        // wrist: the only position button is "Default wrist position" (a full row)
        add(SettingsAction::PresetWrist, kPosInnerX, rowY(1), kPosInnerW, kButtonH);
    } else {
        // head: 3x2, laid out as they are seen (the top row's middle is empty)
        add(SettingsAction::PresetLeftTop, col[0], rowY(1), kPresetW, kButtonH);
        add(SettingsAction::PresetRightTop, col[2], rowY(1), kPresetW, kButtonH);
        add(SettingsAction::PresetLeftBottom, col[0], rowY(2), kPresetW, kButtonH);
        add(SettingsAction::PresetCenterBottom, col[1], rowY(2), kPresetW, kButtonH);
        add(SettingsAction::PresetRightBottom, col[2], rowY(2), kPresetW, kButtonH);
    }
    // Nudge: a cross for up, down, left and right, with Closer / Farther to its right (in the same place for head and wrists)
    const double arrowCol[3] = {kPosInnerX, kPosInnerX + kArrowW + kGap, kPosInnerX + 2 * (kArrowW + kGap)};
    add(SettingsAction::MoveUp, arrowCol[1], rowY(3), kArrowW, kButtonH);
    add(SettingsAction::MoveLeft, arrowCol[0], rowY(4), kArrowW, kButtonH);
    add(SettingsAction::MoveDown, arrowCol[1], rowY(4), kArrowW, kButtonH);
    add(SettingsAction::MoveRight, arrowCol[2], rowY(4), kArrowW, kButtonH);
    add(SettingsAction::MoveNear, kDepthX, rowY(3), kDepthW, kButtonH);
    add(SettingsAction::MoveFar, kDepthX, rowY(4), kDepthW, kButtonH);

    // The right card, "Facing": the same cross as for nudging (⟲ ↑ ⟳ on top, ← ↓ → below) and the 1° / 5° step
    const double facingCol[3] = {kFacingInnerX, kFacingInnerX + kFacingArrowW + kGap,
                                 kFacingInnerX + 2 * (kFacingArrowW + kGap)};
    add(SettingsAction::RollLeft, facingCol[0], rowY(0), kFacingArrowW, kButtonH);
    add(SettingsAction::PitchUp, facingCol[1], rowY(0), kFacingArrowW, kButtonH);
    add(SettingsAction::RollRight, facingCol[2], rowY(0), kFacingArrowW, kButtonH);
    add(SettingsAction::YawLeft, facingCol[0], rowY(1), kFacingArrowW, kButtonH);
    add(SettingsAction::PitchDown, facingCol[1], rowY(1), kFacingArrowW, kButtonH);
    add(SettingsAction::YawRight, facingCol[2], rowY(1), kFacingArrowW, kButtonH);
    segmented(kFacingInnerX, rowY(2), kFacingInnerW, {SettingsAction::AngleStep1, SettingsAction::AngleStep5});
    if (roomLayout) {
        add(SettingsAction::FaceMe, kFacingInnerX, rowY(3), kFacingInnerW, kButtonH);
    } else if (wristLayout) {
        // wrist: fade on tilt (on / off) and the fade slider (start and end)
        const double right = kFacingInnerX + kFacingInnerW;
        segmented(right - kSegmentW, rowY(3), kSegmentW, {SettingsAction::FadeOn, SettingsAction::FadeOff});
        for (int k = 0; k <= kFadeNotches; ++k) {
            add(static_cast<SettingsAction>(static_cast<int>(SettingsAction::FadeStart0) + k),
                kFadeTrackX + (k - 0.5) * kFadeNotchW, rowY(4), kFadeNotchW, kButtonH);
        }
    } else {
        // head: face me / face forward
        const double faceW = (kFacingInnerW - kGap) / 2;
        add(SettingsAction::FaceMe, kFacingInnerX, rowY(3), faceW, kButtonH);
        add(SettingsAction::FaceForward, kFacingInnerX + faceW + kGap, rowY(3), faceW, kButtonH);
    }
    // The bottom row (quit) and the update bar are placed again in every render(), since their widths depend on text and state
}

namespace {
bool isAlertLevel(SettingsAction a) { return a >= SettingsAction::AlertLevel0 && a <= SettingsAction::AlertLevelLast; }
bool isBallDistance(SettingsAction a) { return a >= SettingsAction::BallDistance0 && a <= SettingsAction::BallDistanceLast; }
bool isFadeStart(SettingsAction a) { return a >= SettingsAction::FadeStart0 && a <= SettingsAction::FadeStartLast; }
bool isFadeEnd(SettingsAction a) { return a >= SettingsAction::FadeEnd0 && a <= SettingsAction::FadeEndLast; }
SettingsAction fadeNotch(SettingsAction first, int notch) { return static_cast<SettingsAction>(static_cast<int>(first) + notch); }
int alertLevelIndex(SettingsAction a) { return static_cast<int>(a) - static_cast<int>(SettingsAction::AlertLevel0); }
}  // namespace

std::string SettingsPanel::labelOf(SettingsAction action, const UiText& text) const {
    if (isAlertLevel(action) || isBallDistance(action) || isFadeStart(action) || isFadeEnd(action)) return "";  // drawn as a slider
    switch (action) {
        case SettingsAction::AlertLevel0:
        case SettingsAction::AlertLevelLast:
        case SettingsAction::BallDistance0:
        case SettingsAction::BallDistanceLast:
        case SettingsAction::FadeStart0:
        case SettingsAction::FadeStartLast:
        case SettingsAction::FadeEnd0:
        case SettingsAction::FadeEndLast: return "";
        case SettingsAction::ShowOn: return text.on;
        case SettingsAction::ShowOff: return text.off;
        case SettingsAction::RingOn: return text.on;
        case SettingsAction::RingOff: return text.off;
        case SettingsAction::AlertHeadsetOn: return text.on;
        case SettingsAction::AlertHeadsetLow:
        case SettingsAction::AlertControllersLow: return text.low;
        case SettingsAction::AlertHeadsetOff: return text.off;
        case SettingsAction::AlertControllersOn: return text.on;
        case SettingsAction::AlertControllersOff: return text.off;
        case SettingsAction::AlertChargerOn: return text.on;
        case SettingsAction::AlertChargerOff: return text.off;
        case SettingsAction::AlertThermalOn: return text.on;
        case SettingsAction::AlertThermalOff: return text.off;
        case SettingsAction::AlertWeakOn: return text.on;
        case SettingsAction::AlertWeakOff: return text.off;
        case SettingsAction::AlertUnstableOn: return text.on;
        case SettingsAction::AlertUnstableOff: return text.off;
        case SettingsAction::AlertCountdownOn: return text.on;
        case SettingsAction::AlertCountdownOff: return text.off;
        case SettingsAction::AlertPcHelperOn: return text.on;
        case SettingsAction::AlertPcHelperOff: return text.off;
        case SettingsAction::AlertTestHeadset:
        case SettingsAction::AlertTestControllers:
        case SettingsAction::AlertTestCharger:
        case SettingsAction::AlertTestThermal:
        case SettingsAction::AlertTestWeak:
        case SettingsAction::AlertTestUnstable:
        case SettingsAction::AlertTestCountdown: return text.alertTest;
        case SettingsAction::PageAlerts: return text.pageAlerts;
        case SettingsAction::PageOptions: return text.pageOptions;
        case SettingsAction::BatteryNimh: return "NiMH";
        case SettingsAction::BatteryAlkaline: return text.batteryAlkaline;
        case SettingsAction::PopoutsHover: return text.popoutsHover;
        case SettingsAction::PopoutsStay: return text.popoutsStay;
        case SettingsAction::ToolsClose: return text.toolsClose;
        case SettingsAction::ToolsStay: return text.toolsStay;
        case SettingsAction::ColorCpu:  // the panel's three colors show without a word
        case SettingsAction::ColorGpu:
        case SettingsAction::ColorFrame:
        case SettingsAction::ColorField: return "";
        case SettingsAction::ColorBall: return "Ball";
        case SettingsAction::ColorReset: return text.colorReset;
        case SettingsAction::ColorDone: return text.colorDone;
        case SettingsAction::AttachHead: return text.attachHead;
        case SettingsAction::AttachLeft: return text.attachLeft;
        case SettingsAction::AttachRight: return text.attachRight;
        case SettingsAction::AttachDetached: return text.attachRoom;
        case SettingsAction::BringInFront: return text.bringInFront;
        case SettingsAction::PresetLeftBottom: return text.bottomLeft;
        case SettingsAction::PresetCenterBottom: return text.bottomCenter;
        case SettingsAction::PresetRightBottom: return text.bottomRight;
        case SettingsAction::PresetLeftTop: return text.topLeft;
        case SettingsAction::PresetRightTop: return text.topRight;
        case SettingsAction::PresetWrist: return text.wristPreset;
        case SettingsAction::MoveLeft: return text.moveLeft;
        case SettingsAction::MoveRight: return text.moveRight;
        case SettingsAction::MoveUp: return text.moveUp;
        case SettingsAction::MoveDown: return text.moveDown;
        case SettingsAction::MoveNear: return text.nearer;
        case SettingsAction::MoveFar: return text.farther;
        case SettingsAction::YawLeft: return text.yawLeft;
        case SettingsAction::YawRight: return text.yawRight;
        case SettingsAction::PitchUp: return text.pitchUp;
        case SettingsAction::PitchDown: return text.pitchDown;
        case SettingsAction::RollLeft: return text.rollLeft;
        case SettingsAction::RollRight: return text.rollRight;
        case SettingsAction::FaceMe: return text.faceMe;
        case SettingsAction::FaceForward: return text.faceForward;
        case SettingsAction::AngleStep1: return text.angleStep1;
        case SettingsAction::AngleStep5: return text.angleStep5;
        case SettingsAction::FadeOn: return text.on;
        case SettingsAction::FadeOff: return text.off;
        case SettingsAction::SizeDown:
        case SettingsAction::AlphaDown: return "−";
        case SettingsAction::SizeUp:
        case SettingsAction::AlphaUp: return "＋";
        case SettingsAction::ClockOff: return text.off;
        case SettingsAction::Clock12: return text.clock12;
        case SettingsAction::Clock24: return text.clock24;
        case SettingsAction::Reset: return text.reset;
        case SettingsAction::Quit: return quitArmed_ ? text.quitConfirm : text.quit;
        case SettingsAction::AutostartOn: return text.on;
        case SettingsAction::AutostartOff: return text.off;
        case SettingsAction::UpdateCheckNow: return text.updateCheckNow;
        case SettingsAction::UpdateInstall: return text.updateButton;
        case SettingsAction::UpdateConfirmYes: return text.updateConfirmYes;
        case SettingsAction::UpdateConfirmNo: return text.updateConfirmNo;
        case SettingsAction::UpdateRetry: return text.updateRetry;
        case SettingsAction::UpdateDismiss: return text.updateDismiss;
        case SettingsAction::PageLayout: return text.pageLayout;
        case SettingsAction::PagePlacement: return text.pagePlacement;
        case SettingsAction::PageProfiles: return text.pageProfiles;
        case SettingsAction::ProfileNew: return text.profileNew;
        case SettingsAction::ProfileSave: return text.profileSave;
        case SettingsAction::ProfileRename: return text.profileRename;
        case SettingsAction::ProfileUse:
        case SettingsAction::ProfileReset: {
            if (profileArmed_ != action) return action == SettingsAction::ProfileUse ? text.profileUse : text.profileReset;
            const std::string again = text.profileTapAgain;  // "Tap again: ..." -> "Tap again" on the button
            return again.substr(0, again.find(':'));
        }
        case SettingsAction::ProfileDelete:
            return profileArmed_ == action ? text.profileDeleteAgain : text.profileDelete;
        case SettingsAction::ProfileRow0:  // the rows draw their own names
        case SettingsAction::ProfileRow1:
        case SettingsAction::ProfileRow2:
        case SettingsAction::ProfileRow3:
        case SettingsAction::ProfileRow4:
        case SettingsAction::ProfileRow5:
        case SettingsAction::ProfileRow6:
        case SettingsAction::ProfileRow7: return "";
        case SettingsAction::None: break;
    }
    return "";
}

SettingsAction SettingsPanel::hitTest(double x, double y) const {
    for (const auto& b : buttons_) {
        // The color box covers the page: only its own buttons, and those only while it is open
        const bool inBox = b.action == SettingsAction::ColorField || b.action == SettingsAction::ColorReset ||
                           b.action == SettingsAction::ColorDone;
        if (inBox != (colorBox_ >= 0 && page_ == SettingsPage::Options)) continue;
        const bool isAutostart = b.action == SettingsAction::AutostartOn || b.action == SettingsAction::AutostartOff;
        if (isAutostart && !autostartInstalled_) continue;  // can't be pressed without the unit
        // A Profiles page button drawn disabled (nothing selected, all 8 used, no active profile)
        if (std::find(profileDisabled_.begin(), profileDisabled_.end(), b.action) != profileDisabled_.end()) continue;
        if (x >= b.x && x <= b.x + b.w && y >= b.y && y <= b.y + b.h) return b.action;
    }
    return SettingsAction::None;
}

bool SettingsPanel::pointerMove(double x, double y) {
    if (pressed_ == SettingsAction::ColorField) {  // dragging: the edge holds a pointer that slips out of the field
        pickColor(x, y);
        return true;
    }
    // The editor gets every move on its page (a drag may run over the header and the footer)
    const bool editor = page_ == SettingsPage::Layout && editor_.pointerMove(x, y);
    const SettingsAction now = editor_.busy() ? SettingsAction::None : hitTest(x, y);
    if (isAlertLevel(pressed_) && isAlertLevel(now) && now != pressed_ &&
        alertLevelIndex(now) / 5 == alertLevelIndex(pressed_) / 5) {
        pressed_ = drag_ = now;
    }
    if (isBallDistance(pressed_) && isBallDistance(now) && now != pressed_) pressed_ = drag_ = now;
    if ((isFadeStart(pressed_) || isFadeEnd(pressed_)) && isFadeStart(now)) {  // the knob taken stays the one that moves
        const int notch = static_cast<int>(now) - static_cast<int>(SettingsAction::FadeStart0);
        const SettingsAction to = fadeNotch(isFadeEnd(pressed_) ? SettingsAction::FadeEnd0 : SettingsAction::FadeStart0, notch);
        if (to != pressed_) pressed_ = drag_ = to;
    }
    if (now == hover_) return editor;
    hover_ = now;
    return true;
}

bool SettingsPanel::scroll(double dy) {
    return page_ == SettingsPage::Layout && editor_.scroll(dy);
}

SettingsAction SettingsPanel::pointerDown(double x, double y, double now) {
    hover_ = hitTest(x, y);
    // Any press but the armed profile button cancels the pending second tap (before the early returns below)
    if (hover_ != profileArmed_) profileArmed_ = SettingsAction::None;
    // Off the header / footer buttons, the Layout page's press goes to the editor
    if (hover_ == SettingsAction::None && page_ == SettingsPage::Layout) {
        quitArmed_ = false;
        updateConfirmArmed_ = false;
        editor_.pointerDown(x, y);
        return SettingsAction::None;
    }
    pressed_ = hover_;
    if (isFadeStart(pressed_)) {
        const int notch = static_cast<int>(pressed_) - static_cast<int>(SettingsAction::FadeStart0);
        if (2 * notch >= fadeStartNotch_ + fadeEndNotch_) pressed_ = fadeNotch(SettingsAction::FadeEnd0, notch);
    }
    if (pressed_ == SettingsAction::PageLayout || pressed_ == SettingsAction::PagePlacement ||
        pressed_ == SettingsAction::PageProfiles || pressed_ == SettingsAction::PageAlerts ||
        pressed_ == SettingsAction::PageOptions) {
        page_ = pressed_ == SettingsAction::PageLayout      ? SettingsPage::Layout
                : pressed_ == SettingsAction::PagePlacement ? SettingsPage::Placement
                : pressed_ == SettingsAction::PageAlerts    ? SettingsPage::Alerts
                : pressed_ == SettingsAction::PageOptions   ? SettingsPage::Options
                                                            : SettingsPage::Profiles;
        editor_.pointerLeave();
        quitArmed_ = false;
        updateConfirmArmed_ = false;
        profileArmed_ = SettingsAction::None;
        return SettingsAction::None;
    }
    if (pressed_ == SettingsAction::Quit) {
        // The first press only asks for confirmation, so a slip doesn't quit
        if (quitArmed_ && now <= quitArmedUntil_) return SettingsAction::Quit;
        quitArmed_ = true;
        quitArmedUntil_ = now + kQuitConfirmSec;
        return SettingsAction::None;
    }
    quitArmed_ = false;  // pressing another button cancels the confirmation
    if (pressed_ >= SettingsAction::ColorCpu && pressed_ <= SettingsAction::ColorDone) {
        updateConfirmArmed_ = false;
        if (pressed_ <= SettingsAction::ColorBall) {
            openColorBox(static_cast<int>(pressed_) - static_cast<int>(SettingsAction::ColorCpu));
        } else if (pressed_ == SettingsAction::ColorField) {
            pickColor(x, y);
        } else if (pressed_ == SettingsAction::ColorReset) {
            const unsigned defaults[] = {kDefaultCpu, kDefaultGpu, kDefaultFrame, kDefaultBall};
            pickedRgb_ = defaults[colorBox_];
            colorPicked_ = true;
            colorPlaced_ = false;
        } else {
            colorBox_ = -1;
        }
        return SettingsAction::None;
    }
    if (pressed_ == SettingsAction::UpdateInstall) {
        // The first press of Update only switches to the confirmation ("Update to %s?" + Update / Cancel)
        updateConfirmArmed_ = true;
        return SettingsAction::None;
    }
    if (pressed_ == SettingsAction::UpdateConfirmNo) {
        updateConfirmArmed_ = false;  // cancels the confirmation
        return SettingsAction::None;
    }
    // From here on the confirmation is over (both when Yes runs it and when another button cancels it)
    updateConfirmArmed_ = false;
    // Profiles page. A row selects; Delete always, and Use / Reset when the live layout would be lost, need a
    // second tap within kQuitConfirmSec. Any other press cancels a pending one
    if (pressed_ >= SettingsAction::ProfileRow0 && pressed_ <= SettingsAction::ProfileRow7) {
        const size_t row = static_cast<size_t>(pressed_) - static_cast<size_t>(SettingsAction::ProfileRow0);
        if (row < profileRowIds_.size()) selectedProfile_ = profileRowIds_[row];
        profileArmed_ = SettingsAction::None;
        return SettingsAction::None;
    }
    if (pressed_ == SettingsAction::ProfileUse || pressed_ == SettingsAction::ProfileReset ||
        pressed_ == SettingsAction::ProfileDelete) {
        const bool twoTaps = pressed_ == SettingsAction::ProfileDelete || lastProfiles_.unsaved;
        if (twoTaps && !(profileArmed_ == pressed_ && now <= profileArmedUntil_)) {
            profileArmed_ = pressed_;
            profileArmedUntil_ = now + kQuitConfirmSec;
            return SettingsAction::None;
        }
    }
    profileArmed_ = SettingsAction::None;
    if (pressed_ == SettingsAction::AngleStep1 || pressed_ == SettingsAction::AngleStep5) {
        // The step is remembered only in this panel (not saved to the settings file)
        angleStepDeg_ = pressed_ == SettingsAction::AngleStep5 ? 5.0 : 1.0;
        return SettingsAction::None;
    }
    return pressed_;
}

bool SettingsPanel::pointerUp(double x, double y) {
    const bool editor = editor_.pointerUp(x, y);  // A drop or a tap in the editor
    if (pressed_ == SettingsAction::None) return editor;
    pressed_ = SettingsAction::None;
    return true;
}

bool SettingsPanel::pointerLeave() {
    // The laser left the tab (or the dashboard closed) mid-drag: cancel it, commit nothing
    const bool changed = editor_.pointerLeave() || hover_ != SettingsAction::None || pressed_ != SettingsAction::None;
    hover_ = SettingsAction::None;
    pressed_ = SettingsAction::None;
    return changed;
}

bool SettingsPanel::tick(double now) {
    bool changed = false;
    if (quitArmed_ && now > quitArmedUntil_) {
        quitArmed_ = false;
        changed = true;
    }
    if (profileArmed_ != SettingsAction::None && now > profileArmedUntil_) {
        profileArmed_ = SettingsAction::None;
        changed = true;
    }
    return changed;
}

void SettingsPanel::armQuitForPreview() {
    quitArmed_ = true;
    quitArmedUntil_ = 1e300;
}

void SettingsPanel::armUpdateConfirmForPreview() {
    updateConfirmArmed_ = true;
}

const SettingsPanel::Button* SettingsPanel::findButton(SettingsAction action) const {
    for (const auto& b : buttons_) {
        if (b.action == action) return &b;
    }
    return nullptr;
}

void SettingsPanel::placeFooterButton(SettingsAction action, double x, double y, double w, double h) {
    for (auto& b : buttons_) {
        if (b.action == action) {
            b = {action, x, y, w, h};
            return;
        }
    }
    buttons_.push_back({action, x, y, w, h});
}

void SettingsPanel::drawSegmented(const Pen& pen, const UiText& text, std::initializer_list<SettingsAction> actions,
                                  int selected, bool usable) const {
    std::vector<const Button*> parts;
    for (const SettingsAction action : actions) {
        const Button* b = findButton(action);
        if (b == nullptr) return;
        parts.push_back(b);
    }
    if (parts.empty()) return;
    // Drawn by the shared pill (core/render/draw.h), the one the layout editors use too
    std::vector<PillPart> pill;
    for (const Button* b : parts) pill.push_back({labelOf(b->action, text), pressed_ == b->action, hover_ == b->action});
    const double x = parts.front()->x;
    drawSegmentedPill(pen, x, parts.front()->y, parts.back()->x + parts.back()->w - x, parts.front()->h, pill, selected,
                      usable);
}

void SettingsPanel::drawButton(const Pen& pen, const UiText& text, SettingsAction action, bool selected,
                               double size, int rotateIcon, bool check) const {
    const Button* b = findButton(action);
    if (b == nullptr) return;
    const bool pressed = pressed_ == action;
    const bool hovered = hover_ == action;
    const double r = 18;
    if (selected) {
        // the selected position: accent fill + check mark + bold
        pen.color(pressed ? kAccentPressed : kAccent);
        pen.roundedRect(b->x, b->y, b->w, b->h, r);
        cairo_fill(pen.cr);
    } else {
        pen.color(pressed || hovered ? kControlHover : kControl);
        pen.roundedRect(b->x, b->y, b->w, b->h, r);
        cairo_fill(pen.cr);
        // while pressed the outline takes the accent color, so the press is seen
        strokeRounded(pen, b->x, b->y, b->w, b->h, r, pressed ? kAccent : kBorder, 2);
    }
    const std::string label = labelOf(action, text);
    const double checkW = selected && check ? size * 0.9 : 0;
    const double iconW = rotateIcon != 0 ? size * 1.15 : 0;  // between the rotate icon and the text
    const double labelSize = fitSize(pen, label, size, size * 0.65, b->w - 20 - checkW - iconW, true);
    const double labelW = pen.measure(label, labelSize, true);
    const double tx = b->x + (b->w - labelW - checkW - iconW) / 2;
    const Color fg = selected ? kOnAccent : kText;
    if (selected && check) drawCheck(pen.cr, tx + checkW * 0.4, b->y + b->h / 2, size * 0.72, kOnAccent);
    const double labelX = tx + checkW + (rotateIcon < 0 ? iconW : 0);
    if (rotateIcon != 0) {
        const double iconCx = rotateIcon < 0 ? tx + checkW + size * 0.45 : labelX + labelW + size * 0.7;
        drawRotateArrow(pen.cr, iconCx, b->y + b->h / 2, size * 0.4, rotateIcon < 0, fg);
    }
    pen.text(labelX, centerBaseline(b->y, b->h, labelSize), label, labelSize, fg, true);
}

double SettingsPanel::drawHeader(const Pen& pen, const UiText& text, const Config& config) const {
    pen.text(kPad, centerBaseline(kHeaderY, kHeaderH, 34), text.settingsTitle, 34, kText, true);
    // The status pill at the top right: green fill + ● + text when shown, gray fill + ○ + text when hidden (never by color alone)
    const std::string label = config.visible ? text.panelShown : text.panelHidden;
    const double size = 20;
    const double h = 42;
    const double y = kHeaderY + (kHeaderH - h) / 2;
    const double w = pen.measure(label, size, true) + 58;
    const double x = kWidth - kPad - w;
    pen.color(config.visible ? kSuccessTint : kControl);
    pen.roundedRect(x, y, w, h, h / 2);
    cairo_fill(pen.cr);
    const Color c = config.visible ? kSuccess : kTextMuted;
    if (config.visible) {
        drawDisc(pen.cr, x + 24, y + h / 2, 6.5, c);
    } else {
        pen.color(c);
        cairo_set_line_width(pen.cr, 2.5);
        cairo_new_sub_path(pen.cr);
        cairo_arc(pen.cr, x + 24, y + h / 2, 5.5, 0, 2 * M_PI);
        cairo_stroke(pen.cr);
    }
    pen.text(x + 40, centerBaseline(y, h, size), label, size, c, true);
    return x;
}

void SettingsPanel::drawPanelCard(const Pen& pen, const UiText& text, const Config& config) const {
    drawCard(pen, kLeftCardX, kCardY, kLeftCardW, kCardH, 20, kCard, kCard, 0);
    pen.text(kLeftCardX + kCardPad, kCardY + 42, text.cardPanel, 24, kText, true);
    // row labels (left) and buttons (right)
    const char* labels[4] = {text.rowShow, text.rowSize, text.rowOpacity, text.rowClock};
    for (int i = 0; i < 4; ++i) {
        const double size = fitSize(pen, labels[i], 24, 16, kRowControlX - kLeftCardX - kCardPad - 12, false);
        pen.text(kLeftCardX + kCardPad, centerBaseline(rowY(i), kButtonH, size), labels[i], size, kTextMuted);
    }
    drawSegmented(pen, text, {SettingsAction::ShowOn, SettingsAction::ShowOff}, config.visible ? 0 : 1, true);

    // size and opacity: - value +
    char value[32];
    const double valueCx = kRowControlX + kStepButtonW + kValueW / 2;
    std::snprintf(value, sizeof(value), "%.0f cm", config.widthM * 100.0);
    textCentered(pen, valueCx, centerBaseline(rowY(1), kButtonH, 28), value, 28, kText, true);
    std::snprintf(value, sizeof(value), "%.0f%%", config.alpha * 100.0);
    textCentered(pen, valueCx, centerBaseline(rowY(2), kButtonH, 28), value, 28, kText, true);
    for (const SettingsAction action :
         {SettingsAction::SizeDown, SettingsAction::SizeUp, SettingsAction::AlphaDown, SettingsAction::AlphaUp}) {
        drawButton(pen, text, action, false, 30);
    }
    // clock: Off / 12h / 24h
    const int clock = config.clockFormat == 12 ? 1 : (config.clockFormat == 24 ? 2 : 0);
    drawSegmented(pen, text, {SettingsAction::ClockOff, SettingsAction::Clock12, SettingsAction::Clock24}, clock, true);
    drawButton(pen, text, SettingsAction::Reset, false, 24);
}

void SettingsPanel::drawPositionCard(const Pen& pen, const UiText& text, const Config& config) const {
    drawCard(pen, kPosCardX, kCardY, kPosCardW, kCardH, 20, kCard, kCard, 0);
    const double titleW = pen.text(kPosInnerX, kCardY + 42, text.rowPosition, 24, kText, true);
    // The position now (cm), right of the heading. For the head as seen from the HMD (forward is the distance). For a wrist only
    // the distance from the default (the buttons follow the panel's own axes, so controller coordinates wouldn't match them, and
    // panel coordinates would change just by turning it. The distance shows how far it was moved, however it is turned)
    std::string where;
    if (mode_ == ButtonMode::Room) {
        if (!config.detachedPose.valid) where = text.notPlaced;
    } else if (mode_ == ButtonMode::Wrist) {
        char distance[96];
        std::snprintf(distance, sizeof(distance), text.wristOffsetFormat,
                      std::round(wristDistanceFromStandard(selectedWrist(config)) * 100.0) + 0.0);
        where = std::string(text.positionNow) + "  " + distance;
    } else {
        where = std::string(text.positionNow) + "  " + text.posX + " " + signedCm(config.posX) + "  " + text.posY +
                " " + signedCm(config.posY) + "  " + text.posZ + " " + signedCm(-config.posZ) + " cm";
    }
    const double whereSize = fitSize(pen, where, 18, 13, kPosInnerW - titleW - 16, false);
    pen.text(kPosInnerX + kPosInnerW, kCardY + 40, where, whereSize, kTextMuted, false, true);

    // Attach to: label (left) and choices (right)
    const double attachSize = fitSize(pen, text.rowAttachment, 24, 16, kAttachLabelW - 12, false);
    pen.text(kPosInnerX, centerBaseline(rowY(0), kButtonH, attachSize), text.rowAttachment, attachSize, kTextMuted);
    const int attach = config.attachment == Attachment::LeftWrist ? 1 : (config.attachment == Attachment::RightWrist ? 2 : (config.attachment == Attachment::Detached ? 3 : 0));
    drawSegmented(pen, text, {SettingsAction::AttachHead, SettingsAction::AttachLeft, SettingsAction::AttachRight,
                              SettingsAction::AttachDetached},
                  attach, true);

    // position buttons (a check mark if it is there now)
    if (mode_ == ButtonMode::Room) {
        drawButton(pen, text, SettingsAction::BringInFront, false, 24);
        // The laser hint, on as many lines as it needs
        const std::vector<std::string> lines = wrapText(pen, text.detachedHint, 17, kPosInnerW, false);
        double y = centerBaseline(rowY(2), kButtonH, 17) - 12.0 * static_cast<double>(lines.size() - 1);
        for (const std::string& line : lines) {
            textCentered(pen, kPosInnerX + kPosInnerW / 2, y, line, 17, kTextMuted, false);
            y += 24;
        }
    } else if (mode_ == ButtonMode::Wrist) {
        drawButton(pen, text, SettingsAction::PresetWrist, matchesWristPreset(selectedWrist(config)), 24);
    } else {
        for (const auto& preset : kPresets) drawButton(pen, text, preset.action, matchesPreset(preset, config), 24);
    }
    // the Nudge label goes in the free spot at the cross's upper left
    const double nudgeSize = fitSize(pen, text.rowNudge, 20, 14, kArrowW, false);
    pen.text(kPosInnerX, centerBaseline(rowY(3), kButtonH, nudgeSize), text.rowNudge, nudgeSize, kTextMuted);
    for (const SettingsAction action : {SettingsAction::MoveUp, SettingsAction::MoveLeft, SettingsAction::MoveDown,
                                        SettingsAction::MoveRight, SettingsAction::MoveNear, SettingsAction::MoveFar}) {
        drawButton(pen, text, action, false, 24);
    }
}

void SettingsPanel::drawFacingCard(const Pen& pen, const UiText& text, const Config& config) const {
    drawCard(pen, kFacingCardX, kCardY, kFacingCardW, kCardH, 20, kCard, kCard, 0);
    const double titleW = pen.text(kFacingInnerX, kCardY + 42, text.cardFacing, 24, kText, true);
    // The facing now (degrees), right of the heading (narrow enough not to overlap it). On a wrist, that wrist's values
    double yaw = config.yawDeg;
    double pitch = config.pitchDeg;
    double roll = config.rollDeg;
    if (mode_ == ButtonMode::Wrist) {
        const WristPose& pose = selectedWrist(config);
        yaw = pose.yaw;
        pitch = pose.pitch;
        roll = pose.roll;
    }
    const std::string now = std::string(text.facingNow) + "  " + text.yawName + " " + signedDegrees(yaw) + "  " +
                            text.pitchName + " " + signedDegrees(pitch) + "  " + text.rollName + " " +
                            signedDegrees(roll);
    const double nowSize = fitSize(pen, now, 18, 12, kFacingInnerW - titleW - 16, false);
    if (mode_ != ButtonMode::Room) {
        pen.text(kFacingInnerX + kFacingInnerW, kCardY + 40, now, nowSize, kTextMuted, false, true);
    }

    for (const SettingsAction action :
         {SettingsAction::YawLeft, SettingsAction::YawRight, SettingsAction::PitchUp, SettingsAction::PitchDown}) {
        drawButton(pen, text, action, false, 24);
    }
    drawButton(pen, text, SettingsAction::RollLeft, false, 24, -1);
    drawButton(pen, text, SettingsAction::RollRight, false, 24, +1);
    drawSegmented(pen, text, {SettingsAction::AngleStep1, SettingsAction::AngleStep5}, angleStepDeg_ == 5.0 ? 1 : 0,
                  true);
    if (mode_ == ButtonMode::Room) {
        drawButton(pen, text, SettingsAction::FaceMe, false, 24);
    } else if (mode_ == ButtonMode::Wrist) {
        // Fade on tilt (on / off) and the fade slider (from where it begins to fade to where it is gone)
        const double size = fitSize(pen, text.rowWristFade, 24, 16, kFacingInnerW - kSegmentW - 12, false);
        pen.text(kFacingInnerX, centerBaseline(rowY(3), kButtonH, size), text.rowWristFade, size, kTextMuted);
        drawSegmented(pen, text, {SettingsAction::FadeOn, SettingsAction::FadeOff}, config.wristFade ? 0 : 1, true);
        drawFadeSlider(pen, text, config);
    } else {
        // a check mark if it faces that way now (as with the position presets)
        drawButton(pen, text, SettingsAction::FaceMe, isFacingHead(config), 24);
        drawButton(pen, text, SettingsAction::FaceForward, isFacingForward(config), 24);
    }
}

void SettingsPanel::drawFooter(const Pen& pen, const UiText& text, const Config&,
                               const AutostartStatus& autostart) {
    const double y = kFooterY;
    const bool installed = autostart.state != AutostartStatus::State::NotInstalled;

    // Quit (a subdued button with a red outline, red fill while confirming)
    const double quitX = kWidth - kPad - kQuitW;
    placeFooterButton(SettingsAction::Quit, quitX, y, kQuitW, kButtonH);
    const bool quitHover = hover_ == SettingsAction::Quit || pressed_ == SettingsAction::Quit;
    pen.color(quitArmed_ ? kDanger : (quitHover ? kControlHover : kQuitFill));
    pen.roundedRect(quitX, y, kQuitW, kButtonH, kButtonH / 2);
    cairo_fill(pen.cr);
    strokeRounded(pen, quitX, y, kQuitW, kButtonH, kButtonH / 2, kDanger, 2);
    const std::string quitLabel = labelOf(SettingsAction::Quit, text);
    const double quitSize = fitSize(pen, quitLabel, 24, 14, kQuitW - 28, true);
    textCentered(pen, quitX + kQuitW / 2, centerBaseline(y, kButtonH, quitSize), quitLabel, quitSize,
                 quitArmed_ ? kOnAccent : kText, true);

    // The bottom line (one line only): failure (red) > switching > no unit > the usual note
    const double lineY = centerBaseline(y, kButtonH, 17);
    const double maxW = quitX - kPad - 20;
    std::string note;
    Color noteColor = kTextMuted;
    bool bold = false;
    if (autostart.failed) {
        note = text.autostartFailed;
        noteColor = kDanger;
        bold = true;
    } else if (autostart.busy) {
        note = text.autostartBusy;
        noteColor = kText;
    } else if (!installed) {
        note = text.autostartNotInstalled;
    } else {
        note = text.footer;
    }
    pen.text(kPad, lineY, note, fitSize(pen, note, 17, 12, maxW, bold), noteColor, bold);
}

void SettingsPanel::drawUpdateBar(const Pen& pen, const UiText& text,
                                   const frame_updater::UpdateStatus& update, double left, double right) {
    using frame_updater::UpdateState;

    // Removes the last frame's buttons and places only what the state needs now (so that no other button
    // is left behind in the same place)
    for (const SettingsAction a :
         {SettingsAction::UpdateCheckNow, SettingsAction::UpdateInstall, SettingsAction::UpdateConfirmYes,
          SettingsAction::UpdateConfirmNo, SettingsAction::UpdateRetry, SettingsAction::UpdateDismiss}) {
        buttons_.erase(std::remove_if(buttons_.begin(), buttons_.end(), [a](const Button& b) { return b.action == a; }),
                      buttons_.end());
    }

    const bool confirming = updateConfirmArmed_ && update.state == UpdateState::Available;

    /** Puts the version into a printf format (one %s). */
    const auto format1 = [](const char* fmt, const std::string& value) {
        char buf[192];
        std::snprintf(buf, sizeof(buf), fmt, value.c_str());
        return std::string(buf);
    };

    std::string headline;
    std::string detail;     // a note that follows the heading (moves to the 2nd line if it doesn't fit)
    std::string detailSep;  // between heading and note when they share a line
    Color color = kTextMuted;
    bool bold = false;
    std::vector<SettingsAction> buttons;  // the buttons on the right (from the left)
    // The bar's outline (as in the Frame apps' shared design): pink for a new version and the confirmation, red for a failure, otherwise none
    Color border = kCard;
    double borderWidth = 0;
    std::string hint;  // a small gray note on the right (only while updating)

    if (confirming) {
        headline = format1(text.updateConfirmFormat, update.latest);
        color = kText;
        bold = true;
        border = kAccent;
        borderWidth = 2;
        buttons = {SettingsAction::UpdateConfirmNo, SettingsAction::UpdateConfirmYes};
    } else {
        switch (update.state) {
            case UpdateState::Unknown:
                headline = update.checking ? text.updateChecking : update.current;
                if (!update.checking) buttons = {SettingsAction::UpdateCheckNow};
                break;
            case UpdateState::UpToDate:
                headline = format1(text.updateUpToDateFormat, update.current);
                if (!update.checking) buttons = {SettingsAction::UpdateCheckNow};
                break;
            case UpdateState::Available:
                headline = format1(text.updateAvailableFormat, update.latest);
                color = kAccentText;
                bold = true;
                border = kAccent;
                borderWidth = 2;
                if (!update.installable) {
                    detail = text.updateManual;
                    detailSep = "  ";
                }
                // The order of the design: Check now, Update (the accented Update is rightmost)
                if (!update.checking) buttons.push_back(SettingsAction::UpdateCheckNow);
                if (update.installable) buttons.push_back(SettingsAction::UpdateInstall);
                break;
            case UpdateState::Installing:
                headline = format1(text.updateInstallingFormat, updateStepText(update.step));
                color = kText;
                hint = text.updateConfirmHint;  // says that the screen may close and open again
                break;  // no buttons while it runs
            case UpdateState::Installed:
                headline = format1(text.updateInstalledFormat, update.version);
                color = kSuccess;
                bold = true;
                buttons = {SettingsAction::UpdateDismiss};
                break;
            case UpdateState::CheckFailed:
                // The detailed reason (updateLogHint) isn't shown here: beside the buttons the long text wouldn't fit
                // (see journalctl and the README's troubleshooting part)
                headline = text.updateCheckFailed;
                detail = updateErrorText(update.error);
                detailSep = " ";
                // The outline stays normal and only the text is red (offline this shows every day, and a red outline would be too loud)
                color = kDanger;
                bold = true;
                if (!update.checking) buttons = {SettingsAction::UpdateCheckNow};
                break;
            case UpdateState::InstallFailed:
                headline = text.updateInstallFailed;
                detail = updateErrorText(update.error);
                detailSep = " ";
                color = kDanger;
                bold = true;
                border = kDanger;
                borderWidth = 2;
                buttons = {SettingsAction::UpdateRetry, SettingsAction::UpdateDismiss};
                break;
        }
    }

    drawCard(pen, left, kHeaderY, right - left, kHeaderH, 16, kCard, border, borderWidth);

    // The buttons on the right are right-aligned (as wide as their text, 68px high like the others)
    const double btnY = kHeaderY + (kHeaderH - kButtonH) / 2;
    const double gap = 12;
    const double inset = 8;  // between the bar's edge and the buttons (as above and below)
    double buttonX = right - inset;
    for (auto it = buttons.rbegin(); it != buttons.rend(); ++it) {
        const double w = pen.measure(labelOf(*it, text), 22, true) + 40;
        buttonX -= w;
        placeFooterButton(*it, buttonX, btnY, w, kButtonH);
        buttonX -= gap;
    }
    const double textLeft = left + kCardPad;
    double textRight = buttons.empty() ? right - kCardPad : buttonX + gap - 16;
    if (!hint.empty()) {
        // The note is small and right-aligned. The heading gets its width first, the note gets the rest. If one line can't reach 15px,
        // it is split in two at the end of a sentence (". "), with the same words
        const double headW = pen.measure(headline, 22, bold);
        const double hintRight = right - kCardPad;
        const double hintMaxW = hintRight - (textLeft + headW + 24);
        const double hintSize = fitSize(pen, hint, 17, 12, hintMaxW, false);
        size_t cut = hint.find("。");
        size_t cutLen = 3;  // bytes of the separator
        if (cut == std::string::npos) {
            cut = hint.find(". ");
            cutLen = 1;
        }
        if (hintSize >= 15 || cut == std::string::npos) {
            pen.text(hintRight, centerBaseline(kHeaderY, kHeaderH, hintSize), hint, hintSize, kTextMuted, false, true);
            textRight = hintRight - pen.measure(hint, hintSize, false) - 24;
        } else {
            const std::string first = hint.substr(0, cut + cutLen);
            std::string second = hint.substr(cut + cutLen);
            while (!second.empty() && second[0] == ' ') second.erase(0, 1);
            const double size = std::min(fitSize(pen, first, 16, 12, hintMaxW, false),
                                         fitSize(pen, second, 16, 12, hintMaxW, false));
            pen.text(hintRight, kHeaderY + 36, first, size, kTextMuted, false, true);
            pen.text(hintRight, kHeaderY + 62, second, size, kTextMuted, false, true);
            textRight = hintRight - std::max(pen.measure(first, size, false), pen.measure(second, size, false)) - 24;
        }
    }
    // One line if it fits (20px or more with a note, 14px or more for a heading alone, and only if it truly fits).
    // Otherwise it wraps left of the buttons (the note starts a new line, 3 lines at most, 20px down to 13px).
    // If even that doesn't fit, line 3 is cut with "…". Nothing is drawn under the buttons
    const double maxTextW = textRight - textLeft;
    const std::string oneLine = detail.empty() ? headline : headline + detailSep + detail;
    const double oneSize = fitSize(pen, oneLine, 22, 14, maxTextW, bold);
    if (oneSize >= (detail.empty() ? 14 : 20) && pen.measure(oneLine, oneSize, bold) <= maxTextW) {
        pen.text(textLeft, centerBaseline(kHeaderY, kHeaderH, oneSize), oneLine, oneSize, color, bold);
    } else {
        constexpr int kMaxLines = 3;
        double size = 20;
        std::vector<std::string> lines;
        for (;; size -= 1) {
            lines = wrapText(pen, headline, size, maxTextW, bold);
            if (!detail.empty()) {
                for (std::string& l : wrapText(pen, detail, size, maxTextW, bold)) lines.push_back(std::move(l));
            }
            bool fits = static_cast<int>(lines.size()) <= kMaxLines && lines.size() * size * 1.3 <= kHeaderH - 8;
            for (const std::string& l : lines) fits = fits && pen.measure(l, size, bold) <= maxTextW;
            if (fits || size <= 13) break;
        }
        if (static_cast<int>(lines.size()) > kMaxLines) {
            lines.resize(kMaxLines);
            lines.back() = withEllipsis(pen, lines.back(), size, maxTextW, bold);
        }
        for (std::string& l : lines) {
            if (pen.measure(l, size, bold) > maxTextW) l = withEllipsis(pen, l, size, maxTextW, bold);
        }
        const double lineH = size * 1.3;
        const double top = kHeaderY + (kHeaderH - lines.size() * lineH) / 2;
        for (size_t i = 0; i < lines.size(); ++i) {
            pen.text(textLeft, centerBaseline(top + i * lineH, lineH, size), lines[i], size, color, bold);
        }
    }
    // Update (to the confirmation, and to run it) is an accented button (accent fill + dark text, no check mark)
    for (const SettingsAction a : buttons) {
        const bool primary = a == SettingsAction::UpdateInstall || a == SettingsAction::UpdateConfirmYes;
        drawButton(pen, text, a, primary, 22, 0, false);
    }
}

double SettingsPanel::drawPageSwitch(const Pen& pen, const UiText& text, double left) {
    // Placement | Layout | Profiles | Alerts | Options
    const double y = kHeaderY + (kHeaderH - kButtonH) / 2;
    const double part = kPageSwitchW / 5;
    placeFooterButton(SettingsAction::PagePlacement, left, y, part, kButtonH);
    placeFooterButton(SettingsAction::PageLayout, left + part, y, part, kButtonH);
    placeFooterButton(SettingsAction::PageProfiles, left + 2 * part, y, part, kButtonH);
    placeFooterButton(SettingsAction::PageAlerts, left + 3 * part, y, part, kButtonH);
    placeFooterButton(SettingsAction::PageOptions, left + 4 * part, y, part, kButtonH);
    const int selected = page_ == SettingsPage::Placement ? 0
                         : page_ == SettingsPage::Layout  ? 1
                         : page_ == SettingsPage::Profiles ? 2
                         : page_ == SettingsPage::Alerts   ? 3
                                                           : 4;
    drawSegmented(pen, text,
                  {SettingsAction::PagePlacement, SettingsAction::PageLayout, SettingsAction::PageProfiles,
                   SettingsAction::PageAlerts, SettingsAction::PageOptions},
                  selected, true);
    return left + kPageSwitchW;
}

void SettingsPanel::drawAlertsPage(const Pen& pen, const UiText& text, const Config& config) {
    // One card the width of the page: title, then eight rows (name, what it says, On / Off, Test).
    // The two battery rows have a third position between them, Low: only the later warnings.
    const double x = kPad, w = kWidth - 2 * kPad;
    drawCard(pen, x, kCardY, w, kCardH, 20, kCard, kCard, 0);
    pen.text(x + kCardPad, kCardY + 42, text.cardAlerts, 24, kText, true);
    const double hintSize = fitSize(pen, text.alertsHint, 19, 14, w / 2, false);
    pen.text(x + w - kCardPad, kCardY + 40, text.alertsHint, hintSize, kTextMuted, false, true);
    struct Row {
        const char* name;
        const char* desc;
        SettingsAction on, off, test;
        bool value;
        int slider;  ///< the level block's row; -1: a plain On / Off row
        int volume;
        SettingsAction low = SettingsAction::None;  ///< None: no Low position
        bool lowOnly = false;
    };
    const bool headsetLow = config.alertHeadsetBattery && config.alertHeadsetBatteryLowOnly;
    const bool controllersLow = config.alertControllerBattery && config.alertControllerBatteryLowOnly;
    const char* const controllersDesc =
        config.controllerNimh ? (controllersLow ? text.alertControllersNimhLowDesc : text.alertControllersNimhDesc)
                              : (controllersLow ? text.alertControllersLowDesc : text.alertControllersDesc);
    const Row rows[] = {
        {text.alertHeadset, headsetLow ? text.alertHeadsetLowDesc : text.alertHeadsetDesc, SettingsAction::AlertHeadsetOn, SettingsAction::AlertHeadsetOff,
         SettingsAction::AlertTestHeadset, config.alertHeadsetBattery,
         0, config.alertHeadsetBatteryVolume, SettingsAction::AlertHeadsetLow, headsetLow},
        {text.alertControllers, controllersDesc, SettingsAction::AlertControllersOn, SettingsAction::AlertControllersOff, SettingsAction::AlertTestControllers, config.alertControllerBattery,
         1, config.alertControllerBatteryVolume, SettingsAction::AlertControllersLow, controllersLow},
        {text.alertCharger, text.alertChargerDesc, SettingsAction::AlertChargerOn, SettingsAction::AlertChargerOff,
         SettingsAction::AlertTestCharger, config.alertCharger,
         2, config.alertChargerVolume},
        {text.alertUnstable, text.alertUnstableDesc, SettingsAction::AlertUnstableOn, SettingsAction::AlertUnstableOff, SettingsAction::AlertTestUnstable, config.alertUnstableCharger,
         5, config.alertUnstableChargerVolume},
        {text.alertWeak, text.alertWeakDesc, SettingsAction::AlertWeakOn, SettingsAction::AlertWeakOff,
         SettingsAction::AlertTestWeak, config.alertWeakCharger,
         4, config.alertWeakChargerVolume},
        {text.alertThermal, text.alertThermalDesc, SettingsAction::AlertThermalOn, SettingsAction::AlertThermalOff,
         SettingsAction::AlertTestThermal, config.alertThermal,
         3, config.alertThermalVolume},
        {text.alertCountdown, text.alertCountdownDesc, SettingsAction::AlertCountdownOn, SettingsAction::AlertCountdownOff,
         SettingsAction::AlertTestCountdown, config.alertCountdown,
         6, config.alertCountdownVolume},
        // Not spoken, so no Test: its test action is the sentinel `on`
        {text.alertPcHelper, text.alertPcHelperDesc, SettingsAction::AlertPcHelperOn,
         SettingsAction::AlertPcHelperOff, SettingsAction::AlertPcHelperOn, config.pcHelperWarning,
         -1, 100},
    };
    const double testW = 160, segW = 300;
    const double testX = x + w - kCardPad - testW, segX = testX - kGap - 10 - segW;
    // Each row: [20 % slider 100 %] [On | Off] [Test]. The switches end where the old wide ones did
    const double switchW = 196, switchX = segX + segW - switchW;
    const double notch = 52, trackX = switchX - 76 - 4 * notch;
    const double nameX = x + kCardPad, nameW = 330, descX = nameX + nameW;
    // Eight rows in the height the other pages give five: 46 px buttons
    constexpr int kAlertRows = 8;
    constexpr double kAlertH = 46;
    constexpr double kAlertGap = (kRows * kButtonH + (kRows - 1) * kGap - kAlertRows * kAlertH) / (kAlertRows - 1);
    for (int i = 0; i < kAlertRows; ++i) {
        const Row& r = rows[i];
        const double y = kRowY0 + i * (kAlertH + kAlertGap);
        if (i > 0) {
            pen.color(kControl);
            cairo_rectangle(pen.cr, x + kCardPad, y - kAlertGap / 2 - 0.5, w - 2 * kCardPad, 1);
            cairo_fill(pen.cr);
        }
        const double nameSize = fitSize(pen, r.name, 24, 16, nameW - 16, false);
        pen.text(nameX, centerBaseline(y, kAlertH, nameSize), r.name, nameSize, kText);
        const double descSize = fitSize(pen, r.desc, 20, 14, trackX - 62 - descX, false);
        pen.text(descX, centerBaseline(y, kAlertH, descSize), r.desc, descSize, kTextMuted);
        if (r.slider >= 0) {
            const int at = std::clamp((r.volume + 10) / 20, 1, 5) - 1;
            const auto first = static_cast<SettingsAction>(static_cast<int>(SettingsAction::AlertLevel0) + r.slider * 5);
            drawNotches(pen, first, at, "20%", "100%", trackX, notch, y, kAlertH, r.value);
        }
        if (r.low != SettingsAction::None) {
            placeFooterButton(r.on, switchX, y, switchW / 3, kAlertH);
            placeFooterButton(r.low, switchX + switchW / 3, y, switchW / 3, kAlertH);
            placeFooterButton(r.off, switchX + switchW / 3 * 2, y, switchW / 3, kAlertH);
            drawSegmented(pen, text, {r.on, r.low, r.off}, !r.value ? 2 : r.lowOnly ? 1 : 0, true);
        } else {
            placeFooterButton(r.on, switchX, y, switchW / 2, kAlertH);
            placeFooterButton(r.off, switchX + switchW / 2, y, switchW / 2, kAlertH);
            drawSegmented(pen, text, {r.on, r.off}, r.value ? 0 : 1, true);
        }
        if (r.test == r.on) continue;
        placeFooterButton(r.test, testX, y, testW, kAlertH);
        drawButton(pen, text, r.test, false, 22, 0, false);
    }
}

/** A slider of five notches, each a button of its own. Greyed and dead while `on` is false */
void SettingsPanel::drawFadeSlider(const Pen& pen, const UiText& text, const Config& config) const {
    const bool on = config.wristFade;
    const double y = rowY(4), cy = y + 45, alpha = on ? 1.0 : 0.4;
    char value[48];
    std::snprintf(value, sizeof(value), text.fadeStartFormat, config.wristFadeStartDeg);
    pen.text(kFacingInnerX, y + 18, value, 22, on ? kText : kTextDisabled, true);
    std::snprintf(value, sizeof(value), text.fadeEndFormat, config.wristFadeEndDeg);
    pen.text(kFacingInnerX + kFacingInnerW, y + 18, value, 22, on ? kText : kTextDisabled, true, true);
    const auto at = [](double degrees) { return kFadeTrackX + degrees / kFadeAngleStepDeg * kFadeNotchW; };
    const auto bar = [&](double from, double to) {
        pen.roundedRect(from, cy - 4, to - from, 8, 4);
        cairo_fill(pen.cr);
    };
    pen.color(kControl);
    bar(at(0), at(90));
    pen.color(kBorder, alpha);
    for (int degrees = 0; degrees <= 90; degrees += 10) {
        pen.roundedRect(at(degrees) - 2, cy - 9, 4, 18, 2);
        cairo_fill(pen.cr);
    }
    pen.color(on ? kAccent : kBorder, alpha);
    bar(at(config.wristFadeStartDeg), at(config.wristFadeEndDeg));
    // The knob being dragged, or the one a press would take, is a little bigger
    const SettingsAction held = pressed_ != SettingsAction::None ? pressed_ : hover_;
    const int notch = static_cast<int>(held) - static_cast<int>(SettingsAction::FadeStart0);
    const bool endHot = isFadeEnd(held) || (pressed_ == SettingsAction::None && isFadeStart(held) &&
                                            2 * notch >= fadeStartNotch_ + fadeEndNotch_);
    const bool startHot = isFadeStart(held) && !endHot;
    for (const bool end : {false, true}) {
        const double x = at(end ? config.wristFadeEndDeg : config.wristFadeStartDeg);
        pen.color(on ? kText : kBorder, alpha);
        cairo_new_path(pen.cr);
        cairo_arc(pen.cr, x, cy, on && (end ? endHot : startHot) ? 19 : 17, 0, 6.283185307);
        cairo_fill(pen.cr);
        pen.color(on ? kAccent : kControl);
        cairo_arc(pen.cr, x, cy, 14, 0, 6.283185307);
        cairo_fill(pen.cr);
    }
}

void SettingsPanel::drawNotches(const Pen& pen, SettingsAction first, int at, const char* low, const char* high, double trackX,
                                double notch, double y, double h, bool on) {
    const double cy = y + h / 2, endX = trackX + 4 * notch, knobX = trackX + at * notch;
    const double alpha = on ? 1.0 : 0.4;
    const Color ink = on ? kTextMuted : kTextDisabled;
    pen.text(trackX - 20, centerBaseline(y, h, 19), low, 19, ink, false, true);
    pen.text(endX + 22, centerBaseline(y, h, 19), high, 19, ink);
    pen.color(kControl);
    pen.roundedRect(trackX, cy - 4, 4 * notch, 8, 4);
    cairo_fill(pen.cr);
    bool hot = false;
    for (int k = 0; k < 5; ++k) {
        const auto a = static_cast<SettingsAction>(static_cast<int>(first) + k);
        placeFooterButton(a, trackX + (k - 0.5) * notch, y, notch, h);
        hot = hot || (on && (hover_ == a || pressed_ == a));
        pen.color(kBorder, alpha);
        pen.roundedRect(trackX + k * notch - 2, cy - 9, 4, 18, 2);
        cairo_fill(pen.cr);
    }
    pen.color(on ? kText : kBorder, alpha);
    cairo_new_path(pen.cr);
    cairo_arc(pen.cr, knobX, cy, hot ? 19 : 17, 0, 6.283185307);
    cairo_fill(pen.cr);
    pen.color(on ? kAccent : kControl);
    cairo_arc(pen.cr, knobX, cy, 14, 0, 6.283185307);
    cairo_fill(pen.cr);
}

void SettingsPanel::drawOptionsPage(const Pen& pen, const UiText& text, const Config& config,
                                    const AutostartStatus& autostart) {
    const double x = kPad, w = kWidth - 2 * kPad;
    drawCard(pen, x, kCardY, w, kCardH, 20, kCard, kCard, 0);
    pen.text(x + kCardPad, kCardY + 42, text.cardOptions, 24, kText, true);
    const bool installed = autostart.state != AutostartStatus::State::NotInstalled;
    autostartInstalled_ = installed;
    const int started = autostart.state == AutostartStatus::State::Enabled
                            ? 0
                            : (autostart.state == AutostartStatus::State::Disabled ? 1 : -1);
    struct Row {
        const char* name;
        const char* desc;  ///< lines split at '\n'
        SettingsAction first, second;
        int selected;
        bool enabled;
    };
    // Three on the left, four on the right
    const Row rows[] = {
        {text.rowControllerBattery, text.controllerBatteryDesc, SettingsAction::BatteryNimh,
         SettingsAction::BatteryAlkaline, config.controllerNimh ? 0 : 1, true},
        {text.rowFloorRing, text.floorRingDesc, SettingsAction::RingOn, SettingsAction::RingOff,
         config.floorRing ? 0 : 1, true},
        {text.rowAutostart, text.autostartDesc, SettingsAction::AutostartOn, SettingsAction::AutostartOff, started,
         installed && !autostart.busy},
        {text.rowPopouts, text.popoutsDesc, SettingsAction::PopoutsHover,
         SettingsAction::PopoutsStay, config.popoutsStay ? 1 : 0, true},
        {text.rowTools, text.toolsDesc, SettingsAction::ToolsClose, SettingsAction::ToolsStay, config.toolsStay ? 1 : 0, true},
        {text.rowColors, text.colorsDesc, SettingsAction::ColorCpu, SettingsAction::ColorBall, 0, true},
        {text.rowBallDistance, text.ballDistanceDesc, SettingsAction::BallDistance0, SettingsAction::BallDistanceLast, 0, true},
    };
    constexpr double kColGap = 40, kRowH = 100, segW = 296;
    const double colW = (w - 2 * kCardPad - kColGap) / 2;
    for (int i = 0; i < 7; ++i) {
        const Row& r = rows[i];
        const int column = i < 3 ? 0 : 1, slot = i - 3 * column;
        const double nameX = x + kCardPad + column * (colW + kColGap), top = kRowY0 + slot * kRowH;
        const double segX = nameX + colW - segW, y = top + (kRowH - kButtonH) / 2, room = colW - segW - 20;
        pen.color(kControl);
        cairo_rectangle(pen.cr, nameX, top, colW, 1);
        cairo_fill(pen.cr);
        std::vector<std::string> lines;
        const std::string desc = r.desc;
        for (size_t at = 0; at < desc.size();) {
            const size_t end = std::min(desc.find('\n', at), desc.size());
            lines.push_back(desc.substr(at, end - at));
            at = end + 1;
        }
        constexpr double nameH = 32, lineH = 25;
        double lineTop = top + (kRowH - nameH - lines.size() * lineH) / 2;
        const double nameSize = fitSize(pen, r.name, 24, 16, room, false);
        pen.text(nameX, centerBaseline(lineTop, nameH, nameSize), r.name, nameSize, kText);
        lineTop += nameH;
        for (const std::string& line : lines) {
            const double size = fitSize(pen, line, 19, 13, room, false);
            pen.text(nameX, centerBaseline(lineTop, lineH, size), line, size, kTextMuted);
            lineTop += lineH;
        }
        if (r.first == SettingsAction::ColorCpu) {
            // Each color over the muted version made from it; the touch ball has none
            const unsigned colors[] = {config.colorCpu, config.colorGpu, config.colorFrame, config.colorBall};
            constexpr double gap = 8, bw = (segW - 3 * gap) / 4;
            for (int k = 0; k < 4; ++k) {
                const double strip = k < 3 ? 16 : 0;
                const SettingsAction a = static_cast<SettingsAction>(static_cast<int>(SettingsAction::ColorCpu) + k);
                const double bx = segX + k * (bw + gap);
                placeFooterButton(a, bx, y, bw, kButtonH);
                const Color c = hexColor(colors[k]);
                cairo_save(pen.cr);
                pen.roundedRect(bx, y, bw, kButtonH, 16);
                cairo_clip(pen.cr);
                pen.color(c);
                cairo_paint(pen.cr);
                pen.color(blendColor(c, kBg, kGpuFillAlpha));
                cairo_rectangle(pen.cr, bx, y + kButtonH - strip, bw, strip);
                cairo_fill(pen.cr);
                cairo_restore(pen.cr);
                strokeRounded(pen, bx, y, bw, kButtonH, 16, hover_ == a || pressed_ == a ? kText : kBorder, 2);
                const Color ink = contrastRatio(kOnAccent, c) >= contrastRatio(kText, c) ? kOnAccent : kText;
                textCentered(pen, bx + bw / 2, centerBaseline(y, kButtonH - strip, 19), labelOf(a, text), 19, ink, true);
            }
            continue;
        }
        if (r.first == SettingsAction::BallDistance0) {
            const int at = std::clamp((config.touchBallMm - kBallMinMm) / kBallStepMm, 0, 4);
            drawNotches(pen, r.first, at, "10", "50 mm", segX + 50, 40, y, kButtonH, true);
            continue;
        }
        placeFooterButton(r.first, segX, y, segW / 2, kButtonH);
        placeFooterButton(r.second, segX + segW / 2, y, segW / 2, kButtonH);
        drawSegmented(pen, text, {r.first, r.second}, r.selected, r.enabled);
    }
}

// ---- The color box. Across: every hue. Down: from pale to deep, never so dark that it disappears on the panel
namespace {
constexpr double kBoxX = 230, kBoxY = 64, kBoxW = 1140, kBoxH = 610;
constexpr double kFieldX = kBoxX + 28, kFieldY = kBoxY + 84;
constexpr int kFieldW = 720, kFieldH = 410;
constexpr double kPale = 0.92, kDeep = 0.42;  // lightness at the top and at the bottom

unsigned fieldColor(double x, double y) {
    const double hue = std::clamp(x / kFieldW, 0.0, 0.9999) * 12;  // in steps of 30 degrees
    const double l = kPale - (kPale - kDeep) * std::clamp(y / kFieldH, 0.0, 1.0);
    const auto part = [&](double n) {
        const double k = std::fmod(n + hue, 12.0);
        const double v = l - std::min(l, 1 - l) * std::max(-1.0, std::min({k - 3, 9 - k, 1.0}));
        return static_cast<unsigned>(std::lround(255 * std::clamp(v, 0.0, 1.0)));
    };
    return part(0) << 16 | part(8) << 8 | part(4);
}

/** Where a color sits in the field, or the nearest place if it isn't in it */
void fieldPlace(unsigned rgb, double& x, double& y) {
    const Color c = hexColor(rgb);
    const double top = std::max({c.r, c.g, c.b}), low = std::min({c.r, c.g, c.b}), d = top - low;
    double hue = 0;
    if (d > 0) hue = top == c.r ? std::fmod((c.g - c.b) / d + 6, 6.0) : top == c.g ? (c.b - c.r) / d + 2 : (c.r - c.g) / d + 4;
    x = hue / 6 * kFieldW;
    y = std::clamp((kPale - (top + low) / 2) / (kPale - kDeep), 0.0, 1.0) * kFieldH;
}
}  // namespace

void SettingsPanel::pickColor(double x, double y) {
    colorX_ = std::clamp(x - kFieldX, 0.0, static_cast<double>(kFieldW));
    colorY_ = std::clamp(y - kFieldY, 0.0, static_cast<double>(kFieldH));
    colorPlaced_ = colorPicked_ = true;
    pickedRgb_ = fieldColor(colorX_, colorY_);
}

bool SettingsPanel::takeColor(int& which, unsigned& rgb) {
    if (!colorPicked_ || colorBox_ < 0) return false;
    colorPicked_ = false;
    which = colorBox_;
    rgb = pickedRgb_;
    return true;
}

namespace {
/** The touch ball as the headset draws it, `size` across, its middle at (cx, cy) */
void drawTouchBall(cairo_t* cr, double cx, double cy, double size, unsigned rgb) {
    constexpr int n = 128;
    std::vector<uint8_t> px(static_cast<size_t>(n) * n * 4);
    paintTouchBall(px.data(), n * 4, n, 0, rgb);
    cairo_surface_t* image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, n, n);
    cairo_surface_flush(image);
    unsigned char* data = cairo_image_surface_get_data(image);
    const int stride = cairo_image_surface_get_stride(image);
    for (int y = 0; y < n; ++y) {
        uint32_t* line = reinterpret_cast<uint32_t*>(data + y * stride);
        for (int x = 0; x < n; ++x) {
            const uint8_t* p = &px[(static_cast<size_t>(y) * n + x) * 4];
            const uint32_t a = p[3];  // cairo wants the colors multiplied by it
            line[x] = a << 24 | p[0] * a / 255 << 16 | p[1] * a / 255 << 8 | p[2] * a / 255;
        }
    }
    cairo_surface_mark_dirty(image);
    cairo_save(cr);
    cairo_translate(cr, cx - size / 2, cy - size / 2);
    cairo_scale(cr, size / n, size / n);
    cairo_set_source_surface(cr, image, 0, 0);
    cairo_paint_with_alpha(cr, 0.7);  // as see-through as the real one
    cairo_restore(cr);
    cairo_surface_destroy(image);
}

/** What a touch ball color looks like: over two buttons of the tools, and up close */
void drawBallPreview(const Pen& pen, double x, double w, unsigned rgb) {
    const double top = kFieldY + 34, h = 150;
    pen.color(kPanelCard);
    pen.roundedRect(x, top, w, h, 8);
    cairo_fill(pen.cr);
    const char* words[] = {"Reset", "Start"};
    const Color inks[] = {kTextDisabled, kSuccess};
    constexpr double kw = 118, kh = 92;
    for (int k = 0; k < 2; ++k) {
        const double kx = x + w - 20 - (2 - k) * kw - (1 - k) * 8, ky = top + (h - kh) / 2;
        pen.color(hexColor(0x171b21));  // the button's foot, then its face
        pen.roundedRect(kx, ky + 7, kw, kh - 7, 18);
        cairo_fill(pen.cr);
        pen.color(hexColor(0x3f4853));
        pen.roundedRect(kx, ky, kw, kh - 7, 18);
        cairo_fill(pen.cr);
        pen.text(kx + (kw - pen.measure(words[k], 25, true)) / 2, centerBaseline(ky, kh - 7, 25), words[k], 25, inks[k], true);
    }
    drawTouchBall(pen.cr, x + w - 20 - kw + 6, top + h / 2 + 34, 38, rgb);
    const double low = top + h + 14, lowH = kFieldY + kFieldH - low;
    pen.color(kBg);
    pen.roundedRect(x, low, w, lowH, 8);
    cairo_fill(pen.cr);
    drawTouchBall(pen.cr, x + w / 2, low + lowH / 2, 130, rgb);
}
}  // namespace

void SettingsPanel::drawColorBox(const Pen& pen, const UiText& text, const Config& config) {
    cairo_t* cr = pen.cr;
    pen.roundedRect(0, 0, kWidth, kHeight, 24);  // the page behind it steps back
    pen.color(kBg, 0.75);
    cairo_fill(cr);
    drawCard(pen, kBoxX, kBoxY, kBoxW, kBoxH, 24, kCard, kCard, 0);
    strokeRounded(pen, kBoxX, kBoxY, kBoxW, kBoxH, 24, kBorder, 2);
    pen.text(kBoxX + 28, kBoxY + 52, text.colorTitle[colorBox_], 28, kText, true);

    if (colorField_ == nullptr) {
        colorField_ = cairo_image_surface_create(CAIRO_FORMAT_RGB24, kFieldW, kFieldH);
        cairo_surface_flush(colorField_);
        unsigned char* data = cairo_image_surface_get_data(colorField_);
        const int stride = cairo_image_surface_get_stride(colorField_);
        for (int y = 0; y < kFieldH; ++y) {
            uint32_t* line = reinterpret_cast<uint32_t*>(data + y * stride);
            for (int x = 0; x < kFieldW; ++x) line[x] = fieldColor(x, y);
        }
        cairo_surface_mark_dirty(colorField_);
    }
    pen.roundedRect(kFieldX, kFieldY, kFieldW, kFieldH, 12);
    cairo_set_source_surface(cr, colorField_, kFieldX, kFieldY);
    cairo_fill(cr);
    placeFooterButton(SettingsAction::ColorField, kFieldX, kFieldY, kFieldW, kFieldH);

    const unsigned colors[] = {config.colorCpu, config.colorGpu, config.colorFrame, config.colorBall};
    if (!colorPlaced_) fieldPlace(colors[colorBox_], colorX_, colorY_);
    const double cx = kFieldX + colorX_, cy = kFieldY + colorY_;
    drawDisc(cr, cx, cy, 20, kBg);
    drawDisc(cr, cx, cy, 18, {1, 1, 1});
    drawDisc(cr, cx, cy, 14, hexColor(colors[colorBox_]));

    // What it does to the panel: both graphs and the streaming bar
    const double px = kFieldX + kFieldW + 28, pw = kBoxX + kBoxW - 28 - px;
    pen.text(px, kFieldY + 18, text.colorPreview, 19, kTextMuted);
    placeFooterButton(SettingsAction::ColorReset, kFieldX, kBoxY + 516, 280, kButtonH);
    drawButton(pen, text, SettingsAction::ColorReset, false, 24);
    placeFooterButton(SettingsAction::ColorDone, kBoxX + kBoxW - 28 - 230, kBoxY + 516, 230, kButtonH);
    drawButton(pen, text, SettingsAction::ColorDone, true, 24, 0, false);
    if (colorBox_ == 3) {
        drawBallPreview(pen, px, pw, config.colorBall);
        return;
    }
    for (int k = 0; k < 2; ++k) {
        const Color c = hexColor(colors[k]);
        const double top = kFieldY + 34 + k * 108, gy = top + 26, gh = 64;
        pen.text(px, top + 18, k == 0 ? "CPU" : "GPU", 19, mutedOnCard(c), true);
        pen.color(kBg);
        pen.roundedRect(px, gy, pw, gh, 5);
        cairo_fill(cr);
        const auto wave = [&]() {
            for (int i = 0; i <= 84; ++i)
                cairo_line_to(cr, px + pw * i / 84, gy + gh - 28 - fakeWander(i * 0.4, 21 + k) * 11 - fakeSpike(i * 0.4, 23 + k, 12.0) * 22);
        };
        cairo_new_path(cr);
        cairo_move_to(cr, px, gy + gh);
        wave();
        cairo_line_to(cr, px + pw, gy + gh);
        cairo_close_path(cr);
        pen.color(c, kGpuFillAlpha);
        cairo_fill(cr);
        cairo_new_path(cr);
        wave();
        cairo_set_line_width(cr, 2.5);
        pen.color(c);
        cairo_stroke(cr);
    }
    pen.text(px, kFieldY + 290, "Streaming", 19, kTextMuted, true);
    const double parts[] = {104, 60, pw - 170};
    const char* names[] = {"PC", "Wi-Fi", "Frame"};
    double bx = px;
    for (int k = 0; k < 3; ++k) {
        const Color c = hexColor(colors[k]);
        pen.color(c);
        pen.roundedRect(bx, kFieldY + 302, parts[k], 34, 5);
        cairo_fill(cr);
        const Color ink = contrastRatio(kOnAccent, c) >= contrastRatio(kText, c) ? kOnAccent : kText;
        pen.text(bx + 7, kFieldY + 326, names[k], 18, ink, true);
        bx += parts[k] + 3;
    }
}

void SettingsPanel::drawProfileButton(const Pen& pen, const UiText& text, SettingsAction action, double x, double y,
                                      double w, bool enabled, bool primary) {
    placeFooterButton(action, x, y, w, kButtonH);
    if (enabled && profileArmed_ != action) {
        drawButton(pen, text, action, primary, 22, 0, false);
        return;
    }
    if (!enabled) profileDisabled_.push_back(action);
    // disabled: faded, no border; armed (waiting for the second tap): red like Quit's confirm
    const bool armed = enabled;
    pen.color(armed ? kDanger : kControl);
    pen.roundedRect(x, y, w, kButtonH, 18);
    cairo_fill(pen.cr);
    const std::string label = labelOf(action, text);
    const double size = fitSize(pen, label, 22, 14, w - 20, true);
    textCentered(pen, x + w / 2, centerBaseline(y, kButtonH, size), label, size, armed ? kOnAccent : kTextDisabled, true);
}

void SettingsPanel::drawProfilesPage(const Pen& pen, const UiText& text, const ProfilesUiState& profiles) {
    lastProfiles_ = profiles;
    profileDisabled_.clear();
    profileRowIds_.clear();
    for (const auto& item : profiles.items) profileRowIds_.push_back(item.id);
    const auto has = [&](const std::string& id) {
        return std::find(profileRowIds_.begin(), profileRowIds_.end(), id) != profileRowIds_.end();
    };
    if (!has(selectedProfile_)) {
        selectedProfile_ = has(profiles.activeId) ? profiles.activeId
                           : profileRowIds_.empty() ? std::string()
                                                    : profileRowIds_.front();
    }
    // Rows that no longer exist mustn't stay hittable
    buttons_.erase(std::remove_if(buttons_.begin(), buttons_.end(),
                                  [](const Button& b) {
                                      return b.action >= SettingsAction::ProfileRow0 &&
                                             b.action <= SettingsAction::ProfileRow7;
                                  }),
                   buttons_.end());

    // The list
    const double lx = kPad + kCardPad;
    const double lw = kProfListW - 2 * kCardPad;
    drawCard(pen, kPad, kCardY, kProfListW, kCardH, 20, kCard, kCard, 0);
    pen.text(lx, kCardY + 42, text.cardProfiles, 24, kText, true);
    char count[32];
    std::snprintf(count, sizeof(count), text.profileCountFormat, profiles.items.size(), profiles.maxProfiles);
    pen.text(kPad + kProfListW - kCardPad - pen.measure(count, 18, false), kCardY + 42, count, 18, kTextMuted);
    if (profiles.items.empty()) pen.text(lx, kProfRowY0 + 30, text.profileNone, fitSize(pen, text.profileNone, 18, 12, lw, false), kTextMuted);
    for (size_t i = 0; i < profiles.items.size() && i < 8; ++i) {
        const auto& item = profiles.items[i];
        const SettingsAction action = static_cast<SettingsAction>(static_cast<int>(SettingsAction::ProfileRow0) + static_cast<int>(i));
        const double y = kProfRowY0 + static_cast<double>(i) * (kProfRowH + kProfRowGap);
        placeFooterButton(action, lx, y, lw, kProfRowH);
        const bool selected = item.id == selectedProfile_;
        const bool active = item.id == profiles.activeId;
        pen.color(selected || hover_ == action || pressed_ == action ? kControlHover : kControl);
        pen.roundedRect(lx, y, lw, kProfRowH, 12);
        cairo_fill(pen.cr);
        if (selected) strokeRounded(pen, lx, y, lw, kProfRowH, 12, kAccent, 2);
        // right: "Active" (+ "unsaved changes"), left: the name in what's left
        double right = lx + lw - 14;
        if (active) {
            if (profiles.unsaved) {
                right -= pen.measure(text.profileUnsaved, 16, true);
                pen.text(right, centerBaseline(y, kProfRowH, 16), text.profileUnsaved, 16, kWarn, true);
                right -= 14;
            }
            right -= pen.measure(text.profileActive, 16, true);
            pen.text(right, centerBaseline(y, kProfRowH, 16), text.profileActive, 16, kAccentText, true);
            right -= 16;
        }
        const double nameW = right - (lx + 16);
        pen.text(lx + 16, centerBaseline(y, kProfRowH, 20), item.name, fitSize(pen, item.name, 20, 13, nameW, active),
                 kText, active);
    }

    // The selected profile: its actions, then the live layout's state
    const double x = kProfCard2X + kCardPad;
    const double w = kProfCard2W - 2 * kCardPad;
    drawCard(pen, kProfCard2X, kCardY, kProfCard2W, kCardH, 20, kCard, kCard, 0);
    std::string title = "-";
    for (const auto& item : profiles.items) {
        if (item.id == selectedProfile_) title = item.name;
    }
    pen.text(x, kCardY + 42, title, fitSize(pen, title, 24, 14, w, true), kText, true);
    const bool haveSelected = !selectedProfile_.empty();
    const bool haveActive = has(profiles.activeId);
    const double bw = (w - 2 * kGap) / 3;
    const double row0 = kCardY + 70;
    const double row1 = row0 + kButtonH + kGap;
    drawProfileButton(pen, text, SettingsAction::ProfileUse, x, row0, bw, haveSelected, true);
    drawProfileButton(pen, text, SettingsAction::ProfileRename, x + bw + kGap, row0, bw, haveSelected, false);
    drawProfileButton(pen, text, SettingsAction::ProfileDelete, x + 2 * (bw + kGap), row0, bw, haveSelected, false);
    drawProfileButton(pen, text, SettingsAction::ProfileNew, x, row1, bw, profiles.items.size() < profiles.maxProfiles,
                      false);
    drawProfileButton(pen, text, SettingsAction::ProfileSave, x + bw + kGap, row1, bw, haveActive, false);
    drawProfileButton(pen, text, SettingsAction::ProfileReset, x + 2 * (bw + kGap), row1, bw, true, false);

    double y = row1 + kButtonH + 40;
    std::string state;
    Color stateColor = kTextMuted;
    if (haveActive) {
        std::string activeName;
        for (const auto& item : profiles.items) {
            if (item.id == profiles.activeId) activeName = item.name;
        }
        state = std::string(text.profileActive) + ": " + activeName +
                (profiles.unsaved ? std::string(" · ") + text.profileUnsaved : std::string());
        if (profiles.unsaved) stateColor = kWarn;
    } else if (profiles.unsaved) {
        state = text.profileNotSaved;
        stateColor = kWarn;
    }
    if (!state.empty()) {
        pen.text(x, y, state, fitSize(pen, state, 19, 13, w, true), stateColor, true);
        y += 30;
    }
    if (profileArmed_ == SettingsAction::ProfileUse || profileArmed_ == SettingsAction::ProfileReset) {
        pen.text(x, y, text.profileTapAgain, fitSize(pen, text.profileTapAgain, 18, 12, w, true), kDanger, true);
        y += 28;
    }
    if (!profiles.status.empty()) pen.text(x, y, profiles.status, fitSize(pen, profiles.status, 18, 12, w, false), kText);
    pen.text(x, kCardY + kCardH - kCardPad, text.profileHint, fitSize(pen, text.profileHint, 16, 11, w, false), kTextMuted);
}

void SettingsPanel::render(const Config& config, const AutostartStatus& autostart,
                            const frame_updater::UpdateStatus& update, const ProfilesUiState& profiles) {
    const Pen pen {cr_, &fonts_};
    const UiText& t = uiText();
    // When the attachment or the page changed, the cards' buttons are placed again (the bottom row and update bar follow below)
    const ButtonMode mode = page_ == SettingsPage::Layout            ? ButtonMode::Layout
                            : page_ == SettingsPage::Profiles       ? ButtonMode::Profiles
                            : page_ == SettingsPage::Alerts         ? ButtonMode::Alerts
                            : page_ == SettingsPage::Options        ? ButtonMode::Options
                            : config.attachment == Attachment::Head ? ButtonMode::Head
                            : config.attachment == Attachment::Detached ? ButtonMode::Room
                                                                    : ButtonMode::Wrist;
    if (mode != mode_) {
        mode_ = mode;
        layoutButtons();
    }
    editor_.sync(config.layout);

    // The ground (opaque: the contrast ratios are worked out for an opaque ground)
    cairo_save(cr_);
    cairo_set_operator(cr_, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr_);
    cairo_restore(cr_);
    pen.color(kBg);
    pen.roundedRect(0, 0, kWidth, kHeight, 24);
    cairo_fill(cr_);

    // Top row = title, update bar, status pill. Below it from the left: the panel, position and facing cards.
    // Bottom = quit and the note
    const double pillX = drawHeader(pen, t, config);
    const double titleRight = kPad + pen.measure(t.settingsTitle, 34, true);
    // The page switch after the title, then the update bar
    const double barLeft = drawPageSwitch(pen, t, titleRight + 24) + 20;
    drawUpdateBar(pen, t, update, barLeft, pillX - 20);
    if (page_ == SettingsPage::Placement) {
        drawPanelCard(pen, t, config);
        drawPositionCard(pen, t, config);
        fadeStartNotch_ = static_cast<int>(std::lround(config.wristFadeStartDeg / kFadeAngleStepDeg));
        fadeEndNotch_ = static_cast<int>(std::lround(config.wristFadeEndDeg / kFadeAngleStepDeg));
        drawFacingCard(pen, t, config);
    }
    if (page_ == SettingsPage::Alerts) drawAlertsPage(pen, t, config);
    if (page_ == SettingsPage::Options) drawOptionsPage(pen, t, config, autostart);
    if (page_ == SettingsPage::Profiles) {
        drawProfilesPage(pen, t, profiles);
    } else {
        profileDisabled_.clear();  // its buttons are gone with the page (layoutButtons), so nothing to skip
    }
    drawFooter(pen, t, config, autostart);
    if (page_ == SettingsPage::Options && colorBox_ >= 0) drawColorBox(pen, t, config);
    if (page_ == SettingsPage::Layout) editor_.render(pen, t);  // last: a dragged card is drawn over everything

    cairo_surface_flush(surface_);
}

const std::vector<uint8_t>& SettingsPanel::toRgba() {
    surfaceToRgba(surface_, rgba_);
    return rgba_;
}

bool SettingsPanel::writePng(const std::string& path) const {
    return cairo_surface_write_to_png(surface_, path.c_str()) == CAIRO_STATUS_SUCCESS;
}

int SettingsPanel::width() const {
    return kWidth;
}

int SettingsPanel::height() const {
    return kHeight;
}

void renderThumbnail(const FontSet& fonts, int size, std::vector<uint8_t>& rgba, const std::string& pngPath) {
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t* cr = cairo_create(surface);
    const Pen pen {cr, &fonts};
    // The same icon as the Windows helper (pc-helper res/make-icon.ps1), drawn on a 64-unit grid
    const double s = size / 64.0;
    const bool label = size >= 64;

    pen.color(kBg);
    pen.roundedRect(2 * s, 2 * s, 60 * s, 60 * s, 14 * s);
    cairo_fill_preserve(cr);
    pen.color(hexColor(0x30363d));
    cairo_set_line_width(cr, 1.5 * s);
    cairo_stroke(cr);
    pen.color(kCard);
    pen.roundedRect(8 * s, 8 * s, 48 * s, (label ? 31 : 48) * s, 6 * s);
    cairo_fill(cr);

    static const double kLabelA[5][2] = {{13, 22}, {22, 17}, {30, 20}, {39, 13}, {50, 15}};
    static const double kLabelB[5][2] = {{13, 34}, {22, 30}, {30, 32}, {39, 27}, {50, 29}};
    static const double kSmallA[5][2] = {{14, 26}, {23, 18}, {31, 22}, {40, 13}, {50, 16}};
    static const double kSmallB[5][2] = {{14, 46}, {23, 40}, {31, 43}, {40, 35}, {50, 38}};
    const double lineW = (label ? 3.2 : 4.5) * s, dot = (label ? 2.8 : 3.6) * s;
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    const auto line = [&](const double (*pts)[2], Color c) {
        pen.color(c);
        cairo_set_line_width(cr, lineW);
        for (int k = 0; k < 5; ++k) {
            if (k == 0) cairo_move_to(cr, pts[k][0] * s, pts[k][1] * s);
            else cairo_line_to(cr, pts[k][0] * s, pts[k][1] * s);
        }
        cairo_stroke(cr);
        drawDisc(cr, pts[4][0] * s, pts[4][1] * s, dot, c);
    };
    line(label ? kLabelA : kSmallA, hexColor(0xe27dfd));
    line(label ? kLabelB : kSmallB, hexColor(0x58a6ff));

    if (label) {
        static const char* kWord = "FPR";
        const double w = pen.measure(kWord, 12.5 * s, true);
        pen.text(32 * s - w / 2, 54 * s, kWord, 12.5 * s, hexColor(0xe6edf3), true);
    }

    cairo_surface_flush(surface);
    surfaceToRgba(surface, rgba);
    if (!pngPath.empty()) cairo_surface_write_to_png(surface, pngPath.c_str());
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
}
