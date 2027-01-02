// redux panel: cards (Time/Game, FPS/Resolution, Memory, Wi-Fi & audio, Power & batteries).
// Included inside widgets.cpp's anonymous namespace, so it uses the same helpers and colors.
// Kept in its own file so upstream changes to widgets.cpp merge cleanly.

// ---- Look ----
constexpr Color kTile = hexColor(0x1d2228);       // inner tiles, between the panel's ground and the card (5 % lighter)
constexpr Color kToneGreen = hexColor(0x2d723b);  // battery-bar tones, used for every green / yellow / red fill
constexpr Color kToneYellow = hexColor(0x7d6022);
constexpr Color kToneRed = hexColor(0x923938);
constexpr double kPad = 8;                         // card edge to tile
constexpr double kTileGap = 8;
constexpr double kEdge = kPad + 10;  // content edge of every redux card: where text in a tile starts

/** Card title (Memory, Streaming), on the content edge */
void reduxTitle(const Pen& pen, double x, double y, const std::string& title) {
    pen.text(x + kEdge, y + 25, title, kHeadingPx, kText, true);
}

// Heights: 1 unit = 70, two units = 143 (with the gap between)
constexpr double kOvStripH = 84;             // one graph strip (the PC stats card)
constexpr int kMemoryH = 70;
constexpr int kMemoryPcH = 70;
constexpr int kLinkAudioH = 70;
constexpr int kPowerBatteryH = 70;

// Desktop parts run hotter than the headset (the headset's temperature thresholds don't fit them)
constexpr double kPcCpuTempWarnC = 85, kPcCpuTempCritC = 95;
constexpr double kPcGpuTempWarnC = 80, kPcGpuTempCritC = 87;

Color toneOf(Level level) {
    return level == Level::Crit ? kToneRed : level == Level::Warn ? kToneYellow : kToneGreen;
}

void fillTile(const Pen& pen, double x, double y, double w, double h) {
    pen.color(kTile);
    pen.roundedRect(x, y, w, h, 8);
    cairo_fill(pen.cr);
}

/** A filled pill with light text. @return its width */
double drawTonePill(const Pen& pen, double x, double top, const std::string& s, Color fill, bool alignRight = false,
                    double size = 13) {
    const double w = pen.measure(s, size, true) + 16;
    const double left = alignRight ? x - w : x;
    pen.color(fill);
    pen.roundedRect(left, top, w, size + 8, (size + 8) / 2);
    cairo_fill(pen.cr);
    pen.text(left + 8, top + size + 2, s, size, kText, true);
    return w;
}

/** "2h 40m", "35m" */
std::string shortDuration(double seconds) {
    if (std::isnan(seconds) || seconds < 0) return "";
    const long m = static_cast<long>(seconds / 60.0 + 0.5);
    char b[32];
    if (m >= 60) std::snprintf(b, sizeof(b), "%ldh %02ldm", m / 60, m % 60);
    else std::snprintf(b, sizeof(b), "%ldm", m);
    return b;
}

/** A frame-time line colored per segment: normal color, yellow past warn, red past crit. */
void drawLevelSeries(const Pen& pen, const GraphArea& area, const History& history, Color c, double warn,
                     double crit) {
    cairo_save(pen.cr);
    pen.roundedRect(area.x, area.y, area.w, area.h, 6);
    cairo_clip(pen.cr);
    cairo_set_line_width(pen.cr, 2.0);
    cairo_set_line_cap(pen.cr, CAIRO_LINE_CAP_ROUND);
    bool have = false;
    double px = 0, py = 0, pv = 0;
    for (const auto& p : history.points()) {
        if (std::isnan(p.v)) {
            have = false;
            continue;
        }
        const double x = area.xOf(p.t), y = area.yOf(p.v);
        if (have) {
            const double v = std::max(pv, p.v);
            pen.color(v > crit ? kDanger : v > warn ? kWarn : c);
            cairo_move_to(pen.cr, px, py);
            cairo_line_to(pen.cr, x, y);
            cairo_stroke(pen.cr);
        }
        px = x;
        py = y;
        pv = p.v;
        have = true;
    }
    cairo_restore(pen.cr);
}

// ---- Icons (line drawings, about 16-22 px) ----

void iconHeadset(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.6);
    cairo_set_line_join(pen.cr, CAIRO_LINE_JOIN_ROUND);
    const double t = cy - 6, b = cy + 6;
    cairo_move_to(pen.cr, x + 3, t);
    cairo_line_to(pen.cr, x + 19, t);
    cairo_curve_to(pen.cr, x + 21, t, x + 21, t, x + 21, t + 2);
    cairo_line_to(pen.cr, x + 21, b - 3);
    cairo_curve_to(pen.cr, x + 21, b, x + 21, b, x + 18, b);
    cairo_line_to(pen.cr, x + 15, b);
    cairo_line_to(pen.cr, x + 13, b - 3);
    cairo_line_to(pen.cr, x + 9, b - 3);
    cairo_line_to(pen.cr, x + 7, b);
    cairo_line_to(pen.cr, x + 4, b);
    cairo_curve_to(pen.cr, x + 1, b, x + 1, b, x + 1, b - 3);
    cairo_line_to(pen.cr, x + 1, t + 2);
    cairo_curve_to(pen.cr, x + 1, t, x + 1, t, x + 3, t);
    cairo_close_path(pen.cr);
    cairo_stroke(pen.cr);
    cairo_restore(pen.cr);
}

/** PC: a monitor with a tower beside it, 22 x 16 */
void iconPc(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.5);
    cairo_set_line_cap(pen.cr, CAIRO_LINE_CAP_ROUND);
    pen.roundedRect(x + 1, cy - 6, 12, 8.5, 1.3);
    cairo_stroke(pen.cr);
    cairo_move_to(pen.cr, x + 4.5, cy + 6.5);
    cairo_line_to(pen.cr, x + 9.5, cy + 6.5);
    cairo_move_to(pen.cr, x + 7, cy + 2.5);
    cairo_line_to(pen.cr, x + 7, cy + 6);
    cairo_stroke(pen.cr);
    pen.roundedRect(x + 15, cy - 7, 6, 14, 1.2);
    cairo_stroke(pen.cr);
    cairo_arc(pen.cr, x + 18, cy + 3.5, 1.0, 0, 2 * M_PI);
    cairo_fill(pen.cr);
    cairo_restore(pen.cr);
}

/** A word in a rounded box, w x h */
void wordBox(const Pen& pen, double x, double cy, const char* word, double size, double w, double h, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.3);
    pen.roundedRect(x + 0.5, cy - h / 2, w, h, 3);
    cairo_stroke(pen.cr);
    cairo_restore(pen.cr);
    pen.text(x + 0.5 + (w - pen.measure(word, size, true)) / 2, cy + size * 0.36, word, size, c, true);
}

/** GPU: the word in a rounded box, 22 x 14 */
void iconGpuCard(const Pen& pen, double x, double cy, Color c) { wordBox(pen, x, cy, "GPU", 8.5, 22, 14, c); }

