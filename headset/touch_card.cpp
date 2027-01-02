#include "touch_card.h"

#include "render/theme.h"
#include "render/widgets.h"

#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {
constexpr double kDebounceSec = 0.3, kFlashSec = 0.25, kDoneFlashSec = 10, kTimerMaxSec = 99 * 3600 + 59 * 60 + 59;
// The voice bars. Measured on a worn headset at 60 % of volume: quiet 0.0006, small bumps up to 0.01, speech 0.02 to
// 0.18. This is at full volume, so 0.0086 there
constexpr float kLeakLevel = 0.001f;
constexpr double kVoiceLevel = 0.04, kVoiceHoldSec = 0.7, kVoiceFadeSec = 0.4;
constexpr double kArrowW = 56, kArrowH = 78, kGap = 8, kSeam = 5;
// Every button is this big, and every half or third of a joined one. The two columns: Start and mute, Reset and Switch
constexpr double kKeyW = 72, kKeyH = 56, kKeyY = 7, kKey1 = 421, kKey2 = 346;
constexpr int kTrayPx = 512;
constexpr double kTouchGraphX = 145;  // where the graphs start in a device box
using W = frame_perf_overlay::WidgetType;
constexpr W kToolTypes[] = {W::MicGlobal, W::MicGame, W::Countdown, W::Benchmark, W::Stopwatch, W::Volume};
enum Tool { ToolMic, ToolGameMic, ToolCountdown, ToolBenchmark, ToolStopwatch, ToolVolume };
constexpr Color kTileColor = hexColor(0x161b22);
constexpr Color kKey = hexColor(0x3a424d), kKeyShade = hexColor(0x171b21);
constexpr Color kAlert = hexColor(0x923938);
constexpr Color kGoInk = hexColor(0x3fb950), kStopInk = hexColor(0xc54541);  // the lettering of Start and Pause, and of Stop
constexpr Color kLive = hexColor(0x2d723b);  // the battery tones: green live, red muted


void fill(const Pen& pen, double x, double y, double w, double h, double r, Color c) {
    pen.roundedRect(x, y, w, h, r);
    pen.color(c);
    cairo_fill(pen.cr);
}

constexpr double kKeyR = 5, kLift = 4;  // a button's corners (the panel's cards have the same), and how far it stands up
struct Face {
    Color top, bottom, side;
};
const Face kGrayFace {hexColor(0x4a5360), kKey, kKeyShade};
const Face kLiveFace {hexColor(0x388a4d), kLive, hexColor(0x17401f)};
const Face kAlertFace {hexColor(0xa94544), kAlert, hexColor(0x4a1d1c)};

/** The raised face of a button, without what is written on it */
void raised(const Pen& pen, double x, double y, double w, double h, const Face& f) {
    cairo_t* cr = pen.cr;
    pen.roundedRect(x, y, w, h, kKeyR);
    cairo_pattern_t* g = cairo_pattern_create_linear(0, y, 0, y + h);
    cairo_pattern_add_color_stop_rgb(g, 0, f.top.r, f.top.g, f.top.b);
    cairo_pattern_add_color_stop_rgb(g, 0.45, f.bottom.r, f.bottom.g, f.bottom.b);
    cairo_pattern_add_color_stop_rgb(g, 1, f.bottom.r, f.bottom.g, f.bottom.b);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
    pen.roundedRect(x + 0.5, y + 0.5, w - 1, h - 1, kKeyR - 0.5);
    cairo_set_line_width(cr, 1);
    pen.color(kText, 0.14);
    cairo_stroke(cr);
    cairo_move_to(cr, x + kKeyR, y + 1.5);
    cairo_line_to(cr, x + w - kKeyR, y + 1.5);
    cairo_set_line_width(cr, 1.5);
    pen.color(kText, 0.28);
    cairo_stroke(cr);
}

/** A button's side and the shadow it casts */
void base(const Pen& pen, double x, double y, double w, double h) {
    for (int i = 3; i >= 1; --i) {  // a soft edge in three steps
        pen.roundedRect(x - i, y + kLift + i, w + 2 * i, h, kKeyR + i);
        cairo_set_source_rgba(pen.cr, 0, 0, 0, 0.14);
        cairo_fill(pen.cr);
    }
}

/** A button pushed in: darker, level with its side, shaded from the top */
void sunk(const Pen& pen, double x, double y, double w, double h) {
    cairo_t* cr = pen.cr;
    pen.roundedRect(x, y, w, h, kKeyR);
    cairo_pattern_t* g = cairo_pattern_create_linear(0, y, 0, y + 14);
    cairo_pattern_add_color_stop_rgb(g, 0, 0.07, 0.08, 0.10);
    cairo_pattern_add_color_stop_rgb(g, 1, 0.172, 0.20, 0.235);
    cairo_set_source(cr, g);
    cairo_fill(cr);
    cairo_pattern_destroy(g);
}

/** A raised button. Pressed, it sinks */
void key(const Pen& pen, const TouchCard::Rect& q, const Face& f, bool pressed) {
    const double h = q.h - kLift;
    if (pressed) {
        sunk(pen, q.x, q.y + kLift, q.w, h);
        return;
    }
    base(pen, q.x, q.y, q.w, h);
    fill(pen, q.x, q.y + kLift, q.w, h, kKeyR, f.side);
    raised(pen, q.x, q.y, q.w, h, f);
}

/** Buttons side by side sharing one raised block; a pressed one sinks by itself. pressed: its number, or -1 */
void joinedKey(const Pen& pen, const std::vector<TouchCard::Rect>& parts, int pressed) {
    const TouchCard::Rect &a = parts.front(), &z = parts.back();
    const TouchCard::Rect all {a.x, a.y, z.x + z.w - a.x, a.h};
    key(pen, all, kGrayFace, false);
    if (pressed >= 0) {
        const TouchCard::Rect& p = parts[pressed];
        const double left = pressed == 0 ? p.x - 6 : p.x, right = pressed + 1 == static_cast<int>(parts.size()) ? p.x + p.w + 6 : p.x + p.w;
        cairo_save(pen.cr);
        cairo_rectangle(pen.cr, left, all.y - 6, right - left, all.h + 14);
        cairo_clip(pen.cr);
        fill(pen, all.x, all.y, all.w, all.h - kLift, kKeyR, kPanelCard);
        sunk(pen, all.x, all.y + kLift, all.w, all.h - kLift);
        cairo_restore(pen.cr);
    }
    for (size_t i = 1; i < parts.size(); ++i) {
        const double seam = parts[i].x;
        fill(pen, seam - 1, a.y + 10, 1, a.h - kLift - 20, 0, kKeyShade);
        pen.color(kText, 0.16);
        cairo_rectangle(pen.cr, seam, a.y + 10, 1, a.h - kLift - 20);
        cairo_fill(pen.cr);
    }
}

/** Where a button's lettering stands: on its face, and lower when it is pushed in */
double keyBaseline(const TouchCard::Rect& q, double size, bool pressed) {
    return centerBaseline(q.y + (pressed ? kLift : 0), q.h - kLift, size);
}

/** Text standing on a baseline. align: 0 left, 1 centre, 2 right. @return its width */
double label(const Pen& pen, double x, double base, const char* s, double size, Color c, bool bold = false, int align = 0) {
    const double w = pen.measure(s, size, bold);
    pen.text(x - (align == 0 ? 0 : align == 1 ? w / 2 : w), base, s, size, c, bold);
    return w;
}

// The panel's design: cards 3 px apart, text 13 in from a card's edge, and only its text sizes
constexpr double kCardR = 5, kWellR = 4, kIn = 13;
constexpr double kHead = 15, kSmall = 12, kTiny = 10, kTimePx = 24;
constexpr double kHeadBase = 22;  // a heading's baseline from its card's top

constexpr double kSliderX = 182, kSliderW = 96;  // every volume slider, from its card's left edge: just clear of Frame mic [System]

// The device's name after its card's symbol, level with the slider. A long one is cut at a letter's edge, with an
// ellipsis: the slider's knob reaches 13 px left of it
// The boxed word after it always stays whole: it tells two cards with the same microphone apart.
void deviceName(const Pen& pen, const TouchCard::Rect& c, std::string name, bool slider, const char* boxed = nullptr) {
    constexpr double size = kHead, gap = 14;  // at least, on both sides of the box: the knob needs 13
    const double left = kIn + 19, box = boxed != nullptr ? frame_perf_overlay::wordBoxWidth(pen, boxed) + 1 : 0;
    const double room = boxed != nullptr ? kSliderX - left - box - 2 * gap : (slider ? kSliderX - 15 : 320) - left;
    if (pen.measure(name.c_str(), size) > room) {
        while (!name.empty() && (name.back() == ' ' || pen.measure((name + "\u2026").c_str(), size) > room)) {
            while (!name.empty() && (name.back() & 0xC0) == 0x80) name.pop_back();
            if (!name.empty()) name.pop_back();
        }
        name += "\u2026";
    }
    const double w = label(pen, c.x + left, centerBaseline(c.y, c.h, size), name.c_str(), size, kTextMuted);
    if (boxed != nullptr) frame_perf_overlay::drawWordBox(pen, c.x + (left + w + kSliderX - box) / 2, c.y + c.h / 2, boxed, kTextMuted);  // midway to the slider
}

