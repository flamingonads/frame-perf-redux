// Redux PC cards (Streaming, and the older PC stats card): the PC's own numbers while it streams to the Frame (sent by the redux PC helper,
// headset/pc_link.cpp). Included inside widgets.cpp's anonymous namespace after the redux panel cards, so it
// uses their helpers. Both cards have no height while the PC is silent, which hides them.

constexpr double kPcTitleH = 28;
constexpr double kPcMemH = 24;
constexpr int kPcStatsH =
    static_cast<int>(kPad + kPcTitleH + kOvStripH + kTileGap + kOvStripH + kTileGap + kPcMemH + kPad);
constexpr int kStreamingH = 70;  // one unit: graph and bar beside the title

bool pcActive(const WidgetContext& ctx) { return pcStreaming(ctx); }
// The latency can drop out for a while although the stream is fine (SteamVR's numbers fail a check on the PC).
// While the PC helper keeps sending, the card stays for this long and shows the gap instead of vanishing.
constexpr double kStreamGapHoldSec = 60;
double gStreamSeenAt = -1e9;
bool gStreamShown = false;

/** The PC sends these two only while a game runs there (helpers up to 1.1.3 just the first) */
bool pcGameRuns(const WidgetContext& ctx) { return pcGame(ctx) || ok(ctx, kPcGameSeconds); }

bool streamRuns(const WidgetContext& ctx) {
    if (!pcGameRuns(ctx)) {  // connected to the PC with nothing running: the stream's figures say nothing
        gStreamSeenAt = -1e9;
        return false;
    }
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

/** Without any numbers the card stays as it was */
bool streamActive(const WidgetContext& ctx) {
    if (!pcHeld(ctx)) gStreamShown = streamRuns(ctx);
    return gStreamShown;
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
    drawLoadStrip(pen, tx, ty, innerW, "CPU", cpuColor(), cpu, levelOf(cpu, th.cpuWarnPct, th.cpuCritPct), cpuT,
                  levelOf(cpuT, kPcCpuTempWarnC, kPcCpuTempCritC), h.c, budget, ctx);
    ty += kOvStripH + kTileGap;
    drawLoadStrip(pen, tx, ty, innerW, "GPU", gpuColor(), gpu, levelOf(gpu, th.gpuWarnPct, th.gpuCritPct), gpuT,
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
    slimRect(pen, x, y, kPanelW, kUnitH, kRadius, kPanelCard);
    pen.text(x + kL, y + 26.7, "Streaming", 15, kTextMuted, true);
    const std::string total = ok(ctx, kStreamTotalMs) ? num(f(ctx, kStreamTotalMs), 0) : "--";
    const double nw = pen.text(x + kL, y + 54.2, total, 24, kText, true);
    pen.text(x + kL + nw + 4, y + 54.2, "ms latency", 12, kTextMuted);

    // The latency graph over the bar, both from the graphs' left edge to the card's right edge
    const double gx = x + kGx, gw = kR - kGx, gy = y + 2, gh = 41;
    slimRect(pen, gx, gy, gw, gh, kBarR, kBg);
    GraphArea area {gx, gy, gw, gh, 0.0, 120.0, ctx.now, static_cast<double>(std::max(1, ctx.graphSeconds))};
    const Color lc = latencyColor();
    drawSeriesFill(pen, area, h.a, lc, kGpuFillAlpha);
    drawLevelSeries(pen, area, h.a, lc, 1e9, 1e9);

    // Where the time goes, in three parts: the PC (game + encode), the link (send + network),
    // the Frame (decode + waiting for its screen). Symbol and ms inside each part.
    const double by = y + 48, bh = 18;
    const auto val = [&](uint16_t id) { const double v = f(ctx, id); return std::isnan(v) || v < 0 ? 0.0 : v; };
    struct Part {
        double ms;
        Color color;
        int icon;  // 0 PC, 1 Wi-Fi, 2 headset
    } parts[] = {{val(kStreamGameMs) + val(kStreamEncodeMs), cpuColor(), 0},
                 {val(kStreamSendMs) + val(kStreamNetworkMs), gpuColor(), 1},
                 {val(kStreamDecodeMs) + val(kStreamWaitMs), frameColor(), 2}};
    double sum = 0;
    for (const Part& p : parts) sum += p.ms;
    slimRect(pen, gx, by, gw, bh, kBarR, kBg);
    if (sum <= 0 || !ok(ctx, kStreamTotalMs)) {
        const char* none = "no latency reading";
        pen.text(gx + (gw - pen.measure(none, 12)) / 2, by + 13.5, none, 12, kTextMuted);
        return;
    }
    const auto iconW = [](int icon) { return icon == 1 ? 15.0 : 20.0; };
    const double gap = 2, avail = gw - 2 * gap;
    double widths[3], extra = 0;
    for (int k = 0; k < 3; ++k) {
        const double minW = 7 + iconW(parts[k].icon) + 6 + pen.measure(num(parts[k].ms, 0), 12, true) + 8;
        widths[k] = avail * parts[k].ms / sum;
        if (widths[k] < minW) {
            extra += minW - widths[k];
            widths[k] = minW;
        }
    }
    int widest = 0;
    for (int k = 1; k < 3; ++k)
        if (widths[k] > widths[widest]) widest = k;
    widths[widest] -= extra;  // the room the small parts needed comes from the biggest
    cairo_save(pen.cr);
    cairo_new_path(pen.cr);
    pen.roundedRect(gx, by, gw, bh, kBarR);
    cairo_clip(pen.cr);
    double bx = gx;
    for (int k = 0; k < 3; ++k) {
        slimRect(pen, bx, by, widths[k], bh, 0, parts[k].color);
        const double ix = bx + 7, cy = by + bh / 2;
        if (parts[k].icon == 0) scaled(pen, ix, cy, 0.9, [&] { iconPc(pen, 0, 0, kBg); });
        else if (parts[k].icon == 1) iconWifi(pen, ix, cy - 0.5, kBg);
        else scaled(pen, ix - 1, cy, 0.9, [&] { iconHeadset(pen, 0, 0, kBg); });
        pen.text(ix + iconW(parts[k].icon) + 6, by + 14, num(parts[k].ms, 0), 12, kBg, true);
        bx += widths[k] + gap;
    }
    cairo_restore(pen.cr);
}