/** Fan: four blades round a hub, 11 x 11 */
void iconFan(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    pen.color(c);
    const double cx = x + 5.5;
    for (int k = 0; k < 4; ++k) {
        cairo_save(pen.cr);
        cairo_translate(pen.cr, cx, cy);
        cairo_rotate(pen.cr, k * M_PI / 2);
        cairo_new_path(pen.cr);
        cairo_move_to(pen.cr, 0, -1.2);
        cairo_curve_to(pen.cr, -1, -4, 0.5, -5.5, 2, -4.8);
        cairo_curve_to(pen.cr, 3, -4.2, 2, -2.2, 0.6, -1.2);
        cairo_close_path(pen.cr);
        cairo_fill(pen.cr);
        cairo_restore(pen.cr);
    }
    cairo_new_path(pen.cr);
    cairo_arc(pen.cr, cx, cy, 1.3, 0, 2 * M_PI);
    cairo_fill(pen.cr);
    cairo_restore(pen.cr);
}

/** Two controllers leaning apart in an open V, 22 x 18 */
void iconController(const Pen& pen, double x, double cy, Color c) {
    const auto one = [&](double px, double angle) {
        cairo_save(pen.cr);
        cairo_translate(pen.cr, px, cy + 8);  // pivot at the bottom of the handle
        cairo_rotate(pen.cr, angle);
        cairo_new_path(pen.cr);
        cairo_arc(pen.cr, 0, -12, 4.2, 0, 2 * M_PI);
        cairo_stroke(pen.cr);
        cairo_move_to(pen.cr, -2, -8);
        cairo_line_to(pen.cr, -1.5, 0);
        cairo_line_to(pen.cr, 1.5, 0);
        cairo_line_to(pen.cr, 2, -8);
        cairo_stroke(pen.cr);
        cairo_restore(pen.cr);
    };
    cairo_save(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.6);
    one(x + 8, -0.28);
    one(x + 14, 0.28);
    cairo_restore(pen.cr);
}

void iconPlug(const Pen& pen, double x, double cy, Color c, bool crossed) {
    cairo_save(pen.cr);
    pen.color(c);
    const double t = cy - 8;
    cairo_rectangle(pen.cr, x + 4, t, 2, 5);
    cairo_rectangle(pen.cr, x + 10, t, 2, 5);
    cairo_fill(pen.cr);
    cairo_move_to(pen.cr, x + 2, t + 5);
    cairo_line_to(pen.cr, x + 14, t + 5);
    cairo_line_to(pen.cr, x + 14, t + 8);
    cairo_arc(pen.cr, x + 8, t + 8, 6, 0, M_PI);
    cairo_close_path(pen.cr);
    cairo_fill(pen.cr);
    cairo_rectangle(pen.cr, x + 7, t + 13, 2, 4);
    cairo_fill(pen.cr);
    if (crossed) {
        cairo_set_line_width(pen.cr, 1.6);
        cairo_move_to(pen.cr, x + 1, cy + 9);
        cairo_line_to(pen.cr, x + 16, cy - 8);
        cairo_stroke(pen.cr);
    }
    cairo_restore(pen.cr);
}

/** Antenna mast + 4 bars. bars 0 = not connected (crossed). */
void iconAntenna(const Pen& pen, double x, double baseline, int bars, Color c) {
    cairo_save(pen.cr);
    cairo_set_line_width(pen.cr, 1.8);
    cairo_set_line_cap(pen.cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(pen.cr, CAIRO_LINE_JOIN_ROUND);
    pen.color(bars > 0 ? c : kTextMuted);
    cairo_move_to(pen.cr, x + 5, baseline);
    cairo_line_to(pen.cr, x + 5, baseline - 16);
    cairo_move_to(pen.cr, x + 1, baseline - 20);
    cairo_line_to(pen.cr, x + 5, baseline - 15);
    cairo_line_to(pen.cr, x + 9, baseline - 20);
    cairo_stroke(pen.cr);
    for (int k = 0; k < 4; ++k) {
        const double h = 5 + k * 4;
        if (k < bars) pen.color(c); else pen.color(kControlHover);
        pen.roundedRect(x + 14 + k * 6, baseline - h, 4, h, 1);
        cairo_fill(pen.cr);
    }
    if (bars == 0) {
        pen.color(kTextMuted);
        cairo_move_to(pen.cr, x + 2, baseline);
        cairo_line_to(pen.cr, x + 36, baseline - 20);
        cairo_stroke(pen.cr);
    }
    cairo_restore(pen.cr);
}

void iconHeadphones(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.6);
    cairo_arc(pen.cr, x + 8, cy + 1, 5.6, M_PI, 2 * M_PI);
    cairo_stroke(pen.cr);
    pen.roundedRect(x + 1.5, cy, 3.6, 6.5, 1.2);
    cairo_fill(pen.cr);
    pen.roundedRect(x + 10.9, cy, 3.6, 6.5, 1.2);
    cairo_fill(pen.cr);
    cairo_restore(pen.cr);
}

void iconSpeaker(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    pen.color(c);
    cairo_move_to(pen.cr, x + 1, cy - 2.5);
    cairo_line_to(pen.cr, x + 4, cy - 2.5);
    cairo_line_to(pen.cr, x + 8, cy - 6);
    cairo_line_to(pen.cr, x + 8, cy + 6);
    cairo_line_to(pen.cr, x + 4, cy + 2.5);
    cairo_line_to(pen.cr, x + 1, cy + 2.5);
    cairo_close_path(pen.cr);
    cairo_fill(pen.cr);
    cairo_set_line_width(pen.cr, 1.4);
    cairo_new_path(pen.cr);
    cairo_arc(pen.cr, x + 8, cy, 4, -M_PI / 4, M_PI / 4);
    cairo_stroke(pen.cr);
    cairo_new_path(pen.cr);
    cairo_arc(pen.cr, x + 8, cy, 7, -M_PI / 4, M_PI / 4);
    cairo_stroke(pen.cr);
    cairo_restore(pen.cr);
}

void iconMic(const Pen& pen, double x, double cy, bool muted, Color color = kText) {
    const Color c = muted ? kDanger : color;
    cairo_save(pen.cr);
    pen.color(c);
    pen.roundedRect(x + 5.5, cy - 7, 5, 9, 2.5);
    cairo_fill(pen.cr);
    cairo_set_line_width(pen.cr, 1.4);
    cairo_new_path(pen.cr);
    cairo_arc_negative(pen.cr, x + 8, cy - 0.5, 5, M_PI, 0);
    cairo_stroke(pen.cr);
    cairo_move_to(pen.cr, x + 8, cy + 4.5);
    cairo_line_to(pen.cr, x + 8, cy + 7);
    cairo_stroke(pen.cr);
    if (muted) {
        cairo_set_line_width(pen.cr, 1.8);
        cairo_move_to(pen.cr, x + 2, cy - 7.5);
        cairo_line_to(pen.cr, x + 14, cy + 6.5);
        cairo_stroke(pen.cr);
    }
    cairo_restore(pen.cr);
}

