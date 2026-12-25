// redux panel: four cards (Overview, Memory, Wi-Fi & audio, Power & batteries).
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

/** Card title (Memory, Streaming, Power), on the content edge */
void reduxTitle(const Pen& pen, double x, double y, const std::string& title) {
    pen.text(x + kEdge, y + 25, title, 17, kTextMuted);
}

// Heights
constexpr double kOvTopH = 170;   // fps tile (fps line, then four boxes) and clock tile, while an app runs
constexpr double kOvTopIdleH = 92;  // no app running: fps line only, no boxes
constexpr double kOvLeftW = 324;  // the fps tile, wide enough for "2880 × 2880 · 150 %"
constexpr Color kTeal = hexColor(0x39c5bb);  // the streaming bar's Frame colour: a game's own resolution setting
constexpr double kOvStripH = 84;       // one graph strip (the PC stats card)
constexpr double kOvLaneStripH = 116;  // one device box: title line, CPU lane over GPU lane
constexpr int kOverviewH = static_cast<int>(kPad + kOvTopH + kTileGap + kOvLaneStripH + kPad);  // Frame box only
constexpr int kOverviewPcH =  // while streaming: Frame box, then PC box
    static_cast<int>(kPad + kOvTopH + kTileGap + kOvLaneStripH + kTileGap + kOvLaneStripH + kPad);
constexpr int kOverviewIdleShrink = static_cast<int>(kOvTopH - kOvTopIdleH);  // no app: no boxes
constexpr int kMemoryH = 68;     // one bar (the Frame's RAM)
constexpr int kMemoryPcH = 100;  // while streaming: Frame RAM, then PC RAM and VRAM
constexpr int kLinkAudioH = static_cast<int>(kPad + 62 + kPad);
constexpr int kPowerBatteryH = static_cast<int>(kPad + 62 + kPad);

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

/** GPU: the word in a rounded box, 22 x 14 */
void iconGpuCard(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.3);
    pen.roundedRect(x + 0.5, cy - 7, 22, 14, 3);
    cairo_stroke(pen.cr);
    cairo_restore(pen.cr);
    const double size = 8.5;
    pen.text(x + 11.5 - pen.measure("GPU", size, true) / 2, cy + size * 0.36, "GPU", size, c, true);
}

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