/** A level: the track, its fill in the muted blue, the knob and the figure right of it */
void level(const Pen& pen, const TouchCard::Rect& t, int volume, bool muted) {
    const double at = std::clamp(volume / 100.0, 0.0, 1.0) * t.w;
    if (at > 0) {  // never past the middle of the knob, so nothing shows beside it near 0
        cairo_save(pen.cr);
        cairo_rectangle(pen.cr, t.x, t.y, at, t.h);
        cairo_clip(pen.cr);
        fill(pen, t.x, t.y, std::max(at, 16.0), t.h, 8, muted ? kTextDisabled : mutedOnCard(kLiveFace.top));
        cairo_restore(pen.cr);
    }
    fill(pen, t.x + at - 13, t.y + t.h / 2 - 13, 26, 26, 13, kText);
    char s[16];
    std::snprintf(s, sizeof(s), "%d%%", volume);
    label(pen, t.x + t.w + 13 + 5, t.y + 13, s, kHead, kText, true);  // just clear of the knob at 100 %
}

/** m:ss, and with hours h:mm:ss */
void clockText(char* s, size_t size, int seconds) {
    if (seconds >= 3600) std::snprintf(s, size, "%d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60);
    else std::snprintf(s, size, "%02d:%02d", seconds / 60, seconds % 60);
}

/** Over the limit as written, with one decimal: a figure that reads the same as the limit isn't over it */
bool overLimit(double ms, double limit) { return limit > 0 && std::round(ms * 10) > std::round(limit * 10); }

/** The whole run across the graph's width. Each column shows its slowest frame, so no spike is lost */
void graph(const Pen& pen, double x, double y, double w, double h, const std::vector<float>& ms, double budget,
           double top, Color line) {
    cairo_t* cr = pen.cr;
    fill(pen, x, y, w, h, kWellR, kBg);
    auto yOf = [&](double v) { return y + h - 3 - std::min(v, top) / top * (h - 6); };
    if (!ms.empty()) {
        const int columns = static_cast<int>(std::min<size_t>(ms.size(), static_cast<size_t>(w)));
        std::vector<double> value(columns, 0);
        for (size_t i = 0; i < ms.size(); ++i) {
            double& v = value[i * columns / ms.size()];
            v = std::max(v, static_cast<double>(ms[i]));
        }
        const double step = columns > 1 ? w / (columns - 1) : 0;
        cairo_save(cr);
        pen.roundedRect(x, y, w, h, kWellR);
        cairo_clip(cr);
        cairo_move_to(cr, x, y + h);
        for (int i = 0; i < columns; ++i) cairo_line_to(cr, x + i * step, yOf(value[i]));
        cairo_line_to(cr, x + (columns - 1) * step, y + h);
        cairo_close_path(cr);
        pen.color(line, 0.18);
        cairo_fill(cr);
        cairo_set_line_width(cr, 1.4);
        for (int i = 1; i < columns; ++i) {
            const bool over = std::max(value[i - 1], value[i]) > budget;
            cairo_move_to(cr, x + (i - 1) * step, yOf(value[i - 1]));
            cairo_line_to(cr, x + i * step, yOf(value[i]));
            pen.color(over ? kDanger : line);
            cairo_stroke(cr);
        }
        cairo_restore(cr);
    }
    const double dash[] = {4, 4};
    cairo_set_dash(cr, dash, 2, 0);
    cairo_set_line_width(cr, 1);
    pen.color(kTextMuted);
    cairo_move_to(cr, x, std::round(yOf(budget)) + 0.5);
    cairo_line_to(cr, x + w, std::round(yOf(budget)) + 0.5);
    cairo_stroke(cr);
    cairo_set_dash(cr, nullptr, 0, 0);
}
}  // namespace

TouchCard::TouchCard() {
    const frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();
    setArrangement(frame_perf_overlay::layoutGrid(layout, nullptr, true),
                   frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(layout), nullptr, true), nullptr, 0);
}

void TouchCard::setArrangement(const frame_perf_overlay::GridGeometry& panel,
                               const frame_perf_overlay::GridGeometry& tray, cairo_surface_t* trayImage,
                               unsigned trayVersion) {
    Place places[kTools];
    for (int in = 0; in < 2; ++in) {
        for (const frame_perf_overlay::WidgetSlot& slot : (in ? tray : panel).slots) {
            for (int t = 0; t < kTools; ++t) {
                if (slot.widget.type == kToolTypes[t])
                    places[t] = {true, in == 1, static_cast<double>(slot.x), static_cast<double>(slot.y), static_cast<double>(slot.w), static_cast<double>(slot.h)};
            }
        }
    }
    const bool hasTray = !tray.slots.empty();
    frame_ = pcBox_ = memory_ = power_ = link_ = streaming_ = {0, 0, 0, 0};
    for (const frame_perf_overlay::WidgetSlot& slot : panel.slots) {
        const Rect r {static_cast<double>(slot.x), static_cast<double>(slot.y), static_cast<double>(slot.w),
                      static_cast<double>(slot.h)};
        if (slot.widget.type == W::FramePerf) frame_ = r;
        if (slot.widget.type == W::PcPerf) pcBox_ = r;
        if (slot.widget.type == W::Memory) memory_ = r;
        if (slot.widget.type == W::Streaming) streaming_ = r;
        if (slot.widget.type == W::PowerBattery) power_ = r;
        if (slot.widget.type == W::LinkAudio) link_ = r;
    }
    bool same = panelW_ == panel.width && panelH_ == panel.height && trayH_ == tray.height && hasTray_ == hasTray;
    for (int t = 0; t < kTools; ++t) {
        same = same && places[t].there == places_[t].there && places[t].inTray == places_[t].inTray &&
               places[t].x == places_[t].x && places[t].w == places_[t].w && places[t].y == places_[t].y && places[t].h == places_[t].h;
        places_[t] = places[t];
    }
    panelW_ = panel.width;
    panelH_ = panel.height;
    trayH_ = tray.height;
    trayScale_ = tray.scale;
    hasTray_ = hasTray;
    trayImage_ = trayImage;
    trayVersion_ = trayVersion;
    if (!same) ++arranged_;
    if (!hasTray_) open_ = Closed;
}

int TouchCard::height() const {
    return std::max({panelH_, hasTray_ ? trayH_ : 0, static_cast<int>(kArrowH + 2 * kGap)});
}

TouchCard::Rect TouchCard::card(int t, Side side) const {
    const Place& p = places_[t];
    if (!p.there || (p.inTray && side == Closed)) return {0, 0, 0, 0};
    const double x = p.inTray ? (side == Right ? width() - kTrayPx : 0) : kTouchPanelX;
    const double y = height() - (p.inTray ? trayH_ : panelH_);
    return {x + p.x, y + p.y, p.w, p.h};
}

bool TouchCard::micShown() const {
    return card(ToolMic, open_).w > 0 || card(ToolGameMic, open_).w > 0 || card(ToolVolume, open_).w > 0;
}

TouchCard::Rect TouchCard::rect(Button b, Side side) const {
    const auto on = [&](int tool, double dx, double dy = kKeyY) {
        const Rect c = card(tool, side);
        return c.w > 0 ? Rect{c.x + dx, c.y + dy, kKeyW, kKeyH} : Rect{0, 0, 0, 0};
    };
    const double arrowY = height() - kGap - kArrowH;
    switch (b) {
        case ArrowLeft:
            return hasTray_ ? Rect{kTouchPanelX - kGap - kArrowW, arrowY, kArrowW, kArrowH} : Rect{0, 0, 0, 0};
        case ArrowRight:
            return hasTray_ ? Rect{kTouchPanelX + panelW_ + kGap, arrowY, kArrowW, kArrowH} : Rect{0, 0, 0, 0};
        case Add10m: return on(ToolCountdown, kKey2 - 219);
        case Add1m: return on(ToolCountdown, kKey2 - 147);
        case Add10s: return on(ToolCountdown, kKey2 - 75);
        case TmStart: return on(ToolCountdown, kKey1);
        case TmReset: return on(ToolCountdown, kKey2);
        case BenchStart: return on(ToolBenchmark, kKey1);
        case BenchReset: return on(ToolBenchmark, kKey1, 80);
        case SwStart: return on(ToolStopwatch, kKey1);
        case SwReset: return on(ToolStopwatch, kKey2);
        case MicAll: return on(ToolMic, kKey1);
        case MicGame: return on(ToolGameMic, kKey1);
        case OutDevice: return on(ToolVolume, kKey2);
        case OutMute: return on(ToolVolume, kKey1);
        default: return {0, 0, 0, 0};
    }
}