/** Battery with the % inside, filled in its tone. NaN = not connected ("--"). @return width */
double drawToneBattery(const Pen& pen, double x, double cy, double pct, Level level, bool charging, double w) {
    const double h = 22, top = cy - h / 2;
    cairo_save(pen.cr);
    pen.color(kBorder);
    cairo_set_line_width(pen.cr, 1.6);
    pen.roundedRect(x + 0.8, top + 0.8, w - 1.6, h - 1.6, 5);
    cairo_stroke(pen.cr);
    pen.roundedRect(x + w + 0.5, cy - 4, 3, 8, 1);
    cairo_fill(pen.cr);
    if (!std::isnan(pct)) {
        const double fw = std::max(2.0, (w - 6) * std::clamp(pct, 0.0, 100.0) / 100.0);
        pen.color(toneOf(level));
        pen.roundedRect(x + 3, top + 3, fw, h - 6, 3);
        cairo_fill(pen.cr);
    }
    std::string s = std::isnan(pct) ? "--" : num(pct, 0) + "%";
    const double size = 12;
    double tw = pen.measure(s, size, true) + (charging ? 11 : 0);
    double tx = x + (w - tw) / 2;
    tx += pen.text(tx, cy + 5, s, size, std::isnan(pct) ? kTextMuted : kText, true);
    if (charging) drawBolt(pen, tx + 1, cy + 6, kWarn);
    cairo_restore(pen.cr);
    return w + 4;
}

/** A controller battery on NiMH cells: four segments, green at 4 and 3, yellow at 2, red at 1. */
void drawSegmentBattery(const Pen& pen, double x, double cy, double pct, double w, int decided = -1) {
    if (std::isnan(pct)) {
        drawToneBattery(pen, x, cy, pct, levelOf(pct, 0, 0, true), false, w);  // the empty "--" battery
        return;
    }
    const double h = 22, top = cy - h / 2;
    cairo_save(pen.cr);
    pen.color(kBorder);
    cairo_set_line_width(pen.cr, 1.6);
    pen.roundedRect(x + 0.8, top + 0.8, w - 1.6, h - 1.6, 5);
    cairo_stroke(pen.cr);
    pen.roundedRect(x + w + 0.5, cy - 4, 3, 8, 1);
    cairo_fill(pen.cr);
    const int bars = decided >= 1 && decided <= 4 ? decided : nimhBars(pct);
    const double gap = 2, sw = (w - 6 - 3 * gap) / 4;
    for (int k = 0; k < 4; ++k) {
        pen.color(k < bars ? toneOf(levelOf(bars, 2, 1, true)) : kControl);
        pen.roundedRect(x + 3 + k * (sw + gap), top + 3, sw, h - 6, 2);
        cairo_fill(pen.cr);
    }
    cairo_restore(pen.cr);
}

// ---- Overview ----

constexpr int kHelperNoticeH = 30;  // the "no PC helper" line

/** The PC's numbers stopped for a moment while the stream goes on: its parts stay and show the gap */
bool pcHeld(const WidgetContext& ctx) { return ok(ctx, kPcHeld) && i(ctx, kPcHeld) != 0; }

/** Connected to a PC whose helper sends, with or without a game */
bool pcStreaming(const WidgetContext& ctx) {
    return ok(ctx, kPcCpuPct) || ok(ctx, kPcGpuPct) || ok(ctx, kPcFps) || pcHeld(ctx);
}

/** A game runs on the PC, as far as is known: it stays so while the numbers are away */
bool pcGameRuns(const WidgetContext& ctx) { return ok(ctx, kPcGameOn) && i(ctx, kPcGameOn) != 0; }

/** The PC's own parts show: its performance card, its memory bars and the Streaming card */
bool pcShown(const WidgetContext& ctx) { return pcStreaming(ctx) && pcGameRuns(ctx); }

/** A game on the PC gives the frame rate, or did until the numbers stopped */
bool pcGame(const WidgetContext& ctx) { return ok(ctx, kPcFps) || (ok(ctx, kPcHeld) && i(ctx, kPcHeld) == 2); }

/** Streaming, but no PC helper: the PC performance card is one slim line saying so */
bool pcHelperMissing(const WidgetContext& ctx) {
    return !pcStreaming(ctx) && ok(ctx, kPcHelperMissing) && i(ctx, kPcHelperMissing) != 0;
}


// ---- The slim panel: 1 unit = 70, 3 px gaps, one left and one right edge ----
// All x positions are from the card's left, all text y positions are baselines from the card's top.

constexpr double kPanelW = 506;              // card width: 3 px of ground each side
constexpr double kUnitH = 70;                // one unit
constexpr double kGap3 = 3;                  // between cards and tiles, and card edge to tile
constexpr double kTwoUnitH = 2 * kUnitH + kGap3;
constexpr double kRadius = 5;                // cards and tiles
constexpr double kBarR = 4;                  // graphs and bars
constexpr double kL = 13;                    // left edge of everything in a card
constexpr double kR = kPanelW - 13;          // right edge of everything in a card
constexpr double kColX = 47;                 // words after a device symbol
constexpr double kGx = 145;                  // where every graph and bar starts
constexpr double kGw = 307.4;                // CPU / GPU graph width

void slimRect(const Pen& pen, double x, double y, double w, double h, double r, Color c) {
    pen.color(c);
    cairo_new_path(pen.cr);
    pen.roundedRect(x, y, w, h, r);
    cairo_fill(pen.cr);
}

/** An icon drawn smaller or larger about its left middle */
template <typename F>
void scaled(const Pen& pen, double x, double cy, double k, F&& draw) {
    cairo_save(pen.cr);
    cairo_translate(pen.cr, x, cy);
    cairo_scale(pen.cr, k, k);
    draw();
    cairo_restore(pen.cr);
}

/** Fan: four blades and a hub in a rounded frame, 14 x 14 */
void iconFanFramed(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_translate(pen.cr, x, cy - 7);
    cairo_scale(pen.cr, 14.0 / 24, 14.0 / 24);
    pen.color(c);
    cairo_set_line_width(pen.cr, 2);
    cairo_new_path(pen.cr);
    pen.roundedRect(1.5, 1.5, 21, 21, 4);
    cairo_stroke(pen.cr);
    for (int k = 0; k < 4; ++k) {
        cairo_save(pen.cr);
        cairo_translate(pen.cr, 12, 12);
        cairo_rotate(pen.cr, k * M_PI / 2);
        cairo_new_path(pen.cr);
        cairo_move_to(pen.cr, 0, 0);
        cairo_curve_to(pen.cr, -1.5, -2.2, -1.5, -5.4, 1.4, -6.2);
        cairo_curve_to(pen.cr, 4.6, -6.2, 3.8, -1.8, 0, 0);
        cairo_fill(pen.cr);
        cairo_restore(pen.cr);
    }
    cairo_new_path(pen.cr);
    cairo_arc(pen.cr, 12, 12, 1.8, 0, 2 * M_PI);
    cairo_fill(pen.cr);
    cairo_restore(pen.cr);
}

