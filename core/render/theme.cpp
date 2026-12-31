// The color definitions and the contrast calculation.
#include "theme.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

/**
 * Makes one sRGB channel linear (WCAG 2.x formula).
 * @param c 0 to 1
 * @return the linear value
 */
double linearChannel(double c) {
    return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4);
}

/**
 * Writes a color as #rrggbb (for display).
 * @param c the color
 * @return the text
 */
std::string hexText(Color c) {
    char text[16];
    std::snprintf(text, sizeof(text), "#%02x%02x%02x", static_cast<int>(std::lround(c.r * 255)),
                  static_cast<int>(std::lround(c.g * 255)), static_cast<int>(std::lround(c.b * 255)));
    return text;
}

/**
 * A kind's name (for display).
 * @param kind the kind
 * @return the name
 */
const char* kindName(ContrastKind kind) {
    switch (kind) {
        case ContrastKind::Text: return "text";
        case ContrastKind::Ui: return "shape";
        case ContrastKind::Disabled: return "disabled (guide only)";
    }
    return "";
}

}  // namespace

namespace {
PanelColors gColors;
unsigned gColorsVersion = 0;
}  // namespace

void setPanelColors(const PanelColors& colors) {
    if (colors == gColors) return;
    gColors = colors;
    ++gColorsVersion;
}
unsigned panelColorsVersion() { return gColorsVersion; }
Color cpuColor() { return hexColor(gColors.cpu); }
Color gpuColor() { return hexColor(gColors.gpu); }
Color frameColor() { return hexColor(gColors.frame); }
Color latencyColor() { return gColors.cpu == kDefaultCpu ? hexColor(0xa371f7) : cpuColor(); }

double relativeLuminance(Color c) {
    return 0.2126 * linearChannel(c.r) + 0.7152 * linearChannel(c.g) + 0.0722 * linearChannel(c.b);
}

double contrastRatio(Color a, Color b) {
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);
    const double light = la > lb ? la : lb;
    const double dark = la > lb ? lb : la;
    return (light + 0.05) / (dark + 0.05);
}

double requiredRatio(ContrastKind kind) {
    return kind == ContrastKind::Text ? 4.5 : 3.0;
}

