// The calculations for attaching to a wrist (controller): position and facing, the fade by viewing angle, tracking checks,
// and the state that retries a failed opacity or visibility change. Pure math that never calls OpenVR (easy to test).
#pragma once

#include "config.h"
#include "openvr.h"

#include <cmath>
#include <cstdint>

/** How often the wrist panel is checked while it fades (s). */
constexpr double kWristPollFadeSec = 1.0 / 30.0;
/** How often the wrist panel is checked while fully shown or gone (s). Also sets how fast lost tracking is noticed. */
constexpr double kWristPollSteadySec = 0.1;
/** The most time one fade step may cover (s), so nothing jumps after a long interval. */
constexpr double kWristFadeMaxStepSec = kWristPollFadeSec;

/**
 * Makes the wrist panel's transform as seen from the controller (3x4: rotation in the left 3 columns, position in the last).
 * The rotation is the head panel's panelRotation (own axes, yaw, pitch, roll, positive: right, up, counterclockwise),
 * applied to the panel lying flat on the wrist: R = Rx(-90) · panelRotation(yaw, pitch + 90, roll).
 * Pitch -90 (the default) is the base itself: the front faces the controller's +y, the panel's top points to its -z.
 * Turning about that base keeps the three pairs of turn buttons on separate axes around the default (no gimbal lock).
 * @param pose the wrist position and facing
 * @return the transform from the controller
 */
vr::HmdMatrix34_t wristTransform(const WristPose& pose);

/** Makes the transform from the attached device from the settings. Called when settings are applied, not for every pose. */
vr::HmdMatrix34_t attachmentTransform(const Config& config);

/**
 * Combines transforms (parent · local. Both 3x4, with (0, 0, 0, 1) as the 4th row).
 * @param parent the parent's transform (such as the controller's pose)
 * @param local the transform from the parent (such as wristTransform)
 * @return the combined transform
 */
vr::HmdMatrix34_t composeTransform(const vr::HmdMatrix34_t& parent, const vr::HmdMatrix34_t& local);

/**
 * Decides how much to show the panel from how far it faces the eyes: the angle between its front (+z) and the way to the head.
 * 1 up to fadeStartDeg, 0 from fadeEndDeg, smooth in between (smoothstep).
 * @param panel the panel's transform (world)
 * @param head the head's pose (world)
 * @param fadeStartDeg tilt where the fade begins (degrees, 0 to 85)
 * @param fadeEndDeg tilt where the panel is gone (degrees, 5 to 90, at least 5 past the start)
 * @return how much to show (0 to 1). 0 if head and panel overlap or the values are broken
 */
double wristFacingAlpha(const vr::HmdMatrix34_t& panel, const vr::HmdMatrix34_t& head, double fadeStartDeg,
                        double fadeEndDeg);

/**
 * Moves the shown amount smoothly to its target (time constant 80 ms, the same speed at any interval).
 * @param current the amount now
 * @param target the target amount
 * @param elapsed seconds since the last time
 * @return the new amount
 */
double smoothWristAlpha(double current, double target, double elapsed);

/**
 * Are the head and the controller both connected, with valid poses?
 * @param device the controller's index
 * @param poses every device's pose
 * @return true if both are valid
 */
bool wristTrackingValid(uint32_t device, const vr::TrackedDevicePose_t (&poses)[vr::k_unMaxTrackedDeviceCount]);

/**
 * Decides when to check the wrist panel next. While fading (the amount differs from its target, or the target is between
 * 0 and 1, so the angle is inside the fade) kWristPollFadeSec, fully shown or gone kWristPollSteadySec.
 * @param alpha the amount shown now (0 to 1)
 * @param target the target amount (0 to 1)
 * @return seconds
 */
double wristPollInterval(double alpha, double target);

/**
 * The wrist panel's fade. Kept apart from what OpenVR really took over (PanelPresentationState).
 */
class WristFadeState {
public:
    /**
     * Moves the fade one step on. Starts from 0 when the attachment or controller changed, or tracking or visibility came back.
     * The time since the last step is capped at kWristFadeMaxStepSec (nothing jumps after a long interval).
     * @param wrist whether it is on a wrist (on the head there is no fade, 1 at once)
     * @param active whether it may be shown (switched on and tracked). false gives 0 at once
     * @param device the index of the controller it is on
     * @param target the target amount (0 to 1)
     * @param now the time now (s, monotonic)
     * @return the new amount
     */
    double update(bool wrist, bool active, uint32_t device, double target, double now);

    /** @return the amount worked out last */
    double alpha() const { return alpha_; }

private:
    double alpha_ = 0.0;       ///< the amount now
    double lastTime_ = -1.0;   ///< the last time (negative: none yet)
    uint32_t device_ = vr::k_unTrackedDeviceIndexInvalid;  ///< the last controller index
    bool active_ = false;      ///< whether it could be shown last time
};

/**
 * Remembers the opacity and visibility the overlay really has, and passes only changes on to OpenVR.
 * What OpenVR refused isn't remembered, so the next call tries again (on the head too).
 */
class PanelPresentationState {
public:
    /**
     * Applies the opacity and the visibility.
     * If the opacity is refused, a hidden panel isn't shown yet, so it never appears with the old opacity (hiding is still tried).
     * @param alpha the wanted opacity (0 hides)
     * @param setAlpha passes the opacity on (true if OpenVR took it)
     * @param setVisible shows (true) or hides (false) (true if OpenVR took it)
     * @return true if something was refused and must be tried again
     */
    template <class SetAlpha, class SetVisible>
    bool apply(double alpha, SetAlpha setAlpha, SetVisible setVisible) {
        bool retry = false;
        if (std::abs(alpha - appliedAlpha_) > 0.001 || (alpha == 0.0 && appliedAlpha_ != 0.0)) {
            if (setAlpha(alpha)) {
                appliedAlpha_ = alpha;
            } else {
                retry = true;
            }
        }
        const bool show = alpha > 0.001;
        if (show != shown_ && (!show || !retry)) {
            if (setVisible(show)) {
                shown_ = show;
            } else {
                retry = true;
            }
        }
        return retry;
    }

    /** @return true if OpenVR took the last "show" (false while hidden, faded out or at alpha 0) */
    bool shown() const { return shown_; }

private:
    double appliedAlpha_ = -1.0;  ///< the opacity last accepted (negative: none yet)
    bool shown_ = false;          ///< the visibility last accepted
};