/** CPU or GPU, load and temperature, left of a lane's graph */
void drawLoadLine(const Pen& pen, double x, double base, bool gpu, bool isPc, const WidgetContext& ctx) {
    const Thresholds& th = ctx.thresholds;
    const double load = f(ctx, isPc ? (gpu ? kPcGpuPct : kPcCpuPct) : (gpu ? kGpuBusyPct : kCpuUsagePct));
    const double temp = f(ctx, isPc ? (gpu ? kPcGpuTempC : kPcCpuTempC) : (gpu ? kTempGpuC : kTempCpuC));
    const Level loadLevel = gpu ? levelOf(load, th.gpuWarnPct, th.gpuCritPct) : levelOf(load, th.cpuWarnPct, th.cpuCritPct);
    pen.text(x + kL, base, gpu ? "GPU" : "CPU", 12, mutedOnCard(gpu ? gpuColor() : cpuColor()), true);
    const double nx = x + kColX;
    const double nw = pen.text(nx, base, std::isnan(load) ? "--" : num(load, 0), 24, colorOf(loadLevel), true);
    pen.text(nx + nw + 2, base - 0.3, "%", 15, kTextMuted);
    if (!std::isnan(temp)) {
        const double warn = !isPc ? th.tempWarnC : gpu ? kPcGpuTempWarnC : kPcCpuTempWarnC;
        const double crit = !isPc ? th.tempCritC : gpu ? kPcGpuTempCritC : kPcCpuTempCritC;
        // one column for both temperatures, just right of where "100 %" ends
        pen.text(nx + pen.measure("100", 24, true) + 2 + pen.measure("%", 15) + 8, base, num(temp, 0) + "°", 12,
                 colorOf(levelOf(temp, warn, crit), kTextMuted));
    }
}

void drawStripLane(const Pen& pen, double x, double gy, double gh, bool gpu, bool isPc, const WidgetContext& ctx,
                   const History& history, double budgetMs) {
    const Thresholds& th = ctx.thresholds;
    drawLoadLine(pen, x, gy + gh / 2 + 9.6, gpu, isPc, ctx);

    const double gx = x + kGx;
    slimRect(pen, gx, gy, kGw, gh, kBarR, kBg);
    const double maxV = budgetMs > 0 ? budgetMs * 1.5 : 16.7;
    GraphArea area {gx, gy, kGw, gh, 0.0, maxV, ctx.now, kOverviewGraphSec};
    if (budgetMs > 0) drawGuide(pen, area, budgetMs, kTextMuted);
    const Color c = gpu ? gpuColor() : cpuColor();
    drawSeriesFill(pen, area, history, c, kGpuFillAlpha);
    const double warn = budgetMs > 0 ? budgetMs * th.frameWarnRatio : 1e9;
    const double crit = budgetMs > 0 ? budgetMs * th.frameCritRatio : 1e9;
    drawLevelSeries(pen, area, history, c, warn, crit);
    // The budget level and the latest reading, right of the graph, ending on the card's right edge
    if (budgetMs > 0) pen.text(x + kR, gy + 16.5, num(budgetMs, 1) + " ms", 10, kTextMuted, false, true);
    const auto& pts = history.points();
    if (!pts.empty() && pts.back().v == pts.back().v)
        pen.text(x + kR, gy + gh - 1.5, num(pts.back().v, 1) + " ms", 10, kTextMuted, false, true);
}

void drawHelperNotice(const Pen& pen, double x, double y) {
    slimRect(pen, x, y, kPanelW, kHelperNoticeH, kRadius, kPanelCard);
    iconPc(pen, x + kL, y + 15, kTextMuted);
    pen.text(x + kColX, y + 20, "PC", 15, kTextMuted, true);
    drawTonePill(pen, x + kR, y + 6, "PC helper not connected", kToneYellow, true, 10);
}

/** The Frame or PC card, two units: its name and fan, then a CPU lane over a GPU lane */
void drawDeviceBox(const Pen& pen, double x, double y, bool isPc, const WidgetContext& ctx,
                   const History& cpuHistory, const History& gpuHistory, double budgetMs) {
    slimRect(pen, x, y, kPanelW, kTwoUnitH, kRadius, kPanelCard);
    const double tcy = y + 14, base = y + 19;
    if (isPc) iconPc(pen, x + kL, tcy, kTextMuted);
    else iconHeadset(pen, x + kL - 1, tcy, kTextMuted);
    // Standalone there is only the headset: its symbol says enough
    if (pcShown(ctx)) pen.text(x + kColX, base, isPc ? "PC" : "Frame", 15, kTextMuted, true);

    // Fan, ending where the graphs end: "[GPU] [fan] 1,450 rpm"
    double rx = x + kGx + kGw;
    const double rpm = f(ctx, isPc ? kPcGpuFanRpm : kFanRpm);
    if (isPc ? ok(ctx, kPcGpuFanRpm) : true) {
        const std::string value = std::isnan(rpm) ? "--" : grouped(rpm);
        rx -= pen.measure("rpm", 12);
        pen.text(rx, y + 17, "rpm", 12, kTextMuted);
        rx -= 4 + pen.measure(value, 12, true);
        pen.text(rx, y + 17, value, 12, kText, true);
        rx -= 4 + 14;
        iconFanFramed(pen, rx, tcy - 2, kTextMuted);
        if (isPc) {
            rx -= 6 + 25;
            pen.color(kTextMuted);
            cairo_set_line_width(pen.cr, 1.3);
            cairo_new_path(pen.cr);
            pen.roundedRect(rx + 0.5, tcy - 8, 24, 12, 4);
            cairo_stroke(pen.cr);
            pen.text(rx + 12.5 - pen.measure("GPU", 8, true) / 2, tcy + 1, "GPU", 8, kTextMuted, true);
        }
        rx -= 8;
    }

    const bool throttled = !isPc && (i(ctx, kThrottleCpu) != 0 || i(ctx, kThrottleGpu) != 0);
    const int64_t mismatch = isPc && ok(ctx, kPcHelperMismatch) ? i(ctx, kPcHelperMismatch) : 0;
    const auto pill = [&](const std::string& s, Color c) { drawTonePill(pen, rx, y + 4, s, c, true, 10); };
    if (mismatch == 1) {
        pill("Update PC helper", kToneYellow);
    } else if (mismatch == 2) {
        pill("Update FPR on the Frame", kToneYellow);
    } else if (throttled) {
        pill("Thermal limit", kToneRed);
    } else if (!isPc) {
        double capped = NAN;
        for (uint16_t k = 0; k < kCpuClusterSlots; ++k) {
            const double mx = f(ctx, kCpuCluster0MaxMhz + k), hw = f(ctx, kCpuCluster0HwMaxMhz + k);
            if (!std::isnan(mx) && !std::isnan(hw) && mx < hw - 1.0) capped = mx;
        }
        if (!std::isnan(capped)) {
            char b[32];
            std::snprintf(b, sizeof(b), "Capped %.1f GHz", capped / 1000.0);
            pill(b, kToneYellow);
        }
    }

    drawStripLane(pen, x, y + 24.5, 55.3, false, isPc, ctx, cpuHistory, budgetMs);
    drawStripLane(pen, x, y + 84.8, 55.3, true, isPc, ctx, gpuHistory, budgetMs);
    if (throttled) strokeRounded(pen, x + 1.5, y + 1.5, kPanelW - 3, kTwoUnitH - 3, kRadius, kToneRed, 3.0);
}

/** A game or other scene app is running (here, or on the PC while streaming): the Overview shows its boxes */
bool appRunning(const WidgetContext& ctx) {
    return ok(ctx, kPcGameName) || ok(ctx, kSceneAppName) || ok(ctx, kSceneAppKey);
}

