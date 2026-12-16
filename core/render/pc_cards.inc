// Redux PC column: the PC's own numbers while it streams to the Frame (sent by the redux PC helper,
// headset/pc_link.cpp). Included inside widgets.cpp's anonymous namespace after the redux panel cards, so it
// uses their helpers. Both cards have no height while the PC is silent, which hides their column.

constexpr double kPcTitleH = 28;
constexpr double kPcMemH = 24;
constexpr int kPcStatsH =
    static_cast<int>(kPad + kPcTitleH + kOvStripH + kTileGap + kOvStripH + kTileGap + kPcMemH + kPad);
constexpr double kStGraphH = 38;  // same as one lane of the Overview's CPU and GPU strips
constexpr double kStBarH = 22;
constexpr double kStTopH = kStGraphH + 6 + kStBarH;  // graph, then the bar under it, beside the numbers
constexpr int kStreamingH = static_cast<int>(kPad + kStTopH + kPad + 6);  // graph and bar beside the title

// Desktop parts run hotter than the headset (the headset's temperature thresholds don't fit them)
constexpr double kPcCpuTempWarnC = 85, kPcCpuTempCritC = 95;
constexpr double kPcGpuTempWarnC = 80, kPcGpuTempCritC = 87;

bool pcActive(const WidgetContext& ctx) { return pcStreaming(ctx); }
// The latency can drop out for a while although the stream is fine (SteamVR's numbers fail a check on the PC).
// While the PC helper keeps sending, the card stays for this long and shows the gap instead of vanishing.
constexpr double kStreamGapHoldSec = 60;
double gStreamSeenAt = -1e9;

bool streamActive(const WidgetContext& ctx) {
    if (ok(ctx, kStreamTotalMs)) {
        gStreamSeenAt = ctx.now;
        return true;
    }
    if (!pcStreaming(ctx)) {
        gStreamSeenAt = -1e9;  // the stream is over: a new one starts without the card until it has a latency
        return false;
    }
    const double age = ctx.now - gStreamSeenAt;
    return age >= 0 && age < kStreamGapHoldSec;
}

void drawLoadStrip(const Pen& pen, double x, double y, double w, const char* label, Color c, double load,
                   Level loadLevel, double temp, Level tempLevel, const History& history, double budgetMs,
                   const WidgetContext& ctx) {
    const Thresholds& th = ctx.thresholds;
    fillTile(pen, x, y, w, kOvStripH);
    pen.text(x + 10, y + 20, label, 15, c, true);
    const double lw = pen.text(x + 10, y + 54, std::isnan(load) ? "--" : num(load, 0), 34, colorOf(loadLevel), true);
    pen.text(x + 12 + lw, y + 54, "%", 17, kTextMuted);
    pen.text(x + 10, y + 76, std::isnan(temp) ? "-- °C" : num(temp, 0) + " °C", 18, colorOf(tempLevel));
    const double gx = x + 146, gw = w - 146 - 10, gy = y + 26, gh = kOvStripH - 26 - 8;
    pen.color(kBg);
    pen.roundedRect(gx, gy, gw, gh, 6);
    cairo_fill(pen.cr);
    const double maxV = budgetMs > 0 ? budgetMs * 1.5 : 16.7;
    GraphArea area {gx, gy, gw, gh, 0.0, maxV, ctx.now, static_cast<double>(std::max(1, ctx.graphSeconds))};
    if (budgetMs > 0) drawGuide(pen, area, budgetMs, kTextMuted);
    drawSeriesFill(pen, area, history, c, kGpuFillAlpha);
    const double warn = budgetMs > 0 ? budgetMs * th.frameWarnRatio : 1e9;
    const double crit = budgetMs > 0 ? budgetMs * th.frameCritRatio : 1e9;
    drawLevelSeries(pen, area, history, c, warn, crit);
}

