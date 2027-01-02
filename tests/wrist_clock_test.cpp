// Tests for the wrist attachment, the clock and the settings panel (run by CTest, no SteamVR needed).
// Checks the math (position and facing, fade, retries), clock text, settings file, and the settings panel's hit test and look.
#include "clock.h"
#include "config.h"
#include "detached.h"
#include "draw.h"
#include "grid_renderer.h"
#include "placement.h"
#include "settings_panel.h"
#include "theme.h"

#include <cairo.h>
#include <unistd.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

struct SettingsPanelTestAccess {
    static std::string label(const SettingsPanel& p, SettingsAction a) { return p.labelOf(a, uiText()); }
};

namespace {

/** Throws an exception with the expression and line number if the condition is false. */
#define CHECK(expr)                                                                                  \
    do {                                                                                             \
        if (!(expr)) throw std::runtime_error(std::string(#expr) + " (line " + std::to_string(__LINE__) + ")"); \
    } while (false)

/**
 * Checks that two numbers are about the same.
 * @param actual the actual value
 * @param expected the expected value
 * @param epsilon the allowed difference
 * @param line the calling line (shown on failure)
 */
void nearAt(double actual, double expected, double epsilon, int line) {
    if (std::fabs(actual - expected) < epsilon) return;
    char text[160];
    std::snprintf(text, sizeof(text), "near: %.6f != %.6f (line %d)", actual, expected, line);
    throw std::runtime_error(text);
}
#define NEAR(actual, expected) nearAt((actual), (expected), 1e-4, __LINE__)

/** A 3D vector. */
struct Vec3 {
    double x, y, z;
};

/**
 * Takes a column out of a transform (0 = the panel's right, 1 = up, 2 = out of the panel).
 * @param m the transform
 * @param col the column
 * @return the vector
 */
Vec3 column(const vr::HmdMatrix34_t& m, int col) {
    return {m.m[0][col], m.m[1][col], m.m[2][col]};
}

/**
 * Dot product.
 * @param a a vector
 * @param b a vector
 * @return a·b
 */
double dot(const Vec3& a, const Vec3& b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

/**
 * Makes a test transform from a position and the head panel's rotation (panelRotation).
 * @param yaw left and right (degrees)
 * @param pitch up and down (degrees)
 * @param roll rotation (degrees)
 * @param x position x (m)
 * @param y position y (m)
 * @param z position z (m)
 * @return the transform
 */
vr::HmdMatrix34_t makeTransform(double yaw, double pitch, double roll, double x, double y, double z) {
    double r[3][3];
    panelRotation(yaw, pitch, roll, r);
    vr::HmdMatrix34_t m {};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) m.m[row][col] = static_cast<float>(r[row][col]);
    }
    m.m[0][3] = static_cast<float>(x);
    m.m[1][3] = static_cast<float>(y);
    m.m[2][3] = static_cast<float>(z);
    return m;
}

/**
 * Returns the panel's rotation for the current attachment as a transform (head: panelRotation, wrist: wristTransform).
 * @param config the settings
 * @return the transform (position 0)
 */
vr::HmdMatrix34_t currentRotation(const Config& config) {
    if (config.attachment == Attachment::Head) return makeTransform(config.yawDeg, config.pitchDeg, config.rollDeg, 0, 0, 0);
    WristPose pose = selectedWrist(config);
    pose.x = pose.y = pose.z = 0;
    return wristTransform(pose);
}

/**
 * Checks that one press of each facing button turns the panel the agreed way about its own axes (the same for head and wrists).
 * ↑ up: the front toward the panel's upper side, → right: toward its right, ⟲ rotate left: the top toward its left (counterclockwise).
 * Yaw turns about the parent's upright axis (head: the HMD's up, wrist: the flat panel's top), so it is checked at tilt 0 (wrist: -90).
 * @param config the settings (attachment and facing now, with roll at 0)
 * @param line the calling line
 */
void checkRotationConvention(Config config, int line) {
    const double step = 5.0;
    const double c = std::cos(step * M_PI / 180.0);
    const double s = std::sin(step * M_PI / 180.0);
    const auto before = currentRotation(config);
    const Vec3 right = column(before, 0), up = column(before, 1), normal = column(before, 2);

    Config pitched = config;
    if (!applySettingsAction(SettingsAction::PitchUp, pitched, step)) throw std::runtime_error("PitchUp (line " + std::to_string(line) + ")");
    const Vec3 n1 = column(currentRotation(pitched), 2);
    nearAt(dot(n1, normal), c, 1e-4, line);
    nearAt(dot(n1, up), s, 1e-4, line);

    Config yawed = config;
    if (!applySettingsAction(SettingsAction::YawRight, yawed, step)) throw std::runtime_error("YawRight (line " + std::to_string(line) + ")");
    const Vec3 n2 = column(currentRotation(yawed), 2);
    nearAt(dot(n2, normal), c, 1e-4, line);
    nearAt(dot(n2, right), s, 1e-4, line);

    Config rolled = config;
    if (!applySettingsAction(SettingsAction::RollLeft, rolled, step)) throw std::runtime_error("RollLeft (line " + std::to_string(line) + ")");
    const auto after = currentRotation(rolled);
    nearAt(dot(column(after, 2), normal), 1.0, 1e-4, line);  // the front faces the same way
    nearAt(dot(column(after, 1), up), c, 1e-4, line);
    nearAt(dot(column(after, 1), right), -s, 1e-4, line);   // the top goes left = counterclockwise
}

/** Position and facing math, the fade, tracking checks. */
void geometry() {
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount] {};
    CHECK(!wristTrackingValid(vr::k_unTrackedDeviceIndexInvalid, poses));
    CHECK(!wristTrackingValid(1, poses));
    poses[0].bDeviceIsConnected = poses[0].bPoseIsValid = true;
    poses[1].bDeviceIsConnected = poses[1].bPoseIsValid = true;
    CHECK(wristTrackingValid(1, poses));
    poses[1].bPoseIsValid = false;
    CHECK(!wristTrackingValid(1, poses));
    poses[1].bPoseIsValid = true;
    poses[0].bDeviceIsConnected = false;
    CHECK(!wristTrackingValid(1, poses));

    // 1 when it faces the head, 1 up to 45° (75 - 30), half at 60°, 0 from 75°
    const auto head = makeTransform(0, 0, 0, 0, 0, 0);
    NEAR(wristFacingAlpha(makeTransform(0, 0, 0, 0, 0, -0.5), head, 45, 75), 1);
    NEAR(wristFacingAlpha(makeTransform(45, 0, 0, 0, 0, -0.5), head, 45, 75), 1);
    NEAR(wristFacingAlpha(makeTransform(60, 0, 0, 0, 0, -0.5), head, 45, 75), 0.5);
    NEAR(wristFacingAlpha(makeTransform(90, 0, 0, 0, 0, -0.5), head, 45, 75), 0);
    NEAR(wristFacingAlpha(makeTransform(180, 0, 0, 0, 0, -0.5), head, 45, 75), 0);
    NEAR(wristFacingAlpha(head, head, 45, 75), 0);  // overlaps the head
    // the same when everything moves (controller and head together)
    const auto world = makeTransform(41, 17, -22, 2, 3, 4);
    NEAR(wristFacingAlpha(composeTransform(world, makeTransform(60, 0, 0, 0, 0, -0.5)), composeTransform(world, head), 45, 75),
         0.5);

    // A wrist's default (pitch -90): the front faces the controller's +y, the panel's top its -z, the right side +x
    const auto wrist = wristTransform(WristPose());
    NEAR(wrist.m[0][2], 0);
    NEAR(wrist.m[1][2], 1);
    NEAR(wrist.m[2][2], 0);
    NEAR(wrist.m[2][1], -1);
    NEAR(wrist.m[0][0], 1);
    NEAR(wrist.m[0][3], 0);
    NEAR(wrist.m[1][3], 0.05);
    NEAR(wrist.m[2][3], 0.08);
    // At wrist pitch -180 the front faces the controller's +z and the top +y
    WristPose standing;
    standing.pitch = -180;
    const auto stand = wristTransform(standing);
    NEAR(stand.m[2][2], 1);
    NEAR(stand.m[1][1], 1);

    // The facing buttons work the same for the head and the wrists (at the default, and turned left and right)
    Config c;
    c.attachment = Attachment::Head;
    checkRotationConvention(c, __LINE__);
    c.yawDeg = -30;
    checkRotationConvention(c, __LINE__);
    c.attachment = Attachment::LeftWrist;
    checkRotationConvention(c, __LINE__);
    c.leftWrist.yaw = 25;
    checkRotationConvention(c, __LINE__);
    c.attachment = Attachment::RightWrist;
    checkRotationConvention(c, __LINE__);
    // However it is turned, a wrist's rotation is "the head panel's rotation, applied to the flat panel (pitch -90)":
    // wristTransform(yaw, pitch, roll) = base · panelRotation(yaw, pitch + 90, roll)
    const auto base = wristTransform(WristPose());
    const double samples[][3] = {{-30, -70, 12}, {140, -165, -80}, {5, -10, 179}, {-90, -90, 45}};
    for (const auto& sample : samples) {
        WristPose pose;
        pose.x = pose.y = pose.z = 0;
        pose.yaw = sample[0];
        pose.pitch = sample[1];
        pose.roll = sample[2];
        const auto wristRot = wristTransform(pose);
        const auto headRot = makeTransform(sample[0], sample[1] + 90, sample[2], 0, 0, 0);
        const auto expected = composeTransform(base, headRot);
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) NEAR(wristRot.m[row][col], expected.m[row][col]);
        }
    }

    // The fade is smooth over time (at any interval)
    double alpha = 0;
    for (int i = 0; i < 60; ++i) {
        const double next = smoothWristAlpha(alpha, 1, 1.0 / 60);
        CHECK(next >= alpha && next <= 1);
        alpha = next;
    }
    NEAR(alpha, smoothWristAlpha(0, 1, 1));
    CHECK(smoothWristAlpha(1, 0, 0.2) < 0.1);
}