/** A word-wrapped line of the game title: words, and whether the last one is the grey play time */
struct TitleLine {
    std::string text;
    bool tail = false;  // ends with the play time (drawn grey)
};

/** Wraps "title - 42m" into at most `maxLines` lines of `width`. The play time never splits
 *  and always stays. A word wider than a line goes on on the next one; if the title needs more lines, the last
 *  line ends in "…" before the play time. */
std::vector<TitleLine> wrapTitle(const Pen& pen, const std::string& title, const std::string& tail, double size,
                                 double width, int maxLines) {
    std::vector<std::string> words;
    for (size_t k = 0; k < title.size();) {
        const size_t sp = title.find(' ', k);
        const std::string w = title.substr(k, sp == std::string::npos ? std::string::npos : sp - k);
        if (!w.empty()) words.push_back(w);
        if (sp == std::string::npos) break;
        k = sp + 1;
    }
    const auto fits = [&](const std::string& t) { return pen.measure(t, size) <= width; };
    std::vector<std::string> lines;
    std::vector<bool> joined;  // per line: it goes on in the middle of a word, so no space before it
    std::string cur;
    bool curJoined = false;
    const auto endLine = [&](bool nextJoined) {
        lines.push_back(cur);
        joined.push_back(curJoined);
        cur.clear();
        curJoined = nextJoined;
    };
    for (std::string w : words) {
        // A word wider than the tile (names without spaces, Japanese titles) goes on on the next line
        while (!fits(w)) {
            size_t end = 0;
            for (size_t next = 0; next < w.size();) {
                ++next;  // whole characters only (UTF-8)
                while (next < w.size() && (static_cast<unsigned char>(w[next]) & 0xC0) == 0x80) ++next;
                if (end > 0 && !fits(w.substr(0, next))) break;
                end = next;
            }
            if (end >= w.size()) break;  // a single character: nothing left to split
            if (!cur.empty()) endLine(false);
            cur = w.substr(0, end);
            endLine(true);
            w.erase(0, end);
        }
        const std::string tryLine = cur.empty() ? w : cur + " " + w;
        if (cur.empty() || fits(tryLine)) cur = tryLine;
        else { endLine(false); cur = w; }
    }
    // The play time goes on the last line, or on a line of its own
    if (!tail.empty()) {
        const size_t sp = cur.rfind(" ");
        if (cur.empty() || fits(cur + tail)) {
            cur += tail;
        } else if (sp != std::string::npos && fits(cur.substr(sp + 1) + tail)) {
            // Take the last word down with the play time rather than leave the play time alone
            const std::string last = cur.substr(sp + 1);
            cur.resize(sp);
            endLine(false);
            cur = last + tail;
        } else {
            endLine(false);
            cur = tail.substr(1);
        }
    }
    if (!cur.empty()) endLine(false);
    if (static_cast<int>(lines.size()) > maxLines) {
        // Keep maxLines - 1 lines, then as much as fits of the rest with "…", then the play time
        std::string rest;
        for (size_t k = maxLines - 1; k < lines.size(); ++k) rest += (rest.empty() || joined[k] ? "" : " ") + lines[k];
        std::string body = tail.empty() ? rest : rest.substr(0, rest.size() - tail.size() + 1);  // without the play time
        while (!body.empty() && body.back() == ' ') body.pop_back();
        while (!body.empty() && !fits(body + "…" + tail)) {
            // Drop one whole character (UTF-8: continuation bytes, then the lead byte)
            while (!body.empty() && (static_cast<unsigned char>(body.back()) & 0xC0) == 0x80) body.pop_back();
            if (!body.empty()) body.pop_back();
        }
        lines.resize(maxLines - 1);
        lines.push_back(body + "…" + tail);
    }
    std::vector<TitleLine> out;
    for (size_t k = 0; k < lines.size(); ++k) out.push_back({lines[k], !tail.empty() && k + 1 == lines.size()});
    return out;
}

/** The refresh rate the game runs against: the PC's while it streams */
double refreshHz(const WidgetContext& ctx) {
    return pcGame(ctx) && ok(ctx, kPcDisplayHz) ? f(ctx, kPcDisplayHz) : f(ctx, kFrameDisplayHz);
}

/** The time one frame may take, 0 = unknown */
double frameBudgetMs(const WidgetContext& ctx) {
    const double hz = refreshHz(ctx);
    return std::isnan(hz) || hz <= 0 ? 0.0 : 1000.0 / hz;
}

// Every row of tiles shares these columns: the first tile, then two of the same width, 3 px apart
constexpr double kGridX1 = 3, kGridW1 = 142, kGridX2 = 148, kGridW2 = (kPanelW - kGridX2 - kGap3) / 2;
constexpr double kGridX3 = kGridX2 + kGridW2 + kGap3, kGridW3 = kGridW2;

void gridTiles(const Pen& pen, double x, double y) {
    slimRect(pen, x, y, kGridX1 + kGridW1, kUnitH, kRadius, kPanelCard);
    slimRect(pen, x + kGridX2, y, kGridW2, kUnitH, kRadius, kPanelCard);
    slimRect(pen, x + kGridX3, y, kGridW3, kUnitH, kRadius, kPanelCard);
}

/** Time/Game, one unit: the clock, then the game with its play time behind it, all on the clock's baseline */
void drawTimeGame(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const bool app = appRunning(ctx);
    // The clock and the game title
    const std::string stamp = text(ctx, kClock);
    std::string hhmm = "--", ampm;
    if (stamp.size() >= 16) {
        int hour = std::atoi(stamp.substr(11, 2).c_str());
        const std::string minute = stamp.substr(14, 2);
        if (ctx.clockFormat == 12) {
            ampm = hour >= 12 ? "PM" : "AM";
            hour %= 12;
            if (hour == 0) hour = 12;
            hhmm = std::to_string(hour) + ":" + minute;
        } else {
            hhmm = stamp.substr(11, 5);
        }
    }
    const bool clockOff = ctx.clockFormat == 0;
    const bool flat = !app && ok(ctx, kFlatGameName);
    const double titleX = clockOff ? kL : kGridX2 + kL;
    std::vector<TitleLine> title;
    std::string playTime;
    if (app || flat) {
        const std::string game = flat                    ? text(ctx, kFlatGameName)
                                 : ok(ctx, kPcGameName)  ? text(ctx, kPcGameName)
                                 : ok(ctx, kSceneAppName) ? text(ctx, kSceneAppName)
                                                          : text(ctx, kSceneAppKey);
        if (ok(ctx, kSessionSeconds)) playTime = shortDuration(static_cast<double>(i(ctx, kSessionSeconds)));
        title = wrapTitle(pen, game, playTime.empty() ? "" : " " + playTime, 18, kR - titleX, 2);
    } else {
        title.push_back({"SteamVR", false});
    }

    if (clockOff) {
        slimRect(pen, x, y, kPanelW, kUnitH, kRadius, kPanelCard);
    } else {
        slimRect(pen, x, y, kGridX1 + kGridW1, kUnitH, kRadius, kPanelCard);
        slimRect(pen, x + kGridX2, y, kPanelW - kGridX2, kUnitH, kRadius, kPanelCard);
        const double w = pen.text(x + kL, y + 48, hhmm, 36, kText, true);
        if (!ampm.empty()) pen.text(x + kL + w + 3, y + 48, ampm, 10, kTextMuted);
    }
    // The last line stands on the clock's baseline, a first one above it
    double base = y + 48 - 23.0 * (static_cast<double>(title.size()) - 1);
    for (const TitleLine& line : title) {
        double tx = x + titleX;
        if (line.tail) {
            // The play time is smaller than the space wrapTitle kept for it
            const size_t cut = line.text.size() - std::min(line.text.size(), playTime.size() + 1);
            const std::string name = line.text.substr(0, cut);
            if (!name.empty()) tx += pen.text(tx, base, name, 18, kText) + 8;
            pen.text(tx, base, playTime, 15, kTextMuted);
        } else {
            pen.text(tx, base, line.text, 18, app || flat ? kText : kTextMuted);
        }
        base += 23;
    }
}