void drawPcStats(const Pen& pen, double x, double y, const WidgetContext& ctx, const WidgetHistory& h) {
    const Thresholds& th = ctx.thresholds;
    const double innerW = kCardW - 2 * kPad, tx = x + kPad;
    double ty = y + kPad;
    const double tw = pen.text(tx + 4, ty + 19, "PC", 17, kTextMuted);
    std::string names = text(ctx, kPcCpuName);
    const std::string gpuName = text(ctx, kPcGpuName);
    if (!gpuName.empty()) names += (names.empty() ? "" : " · ") + gpuName;
    if (!names.empty()) {
        const double avail = innerW - tw - 20;
        pen.text(tx + tw + 14, ty + 19, ellipsize(pen, names, 14, avail), 14, kTextMuted);
    }
    ty += kPcTitleH;
    const double hz = f(ctx, kPcDisplayHz);
    const double budget = std::isnan(hz) || hz <= 0 ? 0.0 : 1000.0 / hz;
    const double cpu = f(ctx, kPcCpuPct), cpuT = f(ctx, kPcCpuTempC);
    const double gpu = f(ctx, kPcGpuPct), gpuT = f(ctx, kPcGpuTempC);
    drawLoadStrip(pen, tx, ty, innerW, "CPU", kAccent, cpu, levelOf(cpu, th.cpuWarnPct, th.cpuCritPct), cpuT,
                  levelOf(cpuT, kPcCpuTempWarnC, kPcCpuTempCritC), h.c, budget, ctx);
    ty += kOvStripH + kTileGap;
    drawLoadStrip(pen, tx, ty, innerW, "GPU", kGpu, gpu, levelOf(gpu, th.gpuWarnPct, th.gpuCritPct), gpuT,
                  levelOf(gpuT, kPcGpuTempWarnC, kPcGpuTempCritC), h.d, budget, ctx);
    ty += kOvStripH + kTileGap;

    // VRAM left, RAM right
    const auto memText = [&](uint16_t used, uint16_t total) {
        return std::make_pair(ok(ctx, used) ? num(f(ctx, used), 1) : std::string("--"),
                              ok(ctx, total) ? " / " + num(f(ctx, total), 0) + " GB" : std::string(""));
    };
    const double base = ty + 18;
    double cx = tx + 4;
    const auto vram = memText(kPcVramUsedGib, kPcVramTotalGib);
    cx += pen.text(cx, base, "VRAM ", 15, kTextMuted);
    cx += pen.text(cx, base, vram.first, 18, kText, true);
    pen.text(cx, base, vram.second, 15, kTextMuted);
    const auto ram = memText(kPcRamUsedGib, kPcRamTotalGib);
    const double rw = pen.measure("RAM ", 15) + pen.measure(ram.first, 18, true) + pen.measure(ram.second, 15);
    cx = tx + innerW - 4 - rw;
    cx += pen.text(cx, base, "RAM ", 15, kTextMuted);
    cx += pen.text(cx, base, ram.first, 18, kText, true);
    pen.text(cx, base, ram.second, 15, kTextMuted);
}

struct StreamPart {
    uint16_t id;
    const char* name;
    Color color;
};

const StreamPart kStreamParts[] = {
    {kStreamGameMs, "Game", hexColor(0xa371f7)},    {kStreamEncodeMs, "Encode", hexColor(0xe27dfd)},
    {kStreamSendMs, "Send", hexColor(0xf0883e)},    {kStreamNetworkMs, "Network", hexColor(0x58a6ff)},
    {kStreamDecodeMs, "Decode", hexColor(0x39c5bb)}, {kStreamWaitMs, "Wait", hexColor(0x6e7681)},
};

/** Wi-Fi: two arcs and a dot, 14 x 12 */
void iconWifi(const Pen& pen, double x, double cy, Color c) {
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.color(c);
    cairo_set_line_width(pen.cr, 1.6);
    cairo_set_line_cap(pen.cr, CAIRO_LINE_CAP_ROUND);
    const double ox = x + 7, oy = cy + 5;
    cairo_arc(pen.cr, ox, oy, 8.5, -M_PI * 0.78, -M_PI * 0.22);
    cairo_stroke(pen.cr);
    cairo_arc(pen.cr, ox, oy, 5, -M_PI * 0.78, -M_PI * 0.22);
    cairo_stroke(pen.cr);
    cairo_arc(pen.cr, ox, oy - 0.5, 1.4, 0, 2 * M_PI);
    cairo_fill(pen.cr);
    cairo_restore(pen.cr);
}