TouchCard::Rect TouchCard::slider(int which, Side side) const {
    const Rect c = card(which == 0 ? ToolMic : which == 1 ? ToolGameMic : ToolVolume, side);
    return c.w > 0 ? Rect{c.x + kSliderX, c.y + 27, kSliderW, 16} : Rect{0, 0, 0, 0};
}

void TouchCard::setMic(const MicState& m, double now) {
    if (m.known == mic_.known && m.allMuted == mic_.allMuted && m.game == mic_.game && m.gameMuted == mic_.gameMuted &&
        m.allVolume == mic_.allVolume && m.gameVolume == mic_.gameVolume && m.outKnown == mic_.outKnown &&
        m.outMuted == mic_.outMuted && m.outVolume == mic_.outVolume && m.outCount == mic_.outCount &&
        m.outName == mic_.outName && m.inName == mic_.inName && m.feed == mic_.feed && m.feedMuted == mic_.feedMuted &&
        m.feedVolume == mic_.feedVolume && m.gameHears == mic_.gameHears && m.gameGets == mic_.gameGets)
        return;
    // Some games stay silent after their mute is lifted until they get the focus back
    if (mic_.game && (mic_.gameMuted || mic_.allMuted) && m.game && !m.gameMuted && !m.allMuted) hintUntil_ = now + 20;
    mic_ = m;
    ++micChanges_;
}

void TouchCard::addMicLevels(const std::vector<float>& frame, const std::vector<float>& pc, double now) {
    waveNow_ = now;
    if (pc_ != wavesPc_) wavesPc_ = pc_, waves_[1].clear(), pcMicAt_ = -1e9;
    // Sound that comes through although it is muted still shows: that has to be seen
    const auto push = [](std::vector<float>& to, float v, bool muted) {
        if (to.size() >= kWaveBins) to.erase(to.begin());
        to.push_back(muted && v < kLeakLevel ? -1.0f : v);
    };
    const bool pcMuted = mic_.allMuted || (mic_.feed && mic_.feedMuted);
    for (const float v : frame) push(waves_[0], v, mic_.allMuted);
    if (pc_) {
        for (const float v : pc) push(waves_[1], v, pcMuted);
        if (!pc.empty()) pcMicAt_ = now;
        else if (now - pcMicAt_ > 2) waves_[1].clear();
    } else if (mic_.gameHears) {
        // The sound server gives no way to listen behind the game's own mute, so this is the headset's level through
        // the mute and volume that are really set on the game's recording
        for (const float v : frame) push(waves_[1], static_cast<float>(v * mic_.gameGets), mic_.allMuted || mic_.gameMuted);
    } else {
        waves_[1].clear();
    }
    const size_t added[2] = {frame.size(), pc_ ? pc.size() : waves_[1].empty() ? 0 : frame.size()};
    for (int i = 0; i < 2; ++i) {
        // A working mute is pure silence, so there anything at all counts
        const bool muted = mic_.allMuted || (i == 1 && (pc_ ? mic_.feedMuted : mic_.gameMuted));
        const double enough = muted ? kLeakLevel : std::max(0.0005, kVoiceLevel * micGain(i));
        const std::vector<float>& wave = waves_[i];
        for (size_t k = 0; k < std::min(added[i], wave.size()); ++k) {
            const size_t at = wave.size() - 1 - k;
            if (wave[at] < enough) continue;
            // One short bump is not a voice: another one just before makes it that. Through a mute one is enough
            bool again = muted;
            for (size_t back = 1; back <= std::min<size_t>(3, at); ++back) again = again || wave[at - back] >= enough;
            if (again) spokeAt_[i] = now;
        }
    }
    // Quiet mic cards look the same from one moment to the next: nothing to draw again
    if ((!frame.empty() || !pc.empty()) && (voice(0) > 0 || voice(1) > 0)) ++micChanges_;
}

double TouchCard::micGain(int which) const {
    const auto gain = [](int percent) { return std::pow(percent / 100.0, 3); };  // the sound server's own curve
    return gain(mic_.allVolume) * (which == 0 ? 1.0 : gain(pc_ ? mic_.feedVolume : mic_.gameVolume));
}

double TouchCard::voice(int which) const {
    if (waves_[which].empty()) return 0;
    const double quiet = waveNow_ - spokeAt_[which];
    // Muted ends it at once, unless sound still comes through
    const bool muted = mic_.allMuted || (which == 1 && (pc_ ? mic_.feedMuted : mic_.gameMuted));
    if (muted && quiet > 0.15) return 0;
    return std::clamp((kVoiceHoldSec + kVoiceFadeSec - quiet) / kVoiceFadeSec, 0.0, 1.0);
}

/** The voice bars on a mic card, between the level and the key: not there at all until someone speaks */
void TouchCard::drawVoice(const Pen& pen, int which, const Rect& c) {
    const double strength = voice(which);
    if (strength <= 0) return;
    // Five bars that stay in place. The sound starts in the middle and runs outwards, a twentieth of a second per bar
    constexpr int bars = 5, behind[bars] = {2, 1, 0, 1, 2};
    constexpr double reach[bars] = {1 / 3.0, 2 / 3.0, 1, 2 / 3.0, 1 / 3.0};
    constexpr double wide = 3.4, step = 8.5, x = 351 + (57 - (bars * step - (step - wide))) / 2;
    const std::vector<float>& wave = waves_[which];
    // Turning a mic down makes them smaller too, but gently
    const double soft = std::sqrt(std::max(0.001, micGain(which)));
    for (int k = 0; k < bars; ++k) {
        double v = 0, falls = 1;  // up at once, down over a few moments
        for (int at = static_cast<int>(wave.size()) - 1 - behind[k], n = 0; at >= 0 && n < 6; --at, ++n, falls *= 0.72)
            v = std::max(v, wave[static_cast<size_t>(at)] * falls);
        const double tall = std::clamp(std::sqrt(v / soft) * 85 * reach[k], wide, 42.0 * reach[k]);  // a dot in a pause
        pen.roundedRect(c.x + x + k * step, c.y + 35 - tall / 2, wide, tall, wide / 2);
        pen.color(kText, strength);
        cairo_fill(pen.cr);
    }
}

bool TouchCard::takeMicCommand(MicCommand& command) {
    if (micCommands_.empty()) return false;
    command = micCommands_.front();
    micCommands_.erase(micCommands_.begin());
    return true;
}

void TouchCard::slideTo(int which, double u) {
    if (which == 2 ? !mic_.outKnown : !mic_.known || (which == 1 && (mic_.allMuted || !(pc_ ? feedUsable() : mic_.game)))) return;
    const Rect r = slider(which, open_);
    const int value = static_cast<int>(std::lround(std::clamp((u - r.x) / r.w, 0.0, 1.0) * 20)) * 5;
    int& shown = which == 2 ? mic_.outVolume : which == 1 ? (pc_ ? mic_.feedVolume : mic_.gameVolume) : mic_.allVolume;
    if (value == shown) return;
    shown = value;
    ++micChanges_;
    micCommands_.push_back({which == 1, false, value, which == 2, false, which == 1 && pc_});
}

TouchCard::Button TouchCard::buttonAt(double u, double v) const {
    // Only with the ball's middle on a button: between two buttons presses neither
    for (int i = 0; i < kButtons; ++i) {
        const Button b = static_cast<Button>(i);
        Rect r = rect(b, open_);
        // Joined buttons keep a dead strip on their seam, so a press doesn't slip onto the neighbour
        if (b == Add10m || b == Add1m) r.w -= kSeam;
        if (b == Add1m || b == Add10s) r.x += kSeam, r.w -= kSeam;
        if (r.w > 0 && u >= r.x && u <= r.x + r.w && v >= r.y && v <= r.y + r.h) return b;
    }
    return None;
}