/** FPS/Resolution, one unit: the frame rate, then the render size and its settings, then reprojected and dropped */
void drawFpsResolution(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const Thresholds& th = ctx.thresholds;
    // While the PC streams, the headset's compositor only sees decoded frames: show the game's numbers instead
    const bool pc = pcGame(ctx);
    const double fps = pc ? f(ctx, kPcFps) : f(ctx, kFrameAppFps);
    const double hz = refreshHz(ctx);
    const Level fpsLevel = std::isnan(hz) ? Level::Normal
                                          : levelOf(fps, hz * th.fpsWarnRatio, hz * th.fpsCritRatio, true);
    const std::string fpsText = std::isnan(fps) ? "--" : num(fps, 0);
    const std::string hzText = std::isnan(hz) ? "" : "/ " + num(hz, 0) + " Hz";

    // The frame rate and its unit on one line. 10 px, so three digits and "fps / 120 Hz" fit side by side
    gridTiles(pen, x, y);
    const double ux = x + kL + pen.text(x + kL, y + 48, fpsText, 36, colorOf(fpsLevel), true) + 5;
    pen.text(ux, y + 48, hzText.empty() ? "fps" : "fps " + hzText, 10, kTextMuted);

    // The figures: name, value, and in gray whether it is SteamVR's own choice or set by hand
    struct Row {
        const char* name;
        std::string value;
        Color color;
        std::string how;
    };
    // Names from one left edge, values from another, just past the tile's longest name (fixed, so the values stay
    // put when a row comes or goes)
    // A row without a value is left out, and what stays is centered in the tile
    const auto rowsIn = [&](double left, const char* longest, std::vector<Row> rows) {
        rows.erase(std::remove_if(rows.begin(), rows.end(), [](const Row& r) { return r.value.empty(); }), rows.end());
        const double from = x + std::floor(left + kL);  // whole pixels, or the letters blur
        const double values = from + std::ceil(pen.measure(longest, 10)) + 8;
        double line = y + 39.5 - 9.0 * (static_cast<double>(rows.size()) - 1);  // centered in the tile
        for (const Row& r : rows) {
            pen.text(from, line - 0.5, r.name, 10, kTextMuted);
            const double w = pen.text(values, line, r.value, 12, r.color);
            if (!r.how.empty()) pen.text(values + w + 3, line - 0.5, r.how, 10, kTextMuted);
            line += 18;
        }
    };
    const uint16_t wId = pc ? kPcRenderW : kRenderW, hId = pc ? kPcRenderH : kRenderH;
    const uint16_t gameId = pc ? kPcRenderGamePct : kRenderGamePct;
    const Row none {"", "", kTextMuted, ""};
    std::vector<Row> size;
    size.push_back({"", "--", kTextMuted, ""});  // the resolution always has its row
    if (ok(ctx, wId) && ok(ctx, hId)) size[0] = {"", num(f(ctx, wId), 0) + " × " + num(f(ctx, hId), 0), kText, ""};
    size[0].name = "RESOLUTION";
    // Only a PC has a setting for all games, which the game's own multiplies. On the Frame a game has its own size
    // or the default one, so there its percentage is all there is
    if (pc) {
        Row global = none;
        if (ok(ctx, kPcRenderVrPct)) {
            const double vr = f(ctx, kPcRenderVrPct);  // -1 = Auto; what that comes to is sent apart (newer helpers)
            if (vr >= 0) global = {"", num(vr, 0) + " %", kText, "(Manual)"};
            else if (ok(ctx, kPcRenderAutoPct)) global = {"", num(f(ctx, kPcRenderAutoPct), 0) + " %", kText, "(Auto)"};
            else global = {"", "Auto", kText, ""};
        }
        global.name = "GLOBAL MULTI";
        size.push_back(global);
    }
    // Without a VR game (SteamVR Home, a flat game, the streaming client alone) there is no game to have a setting:
    // the session's own numbers are only there while one runs
    Row game = none;
    if ((pc || ok(ctx, kSessionDropped)) && ok(ctx, gameId)) {
        const std::string pct = num(f(ctx, gameId), 0);
        game = {"", pct + " %", kText, pct == "100" ? "(Default)" : "(Manual)"};
    }
    game.name = "GAME MULTI";
    size.push_back(game);
    rowsIn(kGridX2, "GLOBAL MULTI", size);

    const uint16_t rpId = pc ? kPcReprojPct : kSessionReprojPct;
    const uint16_t dropId = pc ? kPcDropped : kSessionDropped;
    const uint16_t recentId = pc ? kPcDropRecent : kSessionDropRecent;
    const double rp = f(ctx, rpId);
    Row reprojected = none, dropped = none;
    if (ok(ctx, rpId))
        reprojected = {"", num(rp, rp >= 0.05 && rp < 10 ? 1 : 0) + " %", colorOf(levelOf(rp, th.reprojWarnPct, th.reprojCritPct)), ""};
    if (ok(ctx, dropId))
        dropped = {"", grouped(static_cast<double>(i(ctx, dropId))), i(ctx, recentId) != 0 ? kWarn : kText, ""};
    if (pc && pcHeld(ctx)) reprojected = dropped = {"", "--", kTextMuted, ""};  // the rows stay put
    reprojected.name = "REPROJECTED";
    dropped.name = "FRAMES DROPPED";
    rowsIn(kGridX3, "FRAMES DROPPED", {reprojected, dropped});
}

// ---- Memory ----

struct BarPart {
    double gib;
    Color color;
    std::string label;
};