/**
 * Nudging on a wrist follows the panel's own axes: up moves 1cm toward the panel's top, right toward its right, Closer out of it
 * (toward the viewer). Checked at the default facing and some others. Controller coordinates are what is saved.
 */
void panelAxisNudges() {
    const double poses[][3] = {{0, -90, 0}, {30, -60, 20}, {-45, -135, -70}, {170, -10, 95}, {0, -180, 0}};
    const struct {
        SettingsAction action;
        int axis;
        double sign;
    } moves[] = {
        {SettingsAction::MoveRight, 0, 1}, {SettingsAction::MoveLeft, 0, -1}, {SettingsAction::MoveUp, 1, 1},
        {SettingsAction::MoveDown, 1, -1}, {SettingsAction::MoveNear, 2, 1},  {SettingsAction::MoveFar, 2, -1},
    };
    for (const auto& angles : poses) {
        for (const auto& move : moves) {
            Config c;
            c.attachment = Attachment::RightWrist;
            c.rightWrist.yaw = angles[0];
            c.rightWrist.pitch = angles[1];
            c.rightWrist.roll = angles[2];
            const WristPose before = c.rightWrist;
            const auto axes = wristTransform(before);
            CHECK(applySettingsAction(move.action, c));
            const double delta[3] = {c.rightWrist.x - before.x, c.rightWrist.y - before.y, c.rightWrist.z - before.z};
            for (int i = 0; i < 3; ++i) {
                // They are rounded to 1mm, so each axis may be 0.6mm off
                nearAt(delta[i], move.sign * 0.01 * axes.m[i][move.axis], 0.0006, __LINE__);
            }
            // the facing stays
            NEAR(c.rightWrist.yaw, before.yaw);
            NEAR(c.rightWrist.pitch, before.pitch);
            NEAR(c.rightWrist.roll, before.roll);
        }
    }
    // At the default facing, right is the controller's +x (as in the version before)
    Config c;
    c.attachment = Attachment::LeftWrist;
    CHECK(applySettingsAction(SettingsAction::MoveRight, c));
    NEAR(c.leftWrist.x, 0.01);
    NEAR(c.leftWrist.y, 0.05);
    NEAR(c.leftWrist.z, 0.08);
    // kept within ±50cm
    c.leftWrist.x = 0.495;
    CHECK(applySettingsAction(SettingsAction::MoveRight, c));
    NEAR(c.leftWrist.x, 0.5);
    CHECK(!applySettingsAction(SettingsAction::MoveRight, c));
}