const std::vector<ContrastPair>& contrastPairs() {
    // Every combination the drawing uses (all text is checked at 4.5:1, whatever its size)
    static const std::vector<ContrastPair> pairs = {
        // ---- Performance panel (numbers and headings are on the cards) ----
        {"Panel: numbers (card)", kText, kCard, ContrastKind::Text},
        {"Panel: headings, units, notes (card)", kTextMuted, kCard, ContrastKind::Text},
        {"Panel: yellow numbers (card)", kWarn, kCard, ContrastKind::Text},
        {"Panel: red numbers (card)", kDanger, kCard, ContrastKind::Text},
        {"Panel: the word GPU (card)", kGpu, kCard, ContrastKind::Text},
        {"Panel: graph scale (graph ground)", kTextMuted, kBg, ContrastKind::Text},
        {"Panel: throttled badge text (yellow fill)", kOnAccent, kWarn, ContrastKind::Text},
        {"Panel: thermal limit badge text (red fill)", kOnAccent, kDanger, ContrastKind::Text},
        {"Panel: fps, power, CPU temperature line (graph ground)", kAccent, kBg, ContrastKind::Ui},
        {"Panel: fps line (on the GPU load fill)", kAccent, kGpuFill, ContrastKind::Ui},
        {"Panel: GPU temperature line (graph ground)", kGpu, kBg, ContrastKind::Ui},
        {"Panel: yellow threshold line (graph ground)", kWarn, kBg, ContrastKind::Ui},
        {"Panel: red threshold line (graph ground)", kDanger, kBg, ContrastKind::Ui},
        {"Panel: dashed target line (graph ground)", kTextMuted, kBg, ContrastKind::Ui},
        {"Panel: legend dot (card)", kAccent, kCard, ContrastKind::Ui},
        {"Panel: GPU dot (card)", kGpu, kCard, ContrastKind::Ui},
        {"Panel: Wi-Fi icon (strong, card)", kText, kCard, ContrastKind::Ui},
        {"Panel: Wi-Fi icon (weak, card)", kWarn, kCard, ContrastKind::Ui},
        {"Panel: Wi-Fi icon (very weak, card)", kDanger, kCard, ContrastKind::Ui},
        {"Panel: Wi-Fi icon (not connected, struck out, card)", kTextMuted, kCard, ContrastKind::Ui},
        {"Panel: charging bolt (card)", kWarn, kCard, ContrastKind::Ui},
        {"Panel: thermal limit frame (panel ground)", kDanger, kBg, ContrastKind::Ui},
        // ---- Settings panel ----
        {"Settings: headings (panel ground)", kText, kBg, ContrastKind::Text},
        {"Settings: text and values (card)", kText, kCard, ContrastKind::Text},
        {"Settings: notes (panel ground)", kTextMuted, kBg, ContrastKind::Text},
        {"Settings: notes (card)", kTextMuted, kCard, ContrastKind::Text},
        {"Settings: button text", kText, kControl, ContrastKind::Text},
        {"Settings: button text (hovered or pressed)", kText, kControlHover, ContrastKind::Text},
        {"Settings: selected text (accent fill)", kOnAccent, kAccent, ContrastKind::Text},
        {"Settings: selected text (while pressed)", kOnAccent, kAccentPressed, ContrastKind::Text},
        {"Settings: disabled button text", kTextDisabled, kControl, ContrastKind::Disabled},
        {"Settings: \"Panel shown\" pill", kSuccess, kSuccessTint, ContrastKind::Text},
        {"Settings: \"Panel hidden\" pill", kTextMuted, kControl, ContrastKind::Text},
        {"Settings: switching text (panel ground)", kText, kBg, ContrastKind::Text},
        {"Settings: failure text (panel ground)", kDanger, kBg, ContrastKind::Text},
        {"Settings: Quit button text", kText, kQuitFill, ContrastKind::Text},
        {"Settings: Quit button text (hovered)", kText, kControlHover, ContrastKind::Text},
        {"Settings: Quit confirmation text (red fill)", kOnAccent, kDanger, ContrastKind::Text},
        {"Settings: button and pill outline (card)", kBorder, kCard, ContrastKind::Ui},
        {"Settings: button and pill outline (panel ground)", kBorder, kBg, ContrastKind::Ui},
        {"Settings: selected fill (card)", kAccent, kCard, ContrastKind::Ui},
        {"Settings: selected fill (pill ground)", kAccent, kControl, ContrastKind::Ui},
        {"Settings: selected fill (panel ground)", kAccent, kBg, ContrastKind::Ui},
        {"Settings: outline while pressed (card)", kAccent, kCard, ContrastKind::Ui},
        {"Settings: \"Panel shown\" dot", kSuccess, kSuccessTint, ContrastKind::Ui},
        {"Settings: \"Panel hidden\" ring", kTextMuted, kControl, ContrastKind::Ui},
        {"Settings: Quit button outline (panel ground)", kDanger, kBg, ContrastKind::Ui},
        {"Settings: update bar, \"Version is available\" text (card)", kAccentText, kCard, ContrastKind::Text},
        {"Settings: update bar, failure text (card)", kDanger, kCard, ContrastKind::Text},
        {"Settings: update bar, notes (card)", kTextMuted, kCard, ContrastKind::Text},
        {"Settings: update bar, pink outline (panel ground)", kAccent, kBg, ContrastKind::Ui},
        {"Settings: update bar, pink outline (card)", kAccent, kCard, ContrastKind::Ui},
        {"Settings: update bar, red outline (panel ground)", kDanger, kBg, ContrastKind::Ui},
        {"Settings: update bar, red outline (card)", kDanger, kCard, ContrastKind::Ui},
        {"Settings: update bar, accent button text (accent fill)", kOnAccent, kAccent, ContrastKind::Text},
    };
    return pairs;
}

int printContrastReport() {
    int failures = 0;
    double lowest = 100.0;
    const ContrastPair* lowestPair = nullptr;
    std::printf("%-6s %-7s %-7s %6s %5s  %s\n", "result", "color", "ground", "ratio", "needs", "where it is used");
    for (const ContrastPair& pair : contrastPairs()) {
        const double ratio = contrastRatio(pair.fg, pair.bg);
        const double need = requiredRatio(pair.kind);
        const bool ok = ratio >= need;
        if (!ok) ++failures;
        if (ratio < lowest) {
            lowest = ratio;
            lowestPair = &pair;
        }
        std::printf("%-6s %s %s %6.2f %5.1f  %s (%s)\n", ok ? "pass" : "fail", hexText(pair.fg).c_str(),
                    hexText(pair.bg).c_str(), ratio, need, pair.what, kindName(pair.kind));
    }
    if (lowestPair != nullptr) {
        std::printf("lowest ratio: %.2f (%s: %s / %s)\n", lowest, lowestPair->what, hexText(lowestPair->fg).c_str(),
                    hexText(lowestPair->bg).c_str());
    }
    std::printf("%d of %zu pairs fail\n", failures, contrastPairs().size());
    return failures == 0 ? 0 : 1;
}