void drawMemory(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const double used = f(ctx, kRamUsedGib), total = f(ctx, kRamTotalGib);
    double gpu = f(ctx, kGpuMemGib);
    const bool pc = pcShown(ctx);
    const char* heading = "Memory";
    if (std::isnan(gpu) || gpu > used) gpu = std::isnan(gpu) || std::isnan(used) ? 0.0 : used;
    const std::string amount = std::isnan(used) ? "--" : num(used, 1) + " / " + num(total, 1) + " GB";
    // Standalone there is one device only: symbol, heading and a taller bar on one line in the middle of the card
    const double label = pc ? 8 : 12, figure = 12;
    const double bh = pc ? 18 : 28, barY = pc ? y + 24 : y + (kUnitH - bh) / 2;

    slimRect(pen, x, y, kPanelW, kUnitH, kRadius, kPanelCard);
    if (pc) pen.text(x + kL, y + 18, heading, 15, kTextMuted, true);
    else pen.text(x + kColX, y + kUnitH / 2 + 18 * 0.36, heading, 18, kTextMuted, true);
    const double iconK = pc ? 0.66 : 0.98;
    scaled(pen, x + kL - 1, barY + bh / 2, iconK, [&] { iconHeadset(pen, 0, 0, kTextMuted); });
    if (pc) pen.text(x + kColX, barY + bh / 2 + 12 * 0.35 + 0.2, "Frame", 12, kText);

    /** A bar of shares of `whole`, their names inside, the amount at the right end */
    const auto bar = [&](double by, double h, double whole, std::initializer_list<BarPart> parts,
                         const std::string& value, double valueSize, double nameSize) {
        const double bx = x + kGx, bw = kR - kGx;
        slimRect(pen, bx, by, bw, h, kBarR, kBg);
        cairo_save(pen.cr);
        cairo_new_path(pen.cr);
        pen.roundedRect(bx, by, bw, h, kBarR);
        cairo_clip(pen.cr);
        double start = bx;
        for (const BarPart& p : parts) {
            if (std::isnan(p.gib) || !(whole > 0) || p.gib <= 0) continue;
            const double w = std::min(bx + bw - start, bw * p.gib / whole);
            if (w <= 0) continue;
            slimRect(pen, start, by, w, h, 0, p.color);
            if (pen.measure(p.label, nameSize, true) + 10 <= w)
                pen.text(start + 7, by + h / 2 + nameSize * 0.36, p.label, nameSize, kBg, true);
            start += w + 2;
        }
        cairo_restore(pen.cr);
        // The amount: white beside the fill, dark where a full bar runs under it
        const double filled = std::clamp(start - 2, bx, bx + bw);
        for (const bool over : {false, true}) {
            cairo_save(pen.cr);
            cairo_new_path(pen.cr);
            cairo_rectangle(pen.cr, over ? bx : filled, by - h, over ? filled - bx : bx + bw - filled, 3 * h);
            cairo_clip(pen.cr);
            pen.text(x + kR - 6, by + h / 2 + valueSize * 0.36, value, valueSize, over ? kBg : kText, true, true);
            cairo_restore(pen.cr);
        }
    };
    bar(barY, bh, total, {{gpu, gpuColor(), "GPU"}, {used - gpu, cpuColor(), "Apps " + num(used - gpu, 1)}}, amount, figure,
        label);
    if (!pc) return;

    // PC: RAM over VRAM in two thin bars
    scaled(pen, x + kL, y + 55, 0.66, [&] { iconPc(pen, 0, 0, kTextMuted); });
    pen.text(x + kColX, y + 59.4, "PC", 12, kText);
    const auto pcBar = [&](double by, uint16_t usedId, uint16_t totalId, Color c, const char* name) {
        const double u = f(ctx, usedId), t = f(ctx, totalId);
        const std::string a = std::isnan(u) ? "--" : num(u, 1) + " / " + num(t, 0) + " GB";
        bar(by, 9, t, {{u, c, name}}, a, 8, 8);
    };
    pcBar(y + 45, kPcRamUsedGib, kPcRamTotalGib, cpuColor(), "RAM");
    pcBar(y + 56, kPcVramUsedGib, kPcVramTotalGib, gpuColor(), "VRAM");
}

// ---- Wi-Fi & audio ----

/** "67m", minutes only, so "142m to full" still fits next to the battery */
std::string minutesText(double seconds) {
    if (std::isnan(seconds) || seconds < 0) return "";
    return std::to_string(static_cast<long>(seconds / 60.0 + 0.5)) + "m";
}

void drawLinkAudio(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const Thresholds& th = ctx.thresholds;
    gridTiles(pen, x, y);
    const bool connected = i(ctx, kNetConnected) != 0;

    // Rates: up over down, the block centred in its tile
    RateText rate[2];
    double block = 0;
    for (int k = 0; k < 2; ++k) {
        if (connected) rate[k] = formatRate(f(ctx, k == 0 ? kNetTxMbps : kNetRxMbps));
        else rate[k] = {"--", ""};
        block = std::max(block, 15.5 + pen.measure(rate[k].value, 18, true) + 4 + pen.measure(rate[k].unit, 12));
    }
    const double rx = x + kGridX1 + (kGridW1 - block) / 2;
    for (int k = 0; k < 2; ++k) {
        const double b = y + (k == 0 ? 31.4 : 53.1);
        pen.text(rx, b, k == 0 ? "↑" : "↓", 12, kTextMuted);
        const double w = pen.text(rx + 15.5, b, rate[k].value, 18, connected ? kText : kTextMuted, true);
        pen.text(rx + 15.5 + w + 4, b - 0.2, rate[k].unit, 12, kTextMuted);
    }

    // Link: name over signal, each line centred
    const auto centred = [&](double width) { return x + kGridX2 + (kGridW2 - width) / 2.0; };
    const double dbm = connected ? f(ctx, kNetSignalDbm) : NAN;
    const Level sig = levelOf(dbm, th.wifiWarnDbm, th.wifiCritDbm, true);
    const std::string name = !connected ? "Not connected" : i(ctx, kNetHomeWifi) != 0 ? "Wi-Fi" : "Dongle";
    const double c1 = centred(26 + pen.measure(name, 12));
    scaled(pen, c1, y + 29, 0.6,
           [&] { iconAntenna(pen, 0, 0, connected ? std::max(1, wifiBars(dbm, th)) : 0, connected ? colorOf(sig) : kTextMuted); });
    pen.text(c1 + 26, y + 29, name, 12, kTextMuted);
    const std::string dv = std::isnan(dbm) ? "--" : num(dbm, 0);
    const double c2 = centred(pen.measure(dv, 18, true) + 4 + pen.measure("dBm", 12));
    const double dw = pen.text(c2, y + 49.6, dv, 18, sig == Level::Normal ? kText : colorOf(sig), true);
    pen.text(c2 + dw + 4, y + 49.4, "dBm", 12, kTextMuted);

    // Audio: symbol, name and a status dot in three columns, the group centred
    const bool outMuted = i(ctx, kAudioOutMuted) != 0, micMuted = i(ctx, kAudioInMuted) != 0;
    const bool hasOut = ok(ctx, kAudioOutName), hasMic = ok(ctx, kAudioInName);
    const double room = kGridW3 - 16 - 2 * 7 - 12 - 12;
    const std::string outName = hasOut ? ellipsize(pen, text(ctx, kAudioOutName), 12, room) : "--";
    const std::string micName = hasMic ? ellipsize(pen, text(ctx, kAudioInName), 12, room) : "No mic";
    const double nameW = std::max(pen.measure(outName, 12), pen.measure(micName, 12));
    const double ax = x + kGridX3 + (kGridW3 - (16 + 7 + nameW + 7 + 12)) / 2;
    const Color outInk = outMuted ? kDanger : kText;
    if (i(ctx, kAudioOutHeadphones) != 0) iconHeadphones(pen, ax, y + 23, outInk);
    else iconSpeaker(pen, ax, y + 24, outInk);
    if (outMuted) {
        cairo_save(pen.cr);
        cairo_new_path(pen.cr);
        pen.color(kDanger);
        cairo_set_line_width(pen.cr, 1.8);
        cairo_move_to(pen.cr, ax + 1, y + 17);
        cairo_line_to(pen.cr, ax + 15, y + 31);
        cairo_stroke(pen.cr);
        cairo_restore(pen.cr);
    }
    iconMic(pen, ax, y + 45, micMuted);
    pen.text(ax + 23, y + 29.2, outName, 12, hasOut ? kText : kTextMuted);
    pen.text(ax + 23, y + 50.4, micName, 12, hasMic ? kText : kTextMuted);
    const auto statusDot = [&](double cy, bool muted) {
        pen.color(muted ? kDanger : kToneGreen);
        cairo_new_path(pen.cr);
        cairo_arc(pen.cr, ax + 23 + nameW + 7 + 6, cy, 6, 0, 2 * M_PI);
        cairo_fill(pen.cr);
    };
    if (hasOut) statusDot(y + 24.4, outMuted);
    if (hasMic) statusDot(y + 45.6, micMuted);
}