/** How often it checks, to save CPU, and that nothing jumps after a long interval. */
void pollScheduling() {
    NEAR(wristPollInterval(1, 1), kWristPollSteadySec);      // fully shown
    NEAR(wristPollInterval(0, 0), kWristPollSteadySec);      // fully gone
    NEAR(wristPollInterval(0.3, 1), kWristPollFadeSec);      // during the fade
    NEAR(wristPollInterval(0.6, 0.6), kWristPollFadeSec);    // the angle is inside the fade
    CHECK(kWristPollFadeSec >= 1.0 / 30.0 - 1e-9);           // 30Hz at most, even when checking often
    CHECK(kWristPollSteadySec <= 0.1 + 1e-9);                // notices lost tracking within 0.1 s

    WristFadeState fade;
    fade.update(true, true, 1, 1, 10.0);
    for (int i = 1; i <= 60; ++i) fade.update(true, true, 1, 1, 10.0 + i * kWristPollFadeSec);
    CHECK(fade.alpha() > 0.99);
    // If the target drops to 0 while fully shown (checked every 0.1 s), one step still moves only 1/30 s on
    const double t = 10.0 + 60 * kWristPollFadeSec + kWristPollSteadySec;
    const double first = fade.update(true, true, 1, 0, t);
    CHECK(first > 0.6 && first < 0.7);  // a full 0.1 s would drop it to 0.29
    // lost tracking gives 0 at once, without a fade
    NEAR(fade.update(true, false, 1, 1, t + 0.1), 0);
}

/** Retrying refused actions, and where the fade starts after changing the attachment or coming back. */
void placementRecovery() {
    WristFadeState fade;
    NEAR(fade.update(false, true, 0, 1, 1), 1);    // the head is 1 at once
    NEAR(fade.update(true, true, 1, 1, 61), 0);    // changed to a wrist: starts from 0 (the time from 60 s ago doesn't make it jump)
    const double firstStep = fade.update(true, true, 1, 1, 61 + 1.0 / 60);
    CHECK(firstStep > 0 && firstStep < 0.25);
    NEAR(fade.update(true, true, 2, 1, 100), 0);   // changed to the other hand a while later
    CHECK(fade.update(true, true, 2, 1, 100.1) > 0);
    NEAR(fade.update(true, false, 2, 1, 101), 0);  // tracking lost, or switched off
    NEAR(fade.update(true, true, 2, 1, 150), 0);   // starts from 0 when it is back, too
    CHECK(fade.update(true, true, 2, 1, 150.1) > 0);
    NEAR(fade.update(false, true, 0, 1, 151), 1);  // the head at once

    /** Stands in for OpenVR (can refuse a set number of times). */
    struct FakeOverlay {
        double alpha = 0;
        bool shown = false;
        int failAlpha = 0, failShow = 0, failHide = 0;
        int alphaCalls = 0, showCalls = 0, hideCalls = 0;
        /**
         * Takes the opacity.
         * @param value the opacity
         * @return true if accepted
         */
        bool setAlpha(double value) {
            ++alphaCalls;
            if (failAlpha > 0) {
                --failAlpha;
                return false;
            }
            alpha = value;
            return true;
        }
        /**
         * Takes the visibility.
         * @param show true to show
         * @return true if accepted
         */
        bool setVisible(bool show) {
            int& failures = show ? failShow : failHide;
            if (show) ++showCalls; else ++hideCalls;
            if (failures > 0) {
                --failures;
                return false;
            }
            shown = show;
            return true;
        }
    } backend;
    PanelPresentationState state;
    /**
     * Applies the opacity.
     */
    const auto apply = [&](double alpha) {
        return state.apply(alpha, [&](double value) { return backend.setAlpha(value); },
                           [&](bool show) { return backend.setVisible(show); });
    };
    backend.failShow = 1;
    CHECK(apply(0.9));
    CHECK(!backend.shown);
    CHECK(!apply(0.9));
    CHECK(backend.shown && backend.showCalls == 2);
    for (int i = 0; i < 120; ++i) CHECK(!apply(0.9));
    CHECK(backend.showCalls == 2 && backend.alphaCalls == 1);  // what worked isn't passed again

    backend.failHide = 1;
    CHECK(apply(0));
    CHECK(backend.shown);
    NEAR(backend.alpha, 0);
    CHECK(!apply(0));
    CHECK(!backend.shown && backend.hideCalls == 2);

    backend.failAlpha = 1;
    CHECK(apply(0.9));
    CHECK(!backend.shown);  // if the opacity is refused, it isn't shown with the old one
    CHECK(!apply(0.9));
    CHECK(backend.shown);
    NEAR(backend.alpha, 0.9);

    backend.failAlpha = 1;
    CHECK(apply(0));
    CHECK(!backend.shown);  // even if opacity 0 is refused, hiding is tried
    CHECK(!apply(0));
    NEAR(backend.alpha, 0);

    backend.failShow = 100;
    for (int i = 0; i < 100; ++i) CHECK(apply(0.9));  // being refused again and again doesn't break the remembered state
    CHECK(!backend.shown);
    CHECK(!apply(0.9));
    CHECK(backend.shown);
    backend.failAlpha = 1;
    CHECK(apply(0.4));
    NEAR(backend.alpha, 0.9);
    CHECK(!apply(0.9));  // the target is back at the last accepted value
    NEAR(backend.alpha, 0.9);
}