void iconMic(const Pen& pen, double x, double cy, bool muted) {
    const Color c = muted ? kDanger : kText;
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
    const double size = 14;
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

/** While the PC helper sends: the Overview splits its strips into a PC lane and a Frame lane */
constexpr double kHelperNoticeH = 30;

bool pcStreaming(const WidgetContext& ctx) { return ok(ctx, kPcCpuPct) || ok(ctx, kPcGpuPct) || ok(ctx, kPcFps); }

/** Streaming, but no PC helper: the Overview shows one slim PC line saying so */
bool pcHelperMissing(const WidgetContext& ctx) {
    return !pcStreaming(ctx) && ok(ctx, kPcHelperMissing) && i(ctx, kPcHelperMissing) != 0;
}


/** One lane of a two-lane strip: its graph, plus icon, load and temperature level with it on the left */
/** Machine icon, load % and temperature on one line centred on cy; `scale` 1 in a lane, larger in the Frame-only strip */
void drawLoadLine(const Pen& pen, double x, double cy, bool gpu, bool isPc, const WidgetContext& ctx, double scale,
                  bool wordLead = false) {
    const Thresholds& th = ctx.thresholds;
    const double load = f(ctx, isPc ? (gpu ? kPcGpuPct : kPcCpuPct) : (gpu ? kGpuBusyPct : kCpuUsagePct));
    const double temp = f(ctx, isPc ? (gpu ? kPcGpuTempC : kPcCpuTempC) : (gpu ? kTempGpuC : kTempCpuC));
    const Level loadLevel = gpu ? levelOf(load, th.gpuWarnPct, th.gpuCritPct) : levelOf(load, th.cpuWarnPct, th.cpuCritPct);
    double lx = x + 10 + 30 * scale;
    if (wordLead) {
        pen.text(x + 10, cy + 5, gpu ? "GPU" : "CPU", 14, gpu ? kGpu : kAccent, true);
        lx = x + 10 + 38;
    } else {
        cairo_save(pen.cr);
        cairo_translate(pen.cr, x + 10, cy);
        cairo_scale(pen.cr, scale, scale);
        if (isPc) iconPc(pen, 0, 0, kTextMuted);
        else iconHeadset(pen, 0, 0, kTextMuted);
        cairo_restore(pen.cr);
    }
    const double base = cy + 9 * scale;
    lx += pen.text(lx, base, std::isnan(load) ? "--" : num(load, 0), 25 * scale, colorOf(loadLevel), true);
    lx += 3 * scale + pen.text(lx + 3 * scale, base, "%", 14 * scale, kTextMuted);
    if (!std::isnan(temp)) {
        const double warn = !isPc ? th.tempWarnC : gpu ? kPcGpuTempWarnC : kPcCpuTempWarnC;
        const double crit = !isPc ? th.tempCritC : gpu ? kPcGpuTempCritC : kPcCpuTempCritC;
        pen.text(lx + 8 * scale, base, num(temp, 0) + "°", 15 * scale, colorOf(levelOf(temp, warn, crit), kTextMuted));
    }
}

// The graphs stop kGraphLabelW short so two small grey ms labels fit to their right, outside the graph:
// the budget level beside the dashed line, the latest value at the bottom
constexpr double kGraphLabelW = 28;

void drawGraphMs(const Pen& pen, const GraphArea& area, double budgetMs, const History& history) {
    const double lx = area.x + area.w + 4;
    if (budgetMs > 0) pen.text(lx, std::round(area.yOf(budgetMs)) + 3.5, num(budgetMs, 1), 9, kTextMuted);
    const auto& pts = history.points();
    if (!pts.empty() && pts.back().v == pts.back().v)
        pen.text(lx, area.y + area.h - 1, num(pts.back().v, 1), 9, kTextMuted);
}

void drawStripLane(const Pen& pen, double x, double gx, double gy, double gw, double gh, bool gpu, bool isPc,
                   const WidgetContext& ctx, const History& history, double budgetMs) {
    const Thresholds& th = ctx.thresholds;
    drawLoadLine(pen, x, gy + gh / 2, gpu, isPc, ctx, 1.0, true);

    pen.color(kBg);
    pen.roundedRect(gx, gy, gw, gh, 6);
    cairo_fill(pen.cr);
    const double maxV = budgetMs > 0 ? budgetMs * 1.5 : 16.7;
    GraphArea area {gx, gy, gw, gh, 0.0, maxV, ctx.now, static_cast<double>(std::max(1, ctx.graphSeconds))};
    if (budgetMs > 0) drawGuide(pen, area, budgetMs, kTextMuted);
    const Color c = gpu ? kGpu : kAccent;
    drawSeriesFill(pen, area, history, c, kGpuFillAlpha);
    const double warn = budgetMs > 0 ? budgetMs * th.frameWarnRatio : 1e9;
    const double crit = budgetMs > 0 ? budgetMs * th.frameCritRatio : 1e9;
    drawLevelSeries(pen, area, history, c, warn, crit);
    drawGraphMs(pen, area, budgetMs, history);
}

void drawHelperNotice(const Pen& pen, double x, double y, double w, const WidgetContext& ctx) {
    fillTile(pen, x, y, w, kHelperNoticeH);
    iconPc(pen, x + 10, y + 14, kText);
    pen.text(x + 38, y + 20, "PC", 15, kText, true);
    const bool ja = ctx.language == WidgetLanguage::Ja;
    drawTonePill(pen, x + w - 10 - kGraphLabelW, y + 4, ja ? "PC ヘルパー未接続" : "PC helper not connected", kToneYellow,
                 true);
}

/** While streaming: one box per device. Title line "[icon] Frame" / "[icon] PC" with that machine's fan
 *  at the right ("[fan] 4,344 rpm", the PC's as "[GPU][fan] 1,450 rpm"), then a CPU lane over a GPU lane. */
void drawDeviceBox(const Pen& pen, double x, double y, double w, bool isPc, const WidgetContext& ctx,
                   const History& cpuHistory, const History& gpuHistory, double budgetMs) {
    const double boxH = kOvLaneStripH;
    fillTile(pen, x, y, w, boxH);
    const double tcy = y + 14;
    if (isPc) iconPc(pen, x + 10, tcy, kText);
    else iconHeadset(pen, x + 10, tcy, kText);
    pen.text(x + 38, y + 20, isPc ? "PC" : "Frame", 15, kText, true);

    // Fan, right-aligned: the rpm text, the fan symbol before it, and for the PC the GPU card before that
    double rx = x + w - 10 - kGraphLabelW;  // ends where the graphs end
    const double rpm = f(ctx, isPc ? kPcGpuFanRpm : kFanRpm);
    const bool showFan = isPc ? ok(ctx, kPcGpuFanRpm) : true;
    if (showFan) {
        const std::string num_s = std::isnan(rpm) ? "--" : grouped(rpm);
        const double unitW = pen.measure(" rpm", 13.5);
        pen.text(rx - unitW, tcy + 4.5, " rpm", 13.5, kTextMuted);
        rx -= unitW;
        const double numW = pen.measure(num_s, 13.5, true);
        pen.text(rx - numW, tcy + 4.5, num_s, 13.5, kText, true);
        rx -= numW + 5 + 11;
        iconFan(pen, rx, tcy, kTextMuted);
        if (isPc) {
            rx -= 5 + 23;
            iconGpuCard(pen, rx, tcy, kTextMuted);
        }
        rx -= 10;
    }

    // Badge left of the fan. PC: the helper's version doesn't match ours. Frame: thermal limit, else CPU capped
    const bool throttled = !isPc && (i(ctx, kThrottleCpu) != 0 || i(ctx, kThrottleGpu) != 0);
    const int64_t mismatch = isPc && ok(ctx, kPcHelperMismatch) ? i(ctx, kPcHelperMismatch) : 0;
    const bool ja = ctx.language == WidgetLanguage::Ja;
    if (mismatch == 1) {
        drawTonePill(pen, rx, y + 4, ja ? "PC ヘルパーを更新" : "Update PC helper", kToneYellow, true);
    } else if (mismatch == 2) {
        drawTonePill(pen, rx, y + 4, ja ? "Frame の FPR を更新" : "Update FPR on the Frame", kToneYellow, true);
    } else if (throttled) {
        drawTonePill(pen, rx, y + 4, ctx.language == WidgetLanguage::Ja ? "熱で制限中" : "Thermal limit", kToneRed, true);
    } else if (!isPc) {
        // Capped: the fastest cluster's current max below its hardware max (Playtime or a thermal cap)
        double capped = NAN;
        for (uint16_t k = 0; k < kCpuClusterSlots; ++k) {
            const double mx = f(ctx, kCpuCluster0MaxMhz + k), hw = f(ctx, kCpuCluster0HwMaxMhz + k);
            if (!std::isnan(mx) && !std::isnan(hw) && mx < hw - 1.0) capped = mx;
        }
        if (!std::isnan(capped)) {
            char b[32];
            std::snprintf(b, sizeof(b), "Capped %.1f GHz", capped / 1000.0);
            drawTonePill(pen, rx, y + 4, b, kToneYellow, true);
        }
    }

    const double gx = x + 146, gw = w - 146 - 10 - kGraphLabelW, gy = y + 26, gh = boxH - 26 - 8;
    const double laneH = (gh - 6) / 2;
    drawStripLane(pen, x, gx, gy, gw, laneH, false, isPc, ctx, cpuHistory, budgetMs);
    drawStripLane(pen, x, gx, gy + laneH + 6, gw, laneH, true, isPc, ctx, gpuHistory, budgetMs);
    if (throttled) strokeRounded(pen, x + 1.5, y + 1.5, w - 3, boxH - 3, 7, kToneRed, 3.0);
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

/** Wraps "title - 42m" into at most `maxLines` lines of `width`, right-aligned later. The play time never splits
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

void drawOverview(const Pen& pen, double x, double y, const WidgetContext& ctx, const WidgetHistory& h) {
    const Thresholds& th = ctx.thresholds;
    const bool app = appRunning(ctx);
    const double topH = app ? kOvTopH : kOvTopIdleH;
    const double innerW = kCardW - 2 * kPad;
    const double leftW = kOvLeftW;
    const double rightW = innerW - kTileGap - leftW;
    const double tx = x + kPad, ty = y + kPad;

    // fps tile
    fillTile(pen, tx, ty, leftW, topH);
    // While the PC streams, the headset's compositor only sees decoded frames: show the game's numbers instead
    const bool pc = ok(ctx, kPcFps);
    const double fps = pc ? f(ctx, kPcFps) : f(ctx, kFrameAppFps);
    const double hz = pc && ok(ctx, kPcDisplayHz) ? f(ctx, kPcDisplayHz) : f(ctx, kFrameDisplayHz);
    const Level fpsLevel = std::isnan(hz) ? Level::Normal
                                          : levelOf(fps, hz * th.fpsWarnRatio, hz * th.fpsCritRatio, true);
    double cx = tx + 10;
    cx += pen.text(cx, ty + 52, std::isnan(fps) ? "--" : num(fps, 0), 52, colorOf(fpsLevel), true);
    cx += 4 + pen.text(cx + 4, ty + 52, "fps", 20, kTextMuted);
    const int64_t throttled = !pc && ok(ctx, kFrameAppFps) ? i(ctx, kFrameThrottled) : 0;
    if (throttled > 0) {
        cx += 8 + drawTonePill(pen, cx + 8, ty + 37, "1/" + std::to_string(throttled + 1) + " rate", kToneYellow);
    } else if (!std::isnan(hz)) {
        cx += 6 + pen.text(cx + 6, ty + 52, "/ " + num(hz, 0) + " Hz", 17, kTextMuted);
    }
    {
        // Where the frames come from: "[PC] PC" while streaming, "[headset] Frame" otherwise.
        // Its text sits on the same baseline as "/ 90 Hz"
        const bool onPc = pc || pcHelperMissing(ctx);
        const char* label = onPc ? "PC" : "Frame";
        const double pl = cx + 8, pt = ty + 37, pw = 8 + 22 + 5 + pen.measure(label, 13, true) + 9;
        pen.color(kControl);
        pen.roundedRect(pl, pt, pw, 21, 10.5);
        cairo_fill(pen.cr);
        if (onPc) iconPc(pen, pl + 8, pt + 10.5, kText);
        else iconHeadset(pen, pl + 8, pt + 10.5, kText);
        pen.text(pl + 8 + 22 + 5, pt + 15, label, 13, kText, true);
    }

    // Four boxes, a small grey label over each value: reprojected | resolution · SteamVR %,
    //                                                  frames dropped | game multiplier
    if (app) {
    const uint16_t rpId = pc ? kPcReprojPct : kSessionReprojPct;
    const uint16_t dropId = pc ? kPcDropped : kSessionDropped;
    const uint16_t recentId = pc ? kPcDropRecent : kSessionDropRecent;
    const uint16_t wId = pc ? kPcRenderW : kRenderW, hId = pc ? kPcRenderH : kRenderH;
    const uint16_t vrId = pc ? kPcRenderVrPct : kRenderVrPct, gameId = pc ? kPcRenderGamePct : kRenderGamePct;
    const double boxGap = 6, boxH = 40, leftBoxW = 128, rightBoxW = leftW - 20 - boxGap - leftBoxW;
    const double row1 = ty + 74, row2 = row1 + boxH + boxGap;
    const auto box = [&](double bx, double by, double bw, const char* label) {
        pen.color(kBg);
        pen.roundedRect(bx, by, bw, boxH, 6);
        cairo_fill(pen.cr);
        pen.text(bx + 9, by + 14, label, 10, kTextMuted);
    };
    const double c1 = tx + 10, c2 = c1 + leftBoxW + boxGap;
    const double rp = f(ctx, rpId);
    box(c1, row1, leftBoxW, "REPROJECTED");
    pen.text(c1 + 9, row1 + 33, ok(ctx, rpId) ? num(rp, rp < 10 ? 1 : 0) + " %" : "--", 16,
             ok(ctx, rpId) ? colorOf(levelOf(rp, th.reprojWarnPct, th.reprojCritPct)) : kTextMuted, true);
    box(c1, row2, leftBoxW, "FRAMES DROPPED");
    pen.text(c1 + 9, row2 + 33, ok(ctx, dropId) ? grouped(static_cast<double>(i(ctx, dropId))) : "--", 16,
             !ok(ctx, dropId) ? kTextMuted : i(ctx, recentId) != 0 ? kWarn : kText, true);
    box(c2, row1, rightBoxW, "RESOLUTION · STEAMVR %");
    if (ok(ctx, wId) && ok(ctx, hId)) {
        double vx = c2 + 9;
        vx += pen.text(vx, row1 + 33, num(f(ctx, wId), 0) + " × " + num(f(ctx, hId), 0), 16, kText, true);
        if (ok(ctx, vrId)) {
            vx += pen.text(vx, row1 + 33, " · ", 16, kTextMuted);
            const double vr = f(ctx, vrId);  // -1 = SteamVR on Auto
            pen.text(vx, row1 + 33, vr < 0 ? "Auto" : num(vr, 0) + " %", 16, kText, true);
        }
    } else {
        pen.text(c2 + 9, row1 + 33, "--", 16, kTextMuted, true);
    }
    box(c2, row2, rightBoxW, "GAME MULTIPLIER");
    const double game = f(ctx, gameId);
    // Turquoise when the game has its own setting (not 100 %); white otherwise
    pen.text(c2 + 9, row2 + 33, ok(ctx, gameId) ? num(game, 0) + " %" : "--", 16,
             !ok(ctx, gameId) ? kTextMuted : std::fabs(game - 100.0) > 0.5 ? kTeal : kText, true);
    }

    // Clock tile: time, then "Game title - 42m" on up to three right-aligned lines at the bottom (no scrolling).
    // With the clock off the title has the tile to itself: larger, in the middle, up to five lines.
    const double rx = tx + leftW + kTileGap;
    fillTile(pen, rx, ty, rightW, topH);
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
    double timeRight = rx + rightW - 10;
    if (!ampm.empty()) {  // small, so "12:59 PM" stays inside the tile
        timeRight -= pen.text(timeRight, ty + 42, ampm, 16, kTextMuted, false, true) + 5;
    }
    if (!clockOff) pen.text(timeRight, ty + 42, hhmm, 34, kText, true, true);
    const double titleSize = clockOff ? 19 : 14, lineH = clockOff ? 25 : 18, right = rx + rightW - 10;
    const auto lastBaseOf = [&](size_t lineCount) {
        if (!clockOff) return ty + topH - 14;
        return std::round(ty + topH / 2 + titleSize * 0.36 + static_cast<double>(lineCount - 1) * lineH / 2);
    };
    // A flat game gets its title and play time only: the boxes are VR numbers
    const bool flat = !app && ok(ctx, kFlatGameName);
    if (app || flat) {
        const std::string game = flat                    ? text(ctx, kFlatGameName)
                                 : ok(ctx, kPcGameName)  ? text(ctx, kPcGameName)
                                 : ok(ctx, kSceneAppName) ? text(ctx, kSceneAppName)
                                                          : text(ctx, kSceneAppKey);
        const std::string tail = ok(ctx, kSessionSeconds)
                                     ? " - " + shortDuration(static_cast<double>(i(ctx, kSessionSeconds)))
                                     : "";
        const int maxLines = clockOff ? (flat ? 3 : 5) : (flat ? 2 : 3);
        const std::vector<TitleLine> lines = wrapTitle(pen, game, tail, titleSize, rightW - 20, maxLines);
        const double lastBase = lastBaseOf(lines.size());
        for (size_t k = 0; k < lines.size(); ++k) {
            const double base = lastBase - static_cast<double>(lines.size() - 1 - k) * lineH;
            const TitleLine& line = lines[k];
            if (line.tail && line.text.size() >= tail.size() - 1) {
                // Title part white, play time grey
                const bool own = line.text.size() < tail.size();  // the play time alone on its line
                const std::string tailText = own ? line.text : tail;
                const std::string head = own ? "" : line.text.substr(0, line.text.size() - tail.size());
                const double tailW = pen.measure(tailText, titleSize);
                const double headW = pen.measure(head, titleSize);
                pen.text(right - tailW - headW, base, head, titleSize, kText);
                pen.text(right - tailW, base, tailText, titleSize, kTextMuted);
            } else {
                pen.text(right, base, line.text, titleSize, kText, false, true);
            }
        }
    } else {
        pen.text(right, lastBaseOf(1), "SteamVR", titleSize, kTextMuted, false, true);
    }

    const double budget = std::isnan(hz) || hz <= 0 ? 0.0 : 1000.0 / hz;
    const double s1 = ty + topH + kTileGap;
    // A Frame box (CPU, then GPU) with its fan in the title line; while streaming a PC box below it
    drawDeviceBox(pen, tx, s1, innerW, false, ctx, h.c, h.d, budget);
    if (pcStreaming(ctx)) drawDeviceBox(pen, tx, s1 + kOvLaneStripH + kTileGap, innerW, true, ctx, h.a, h.b, budget);
    else if (pcHelperMissing(ctx)) drawHelperNotice(pen, tx, s1 + kOvLaneStripH + kTileGap, innerW, ctx);
}

// ---- Memory ----

/** Text inside a bar that inverts where the fill ends: dark over the fill, `light` over the empty part */
void barText(const Pen& pen, double left, double baseline, const std::string& s, double size, double barY,
             double barH, double fillEnd, Color light) {
    cairo_save(pen.cr);
    cairo_rectangle(pen.cr, left - 2, barY, std::max(0.0, fillEnd - left + 2), barH);
    cairo_clip(pen.cr);
    pen.text(left, baseline, s, size, kBg, true);
    cairo_restore(pen.cr);
    cairo_save(pen.cr);
    cairo_rectangle(pen.cr, fillEnd, barY, 4000, barH);
    cairo_clip(pen.cr);
    pen.text(left, baseline, s, size, light, true);
    cairo_restore(pen.cr);
}

struct BarPart {
    double gib;
    Color color;
    std::string label;
};

/** A memory bar: filled shares of `total`, their labels inside, the amount at the right end (all inverting) */
void drawMemBar(const Pen& pen, double bx, double by, double bw, double bh, double total,
                std::initializer_list<BarPart> parts, const std::string& amount, double size = 13,
                double radius = 6, double labelSize = 0) {
    if (!(labelSize > 0)) labelSize = size;
    pen.color(kBg);
    pen.roundedRect(bx, by, bw, bh, radius);
    cairo_fill(pen.cr);
    double fillEnd = bx;
    cairo_save(pen.cr);
    pen.roundedRect(bx, by, bw, bh, radius);
    cairo_clip(pen.cr);
    bool first = true;
    for (const BarPart& p : parts) {
        if (std::isnan(p.gib) || !(total > 0) || p.gib <= 0) continue;
        const double start = fillEnd + (first ? 0.0 : 2.0);
        const double w = std::min(bx + bw, start + bw * p.gib / total) - start;
        if (w <= 0) continue;
        pen.color(p.color);
        cairo_rectangle(pen.cr, start, by, w, bh);
        cairo_fill(pen.cr);
        fillEnd = start + w;
        first = false;
    }
    cairo_restore(pen.cr);

    const double base = by + bh / 2 + size * 0.35;
    const double amountW = pen.measure(amount, size, true);
    const double amountX = bx + bw - 8 - amountW;
    barText(pen, amountX, base, amount, size, by, bh, fillEnd, kText);
    // labels: each inside its own share when it fits there and stays clear of the amount
    double start = bx;
    first = true;
    for (const BarPart& p : parts) {
        if (std::isnan(p.gib) || !(total > 0)) continue;
        const double w = bw * std::max(0.0, p.gib) / total;
        const double s0 = start + (first ? 0.0 : 2.0);
        const bool only = parts.size() == 1;
        std::string label = p.label;
        // too narrow for "GPU 1.7": try just "GPU"
        if (!only && pen.measure(label, labelSize, true) + 14 > w && label.find(' ') != std::string::npos)
            label = label.substr(0, label.find(' '));
        const double lw = pen.measure(label, labelSize, true);
        const double lbase = by + bh / 2 + labelSize * 0.35;
        if (!label.empty() && (only || lw + 14 <= w) && s0 + 7 + lw + 10 <= amountX)
            barText(pen, s0 + 7, lbase, label, labelSize, by, bh, fillEnd, kTextMuted);
        start = s0 + w;
        first = false;
    }
}

void drawMemory(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const double used = f(ctx, kRamUsedGib), total = f(ctx, kRamTotalGib);
    double gpu = f(ctx, kGpuMemGib);
    const bool pc = pcStreaming(ctx);
    const double lx = x + kEdge, r = x + kCardW - kEdge, bh = 22;
    double by = y + 34;
    double bx = lx;
    if (pc) {
        iconHeadset(pen, lx, by + bh / 2, kTextMuted);
        bx = lx + 32;
    }
    if (std::isnan(gpu) || gpu > used) gpu = std::isnan(gpu) || std::isnan(used) ? 0.0 : used;
    const std::string amount = std::isnan(used) ? "--" : num(used, 1) + " / " + num(total, 1) + " GB";
    drawMemBar(pen, bx, by, r - bx, bh, total,
               {{gpu, kGpu, "GPU " + num(gpu, 1)}, {used - gpu, kAccent, "Apps " + num(used - gpu, 1)}}, amount,
               13, 6, 10);
    if (!pc) return;

    // PC: RAM over VRAM, two thin bars in one bar's height, both the full width
    by += bh + 10;
    iconPc(pen, lx, by + bh / 2, kTextMuted);
    const double thinH = (bh - 2) / 2;
    const auto pcBar = [&](double by2, uint16_t usedId, uint16_t totalId, Color c, const char* label) {
        const double u = f(ctx, usedId), t = f(ctx, totalId);
        const std::string a = std::isnan(u) ? "--" : num(u, 1) + " / " + num(t, 0) + " GB";
        drawMemBar(pen, bx, by2, r - bx, thinH, t, {{u, c, label}}, a, 10, 3);
    };
    pcBar(by, kPcRamUsedGib, kPcRamTotalGib, kAccent, "RAM");
    pcBar(by + thinH + 2, kPcVramUsedGib, kPcVramTotalGib, kGpu, "VRAM");
}

// ---- Wi-Fi & audio ----

// Wi-Fi/Audio and Power share one grid: three tiles of these widths, so the tile edges line up between the cards
constexpr double kGridW1 = 118, kGridW2 = 168;
constexpr double kGridW3 = kCardW - 2 * kPad - kGridW1 - kGridW2 - 2 * kTileGap;
constexpr double kGridTileH = 62;

/** "67m", minutes only, so "142m to full" still fits next to the battery */
std::string minutesText(double seconds) {
    if (std::isnan(seconds) || seconds < 0) return "";
    return std::to_string(static_cast<long>(seconds / 60.0 + 0.5)) + "m";
}

void drawLinkAudio(const Pen& pen, double x, double y, const WidgetContext& ctx) {
    const Thresholds& th = ctx.thresholds;
    const double tx = x + kPad, ty = y + kPad;
    const double l1 = ty + 25, l2 = ty + 51;
    const double mx = tx + kGridW1 + kTileGap, ax = mx + kGridW2 + kTileGap;
    fillTile(pen, tx, ty, kGridW1, kGridTileH);
    fillTile(pen, mx, ty, kGridW2, kGridTileH);
    fillTile(pen, ax, ty, kGridW3, kGridTileH);
    const bool connected = i(ctx, kNetConnected) != 0;

    // Rates: up over down
    for (int k = 0; k < 2; ++k) {
        const double b = k == 0 ? l1 : l2;
        double cx = tx + 10;
        if (!connected) { pen.text(cx, b, "--", 20, kTextMuted, true); continue; }
        const RateText r = formatRate(f(ctx, k == 0 ? kNetTxMbps : kNetRxMbps));
        cx += drawArrow(pen, cx, b, k == 0, kTextMuted) + 4;
        cx += pen.text(cx, b, r.value, 20, kText, true);
        pen.text(cx, b, r.unit, 13, kTextMuted);
    }

    // Link: name over signal, each line centered in the tile
    const auto centered = [&](double width) { return mx + (kGridW2 - width) / 2.0; };
    if (!connected) {
        const double c1 = centered(44 + pen.measure("Not connected", 14));
        iconAntenna(pen, c1, l1 + 2, 0, kTextMuted);
        pen.text(c1 + 44, l1, "Not connected", 14, kTextMuted);
        pen.text(centered(pen.measure("--", 20, true)), l2, "--", 20, kTextMuted, true);
    } else {
        const double dbm = f(ctx, kNetSignalDbm);
        const Level sig = levelOf(dbm, th.wifiWarnDbm, th.wifiCritDbm, true);
        const std::string name = i(ctx, kNetHomeWifi) != 0 ? "Wi-Fi" : "Dongle";
        const std::string dv = std::isnan(dbm) ? "--" : num(dbm, 0);
        const double c1 = centered(44 + pen.measure(name, 15));
        iconAntenna(pen, c1, l1 + 2, std::max(1, wifiBars(dbm, th)), colorOf(sig));
        pen.text(c1 + 44, l1, name, 15, kTextMuted);
        const double c2 = centered(pen.measure(dv, 20, true) + 4 + pen.measure("dBm", 13));
        const double dw = pen.text(c2, l2, dv, 20, sig == Level::Normal ? kText : colorOf(sig), true);
        pen.text(c2 + dw + 4, l2, "dBm", 13, kTextMuted);
    }

    // Audio
    const double aw = kGridW3;
    if (i(ctx, kAudioOutHeadphones) != 0) iconHeadphones(pen, ax + 10, l1 - 6, kText);
    else iconSpeaker(pen, ax + 10, l1 - 5, kText);
    const bool outMuted = i(ctx, kAudioOutMuted) != 0;
    const std::string vol = outMuted ? "Muted" : "";  // no volume, only a mute note
    const double volW = pen.measure(vol, 14);
    pen.text(ax + aw - 10, l1, vol, 14, outMuted ? kDanger : kTextMuted, false, true);
    pen.text(ax + 32, l1, ellipsize(pen, ok(ctx, kAudioOutName) ? text(ctx, kAudioOutName) : "--", 16,
                                    aw - 46 - volW), 16, kText);
    const bool micMuted = i(ctx, kAudioInMuted) != 0;
    iconMic(pen, ax + 10, l2 - 5, micMuted);
    if (ok(ctx, kAudioInName)) {
        // Live / Muted right after the name
        const std::string tag = micMuted ? "Muted" : "Live";
        const double pillW = pen.measure(tag, 12.5, true) + 16;
        const double nw = pen.text(ax + 32, l2, ellipsize(pen, text(ctx, kAudioInName), 16, aw - 48 - pillW), 16, kText);
        drawTonePill(pen, ax + 32 + nw + 6, l2 - 15, tag, micMuted ? kToneRed : kToneGreen, false, 12.5);
    } else {
        pen.text(ax + 32, l2, "No mic", 16, kTextMuted);
    }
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
    const double tx = x + kPad, ty = y + kPad;
    const double l1 = ty + 25, l2 = ty + 51;
    const double mx = tx + kGridW1 + kTileGap, bx0 = mx + kGridW2 + kTileGap;
    fillTile(pen, tx, ty, kGridW1, kGridTileH);
    fillTile(pen, mx, ty, kGridW2, kGridTileH);
    fillTile(pen, bx0, ty, kGridW3, kGridTileH);

    // Power and the draw
    pen.text(tx + 10, l1, "Power", 15, kTextMuted);
    const double draw = f(ctx, kPowerVphW);
    const double dw = pen.text(tx + 10, l2, std::isnan(draw) ? "--" : num(draw, 2), 20,
                               colorOf(levelOf(draw, th.powerWarnW, th.powerCritW)), true);
    pen.text(tx + 10 + dw + 3, l2, "W", 13, kTextMuted);

    // Charger: "USB-C PD" over "9.2W out of 30W offered"
    const bool plugged = i(ctx, kBatteryPlugged) != 0;
    const int64_t status = i(ctx, kBatteryStatus);
    const bool full = status == static_cast<int64_t>(BatteryStatus::Full) || text(ctx, kBatteryChargerMode) == "Full";
    // Each line centered in the tile
    const auto centered = [&](double width) { return mx + (kGridW2 - width) / 2.0; };
    if (!plugged) {
        const double c1 = centered(22 + pen.measure("USB-C", 15));
        iconPlug(pen, c1, l1 - 5, kTextMuted, true);
        pen.text(c1 + 22, l1, "USB-C", 15, kTextMuted);
        pen.text(centered(pen.measure("not connected", 15)), l2, "not connected", 15, kTextMuted);
    } else {
        const double inW = f(ctx, kBatteryInputW);
        const double offered = f(ctx, kBatteryPdOfferedW);
        // The voice alerts' verdict (kept every second, so it shows the moment the panel is looked at), or 9 s of
        // the panel's own readings for the first minute after plugging in
        const bool draining = !full && ((ok(ctx, kBatteryChargerShort) && i(ctx, kBatteryChargerShort) != 0) ||
                                        sustainedDrain(h.a, f(ctx, kBatteryPct), ctx.now));
        std::string type = text(ctx, kBatteryUsbType);
        if (type == "C") type.clear();  // a plain USB-C charger: "USB-C", not "USB-C C"
        const Color c = draining ? kWarn : kText;
        if (draining) strokeRounded(pen, mx + 0.75, ty + 0.75, kGridW2 - 1.5, kGridTileH - 1.5, 8, kToneYellow, 1.5);
        const std::string label = "USB-C" + (type.empty() ? std::string("") : " " + type);
        const double c1 = centered(22 + pen.measure(label, 15));
        iconPlug(pen, c1, l1 - 5, c, false);
        pen.text(c1 + 22, l1, label, 15, c);
        const std::string value = std::isnan(inW) ? "--" : num(inW, 1) + "W";
        const std::string tail = std::isnan(offered) ? " in" : " out of " + num(offered, 0) + "W offered";
        const double c2 = centered(pen.measure(value, 13, true) + pen.measure(tail, 13));
        const double vw = pen.text(c2, l2, value, 13, c, true);
        pen.text(c2 + vw, l2, tail, 13, draining ? kWarn : kTextMuted);
    }

    // Batteries: all 52 px; the time and the right controller end at the tile's right edge
    const double bw = 52, right = bx0 + kGridW3 - 10;
    const double pct = f(ctx, kBatteryPct);
    const bool charging = status == static_cast<int64_t>(BatteryStatus::Charging);
    const double c1 = l1 - 5, c2 = l2 - 5;
    iconHeadset(pen, bx0 + 10, c1, kTextMuted);
    drawToneBattery(pen, bx0 + 38, c1, pct, levelOf(pct, th.batteryWarnPct, th.batteryCritPct, true), charging, bw);
    std::string left;
    // From 95 % the charger is topping up: the current tapers, so mAh left / current overshoots (50-90 min shown
    // when it was a few minutes), and the end depends on the charger's cut-off, which isn't readable
    if (charging && ok(ctx, kBatteryTimeToFullS) && !(pct >= 95.0)) left = minutesText(static_cast<double>(i(ctx, kBatteryTimeToFullS))) + " to full";
    else if (!plugged && ok(ctx, kBatteryTimeToEmptyS)) left = minutesText(static_cast<double>(i(ctx, kBatteryTimeToEmptyS))) + " left";
    if (left.size() > 1 && left[0] != ' ') pen.text(right, c1 + 5, left, 13, kTextMuted, false, true);

    const double lp = f(ctx, kCtrlLeftPct), rp = f(ctx, kCtrlRightPct);
    iconController(pen, bx0 + 10, c2, kTextMuted);
    if (ctx.controllerNimh) {
        drawSegmentBattery(pen, bx0 + 38, c2, lp, bw, ctx.nimhBarsLeft);
        drawSegmentBattery(pen, right - 4 - bw, c2, rp, bw, ctx.nimhBarsRight);
    } else {
        drawToneBattery(pen, bx0 + 38, c2, lp, levelOf(lp, th.controllerWarnPct, th.controllerCritPct, true), false, bw);
        drawToneBattery(pen, right - 4 - bw, c2, rp, levelOf(rp, th.controllerWarnPct, th.controllerCritPct, true), false, bw);
    }
}
