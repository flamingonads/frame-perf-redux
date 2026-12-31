// The screen's colors (all defined here) and the WCAG 2.x contrast ratio.
// Palette (dark grounds as GitHub's + the theme color #e27dfd).
// Drawing uses only these colors, and --contrast-report checks the same combinations and says pass or fail.
#pragma once

#include "draw.h"

#include <vector>

/**
 * Makes a color from hex RGB (such as 0xe27dfd).
 * @param rgb 0xRRGGBB
 * @return the color (0 to 1)
 */
constexpr Color hexColor(unsigned rgb) {
    return {((rgb >> 16) & 0xFF) / 255.0, ((rgb >> 8) & 0xFF) / 255.0, (rgb & 0xFF) / 255.0};
}

/**
 * Mixes two colors (how a see-through color looks on an opaque ground).
 * @param top the color on top
 * @param bottom the color below
 * @param alpha the top color's opacity (0 to 1)
 * @return the mixed color
 */
constexpr Color blendColor(Color top, Color bottom, double alpha) {
    return {top.r * alpha + bottom.r * (1 - alpha), top.g * alpha + bottom.g * (1 - alpha),
            top.b * alpha + bottom.b * (1 - alpha)};
}

// ---- Grounds (dark, as GitHub's) ----
constexpr Color kBg = hexColor(0x0d1117);            ///< the panel's ground, the graphs' ground
constexpr Color kCard = hexColor(0x161b22);          ///< cards
constexpr Color kPanelCard = hexColor(0x22262d);     ///< panel cards: kCard 5 % lighter, so the dark pills stand out
constexpr Color kControl = hexColor(0x21262d);       ///< the ground of buttons and pills
constexpr Color kControlHover = hexColor(0x30363d);  ///< a button that is hovered or pressed
// ---- Text ----
constexpr Color kText = hexColor(0xe6edf3);          ///< text and numbers
constexpr Color kTextMuted = hexColor(0x9198a1);     ///< notes (headings, units, explanations)
constexpr Color kTextDisabled = hexColor(0x7d8590);  ///< the text of a disabled button
// ---- Outlines (3:1 or more against the ground, WCAG 1.4.11) ----
constexpr Color kBorder = hexColor(0x6e7681);
// ---- Theme color ----
constexpr Color kAccent = hexColor(0xe27dfd);         ///< selected, and the fps / power / CPU temperature lines
constexpr Color kAccentPressed = hexColor(0xc45fe0);  ///< while pressed (a little deeper)
constexpr Color kOnAccent = hexColor(0x0d1117);       ///< text on accent, yellow and red fills (white has only 2.4:1)
constexpr double kAccentTintAlpha = 0.20;             ///< faint accent fill and glow
constexpr Color kAccentText = hexColor(0xf0c4fa);     ///< pink text on a card (the update bar's "Version is available")
// ---- The second line (GPU) ----
constexpr Color kGpu = hexColor(0x58a6ff);            ///< GPU (load fill, temperature line, the word "GPU")
constexpr double kGpuFillAlpha = 0.22;                ///< the GPU load fill on the graph's ground
constexpr Color kGpuFill = blendColor(kGpu, kBg, kGpuFillAlpha);
// ---- The panel's three colors, chosen on the Options page. Everything on the panel, the tools and the pop-outs takes
// them from here; the settings pages keep kAccent. Muted versions are always made from these, never chosen
constexpr unsigned kDefaultCpu = 0xe27dfd, kDefaultGpu = 0x58a6ff, kDefaultFrame = 0x39c5bb;
struct PanelColors {
    unsigned cpu = kDefaultCpu, gpu = kDefaultGpu, frame = kDefaultFrame;  ///< 0xRRGGBB
    bool operator==(const PanelColors& o) const { return cpu == o.cpu && gpu == o.gpu && frame == o.frame; }
};
void setPanelColors(const PanelColors& colors);
unsigned panelColorsVersion();  ///< changes with the colors: part of every "does it need a redraw" check
Color cpuColor();
Color gpuColor();
Color frameColor();
Color latencyColor();                 ///< purple, or the CPU color once that has been changed
constexpr double kWordAlpha = 0.55;   ///< the muted words and slider fills: this much color over the card
inline Color mutedOnCard(Color c) { return blendColor(c, kPanelCard, kWordAlpha); }

// ---- State colors (never by color alone: a dot or a word goes with them) ----
constexpr Color kSuccess = hexColor(0x3fb950);        ///< the panel is shown
constexpr Color kSuccessTint = blendColor(kSuccess, kBg, 0.15);
constexpr Color kWarn = hexColor(0xd29922);           ///< warning (yellow): past a threshold, held back by reprojection
constexpr Color kDanger = hexColor(0xf85149);         ///< danger (red): far past it, thermal limit, failure
constexpr Color kQuitFill = blendColor(kDanger, kBg, 0.12);  ///< the Quit button's fill (subdued)

/** What a contrast is checked for. */
enum class ContrastKind {
    Text,      ///< text (4.5:1 or more)
    Ui,        ///< outlines, selection, graph lines, shapes (3:1 or more, WCAG 1.4.11)
    Disabled,  ///< a disabled button's text (exempt in WCAG. 3:1 as a guide, so it can be read)
};

/** One combination of a text or shape color and its ground. */
struct ContrastPair {
    const char* what;  ///< where it is used
    Color fg;
    Color bg;
    ContrastKind kind;
};

/**
 * Relative luminance, WCAG 2.x.
 * @param c the color
 * @return 0 (black) to 1 (white)
 */
double relativeLuminance(Color c);

/**
 * Contrast ratio, WCAG 2.x.
 * @param a a color
 * @param b a color
 * @return 1 to 21
 */
double contrastRatio(Color a, Color b);

/**
 * The ratio each kind needs.
 * @param kind the kind
 * @return 4.5 or 3
 */
double requiredRatio(ContrastKind kind);

/**
 * The combinations on screen (keep in step with what panel.cpp and settings_panel.cpp draw).
 * @return the list
 */
const std::vector<ContrastPair>& contrastPairs();

/**
 * --contrast-report: writes every combination's ratio and result to standard output.
 * @return 0 if all pass, 1 if any fails
 */
int printContrastReport();