bool TouchCard::update(int hand, bool tracked, double u, double v, double z, double panelWidthM, double now,
                       double panelTopV) {
    Hand& h = hands_[hand];
    const double pxPerM = panelWidthM > 0 ? kTouchPanelPx / panelWidthM : 0;
    // What is on screen: the panel, the arrows, and the tray on the side it is open
    const double arrow = hasTray_ ? kGap + kArrowW : 0;
    const double x0 = open_ == Left ? 0 : kTouchPanelX - arrow;
    const double x1 = open_ == Right ? width() : kTouchPanelX + panelW_ + arrow;
    const double y0 = open_ == Closed ? panelTopV : std::min(panelTopV, static_cast<double>(height() - trayH_));
    const double bottom = height();
    // Real distance to it, not only straight ahead. Behind it only right behind counts
    const bool over = u >= x0 && u <= x1 && v >= y0 && v <= bottom;
    const double dx = std::max({x0 - u, u - x1, 0.0}), dy = std::max({y0 - v, v - bottom, 0.0});
    const double distance = pxPerM > 0 ? std::hypot(std::hypot(dx, dy) / pxPerM, std::max(z, 0.0)) : 0.0;
    h.near = tracked && pxPerM > 0 && distance <= kTouchBubbleM && z >= -kTouchBehindM && (z >= 0 || over);
    // Over the numbers or the Memory card: the lists. Over a graph: the long graphs. A little slack once showing, so
    // that it doesn't flicker at the edge
    const double slack = h.hover != NoPop ? 14 : 0;
    const double px = u - kTouchPanelX, py = v - panelTopV;
    const auto in = [&](double x, double y, double w, double hh) {
        return px >= x - slack && px <= x + w + slack && py >= y - slack && py <= y + hh + slack;
    };
    Pop found = NoPop;
    if (h.near && z <= kTouchHoverM + (h.hover != NoPop ? kTouchHoverKeepM : 0)) {
        if (frame_.w > 0 && in(frame_.x, frame_.y, frame_.w, frame_.h)) {
            found = px < frame_.x + kTouchGraphX - (h.hover == PopGraphs ? slack : 0) ? PopList : PopGraphs;
        } else if (pcNumbers_ && pcBox_.h >= kTouchFrameBoxH && in(pcBox_.x, pcBox_.y, pcBox_.w, pcBox_.h)) {
            found = px < pcBox_.x + kTouchGraphX - (h.hover == PopPcGraphs ? slack : 0) ? PopPcList : PopPcGraphs;
        } else if (memory_.w > 0 && in(memory_.x, memory_.y, memory_.w, memory_.h)) {
            found = pcNumbers_ ? PopMemory : PopList;
        } else if (pcNumbers_ && streaming_.w > 0 && streaming_.h > 0 && in(streaming_.x, streaming_.y, streaming_.w, streaming_.h)) {
            found = PopStream;
        } else if (power_.w > 0 && in(power_.x, power_.y, power_.w, power_.h)) {
            found = PopPower;
        } else if (link_.w > 0 && in(link_.x + 3, link_.y + 3, 316, 64)) {  // the rates, then the signal beside them
            const double edge = link_.x + 146.5 + (h.hover == PopNet ? slack : h.hover == PopSignal ? -slack : 0);
            found = px < edge ? PopNet : PopSignal;
        }
    }
    if (found != h.hover) h.hoverSince = now, h.acted = false;
    h.hover = found;
    if (stay_ && found != NoPop && !h.acted && !isOpen(found) && now - h.hoverSince >= kTouchDwellSec) {
        stayed_.push_back(found);
        h.acted = true;
    }
    if (!h.near || !over) {
        h.armed = false;  // coming back in from behind or the side must not press
        h.slide = -1;
        return false;
    }
    if (z >= kTouchBallM + kTouchRearmM) {
        h.armed = true;
        h.slide = -1;
    }
    // A slider follows the ball from the moment it touches until it is pulled back
    if (h.slide >= 0) {
        slideTo(h.slide, u);
        return false;
    }
    if (h.armed && z <= kTouchBallM) {
        for (int i = 0; i < 3; ++i) {
            const Rect r = slider(i, open_);
            if (r.w > 0 && u >= r.x - 14 && u <= r.x + r.w + 14 && v >= r.y - 20 && v <= r.y + r.h + 20) {
                h.armed = false;
                h.slide = i;
                slideTo(i, u);
                return true;
            }
        }
    }
    if (!h.armed || z > kTouchBallM) return false;
    h.armed = false;
    const Button button = buttonAt(u, v);
    // "Stay open": a tap closes what an earlier visit opened, or opens it at once
    if (button == None && stay_ && h.hover != NoPop && !h.acted) {
        h.acted = true;
        const Pop spot = static_cast<Pop>(h.hover);
        if (isOpen(spot)) close(spot);
        else stayed_.push_back(spot);
        return true;
    }
    if (button == None || (pressedAt_ >= 0 && now - pressedAt_ < kDebounceSec)) return false;
    pressedAt_ = now;
    flash_ = button;
    flashUntil_ = now + kFlashSec;
    ++presses_;
    press(button, now);
    return true;
}

bool TouchCard::isOpen(Pop p) const { return std::find(stayed_.begin(), stayed_.end(), p) != stayed_.end(); }

void TouchCard::close(Pop p) { stayed_.erase(std::remove(stayed_.begin(), stayed_.end(), p), stayed_.end()); }

std::vector<TouchCard::Pop> TouchCard::pops() const {
    if (stay_) return stayed_;
    return hovering() ? std::vector<Pop>{pop()} : std::vector<Pop>{};
}

int TouchCard::popMaxHeight(Pop p) { return p == PopPower ? kTouchPowerH : p == PopNet ? kTouchNetH : kTouchPopH; }

int TouchCard::popHeight(Pop p) const {
    return p == PopSignal && signalLinks() != 3 ? kTouchNetH : popMaxHeight(p);
}

double TouchCard::timer(double now) const {
    return tmRunning_ ? std::max(0.0, tmEndsAt_ - now) : tmLeft_;
}

void TouchCard::setSource(bool pcStreaming, double hz, bool noHelper, bool game) {
    if (hz > 1) budgetMs_ = 1000.0 / hz;
    // While streaming the headset's own figures say nothing about the game: a headset run is dropped. A PC run is
    // kept through a gap in the PC's numbers
    if (pcStreaming && !pc_ && bench_.state() != Benchmark::State::Idle && !benchPc_) bench_.reset();
    const bool numbers = pcStreaming && !noHelper && game;  // as the PC's cards
    if (pcNumbers_ && !numbers) {  // the PC's pop-outs have nothing to show, and their spots are gone
        for (Pop p : {PopPcGraphs, PopPcList, PopMemory, PopStream}) close(p);
    }
    pc_ = pcStreaming;
    pcNumbers_ = numbers;
}

void TouchCard::press(Button b, double now) {
    if (b == ArrowLeft || b == ArrowRight) {
        const Side side = b == ArrowLeft ? Left : Right;
        open_ = open_ == side ? Closed : side;
        return;
    }
    const double add = b == Add10m ? 600 : b == Add1m ? 60 : b == Add10s ? 10 : 0;
    if (add > 0) {
        tmDoneAt_ = -1;
        const double left = std::min(timer(now) + add, kTimerMaxSec);
        tmLeft_ = left;
        tmEndsAt_ = now + left;
        return;
    }
    switch (b) {
        case SwStart:
            if (swRunning_) swTotal_ += now - swStartedAt_;
            else swStartedAt_ = now;
            swRunning_ = !swRunning_;
            break;
        case SwReset: swRunning_ = false; swTotal_ = 0; break;
        case TmStart:
            tmDoneAt_ = -1;
            if (tmRunning_) {
                tmLeft_ = timer(now);
                tmRunning_ = false;
            } else if (tmLeft_ > 0) {
                tmEndsAt_ = now + tmLeft_;
                tmRunning_ = true;
            }
            break;
        case TmReset: tmRunning_ = false; tmLeft_ = 0; tmDoneAt_ = -1; break;
        case BenchStart:
            if (bench_.state() == Benchmark::State::Running) bench_.stop(now);
            else if (!pc_ || pcFrames_) {
                benchPc_ = pc_;
                bench_.start(now);
            }
            break;
        case BenchReset: bench_.reset(); break;
        case MicAll:
            if (mic_.known) micCommands_.push_back({false, true, mic_.allMuted ? 0 : 1});
            break;
        case MicGame:
            // Muted on the Frame covers this too. While streaming it is the whole PC, standalone the game alone
            if (mic_.allMuted) break;
            if (pc_ && feedUsable()) micCommands_.push_back({true, true, mic_.feedMuted ? 0 : 1, false, false, true});
            if (!pc_ && mic_.game) micCommands_.push_back({true, true, mic_.gameMuted ? 0 : 1});
            break;
        case OutDevice:
            if (mic_.outKnown && mic_.outCount > 1) micCommands_.push_back({false, false, 0, true, true});
            break;
        case OutMute:
            if (mic_.outKnown) micCommands_.push_back({false, true, mic_.outMuted ? 0 : 1, true});
            break;
        default: break;
    }
}

bool TouchCard::tick(double now) {
    bench_.tick(now);
    if (tmRunning_ && now >= tmEndsAt_) {
        tmRunning_ = false;
        tmLeft_ = 0;
        tmDoneAt_ = now;
        return true;
    }
    return false;
}