/** The clock's text. */
void clockCases() {
    std::tm t {};
    CHECK(formatClock(t, 12) == "12:00 AM");
    CHECK(formatClock(t, 24) == "00:00");
    t.tm_hour = 12;
    t.tm_min = 5;
    CHECK(formatClock(t, 12) == "12:05 PM");
    t.tm_hour = 23;
    t.tm_min = 59;
    CHECK(formatClock(t, 12) == "11:59 PM");
    CHECK(formatClock(t, 24) == "23:59");
    CHECK(formatClock(t, 0).empty());
}

/**
 * Applying settings, and reading and writing the settings file.
 * @param file a temporary settings file's path
 */
void configuration(const std::string& file) {
    Config c;
    std::vector<std::string> warnings;
    std::string error;
    {
        std::ofstream out(file);
        out << R"({"visible":false,"position":{"x":0.2,"y":-0.1,"z":-0.7}})";
    }
    CHECK(loadConfig(file, c, warnings, error));
    CHECK(c.attachment == Attachment::Head && !c.visible);
    NEAR(c.posX, 0.2);
    CHECK(c.clockFormat == 24 && c.wristFade);
    NEAR(c.wristFadeEndDeg, 75);

    // head: the position cross moves 2cm, Closer / Farther 5cm in the same direction
    CHECK(applySettingsAction(SettingsAction::MoveRight, c));
    NEAR(c.posX, 0.22);
    CHECK(applySettingsAction(SettingsAction::MoveNear, c));
    NEAR(c.posZ, -0.65);
    const WristPose standard;
    CHECK(!(c.leftWrist != standard) && !(c.rightWrist != standard));

    // Left hand: the same buttons move 1cm along the panel's own axes, and only the left hand's values. At the default facing
    // (pitch -90) the panel's right = the controller's +x, up = -z, out of the panel (Closer) = +y
    CHECK(applySettingsAction(SettingsAction::AttachLeft, c));
    const double headX = c.posX, headZ = c.posZ;
    CHECK(applySettingsAction(SettingsAction::MoveRight, c));
    CHECK(applySettingsAction(SettingsAction::MoveUp, c));
    CHECK(applySettingsAction(SettingsAction::MoveNear, c));
    CHECK(applySettingsAction(SettingsAction::MoveFar, c));
    CHECK(applySettingsAction(SettingsAction::MoveFar, c));
    NEAR(c.leftWrist.x, 0.01);
    NEAR(c.leftWrist.y, 0.04);
    NEAR(c.leftWrist.z, 0.07);
    CHECK(applySettingsAction(SettingsAction::PitchDown, c));  // in steps of 1°
    NEAR(c.leftWrist.pitch, -91);
    NEAR(c.posX, headX);
    NEAR(c.posZ, headZ);
    const WristPose left = c.leftWrist;

    // right hand: the left hand's values stay
    CHECK(applySettingsAction(SettingsAction::AttachRight, c));
    CHECK(applySettingsAction(SettingsAction::MoveDown, c));
    CHECK(applySettingsAction(SettingsAction::YawRight, c, 5));
    NEAR(c.rightWrist.z, 0.09);  // ↓ down = the opposite of the panel's up = the controller's +z
    NEAR(c.rightWrist.yaw, 5);
    CHECK(!(c.leftWrist != left));

    // the head's and the wrists' rotations don't affect each other
    const WristPose right = c.rightWrist;
    CHECK(applySettingsAction(SettingsAction::AttachHead, c));
    CHECK(applySettingsAction(SettingsAction::PitchUp, c, 5));
    CHECK(applySettingsAction(SettingsAction::YawRight, c, 5));
    CHECK(applySettingsAction(SettingsAction::RollLeft, c));
    NEAR(c.pitchDeg, 5);
    NEAR(c.yawDeg, 5);
    NEAR(c.rollDeg, 1);
    CHECK(!(c.rightWrist != right) && !(c.leftWrist != left));
    CHECK(applySettingsAction(SettingsAction::AttachRight, c));
    CHECK(applySettingsAction(SettingsAction::PitchUp, c, 5));
    CHECK(applySettingsAction(SettingsAction::RollRight, c, 5));
    NEAR(c.rightWrist.pitch, right.pitch + 5);
    NEAR(c.rightWrist.roll, -5);
    NEAR(c.pitchDeg, 5);
    NEAR(c.rollDeg, 1);
    CHECK(!(c.leftWrist != left));

    // The same button changes the same value the same way for the left and right hand
    for (const SettingsAction action :
         {SettingsAction::MoveLeft, SettingsAction::MoveRight, SettingsAction::MoveUp, SettingsAction::MoveDown,
          SettingsAction::MoveNear, SettingsAction::MoveFar, SettingsAction::YawLeft, SettingsAction::YawRight,
          SettingsAction::PitchUp, SettingsAction::PitchDown, SettingsAction::RollLeft, SettingsAction::RollRight}) {
        Config hands;
        hands.attachment = Attachment::LeftWrist;
        CHECK(applySettingsAction(action, hands, 5));
        hands.attachment = Attachment::RightWrist;
        CHECK(applySettingsAction(action, hands, 5));
        CHECK(!(hands.leftWrist != hands.rightWrist));
    }

    // Default wrist position: only the selected hand goes back to the default
    CHECK(applySettingsAction(SettingsAction::PresetWrist, c));
    CHECK(!(c.rightWrist != standard));
    CHECK(!(c.leftWrist != left));
    CHECK(!applySettingsAction(SettingsAction::PresetWrist, c));  // already the default, so nothing changes

    // Saves and reads back (the new keys too, with no warning about unknown keys)
    c.updateCheck = false;
    c.clockFormat = 12;
    c.wristFade = false;
    c.wristFadeEndDeg = 80;
    c.wristFadeStartDeg = 65;
    CHECK(saveConfig(file, c, error));
    Config roundTrip;
    warnings.clear();
    CHECK(loadConfig(file, roundTrip, warnings, error));
    CHECK(warnings.empty());
    CHECK(roundTrip.attachment == Attachment::RightWrist && roundTrip.clockFormat == 12);
    CHECK(!(roundTrip.leftWrist != c.leftWrist) && !(roundTrip.rightWrist != c.rightWrist));
    CHECK(!roundTrip.wristFade);
    NEAR(roundTrip.wristFadeEndDeg, 80);
    NEAR(roundTrip.wristFadeStartDeg, 65);
    CHECK(!roundTrip.updateCheck);
    NEAR(roundTrip.pitchDeg, 5);
    NEAR(roundTrip.yawDeg, 5);
    NEAR(roundTrip.rollDeg, 1);
    NEAR(roundTrip.posZ, headZ);

    // Values out of range or of the wrong type give a warning and are clamped (a wrist's pitch is -180 to 0)
    {
        std::ofstream out(file);
        out << R"({"attachment":"bad","clock_format":12.5,"left_wrist":{"x":9,"pitch":-300},)"
            << R"("right_wrist":{"pitch":20,"roll":400,"w":1},"wrist_fade_end_deg":3})";
    }
    warnings.clear();
    CHECK(loadConfig(file, c, warnings, error));
    CHECK(warnings.size() >= 7);
    CHECK(c.attachment == Attachment::Head && c.clockFormat == 24);
    NEAR(c.leftWrist.x, 0.5);
    NEAR(c.leftWrist.pitch, -180);
    NEAR(c.rightWrist.pitch, 0);
    NEAR(c.rightWrist.roll, 180);
    NEAR(c.wristFadeEndDeg, 5);
    NEAR(c.wristFadeStartDeg, 0);

    // A wrist's position stops at ±50cm, its pitch at -180 and 0
    CHECK(applySettingsAction(SettingsAction::AttachLeft, c));
    CHECK(!applySettingsAction(SettingsAction::MoveRight, c));
    NEAR(c.leftWrist.x, 0.5);
    CHECK(!applySettingsAction(SettingsAction::PitchDown, c, 5));
    NEAR(c.leftWrist.pitch, -180);
    CHECK(applySettingsAction(SettingsAction::AttachRight, c));
    CHECK(!applySettingsAction(SettingsAction::PitchUp, c, 5));
    NEAR(c.rightWrist.pitch, 0);
    // The fade's two knobs: 5 degrees a notch, never closer than one notch, nothing while the fade is off
    const auto knob = [](SettingsAction first, int k) { return static_cast<SettingsAction>(static_cast<int>(first) + k); };
    c.wristFade = true;
    c.wristFadeStartDeg = 10;
    c.wristFadeEndDeg = 40;
    CHECK(applySettingsAction(knob(SettingsAction::FadeStart0, 4), c));
    NEAR(c.wristFadeStartDeg, 20);
    NEAR(c.wristFadeEndDeg, 40);
    CHECK(applySettingsAction(knob(SettingsAction::FadeStart0, 18), c));
    NEAR(c.wristFadeStartDeg, 35);
    CHECK(applySettingsAction(knob(SettingsAction::FadeEnd0, 18), c));
    NEAR(c.wristFadeEndDeg, 90);
    NEAR(c.wristFadeStartDeg, 35);
    CHECK(applySettingsAction(knob(SettingsAction::FadeEnd0, 0), c));
    NEAR(c.wristFadeEndDeg, 40);
    c.wristFade = false;
    CHECK(!applySettingsAction(knob(SettingsAction::FadeStart0, 0), c));
    c.wristFade = true;
    // A narrow and a wide band, and a file from before the start had its own key
    const auto head2 = makeTransform(0, 0, 0, 0, 0, 0);
    NEAR(wristFacingAlpha(makeTransform(10, 0, 0, 0, 0, -0.5), head2, 10, 15), 1);
    NEAR(wristFacingAlpha(makeTransform(15, 0, 0, 0, 0, -0.5), head2, 10, 15), 0);
    NEAR(wristFacingAlpha(makeTransform(45, 0, 0, 0, 0, -0.5), head2, 0, 90), 0.5);
    {
        std::ofstream out(file);
        out << R"({"wrist_fade_end_deg":40})";
    }
    Config older;
    warnings.clear();
    CHECK(loadConfig(file, older, warnings, error) && warnings.empty());
    NEAR(older.wristFadeStartDeg, 10);
    {
        std::ofstream out(file);
        out << R"({"wrist_fade_start_deg":60,"wrist_fade_end_deg":40})";
    }
    CHECK(loadConfig(file, older, warnings, error));
    NEAR(older.wristFadeStartDeg, 35);
    CHECK(!applySettingsAction(SettingsAction::Clock24, c));  // 24h already
    CHECK(applySettingsAction(SettingsAction::Clock12, c) && c.clockFormat == 12);
    CHECK(applySettingsAction(SettingsAction::ClockOff, c) && c.clockFormat == 0);

    // The battery alerts: On, Low, Off, each switch on its own
    CHECK(!applySettingsAction(SettingsAction::AlertHeadsetOn, c));  // already On
    // The countdown's beep: its own switch and slider, which is dead while the switch is off
    const auto countdownLevel = [](int notch) { return static_cast<SettingsAction>(static_cast<int>(SettingsAction::AlertLevel0) + 30 + notch); };
    CHECK(c.alertCountdown && c.alertCountdownVolume == 80);
    CHECK(countdownLevel(4) == SettingsAction::AlertLevelLast);
    CHECK(applySettingsAction(countdownLevel(1), c) && c.alertCountdownVolume == 40 && c.alertUnstableChargerVolume == 100);
    CHECK(applySettingsAction(SettingsAction::AlertCountdownOff, c) && !c.alertCountdown);
    CHECK(!applySettingsAction(countdownLevel(4), c) && c.alertCountdownVolume == 40);
    CHECK(applySettingsAction(SettingsAction::AlertCountdownOn, c) && c.alertCountdown);
    CHECK(applySettingsAction(SettingsAction::AlertHeadsetLow, c));
    CHECK(c.alertHeadsetBattery && c.alertHeadsetBatteryLowOnly && !c.alertControllerBatteryLowOnly);
    CHECK(!applySettingsAction(SettingsAction::AlertHeadsetLow, c));
    CHECK(applySettingsAction(SettingsAction::AlertHeadsetOff, c));
    CHECK(!c.alertHeadsetBattery && !c.alertHeadsetBatteryLowOnly);
    CHECK(applySettingsAction(SettingsAction::AlertControllersLow, c));
    CHECK(c.alertControllerBattery && c.alertControllerBatteryLowOnly);
    CHECK(applySettingsAction(SettingsAction::AlertControllersOn, c));
    CHECK(c.alertControllerBattery && !c.alertControllerBatteryLowOnly);

    // broken JSON keeps the settings from before
    {
        std::ofstream out(file);
        out << "{invalid";
    }
    const WristPose before = c.leftWrist;
    CHECK(!loadConfig(file, c, warnings, error));
    CHECK(!(before != c.leftWrist));

    // Reset: attachment, both hands, fade on tilt and the clock go back too
    c.floorRing = false;
    c.popoutsStay = true;
    c.colorGpu = 0x123456;
    resetDisplaySettings(c);
    CHECK(c.popoutsStay && c.colorGpu == 0x123456);
    CHECK(!c.floorRing);  // on the Options page, not this one
    CHECK(c.attachment == Attachment::Head && c.clockFormat == 24 && c.wristFade);
    CHECK(!(c.leftWrist != standard) && !(c.rightWrist != standard));
    NEAR(c.pitchDeg, 0);
    NEAR(c.yawDeg, 0);
    NEAR(c.rollDeg, 0);
}

