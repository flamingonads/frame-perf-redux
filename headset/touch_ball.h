// The touch ball: the lit ball ahead of each controller that opens pop-outs and presses the tools' buttons.
// Its place on the controller and its picture, shared by the headset overlay and the preview on the Options page.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

constexpr unsigned kDefaultBall = 0x58a6ff;
constexpr int kBallMinMm = 10, kBallMaxMm = 50, kBallStepMm = 10;  ///< its distance from the controller

struct TouchTip {
    double x, y, z;  ///< from the controller pose, in meters (x right, y up, z back)
};

/** The ball's center. At 10 mm it has a gap of 10 mm off the faceplate's top rim, measured on the model of the
 * controller, then 15 mm further in by eye. Further out it follows the faceplate's tilt toward 12 o'clock, the way from
 * the A to the Y button on the model. hand: 0 left, 1 right (the left one is mirrored) */
inline TouchTip touchTip(int hand, int mm) {
    const double out = (std::clamp(mm, kBallMinMm, kBallMaxMm) - kBallMinMm) / 1000.0;
    const double x = -0.0179 - 0.1008 * out;
    return {hand == 0 ? -x : x, -0.0323 - 0.5865 * out, 0.0020 - 0.8035 * out};
}

/** Draws the ball into an n x n picture, four bytes a pixel (red, green, blue, alpha; not premultiplied).
 * bulge: how far its front is shifted to the side, for a picture per eye */
inline void paintTouchBall(uint8_t* px, int stride, int n, float bulge, unsigned rgb) {
    const float base[3] = {static_cast<float>(rgb >> 16 & 0xff), static_cast<float>(rgb >> 8 & 0xff),
                           static_cast<float>(rgb & 0xff)};
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const float ox = (x - (n / 2 - 0.5f)) / (n / 2 - 1.0f), ny = (y - (n / 2 - 0.5f)) / (n / 2 - 1.0f);
            const float r = std::sqrt(ox * ox + ny * ny);
            const float h = std::sqrt(std::max(0.0f, 1.0f - r * r));
            const float nx = ox + bulge * h;  // the point of the ball seen here
            const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
            const float diffuse = std::max(0.0f, -0.45f * nx - 0.55f * ny + 0.70f * nz);  // light: upper left
            const float shine = std::pow(diffuse, 24.0f);
            uint8_t* p = px + y * stride + x * 4;
            for (int i = 0; i < 3; ++i) {
                p[i] = static_cast<uint8_t>(std::min(255.0f, base[i] * (0.22f + 0.70f * diffuse) + 110.0f * shine));
            }
            p[3] = static_cast<uint8_t>(std::clamp((1.0f - r) * (n / 2), 0.0f, 1.0f) * 255.0f);
        }
    }
}
