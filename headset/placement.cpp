// The calculations for attaching to a wrist.
#include "placement.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kRadians = M_PI / 180.0;
constexpr double kFadeTimeConstant = 0.08;  ///< the fade's time constant (s)

}  // namespace

vr::HmdMatrix34_t wristTransform(const WristPose& pose) {
    // Rotation from the base (flat on the wrist). The same function as the head's panel, with pitch counted from the base (+90)
    double r[3][3];
    panelRotation(pose.yaw, pose.pitch + 90.0, pose.roll, r);
    // Base = Rx(-90) = [1 0 0; 0 0 1; 0 -1 0]. Multiplied from the left, row 2 is r's row 3 and row 3 is minus r's row 2
    vr::HmdMatrix34_t m {};
    for (int col = 0; col < 3; ++col) {
        m.m[0][col] = static_cast<float>(r[0][col]);
        m.m[1][col] = static_cast<float>(r[2][col]);
        m.m[2][col] = static_cast<float>(-r[1][col]);
    }
    m.m[0][3] = static_cast<float>(pose.x);
    m.m[1][3] = static_cast<float>(pose.y);
    m.m[2][3] = static_cast<float>(pose.z);
    return m;
}

vr::HmdMatrix34_t attachmentTransform(const Config& config) {
    if (config.attachment == Attachment::LeftWrist || config.attachment == Attachment::RightWrist) {
        return wristTransform(selectedWrist(config));
    }
    double rotation[3][3];
    panelRotation(config, rotation);
    const double position[3] = {config.posX, config.posY, config.posZ};
    vr::HmdMatrix34_t transform {};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) transform.m[row][col] = static_cast<float>(rotation[row][col]);
        transform.m[row][3] = static_cast<float>(position[row]);
    }
    return transform;
}

vr::HmdMatrix34_t composeTransform(const vr::HmdMatrix34_t& parent, const vr::HmdMatrix34_t& local) {
    vr::HmdMatrix34_t out {};
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            for (int k = 0; k < 3; ++k) out.m[row][col] += parent.m[row][k] * local.m[k][col];
        }
        out.m[row][3] += parent.m[row][3];
    }
    return out;
}

double wristFacingAlpha(const vr::HmdMatrix34_t& panel, const vr::HmdMatrix34_t& head, double fadeStartDeg,
                        double fadeEndDeg) {
    double toHead[3];
    double length = 0;
    for (int i = 0; i < 3; ++i) {
        toHead[i] = head.m[i][3] - panel.m[i][3];
        length += toHead[i] * toHead[i];
    }
    if (!std::isfinite(length) || length < 1e-8) return 0;
    length = std::sqrt(length);
    // The dot product of the panel's facing (its +z axis = 3rd column) and the way to the head
    double facing = 0;
    for (int i = 0; i < 3; ++i) facing += panel.m[i][2] * toHead[i] / length;
    if (!std::isfinite(facing)) return 0;
    const double angle = std::acos(std::clamp(facing, -1.0, 1.0)) / kRadians;
    const double end = std::clamp(fadeEndDeg, kFadeGapDeg, 90.0);
    const double start = std::clamp(fadeStartDeg, 0.0, end - kFadeGapDeg);
    const double t = std::clamp((end - angle) / (end - start), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

double smoothWristAlpha(double current, double target, double elapsed) {
    // Approaches with a time constant of 80 ms (no jump even when it crosses the whole fade at once)
    return target + (current - target) * std::exp(-std::max(0.0, elapsed) / kFadeTimeConstant);
}

bool wristTrackingValid(uint32_t device, const vr::TrackedDevicePose_t (&poses)[vr::k_unMaxTrackedDeviceCount]) {
    if (device >= vr::k_unMaxTrackedDeviceCount) return false;
    const vr::TrackedDevicePose_t& head = poses[vr::k_unTrackedDeviceIndex_Hmd];
    return head.bDeviceIsConnected && head.bPoseIsValid && poses[device].bDeviceIsConnected &&
           poses[device].bPoseIsValid;
}

double wristPollInterval(double alpha, double target) {
    const bool changing = std::fabs(alpha - target) > 0.01;
    const bool inBand = target > 0.001 && target < 0.999;
    return changing || inBand ? kWristPollFadeSec : kWristPollSteadySec;
}

double WristFadeState::update(bool wrist, bool active, uint32_t device, double target, double now) {
    const bool start = !active_ || device != device_ || lastTime_ < 0;
    const double elapsed = start ? 0.0 : std::clamp(now - lastTime_, 0.0, kWristFadeMaxStepSec);
    lastTime_ = now;
    device_ = device;
    active_ = active;
    // Not allowed to show: 0 at once (a panel that lost tracking doesn't hang in the air). It fades in from 0 when it is back
    if (!active || start) alpha_ = 0.0;
    if (active) alpha_ = wrist ? smoothWristAlpha(alpha_, target, elapsed) : 1.0;
    return alpha_;
}