/**
 * The performance panel's height: with the clock it is one General clock row taller, without it (0) one row (22 px) less.
 * The default layout has one column, so the width stays 512.
 * @param directory a temporary folder for the PNGs
 */
void panelHeights(const std::string& directory) {
    Config c;
    FontSet fonts;
    fonts.load(c.fontPath, c.boldFontPath);
    frame_perf_overlay::GridRenderer renderer(fonts);
    // This checks that the height changes by the clock's row, so all default widgets are drawn in one column
    frame_perf_overlay::Layout oneColumn = frame_perf_overlay::defaultLayout();
    for (size_t i = 1; i < oneColumn.columns.size(); ++i) {
        for (const auto& w : oneColumn.columns[i].widgets) oneColumn.columns[0].widgets.push_back(w);
    }
    oneColumn.columns.resize(1);
    renderer.setLayout(oneColumn);
    frame_perf_overlay::MetricStore store;
    int withClock = 0;
    for (const int format : {24, 12, 0}) {
        frame_perf_overlay::WidgetContext ctx;
        ctx.store = &store;
        ctx.now = 1.0;
        ctx.clockFormat = format;
        renderer.updateGeometry(ctx);
        renderer.render(ctx);
        const int width = renderer.geometry().textureWidth;
        const int height = renderer.geometry().textureHeight;
        if (format == 24) withClock = height;
        const int expected = format != 0 ? withClock : withClock - 22;
        CHECK(width == 512 && height == expected);
        CHECK(renderer.toRgba().size() == static_cast<size_t>(width) * static_cast<size_t>(height) * 4u);
        // the PNG is as high as the visible part
        const std::string path = directory + "/panel-" + std::to_string(format) + ".png";
        CHECK(renderer.writePng(path));
        cairo_surface_t* png = cairo_image_surface_create_from_png(path.c_str());
        CHECK(cairo_image_surface_get_width(png) == 512 && cairo_image_surface_get_height(png) == expected);
        cairo_surface_destroy(png);
    }
}