// ---- Power & batteries ----

/**
 * The weak-charger warning: plugged in, yet the battery has been giving power for the last 15 s and is not nearly
 * full. Near full the charger regulates in and out (5-11 W at 99 %), which would flash the warning on and off.
 */
bool sustainedDrain(const History& battW, double pct, double now) {
    if (!std::isnan(pct) && pct >= 95.0) return false;
    int n = 0;
    double first = now;
    for (const auto& p : battW.points()) {
        if (p.t < now - 15.0) continue;
        if (std::isnan(p.v) || p.v >= -0.3) return false;
        first = std::min(first, p.t);
        ++n;
    }
    return n >= 2 && now - first >= 9.0;
}

void drawPowerBattery(const Pen& pen, double x, double y, const WidgetContext& ctx, const WidgetHistory& h) {
    const Thresholds& th = ctx.thresholds;
    gridTiles(pen, x, y);

    // Power and the draw
    const double draw = f(ctx, kPowerVphW);
    const std::string dv = std::isnan(draw) ? "--" : num(draw, 2);
    const double block = std::max(pen.measure("Power out", 15, true), pen.measure(dv, 18, true) + 3 + pen.measure("W", 12));
    const double px = x + kGridX1 + (kGridW1 - block) / 2;
    pen.text(px, y + 23.5, "Power out", 15, kTextMuted, true);
    const double dw = pen.text(px, y + 48.6, dv, 18, colorOf(levelOf(draw, th.powerWarnW, th.powerCritW)), true);
    pen.text(px + dw + 3, y + 48.4, "W", 12, kTextMuted);

    // Charger: "Power in", "USB-C PD", "9.2W out of 30W offered", all from one left edge, the block centered in its tile
    const bool plugged = i(ctx, kBatteryPlugged) != 0;
    const double inW = f(ctx, kBatteryInputW), offered = f(ctx, kBatteryPdOfferedW);
    std::string type = plugged ? text(ctx, kBatteryUsbType) : "";
    if (type == "C") type.clear();  // a plain USB-C charger: "USB-C", not "USB-C C"
    const std::string plugName = "USB-C" + (type.empty() ? std::string("") : " " + type);
    const std::string value = !plugged ? "" : std::isnan(inW) ? "--" : num(inW, 1) + "W";
    const std::string tail = !plugged ? "not connected" : std::isnan(offered) ? " in" : " out of " + num(offered, 0) + "W offered";
    const double blockW = std::max({pen.measure("Power in", 15, true), 15 + pen.measure(plugName, 12),
                                    pen.measure(value, 12, true) + pen.measure(tail, 12)});
    const double cx = x + kGridX2 + (kGridW2 - blockW) / 2;
    pen.text(cx, y + 23.5, "Power in", 15, kTextMuted, true);
    const int64_t status = i(ctx, kBatteryStatus);
    const bool full = status == static_cast<int64_t>(BatteryStatus::Full) || text(ctx, kBatteryChargerMode) == "Full";
    const auto plugLine = [&](const std::string& label, Color c, bool crossed) {
        scaled(pen, cx, y + 37.4, 0.68, [&] { iconPlug(pen, 0, 0, c, crossed); });
        pen.text(cx + 15, y + 41.5, label, 12, c);
    };
    if (!plugged) {
        plugLine(plugName, kTextMuted, true);
        pen.text(cx, y + 57, tail, 12, kTextMuted);
    } else {
        // The voice alerts' verdict (kept every second, so it shows the moment the panel is looked at), or 9 s of
        // the panel's own readings for the first minute after plugging in
        const bool draining = !full && ((ok(ctx, kBatteryChargerShort) && i(ctx, kBatteryChargerShort) != 0) ||
                                        sustainedDrain(h.a, f(ctx, kBatteryPct), ctx.now));
        const Color c = draining ? kWarn : kText;
        if (draining) strokeRounded(pen, x + kGridX2 + 0.75, y + 0.75, kGridW2 - 1.5, kUnitH - 1.5, kRadius, kToneYellow, 1.5);
        plugLine(plugName, c, false);
        const double vw = pen.text(cx, y + 57, value, 12, c, true);
        pen.text(cx + vw, y + 57, tail, 12, draining ? kWarn : kTextMuted);
    }

    // Batteries: all 52 px; the time and the right controller end on the card's right edge
    const double bw = 52, bx = x + kGridX3 + 38, right = x + kR;
    const double pct = f(ctx, kBatteryPct);
    const bool charging = status == static_cast<int64_t>(BatteryStatus::Charging);
    const double c1 = y + 23, c2 = y + 49;
    iconHeadset(pen, x + kGridX3 + 9, c1, kTextMuted);
    drawToneBattery(pen, bx, c1, pct, levelOf(pct, th.batteryWarnPct, th.batteryCritPct, true), charging, bw);
    std::string left;
    // From 95 % the charger is topping up: the current tapers, so mAh left / current overshoots (50-90 min shown
    // when it was a few minutes), and the end depends on the charger's cut-off, which isn't readable
    if (charging && ok(ctx, kBatteryTimeToFullS) && !(pct >= 95.0)) left = minutesText(static_cast<double>(i(ctx, kBatteryTimeToFullS))) + " to full";
    else if (!plugged && ok(ctx, kBatteryTimeToEmptyS)) left = minutesText(static_cast<double>(i(ctx, kBatteryTimeToEmptyS))) + " left";
    if (left.size() > 1 && left[0] != ' ') pen.text(right, c1 + 4, left, 12, kTextMuted, false, true);

    const double lp = f(ctx, kCtrlLeftPct), rp = f(ctx, kCtrlRightPct);
    iconController(pen, x + kGridX3 + 9, c2, kTextMuted);
    if (ctx.controllerNimh) {
        drawSegmentBattery(pen, bx, c2, lp, bw, ctx.nimhBarsLeft);
        drawSegmentBattery(pen, right - 4 - bw, c2, rp, bw, ctx.nimhBarsRight);
    } else {
        drawToneBattery(pen, bx, c2, lp, levelOf(lp, th.controllerWarnPct, th.controllerCritPct, true), false, bw);
        drawToneBattery(pen, right - 4 - bw, c2, rp, levelOf(rp, th.controllerWarnPct, th.controllerCritPct, true), false, bw);
    }
}