void drawStreaming(const Pen& pen, double x, double y, const WidgetContext& ctx, const WidgetHistory& h) {
    const double innerW = kCardW - 2 * kPad, tx = x + kPad;
    double ty = y + kPad;
    reduxTitle(pen, x, y, "Streaming");

    // "56 ms latency" under the title, level with the bar, same size as the Overview's CPU and GPU lanes.
    // (The "worst 5 %" line was dropped: it only covered the last second.)
    const std::string total = ok(ctx, kStreamTotalMs) ? num(f(ctx, kStreamTotalMs), 0) : "--";
    const double numEnd = x + kEdge + pen.measure(total, 25, true);
    const double b1 = ty + kStGraphH + 6 + kStBarH / 2 + 9 - 12;
    pen.text(numEnd, b1, total, 25, kText, true, true);
    pen.text(numEnd + 4, b1, "ms latency", 14, kTextMuted);
    // The bitrate under it, smaller: Steam's own figure and unit (Mibit/s), so it matches Steam's overlay
    const std::string rate = ok(ctx, kStreamMbps) ? num(f(ctx, kStreamMbps), 0) : "--";
    const double rateEnd = x + kEdge + pen.measure(rate, 15, true);
    pen.text(rateEnd, b1 + 21, rate, 15, kText, true, true);
    pen.text(rateEnd + 4, b1 + 21, "Mibit/s", 13, kTextMuted);

    // Graph and bar line up with the Overview strips' graphs (146 px in, 10 px short of the edge)
    const double gx = tx + 146, gw = innerW - 146 - 10, gy = ty, gh = kStGraphH;
    pen.color(kBg);
    pen.roundedRect(gx, gy, gw, gh, 6);
    cairo_fill(pen.cr);
    GraphArea area {gx, gy, gw, gh, 0.0, 120.0, ctx.now, static_cast<double>(std::max(1, ctx.graphSeconds))};
    const Color lc = hexColor(0xa371f7);
    drawSeriesFill(pen, area, h.a, lc, kGpuFillAlpha);
    drawLevelSeries(pen, area, h.a, lc, 1e9, 1e9);
    ty += kStGraphH + 6;

    // Where the time goes, in three parts: the PC (game + encode), the link (send + network),
    // the Frame (decode + waiting for its screen). Icon and ms inside each part.
    const auto val = [&](uint16_t id) { const double v = f(ctx, id); return std::isnan(v) || v < 0 ? 0.0 : v; };
    struct Part {
        double ms;
        Color color;
        int icon;  // 0 PC, 1 Wi-Fi, 2 headset
    } parts[] = {{val(kStreamGameMs) + val(kStreamEncodeMs), kAccent, 0},
                 {val(kStreamSendMs) + val(kStreamNetworkMs), kGpu, 1},
                 {val(kStreamDecodeMs) + val(kStreamWaitMs), hexColor(0x39c5bb), 2}};
    double sum = 0;
    for (const Part& p : parts) sum += p.ms;
    if (sum <= 0 || !ok(ctx, kStreamTotalMs)) {
        pen.color(kBg);
        pen.roundedRect(gx, ty, gw, kStBarH, 6);
        cairo_fill(pen.cr);
        const char* none = "no latency reading";
        pen.text(gx + (gw - pen.measure(none, 13)) / 2, ty + kStBarH / 2 + 4.5, none, 13, kTextMuted);
        return;
    }
    const double gap = 2, avail = gw - 2 * gap;
    double widths[3], minW[3], extra = 0;
    for (int k = 0; k < 3; ++k) {
        const double iconW = parts[k].icon == 1 ? 14 : 22;
        minW[k] = 7 + iconW + 5 + pen.measure(num(parts[k].ms, 0), 13, true) + 8;
        widths[k] = avail * parts[k].ms / sum;
        if (widths[k] < minW[k]) {
            extra += minW[k] - widths[k];
            widths[k] = minW[k];
        }
    }
    int widest = 0;
    for (int k = 1; k < 3; ++k)
        if (widths[k] > widths[widest]) widest = k;
    widths[widest] -= extra;  // the room the small parts needed comes from the biggest
    double bx = gx;
    for (int k = 0; k < 3; ++k) {
        pen.color(parts[k].color);
        const double rl = k == 0 ? 6 : 0, rr = k == 2 ? 6 : 0;
        if (rl > 0 || rr > 0) {
            pen.roundedRect(bx, ty, widths[k], kStBarH, 6);
            cairo_fill(pen.cr);
            // square off the inner side
            cairo_rectangle(pen.cr, k == 0 ? bx + widths[k] - 6 : bx, ty, 6, kStBarH);
            cairo_fill(pen.cr);
        } else {
            cairo_rectangle(pen.cr, bx, ty, widths[k], kStBarH);
            cairo_fill(pen.cr);
        }
        double ix = bx + 7;
        const double cy = ty + kStBarH / 2;
        if (parts[k].icon == 0) iconPc(pen, ix, cy, kBg);
        else if (parts[k].icon == 1) iconWifi(pen, ix, cy, kBg);
        else iconHeadset(pen, ix, cy, kBg);
        ix += (parts[k].icon == 1 ? 14 : 22) + 5;
        pen.text(ix, cy + 4.5, num(parts[k].ms, 0), 13, kBg, true);
        bx += widths[k] + gap;
    }
}