/** Where a button should be (px in the settings panel's image). */
struct ExpectedButton {
    SettingsAction action;
    double x, y, w, h;
};

/**
 * One pixel's color (RGB).
 * @param rgba the settings panel's non-premultiplied RGBA
 * @param width the image's width
 * @param x px from the left edge
 * @param y px from the top edge
 * @return 0xRRGGBB
 */
unsigned pixel(const std::vector<uint8_t>& rgba, int width, double x, double y) {
    const size_t i = (static_cast<size_t>(y) * width + static_cast<size_t>(x)) * 4;
    return (static_cast<unsigned>(rgba[i]) << 16) | (static_cast<unsigned>(rgba[i + 1]) << 8) | rgba[i + 2];
}

/**
 * Makes a color 0xRRGGBB.
 * @param c the color
 * @return 0xRRGGBB
 */
unsigned hex(Color c) {
    return (static_cast<unsigned>(std::lround(c.r * 255)) << 16) | (static_cast<unsigned>(std::lround(c.g * 255)) << 8) |
           static_cast<unsigned>(std::lround(c.b * 255));
}

/**
 * Checks that pressing any button's middle gives its action, that a button is drawn there (not the card's color),
 * and that just above it is still the card's ground (outside the button). Finds a hit test that doesn't match the look.
 * @param panel the settings panel (after drawing)
 * @param buttons the expected buttons
 * @param now the time of the press
 */
void checkButtons(SettingsPanel& panel, const std::vector<ExpectedButton>& buttons, double now) {
    const std::vector<uint8_t> rgba = panel.toRgba();
    for (const auto& b : buttons) {
        const std::string where = " at (" + std::to_string(static_cast<int>(b.x)) + ", " + std::to_string(static_cast<int>(b.y)) + ")";
        // Look: just inside the left edge is the button (its ground or the accent), just above and below is the card's ground
        const unsigned inside = pixel(rgba, panel.width(), b.x + 3, b.y + b.h / 2);
        if (inside == hex(kCard) || inside == hex(kBg)) throw std::runtime_error("button not drawn" + where);
        if (pixel(rgba, panel.width(), b.x + b.w / 2, b.y - 4) != hex(kCard)) throw std::runtime_error("above not card" + where);
        if (pixel(rgba, panel.width(), b.x + b.w / 2, b.y + b.h + 4) != hex(kCard)) throw std::runtime_error("below not card" + where);
        // Hit test: the middle, and just inside the edges
        const SettingsAction centre = panel.pointerDown(b.x + b.w / 2, b.y + b.h / 2, now);
        if (centre != b.action && b.action != SettingsAction::AngleStep1 && b.action != SettingsAction::AngleStep5) {
            throw std::runtime_error("hit test" + where);
        }
        if (panel.pointerDown(b.x + 2, b.y + 2, now) != centre) throw std::runtime_error("hit edge" + where);
        if (centre != SettingsAction::None && panel.pointerDown(b.x + b.w / 2, b.y - 3, now) == centre) {
            throw std::runtime_error("hit above" + where);
        }
    }
    panel.pointerLeave();
}