/** Sound out: the device in use after the heading, a key to go to the next one, mute, and the level */
void TouchCard::drawVolume(const Pen& pen) {
    const Rect c = card(ToolVolume, open_);
    if (c.w <= 0) return;
    cairo_t* cr = pen.cr;
    const bool there = mic_.outKnown, muted = there && mic_.outMuted, more = there && mic_.outCount > 1;
    fill(pen, c.x, c.y, c.w, c.h, kCardR, kPanelCard);
    frame_perf_overlay::drawSpeakerIcon(pen, c.x + kIn, c.y + c.h / 2, kTextMuted);
    deviceName(pen, c, mic_.outName, true);

    // Switch device: two arrows chasing each other round, over the word. Grey with nothing to switch to
    const Rect d = rect(OutDevice, open_);
    const Color ink = more ? kText : kTextDisabled;
    const bool in = flash_ == OutDevice && flashing_;
    key(pen, d, kGrayFace, in);
    const Color lettering = ink;
    const double sink = in ? kLift : 0;
    const double ax = d.x + d.w / 2, ay = d.y + 18 + sink, r = 8;
    cairo_set_line_width(cr, 2.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    pen.color(lettering);
    for (int half = 0; half < 2; ++half) {
        const double from = M_PI * (half + 0.12), to = M_PI * (half + 0.78);
        cairo_new_sub_path(cr);
        cairo_arc(cr, ax, ay, r, from, to);
        cairo_stroke(cr);
        // The head, along the way the arc is going
        const double ex = ax + r * std::cos(to), ey = ay + r * std::sin(to);
        const double tx = -std::sin(to), ty = std::cos(to), nx = std::cos(to), ny = std::sin(to);
        cairo_move_to(cr, ex + tx * 5.5, ey + ty * 5.5);
        cairo_line_to(cr, ex + nx * 4, ey + ny * 4);
        cairo_line_to(cr, ex - nx * 4, ey - ny * 4);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    textCentered(pen, d.x + d.w / 2, d.y + 43 + sink, "Switch", kSmall, lettering, true);

    const Rect q = rect(OutMute, open_);
    const bool down = flashing_ && flash_ == OutMute;
    key(pen, q, muted ? kAlertFace : there ? kLiveFace : kGrayFace, down);  // as the mic keys
    textCentered(pen, q.x + q.w / 2, keyBaseline(q, kHead, down), muted ? "Muted" : there ? "Active" : "--", kHead,
                 there ? kText : kTextDisabled, true);

    const Rect t = slider(2, open_);
    fill(pen, t.x, t.y, t.w, t.h, 8, kBg);
    if (there) level(pen, t, mic_.outVolume, muted);
}

void TouchCard::drawTools(const Pen& pen, double now) {
    const bool flashing = now < flashUntil_; flashing_ = flashing;
    const bool done = tmDoneAt_ >= 0 && now - tmDoneAt_ < kDoneFlashSec;
    const bool blink = done && !(static_cast<int>((now - tmDoneAt_) * 2) & 1);
    char s[64];

    for (int i = ToolCountdown; i <= ToolStopwatch; ++i) {
        const Rect c = card(i, open_);
        if (c.w > 0) fill(pen, c.x, c.y, c.w, c.h, kCardR, i == ToolCountdown && blink ? kAlert : kPanelCard);
    }

    drawVolume(pen);

    // Microphone: the whole headset and the game, each a strip of its own
    for (int i = 0; i < 2; ++i) {
        const Rect c = card(i, open_);
        if (c.w <= 0) continue;
        const bool feed = i == 1 && pc_;  // while streaming the second card is the whole PC
        const bool there = i == 0 ? mic_.known : feed ? feedUsable() : mic_.game;
        // Muted on the Frame mutes the game and the PC too, and shows it
        const bool linked = i == 1 && mic_.allMuted;
        const bool muted = there && (i == 0 ? mic_.allMuted : (feed ? mic_.feedMuted : mic_.gameMuted) || linked);
        const int volume = i == 0 ? mic_.allVolume : feed ? mic_.feedVolume : mic_.gameVolume;
        const double cx = c.x, cy = c.y;
        fill(pen, cx, cy, c.w, c.h, kCardR, kPanelCard);
        frame_perf_overlay::drawMicIcon(pen, cx + kIn, cy + c.h / 2, muted, kTextMuted);
        // The microphone, or why there is nothing to control. Both cards are the same microphone, so they share its
        // name, and say who hears it: everything on the headset, the game alone, or the PC
        const char* why = feed && pcOwnMic_ ? "PC mic in use" : there ? nullptr : i == 0 ? "No mic" : feed ? "No PC feed" : "Game microphone not active";
        if (why != nullptr) deviceName(pen, c, why, there);
        else deviceName(pen, c, mic_.inName.empty() ? "Frame mic" : mic_.inName, true, i == 0 ? "System" : feed ? "PC" : "Game");
        const Button b = i == 0 ? MicAll : MicGame;
        const Rect q = rect(b, open_);
        const char* text = !there ? "--" : muted ? "Muted" : "Live";
        const double size = kHead;
        const bool down = flashing_ && flash_ == b;
        key(pen, q, muted ? kAlertFace : there ? kLiveFace : kGrayFace, down);
        textCentered(pen, q.x + q.w / 2, keyBaseline(q, size, down), text, size, there ? kText : kTextDisabled, true);
        const Rect t = slider(i, open_);
        if (there) {  // no slider with nothing to control: what the card says takes its place
            fill(pen, t.x, t.y, t.w, t.h, 8, kBg);
            level(pen, t, volume, muted);
        }
        if (i == 1 && there && !muted && now < hintUntil_)
            label(pen, cx + kIn + 19, cy + 61, "Silent? Open and close the SteamVR menu", kTiny, kTextMuted);
        if (!there) {  // nothing to control: the whole card fades away
            pen.roundedRect(cx, cy, c.w, c.h, kCardR);
            pen.color(kBg, 0.55);
            cairo_fill(pen.cr);
        }
        drawVoice(pen, i, c);  // whatever the key says: sound that arrives is always seen, in case a mute fails
        // What the second card is for, said over the fade too
        if (i == 1 && !(there && !muted && now < hintUntil_))
            label(pen, cx + kIn + 19, cy + 61, feed ? "Control your PC voice traffic separately from your Frame voice traffic"
                                                       : "Control your game voice traffic separately from your system voice traffic", 8, kTextMuted);
    }

    const Rect cd = card(ToolCountdown, open_);
    const Rect bm = card(ToolBenchmark, open_);
    const Rect st = card(ToolStopwatch, open_);
    const bool running = bench_.state() == Benchmark::State::Running;

    // Countdown
    if (cd.w > 0) {
        label(pen, cd.x + kIn, cd.y + kHeadBase, done ? "Time up" : "Countdown", kHead, blink ? kText : kTextMuted, true);
        const int tm = static_cast<int>(std::ceil(timer(now) - 1e-6));
        clockText(s, sizeof(s), tm);
        label(pen, cd.x + kIn, cd.y + 52, s, kTimePx, kText, true);
    }

    // Benchmark
    if (bm.w > 0) {
    const double x = bm.x, by = bm.y;
    const BenchResult r = bench_.result();
    const double titleW = label(pen, x + kIn, by + kHeadBase, "Benchmark", kHead, kTextMuted, true);
    if (bench_.state() == Benchmark::State::Idle) std::snprintf(s, sizeof(s), "%d s", static_cast<int>(kBenchSec));
    else if (running) s[0] = 0;  // the banner counts down, once is enough
    else std::snprintf(s, sizeof(s), "%d s", static_cast<int>(bench_.seconds(now)));
    // Title, then the device's symbol, then how long the run lasted (nothing while it runs)
    const double iconX = x + kIn + titleW + 8;
    frame_perf_overlay::drawDeviceIcon(pen, benchOnPc(), iconX, by + 17, kTextMuted);
    label(pen, iconX + 27, by + kHeadBase, s, kSmall, kTextMuted);

    if (pc_ && !pcFrames_ && bench_.state() == Benchmark::State::Idle) {
        label(pen, x + 215, by + 76, "PC figures need the", kSmall, kTextMuted, false, 1);
        label(pen, x + 215, by + 93, "PC helper update", kSmall, kTextMuted, false, 1);
    } else {
        auto figure = [&](const char* format, double value) {
            if (r.frames > 0) std::snprintf(s, sizeof(s), format, value);
            else std::snprintf(s, sizeof(s), "--");
        };
        // Each figure right after its own label, with room for its widest value before the next: nothing ever moves
        double right = x + 408;  // the graphs' right edge
        const auto stat = [&](const char* format, double value, const char* widest, const char* name) {
            figure(format, value);
            right -= pen.measure(widest, kHead, true);
            label(pen, right, by + kHeadBase, s, kHead, kText, true);
            right -= 5;
            right -= label(pen, right, by + kHeadBase, name, kTiny, kTextMuted, false, 2) + 18;
        };
        stat("%.1f%%", r.reprojectedPct, "100.0%", "Reprojected");
        stat("%.1f", r.fps, "888.8", "Avg FPS");

        // One scale for both lanes, capped so that one long hitch doesn't flatten the rest
        const double top = std::min(budgetMs_ * 2, std::max({budgetMs_ * 1.35, r.cpuHigh * 1.05, r.gpuHigh * 1.05}));
        for (int i = 0; i < 2; ++i) {
            const double ly = by + 32 + i * 56;
            const Color c = i == 0 ? cpuColor() : gpuColor();
            label(pen, x + kIn, ly + 28, i == 0 ? "CPU" : "GPU", kSmall, mutedOnCard(c), true);
            const double values[3] = {i == 0 ? r.cpuHigh : r.gpuHigh, i == 0 ? r.cpuAvg : r.gpuAvg,
                                      i == 0 ? r.cpuLow : r.gpuLow};
            const char* names[3] = {"high", "avg", "low"};
            for (int j = 0; j < 3; ++j) {
                const double base = ly + 14 + j * 14;
                label(pen, x + 53, base, names[j], kTiny, kTextMuted);
                figure("%.1f", values[j]);
                label(pen, x + 109, base, s, kSmall, r.frames > 0 && overLimit(values[j], budgetMs_) ? kDanger : kText, true, 2);
                std::snprintf(s, sizeof(s), "/ %.1f", budgetMs_);
                label(pen, x + 113, base, s, kTiny, kTextMuted);
            }
            graph(pen, x + 153, ly, 255, 48, i == 0 ? bench_.cpu() : bench_.gpu(), budgetMs_, top, c);
        }
    }
    if (running) {  // the figures fade back, and a banner with a bar that runs out says that it is measuring
        const auto wash = [&](double wx, double wy, double ww, double wh) {
            fill(pen, wx, wy, ww, wh, 0, kPanelCard);
        };
        cairo_push_group(pen.cr);
        wash(x + 160, by + 6, 259, 23);
        wash(x + 8, by + 30, 411, 108);
        cairo_pop_group_to_source(pen.cr);
        cairo_paint_with_alpha(pen.cr, 0.8);
        const int left = static_cast<int>(kBenchSec) - static_cast<int>(bench_.seconds(now));
        fill(pen, x + 45, by + 55, 340, 58, kCardR, kBg);
        std::snprintf(s, sizeof(s), "Benchmark running \u00b7 %d s", left);
        textCentered(pen, x + 215, by + 81, s, kHead, kText, true);
        fill(pen, x + 65, by + 93, 300, 8, 4, kControlHover);
        fill(pen, x + 65, by + 93, std::max(8.0, 300.0 * left / kBenchSec), 8, 4, gpuColor());
    }
    }

    // Stopwatch
    if (st.w > 0) {
        label(pen, st.x + kIn, st.y + kHeadBase, "Stopwatch", kHead, kTextMuted, true);
        const double sw = stopwatch(now);
        const int whole = static_cast<int>(sw), tenth = static_cast<int>(sw * 10) % 10;
        clockText(s, sizeof(s), whole);
        std::snprintf(s + std::strlen(s), sizeof(s) - std::strlen(s), ".%d", tenth);
        label(pen, st.x + kIn, st.y + 52, s, kTimePx, kText, true);
    }

    // Start and pause are green, stop red, the time buttons white; reset stays gray. Never a chosen color
    for (int i = Add10m; i <= SwReset; ++i) {
        const Button b = static_cast<Button>(i);
        const Rect q = rect(b, open_);
        if (q.w <= 0) continue;
        const char* text = "Reset";
        Color ink = kTextDisabled;
        constexpr double size = kHead;
        auto toggle = [&](bool on, const char* stop) {
            text = on ? stop : "Start";
            ink = on && b != TmStart ? kStopInk : kGoInk;
        };
        if (b == SwStart) toggle(swRunning_, "Stop");
        if (b == TmStart) {
            toggle(tmRunning_, "Pause");
            if (!tmRunning_ && timer(now) <= 0) ink = kTextDisabled;  // no time added yet: nothing to start
        }
        if (b == BenchStart) {
            toggle(running, "Stop");
            if (pc_ && !pcFrames_ && !running) ink = kTextDisabled;  // nothing to measure: the PC helper sends no frames
        }
        if (b == Add10m) { text = "+10m"; ink = kText; }
        if (b == Add1m) { text = "+1m"; ink = kText; }
        if (b == Add10s) { text = "+10s"; ink = kText; }
        const bool lit = flashing && flash_ == b;
        if (b == Add10m) {
            const int pressed = flashing && flash_ >= Add10m && flash_ <= Add10s ? flash_ - Add10m : -1;
            joinedKey(pen, {q, rect(Add1m, open_), rect(Add10s, open_)}, pressed);
        } else if (b != Add1m && b != Add10s) {
            key(pen, q, kGrayFace, lit);
        }
        textCentered(pen, q.x + q.w / 2, keyBaseline(q, size, lit), text, size, ink, true);
    }
}

bool TouchCard::draw(cairo_surface_t* surface, double now) {
    const bool flashing = now < flashUntil_;
    const bool done = tmDoneAt_ >= 0 && now - tmDoneAt_ < kDoneFlashSec;
    const int blink = done ? 1 + (static_cast<int>((now - tmDoneAt_) * 2) & 1) : 0;
    // Redraw only when something on screen changes: closed with no tool on the panel, that is the arrows alone
    bool shown = open_ != Closed;
    for (const Place& p : places_) shown = shown || (p.there && !p.inTray);
    long long state = shown ? static_cast<long long>(stopwatch(now) * 10) : 0;
    for (long long part : {static_cast<long long>(shown ? std::ceil(timer(now) - 1e-6) : 0),
                           static_cast<long long>(swRunning_ * 2 + tmRunning_),
                           static_cast<long long>(flashing ? flash_ + 1 : 0), static_cast<long long>(open_ + 1),
                           static_cast<long long>(blink), static_cast<long long>(bench_.state()),
                           static_cast<long long>(shown ? bench_.seconds(now) : 0), static_cast<long long>(pc_), static_cast<long long>(pcFrames_),
                           static_cast<long long>(budgetMs_ * 10), static_cast<long long>(presses_),
                           static_cast<long long>(micChanges_), static_cast<long long>(panelColorsVersion()), static_cast<long long>(now < hintUntil_),
                           static_cast<long long>(std::ceil(voice(0) * 8) * 16 + std::ceil(voice(1) * 8)),
                           static_cast<long long>(arranged_), static_cast<long long>(open_ != Closed ? trayVersion_ : 0)}) {
        state = state * 1000003 + part;
    }
    if (state == drawn_) return false;
    drawn_ = state;
    long long beside = panelColorsVersion();
    for (long long part : {static_cast<long long>(flashing && flash_ <= ArrowRight ? flash_ + 1 : 0),
                           static_cast<long long>(blink), static_cast<long long>(arranged_)}) {
        beside = beside * 1000003 + part;
    }
    if (open_ != Closed) beside = -2;  // the tray's tools move all the time
    besideChanged_ = beside != beside_ || beside == -2;
    beside_ = beside;

    cairo_t* cr = cairo_create(surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    const Pen pen{cr, &fonts_};

    // The two arrows, lettered like the other buttons. The open side's points back; a finished timer out of sight blinks red
    for (int i = ArrowLeft; i <= ArrowRight; ++i) {
        const Button b = static_cast<Button>(i);
        const Rect q = rect(b, Closed);
        if (q.w <= 0) continue;
        const bool isOpen = open_ == (b == ArrowLeft ? Left : Right);
        const bool lit = flashing && flash_ == b;
        const double out = (b == ArrowLeft ? -1 : 1) * (isOpen ? -1 : 1);
        const double cx = b == ArrowLeft ? kTouchPanelX - 19 : kTouchPanelX + panelW_ + 19;
        const double cy = height() - 25 - 14.75;
        cairo_move_to(cr, cx - out * 6.3, cy - 12.5);
        cairo_line_to(cr, cx + out * 6.3, cy);
        cairo_line_to(cr, cx - out * 6.3, cy + 12.5);
        cairo_set_line_width(cr, 4.5);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
        pen.color(blink == 1 && card(ToolCountdown, open_).w <= 0 ? kDanger : lit ? kTextMuted : kText);
        cairo_stroke(cr);
    }
    if (open_ != Closed) {
        const double tx = open_ == Right ? width() - kTrayPx : 0, ty = height() - trayH_;
        if (trayImage_ != nullptr) {
            cairo_save(cr);
            cairo_translate(cr, tx, ty);
            cairo_scale(cr, 1 / trayScale_, 1 / trayScale_);
            cairo_set_source_surface(cr, trayImage_, 0, 0);
            cairo_paint(cr);
            cairo_restore(cr);
        } else {
            fill(pen, tx, ty, kTrayPx, trayH_, kCardR, kBg);
        }
    }
    if (shown) drawTools(pen, now);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return true;
}

void TouchCard::takePanelPart(cairo_surface_t* picture, cairo_surface_t*& part) const {
    const int w = std::max(1, panelW_), h = std::max(1, panelH_);
    if (part == nullptr || cairo_image_surface_get_width(part) != w || cairo_image_surface_get_height(part) != h) {
        if (part != nullptr) cairo_surface_destroy(part);
        part = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    }
    const double x = kTouchPanelX, y = height() - panelH_;
    cairo_t* cr = cairo_create(part);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, picture, -x, -y);
    cairo_paint(cr);
    cairo_destroy(cr);
    cr = cairo_create(picture);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
    cairo_destroy(cr);
    cairo_surface_flush(part);
    cairo_surface_flush(picture);
}

void TouchCard::setProcesses(std::vector<PopRow> cpu, std::vector<PopRow> ram, bool cpuValid) {
    cpuRows_ = std::move(cpu);
    ramRows_ = std::move(ram);
    cpuValid_ = cpuValid;
    ++listVersion_;
}

void TouchCard::setGraphs(const History* cpu, const History* gpu, const History* pcCpu, const History* pcGpu,
                          double now, const Thresholds& thresholds) {
    thresholds_ = thresholds;
    graphs_[0] = cpu;
    graphs_[1] = gpu;
    graphs_[2] = pcCpu;
    graphs_[3] = pcGpu;
    graphNow_ = now;
}

namespace {
constexpr double kPopRight = 496, kPopGx = 16, kPopGw = 389, kPopGh = 107, kPopSide = 413;

/** A pop-out card's ground and heading. y: its top in the picture. device: 0 headset, 1 PC, -1 no symbol */
void popCard(const Pen& pen, double y, double h, const char* title, const char* sub, int device = -1) {
    fill(pen, 3, y, 506, h, kCardR, kPanelCard);
    double x = 16;
    if (device >= 0) {
        frame_perf_overlay::drawDeviceIcon(pen, device == 1, x, y + 16, kTextMuted);
        x += 27;
    }
    x += label(pen, x, y + 21, title, kHead, kTextMuted, true) + 7;
    label(pen, x, y + 21, sub, kSmall, kTextMuted);
}

/** high, avg and low of a graph, figures past the limit red, and the limit level with its line in the graph (two thirds up). The last line standing on `bottom`. Name, figure and unit share a baseline */
void figures(const Pen& pen, double bottom, double step, const History* history, const char* unit, bool whole,
             double limit = 0) {
    double high = NAN, low = NAN, sum = 0;
    int count = 0;
    if (history != nullptr) {
        high = history->maxValue();
        low = history->minValue();
        for (const History::Point& p : history->points()) {
            if (p.v == p.v) sum += p.v, ++count;
        }
    }
    const double values[3] = {high, count ? sum / count : NAN, low};
    const char* names[3] = {"high", "avg", "low"};
    const double unitW = pen.measure(unit, kTiny);
    if (limit > 0) {
        const double base = std::round(bottom - kPopGh * 2 / 3 + 3.6);
        char s[32];
        std::snprintf(s, sizeof(s), "%.1f", limit);
        label(pen, kPopSide, base, "limit", kTiny, kTextMuted);
        label(pen, kPopRight - unitW - 4, base, s, kSmall, kText, true, 2);
        label(pen, kPopRight, base, unit, kTiny, kTextMuted, false, 2);
    }
    for (int i = 0; i < 3; ++i) {
        const double base = bottom - (2 - i) * step;
        char s[32] = "--";
        // No decimals for megabits, nor from 100 up: the column is only as wide as three figures and "Mibit/s"
        if (values[i] == values[i]) std::snprintf(s, sizeof(s), whole || values[i] >= 99.95 ? "%.0f" : "%.1f", values[i]);
        label(pen, kPopSide, base, names[i], kTiny, kTextMuted);
        label(pen, kPopRight - unitW - 4, base, s, kSmall, overLimit(values[i], limit) ? kDanger : kText, true, 2);
        label(pen, kPopRight, base, unit, kTiny, kTextMuted, false, 2);
    }
}
}  // namespace

/** CPU over GPU, the last three minutes of each, against the frame time the display allows */
void TouchCard::drawGraphs(const Pen& pen, bool pc) {
    fill(pen, 0, 0, kTouchPopW, kTouchPopH, kCardR, kBg);
    for (int i = 0; i < 2; ++i) {
        const History* history = graphs_[(pc ? 2 : 0) + i];
        const double y = 3 + i * 146;
        popCard(pen, y, 143, i == 0 ? "CPU" : "GPU", "180s", pc);
        const History none;
        frame_perf_overlay::drawPopGraph(pen, kPopGx, y + 27, kPopGw, kPopGh, history != nullptr ? *history : none, i == 1,
                                         budgetMs_, graphNow_, thresholds_);
        figures(pen, y + 27 + kPopGh, 16, history, "ms", false, budgetMs_);
    }
}

void TouchCard::setPcProcesses(std::vector<PopRow> cpu, std::vector<PopRow> ram, bool old) {
    pcRowsOld_ = old;
    pcCpuRows_ = std::move(cpu);
    pcRamRows_ = std::move(ram);
    ++listVersion_;
}

/** Two top ten lists side by side: one device's CPU and RAM, or (the Memory card while streaming) both devices' RAM */
void TouchCard::drawLists(const Pen& pen, Pop mode) {
    cairo_t* cr = pen.cr;
    fill(pen, 0, 0, kTouchPopW, kTouchPopH, kCardR, kBg);
    for (int side = 0; side < 2; ++side) {
        const bool pc = mode == PopPcList || (mode == PopMemory && side == 1);
        const bool ram = mode == PopMemory || side == 1;
        const double x = 3 + side * 254, y = 3, w = 251 + side;
        const std::vector<PopRow>& rows = ram ? (pc ? pcRamRows_ : ramRows_) : (pc ? pcCpuRows_ : cpuRows_);
        const bool valid = ram || pc || cpuValid_;  // CPU use needs two readings
        const bool old = pc && pcRowsOld_;
        const Color ink = old ? kTextMuted : kText;
        fill(pen, x, y, w, kTouchPopH - 6, kCardR, kPanelCard);
        frame_perf_overlay::drawDeviceIcon(pen, pc, x + kIn, y + 16, kTextMuted);
        label(pen, x + kIn + 27, y + 21, ram ? "RAM Top 10" : "CPU Top 10", kHead, kTextMuted, true);
        label(pen, x + w - kIn, y + 21, ram ? "MiB" : "% of one core", kTiny, kTextMuted, false, 2);
        if (pc && rows.empty()) {  // an older helper, or its first seconds
            label(pen, x + w / 2, y + 140, "Waiting for the PC helper", kSmall, kTextMuted, false, 1);
        }
        double top = 0;
        for (const PopRow& r : rows) top = std::max(top, r.value);
        for (int i = 0; i < kTouchPopRows && i < static_cast<int>(rows.size()); ++i) {
            const double ry = y + 30 + i * 25.8;
            if (valid && top > 0) {
                pen.roundedRect(x + 3, ry, std::max(8.0, (w - 6) * rows[i].value / top), 22.8, kWellR);
                if (old) pen.color(kTextMuted, 0.13);
                else pen.color(ram ? gpuColor() : cpuColor(), 0.35);
                cairo_fill(cr);
            }
            const double base = std::round(ry + 16);
            std::string name = rows[i].name;
            while (name.size() > 1 && pen.measure(name, kSmall) > w - 80) name.pop_back();
            label(pen, x + kIn, base, name.c_str(), kSmall, ink);
            char s[32];
            if (!valid) std::snprintf(s, sizeof(s), "--");
            else std::snprintf(s, sizeof(s), ram ? "%.0f" : "%.1f", rows[i].value);
            label(pen, x + w - kIn, base, s, kSmall, ink, true, 2);
        }
    }
}

namespace {
constexpr Color kOther = hexColor(0x6e7681);

/** One or two lines over the last three minutes. A stretch with no readings (sleep) stays empty */
void lines(const Pen& pen, double x, double y, double w, double h, const History* a, Color ca, const History* b, Color cb,
           double top, double now, double floor = 0) {
    cairo_t* cr = pen.cr;
    fill(pen, x, y, w, h, kWellR, kBg);
    cairo_save(cr);
    pen.roundedRect(x, y, w, h, kWellR);
    cairo_clip(cr);
    for (int k = 0; k < 2; ++k) {
        const History* history = k ? b : a;
        const Color c = k ? cb : ca;
        if (history == nullptr) continue;
        std::vector<std::pair<double, double>> run;
        const auto flush = [&]() {
            if (run.size() > 1) {
                cairo_new_path(cr);
                cairo_move_to(cr, run.front().first, y + h);
                for (const auto& p : run) cairo_line_to(cr, p.first, p.second);
                cairo_line_to(cr, run.back().first, y + h);
                cairo_close_path(cr);
                pen.color(c, 0.16);
                cairo_fill(cr);
                cairo_new_path(cr);
                for (const auto& p : run) cairo_line_to(cr, p.first, p.second);
                cairo_set_line_width(cr, 1.6);
                cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
                pen.color(c);
                cairo_stroke(cr);
            }
            run.clear();
        };
        double last = -1e9;
        for (const History::Point& p : history->points()) {
            if (p.v != p.v || p.t - last > 5) flush();
            last = p.t;
            if (p.v != p.v) continue;
            run.push_back({x + w * (1 - (now - p.t) / kBelowGraphSec), y + h - 3 - std::clamp((p.v - floor) / (top - floor), 0.0, 1.0) * (h - 8)});
        }
        flush();
    }
    cairo_restore(cr);
}

/** The next round figure above both lines */
double roundTop(const History* a, const History* b, double least) {
    double high = 0;
    for (const History* h : {a, b}) {
        if (h != nullptr && h->maxValue() == h->maxValue()) high = std::max(high, h->maxValue());
    }
    for (double scale = least;; scale *= 10) {
        for (double step : {1.0, 2.0, 5.0}) {
            if (scale * step >= high) return scale * step;
        }
    }
}

/** The scale's top, small in the graph's corner */
void scaleTop(const Pen& pen, double y, double top, const char* unit) {
    char s[48];
    std::snprintf(s, sizeof(s), "%.0f %s", top, unit);
    label(pen, kPopGx + 5, y + 12, s, kTiny, kTextMuted);
}

/** The card the network and power pop-outs start with: two lines and their figures */
void trendCard(const Pen& pen, const char* title, const History* first, const char* firstName, Color firstColor,
                 const History* second, const char* secondName, Color secondColor, const char* unit, double least, double now,
                 bool whole, double most = 0) {
    popCard(pen, 3, 143, title, "180s");
    double top = roundTop(first, second, least);
    if (most > 0) top = std::min(top, most);
    lines(pen, kPopGx, 30, kPopGw, kPopGh, second, secondColor, first, firstColor, top, now);
    scaleTop(pen, 30, top, unit);
    const double bottom = 30 + kPopGh;
    label(pen, kPopSide, bottom - 115, firstName, kSmall, firstColor, true);
    figures(pen, bottom - 72, 14, first, unit, whole);
    label(pen, kPopSide, bottom - 43, secondName, kSmall, secondColor, true);
    figures(pen, bottom, 14, second, unit, whole);
}

std::string number(const char* format, double v) {
    if (v != v) return "--";
    char s[48];
    std::snprintf(s, sizeof(s), format, v);
    return s;
}
}  // namespace

void TouchCard::drawNetwork(const Pen& pen) {
    fill(pen, 0, 0, kTouchBelowW, kTouchNetH, kCardR, kBg);
    trendCard(pen, "Network", below_.up, "Upload", cpuColor(), below_.down, "Download", gpuColor(), "Mbps", 1.0, below_.now, true, 300.0);
    double x = 169;
    for (int k = 0; k < 2; ++k) {
        const Color c = k ? gpuColor() : cpuColor();  // in the order of the card that opens it
        fill(pen, x, 20, 10, 1.5, 0, c);
        x += 13 + label(pen, x + 13, 24, k ? "Download" : "Upload", kTiny, c) + 15;
    }
}

/** The stream's latency (pink) over its bitrate (blue), the last three minutes, each with high, avg and low */
void TouchCard::drawStream(const Pen& pen) {
    fill(pen, 0, 0, kTouchPopW, kTouchPopH, kCardR, kBg);
    for (int i = 0; i < 2; ++i) {
        const History* history = i == 0 ? latency_ : mbps_;
        const double y = 3 + i * 146;
        const Color c = i == 0 ? cpuColor() : gpuColor();
        const char* unit = i == 0 ? "ms" : "Mibit/s";
        popCard(pen, y, 143, i == 0 ? "Streaming latency" : "Streaming bitrate", "180s");
        const double top = roundTop(history, nullptr, 10.0);
        lines(pen, kPopGx, y + 27, kPopGw, kPopGh, history, c, nullptr, c, top, graphNow_);
        scaleTop(pen, y + 27, top, unit);
        figures(pen, y + 27 + kPopGh, 16, history, unit, i == 1);
    }
}

int TouchCard::signalLinks() const {
    int links = 0;
    for (int k = 0; k < 2; ++k) {
        const History* h = below_.signal[k];
        if (h != nullptr && h->maxValue() == h->maxValue()) links |= 1 << k;  // a link that dropped out keeps its graph
    }
    return links;
}

/** The signal of each Wi-Fi link, the last three minutes: one card or two */
void TouchCard::drawSignal(const Pen& pen) {
    const int links = signalLinks();
    fill(pen, 0, 0, kTouchBelowW, links == 3 ? kTouchPopH : kTouchNetH, kCardR, kBg);
    constexpr double kTop = -20, kFloor = -90;  // right beside it, and about to drop
    double y = 3;
    for (int k = 0; k < 2; ++k) {
        if (links != 0 ? (links & 1 << k) == 0 : k == 0) continue;
        const Color c = k == 0 ? gpuColor() : cpuColor();
        popCard(pen, y, 143, k == 0 ? "Dongle reception" : "Wi-Fi reception", "180s");
        lines(pen, kPopGx, y + 27, kPopGw, kPopGh, below_.signal[k], c, nullptr, c, kTop, below_.now, kFloor);
        scaleTop(pen, y + 27, kTop, "dBm");
        figures(pen, y + 27 + kPopGh, 16, below_.signal[k], "dBm", true);
        y += 146;
    }
}

void TouchCard::drawPower(const Pen& pen) {
    const PowerNow& p = below_.power;
    const Usage& u = below_.usage;
    fill(pen, 0, 0, kTouchBelowW, kTouchPowerH, kCardR, kBg);
    trendCard(pen, "Power", below_.used, "Power used", cpuColor(), below_.in, "Power in", gpuColor(), "W", 10.0, below_.now, false);

    // Right now: the charger and the battery, then where the power goes
    popCard(pen, 149, 143, "Current draw", "");
    const bool plugged = p.inW == p.inW;
    struct Tile {
        const char* name;
        std::string value, note;
    };
    const Tile tiles[6] = {
        {"POWER IN", plugged ? number("%.1f W", p.inW) : "0 W",
         plugged ? number("%.1f V", p.inV) + " / " + number("%.2f A", p.inA) : "unplugged"},
        {"CHARGER OFFERS", number("%.0f W", p.offeredW),
         plugged ? number("%.0f V", p.offeredV) + " / " + number("%.0f A", p.offeredA) : ""},
        {"BATTERY", number("%+.1f W", p.batteryW), p.batteryW < 0 ? "drawing" : p.batteryW > 0 ? "charging" : ""},
        {"BATTERY LEVEL", number("%.0f %%", p.batteryPct), number("%.2f V", p.batteryV)},
        {"BATTERY HEALTH", number("%.0f mAh", p.fullMah), number("%.0f cycles", p.cycles)},
        {"BATTERY TEMP", number("%.0f\u00b0C", p.tempC), ""},
    };
    for (int i = 0; i < 6; ++i) {
        const double x = 6 + (i % 3) * 167.5, y = 176 + (i / 3) * 58;
        fill(pen, x, y, 165, 55, kCardR, kTileColor);
        label(pen, x + 15, y + 21, tiles[i].name, kTiny, kTextMuted);
        const double w = label(pen, x + 15, y + 41, tiles[i].value.c_str(), 18, kText, true);
        label(pen, x + 20 + w, y + 41, tiles[i].note.c_str(), kTiny, kTextMuted);
    }

    // The ten processes using the most
    popCard(pen, 295, 216, "Power draw \u00b7 Top 10", u.seconds > 0 ? number("%.0fs average", u.seconds).c_str() : "measuring\u2026");
    constexpr double kWatt = 261, kCpuX = 363, kGpuX = 455;
    label(pen, kWatt, 335, "Est. Watt", kSmall, kText, true, 1);
    label(pen, kCpuX, 335, "CPU %", kSmall, cpuColor(), true, 1);
    label(pen, kGpuX, 335, "GPU %", kSmall, gpuColor(), true, 1);
    for (size_t i = 0; i < u.rows.size() && i < static_cast<size_t>(kUsageRows); ++i) {
        const UsageRow& r = u.rows[i];
        const double y = 339 + i * 16.4, base = std::round(y + 12.6);
        if (i % 2 == 0) fill(pen, 6, y, 500, 16.4, 0, kTileColor);
        std::string name = r.name;
        while (name.size() > 1 && pen.measure(name.c_str(), kSmall) > 200) name.pop_back();
        label(pen, 16, base, name.c_str(), kSmall, kText);
        label(pen, kWatt, base, number("%.2f", r.watts).c_str(), kSmall, kText, true, 1);
        label(pen, kCpuX, base, number("%.1f", r.cpu).c_str(), kSmall, kText, false, 1);
        label(pen, kGpuX, base, r.gpu < 0 ? "--" : number("%.1f", r.gpu).c_str(), kSmall, kText, false, 1);
    }
}

bool TouchCard::drawPop(Pop p, cairo_surface_t* surface) {
    if (p <= NoPop || p >= kPops) return false;
    const bool lists = p == PopList || p == PopPcList || p == PopMemory;
    const bool below = p == PopPower || p == PopNet || p == PopSignal;
    const long long data = lists ? listVersion_ : below ? below_.version : static_cast<long long>(graphNow_ * 2);
    const long long state = (data + 1) * 1000 + panelColorsVersion() % 1000;
    if (state == popStates_[p]) return false;
    popStates_[p] = state;
    cairo_t* cr = cairo_create(surface);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_translate(cr, 0, popMaxHeight(p) - popHeight(p));
    const Pen pen{cr, &fonts_};
    switch (p) {
        case PopPower: drawPower(pen); break;
        case PopNet: drawNetwork(pen); break;
        case PopSignal: drawSignal(pen); break;
        case PopStream: drawStream(pen); break;
        case PopGraphs: drawGraphs(pen, false); break;
        case PopPcGraphs: drawGraphs(pen, true); break;
        default: drawLists(pen, p); break;
    }
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    return true;
}