/**
 * The settings panel: no separate screens, the attachment switch, and the cross and facing buttons in the same place for all.
 * @param directory a temporary folder for the PNGs
 */
void controls(const std::string& directory) {
    Config c;
    FontSet fonts;
    fonts.load(c.fontPath, c.boldFontPath);
    SettingsPanel panel(fonts);
    const AutostartStatus service {AutostartStatus::State::Enabled, false, false};
    CHECK(panel.width() == 1600 && panel.height() <= 760);

    // Buttons in the same place for every attachment
    const std::vector<ExpectedButton> common = {
        // panel
        {SettingsAction::ShowOn, 168, 188, 130, 68}, {SettingsAction::ShowOff, 298, 188, 130, 68},
        {SettingsAction::SizeDown, 168, 267, 84, 68}, {SettingsAction::SizeUp, 372, 267, 84, 68},
        {SettingsAction::AlphaDown, 168, 346, 84, 68}, {SettingsAction::AlphaUp, 372, 346, 84, 68},
        {SettingsAction::ClockOff, 168, 425, 96, 68}, {SettingsAction::Clock12, 264, 425, 96, 68},
        {SettingsAction::Clock24, 360, 425, 96, 68}, {SettingsAction::Reset, 168, 504, 288, 68},
        // position: attachment, cross, Closer / Farther
        {SettingsAction::AttachHead, 630, 188, 102.5, 68}, {SettingsAction::AttachLeft, 732.5, 188, 102.5, 68},
        {SettingsAction::AttachRight, 835, 188, 102.5, 68}, {SettingsAction::AttachDetached, 937.5, 188, 102.5, 68},
        {SettingsAction::MoveUp, 637, 425, 106, 68}, {SettingsAction::MoveLeft, 520, 504, 106, 68},
        {SettingsAction::MoveDown, 637, 504, 106, 68}, {SettingsAction::MoveRight, 754, 504, 106, 68},
        {SettingsAction::MoveNear, 870, 425, 170, 68}, {SettingsAction::MoveFar, 870, 504, 170, 68},
        // facing: cross and step
        {SettingsAction::RollLeft, 1104, 188, 142, 68}, {SettingsAction::PitchUp, 1257, 188, 142, 68},
        {SettingsAction::RollRight, 1410, 188, 142, 68}, {SettingsAction::YawLeft, 1104, 267, 142, 68},
        {SettingsAction::PitchDown, 1257, 267, 142, 68}, {SettingsAction::YawRight, 1410, 267, 142, 68},
        {SettingsAction::AngleStep1, 1104, 346, 224, 68}, {SettingsAction::AngleStep5, 1328, 346, 224, 68},
    };
    const std::vector<ExpectedButton> headOnly = {
        {SettingsAction::PresetLeftTop, 520, 267, 166, 68}, {SettingsAction::PresetRightTop, 874, 267, 166, 68},
        {SettingsAction::PresetLeftBottom, 520, 346, 166, 68}, {SettingsAction::PresetCenterBottom, 697, 346, 166, 68},
        {SettingsAction::PresetRightBottom, 874, 346, 166, 68},
        {SettingsAction::FaceMe, 1104, 425, 218.5, 68}, {SettingsAction::FaceForward, 1333.5, 425, 218.5, 68},
    };
    const std::vector<ExpectedButton> wristOnly = {
        {SettingsAction::PresetWrist, 520, 267, 520, 68},
        {SettingsAction::FadeOn, 1292, 425, 130, 68}, {SettingsAction::FadeOff, 1422, 425, 130, 68},
    };

    {
        c = Config();
        const std::string code = "en";
        // head
        panel.render(c, service, {});
        checkButtons(panel, common, 1);
        checkButtons(panel, headOnly, 1);
        CHECK(panel.pointerDown(780, 301, 1) == SettingsAction::None);   // the top row's middle is empty
        CHECK(panel.pointerDown(1200, 538, 1) == SettingsAction::None);  // the facing card's bottom row is empty
        panel.pointerLeave();
        panel.render(c, service, {});
        CHECK(panel.writePng(directory + "/head-" + code + ".png"));
        // Left and right hand: the same cross and facing buttons, only the position buttons and the last rows change
        for (const SettingsAction attach : {SettingsAction::AttachLeft, SettingsAction::AttachRight}) {
            CHECK(panel.pointerDown(attach == SettingsAction::AttachLeft ? 783 : 886, 222, 2) == attach);
            CHECK(applySettingsAction(attach, c));
            panel.pointerLeave();
            panel.render(c, service, {});
            checkButtons(panel, common, 3);
            checkButtons(panel, wristOnly, 3);
            CHECK(panel.pointerDown(1200, 459, 3) == SettingsAction::None);  // there is no Face me
            CHECK(panel.pointerDown(600, 380, 3) == SettingsAction::None);   // the head's position buttons aren't there
            // The fade slider (45 to 75 degrees): a press takes the nearer knob, a drag keeps it past the other one
            const auto x = [](int k) { return 1122 + k * 412.0 / 18; };
            const auto is = [](SettingsAction first, int k) { return static_cast<SettingsAction>(static_cast<int>(first) + k); };
            CHECK(panel.pointerDown(x(2), 538, 3) == is(SettingsAction::FadeStart0, 2));
            panel.pointerMove(x(17), 538);
            CHECK(panel.takeDrag() == is(SettingsAction::FadeStart0, 17));
            CHECK(panel.holding());  // not saved yet
            panel.pointerMove(x(17), 200);  // off the slider: nothing more
            CHECK(panel.takeDrag() == SettingsAction::None);
            panel.pointerUp(x(17), 200);
            CHECK(panel.pointerDown(x(14), 538, 3) == is(SettingsAction::FadeEnd0, 14));
            panel.pointerMove(x(0), 538);
            CHECK(panel.takeDrag() == is(SettingsAction::FadeEnd0, 0));
            panel.pointerUp(x(0), 538);
            CHECK(!panel.holding());  // let go: now it is saved
            panel.pointerLeave();
            panel.render(c, service, {});
            CHECK(panel.writePng(directory + "/" + (attach == SettingsAction::AttachLeft ? "left-" : "right-") + code + ".png"));
        }
        // Room: "bring it in front of me" and "face me"; the arrows and turn buttons stay where they are
        CHECK(applySettingsAction(SettingsAction::AttachDetached, c));
        panel.pointerLeave();
        panel.render(c, service, {});
        checkButtons(panel, common, 3);
        checkButtons(panel, {{SettingsAction::BringInFront, 520, 267, 520, 68}, {SettingsAction::FaceMe, 1104, 425, 448, 68}}, 3);
        CHECK(!applySettingsAction(SettingsAction::MoveLeft, c));  // nothing to move until it has been placed
        CHECK(panel.writePng(directory + "/room-" + code + ".png"));
        // back on the head, the head's buttons are back
        CHECK(applySettingsAction(SettingsAction::AttachHead, c));
        panel.render(c, service, {});
        checkButtons(panel, headOnly, 4);
    }

    CHECK(SettingsPanelTestAccess::label(panel, SettingsAction::SizeDown) == "−");
    CHECK(SettingsPanelTestAccess::label(panel, SettingsAction::AlphaDown) == "−");
    CHECK(SettingsPanelTestAccess::label(panel, SettingsAction::SizeUp) == "＋");
    CHECK(SettingsPanelTestAccess::label(panel, SettingsAction::AlphaUp) == "＋");

    // The step switch stays inside the panel
    c = Config();
    panel.render(c, service, {});
    CHECK(panel.pointerDown(1440, 380, 5) == SettingsAction::None);
    NEAR(panel.angleStepDeg(), 5);
    CHECK(panel.pointerDown(1200, 380, 5) == SettingsAction::None);
    NEAR(panel.angleStepDeg(), 1);

    // The update bar (new version, confirming) never takes the attachment, clock or facing buttons' presses
    frame_updater::UpdateStatus update;
    update.state = frame_updater::UpdateState::Available;
    update.current = "0.2.0";
    update.latest = "0.3.0";
    update.installable = true;
    c.attachment = Attachment::LeftWrist;
    panel.render(c, service, update);
    CHECK(panel.pointerDown(886, 222, 6) == SettingsAction::AttachRight);
    CHECK(panel.pointerDown(400, 459, 6) == SettingsAction::Clock24);
    panel.armUpdateConfirmForPreview();
    panel.render(c, service, update);
    CHECK(panel.pointerDown(1320, 222, 6) == SettingsAction::PitchUp);
    CHECK(panel.pointerDown(1340, 459, 6) == SettingsAction::FadeOn);
    panel.pointerLeave();
}

void roomPin(const std::string& directory) {
    vr::HmdMatrix34_t hmd {};
    hmd.m[0][0] = hmd.m[1][1] = hmd.m[2][2] = 1.0f;
    hmd.m[1][3] = 1.6f;
    Config c;
    c.attachment = Attachment::Detached;
    c.detachedPose = placeInFront(hmd);  // 40 cm ahead at eye height, facing back
    CHECK(c.detachedPose.valid);
    NEAR(c.detachedPose.m[0][3], 0.0);
    NEAR(c.detachedPose.m[1][3], 1.6);
    NEAR(c.detachedPose.m[2][3], -kDetachedFrontDistanceM);
    NEAR(c.detachedPose.m[2][2], 1.0);
    const double before = c.detachedPose.m[0][3];
    CHECK(applySettingsAction(SettingsAction::MoveRight, c));
    NEAR(c.detachedPose.m[0][3], before + kDetachedNudgeM);
    NEAR(c.posX, Config().posX);  // the head position is left alone

    std::string error;
    const std::string path = directory + "/room.json";
    CHECK(saveConfig(path, c, error));
    Config loaded;
    std::vector<std::string> warnings;
    CHECK(loadConfig(path, loaded, warnings, error));
    CHECK(loaded.attachment == Attachment::Detached && loaded.detachedPose.valid);
    NEAR(loaded.detachedPose.m[1][3], 1.6);

    // The laser drags it: the panel follows the controller, and stays put on release
    DetachedGrab grab;
    vr::HmdMatrix34_t hand = hmd;
    const auto pose = [&hand](uint32_t, vr::HmdMatrix34_t& out) { out = hand; return true; };
    DetachedPose at = c.detachedPose;
    stepGrab(grab, {{true, 1}}, false, true, pose, at);
    hand.m[0][3] += 0.5f;
    CHECK(stepGrab(grab, {}, false, true, pose, at).moved);
    NEAR(at.m[0][3], c.detachedPose.m[0][3] + 0.5);
    CHECK(stepGrab(grab, {{false, 1}}, false, true, pose, at).released);
    CHECK(!grab.active());
    CHECK(applySettingsAction(SettingsAction::Reset, c));
    CHECK(c.attachment == Attachment::Head && !c.detachedPose.valid);
}

}  // namespace

/**
 * Runs all tests.
 * @return 0 = all passed, 1 = failed, 2 = can't make the temporary folder
 */
int main() {
    char directory[] = "/tmp/frame-overlay-test-XXXXXX";
    if (mkdtemp(directory) == nullptr) return 2;
    try {
        geometry();
        panelAxisNudges();
        pollScheduling();
        roomPin(directory);
        placementRecovery();
        clockCases();
        configuration(std::string(directory) + "/config.json");
        panelHeights(directory);
        controls(directory);
        std::cout << "Geometry, rotation convention, panel-axis nudges, polling, placement recovery, clock, config, panel heights and UI controls passed.\n";
        std::filesystem::remove_all(directory);
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << " (artifacts: " << directory << ")\n";
        return 1;
    }
    return 0;
}
