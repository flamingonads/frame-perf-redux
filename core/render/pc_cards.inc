// Redux PC column: the PC's own numbers while it streams to the Frame (sent by the redux PC helper,
// headset/pc_link.cpp). Included inside widgets.cpp's anonymous namespace after the redux panel cards, so it
// uses their helpers. Both cards have no height while the PC is silent, which hides their column.

constexpr double kPcTitleH = 28;
constexpr double kPcMemH = 24;
constexpr int kPcStatsH =
    static_cast<int>(kPad + kPcTitleH + kOvStripH + kTileGap + kOvStripH + kTileGap + kPcMemH + kPad);
constexpr double kStTopH = 80;
constexpr double kStBarH = 14;
constexpr double kStLegendH = 44;
constexpr int kStreamingH = static_cast<int>(kPad + kPcTitleH + kStTopH + 10 + kStBarH + kStLegendH + kPad);

// Desktop parts run hotter than the headset (the headset's temperature thresholds don't fit them)
constexpr double kPcCpuTempWarnC = 85, kPcCpuTempCritC = 95;
constexpr double kPcGpuTempWarnC = 80, kPcGpuTempCritC = 87;

bool pcActive(const WidgetContext& ctx) { return ok(ctx, kPcCpuPct) || ok(ctx, kPcGpuPct) || ok(ctx, kPcFps); }
bool streamActive(const WidgetContext& ctx) { return ok(ctx, kStreamTotalMs); }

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

void drawStreaming(const Pen& pen, double x, double y, const WidgetContext& ctx, const WidgetHistory& h) {
    const double innerW = kCardW - 2 * kPad, tx = x + kPad;
    double ty = y + kPad;
    pen.text(tx + 4, ty + 19, "Streaming", 17, kTextMuted);
    {
        // right: "ping 2.3 ms · 148 Mbps"
        const std::string ping = ok(ctx, kStreamPingMs) ? num(f(ctx, kStreamPingMs), 1) : "--";
        const std::string mbps = ok(ctx, kStreamMbps) ? num(f(ctx, kStreamMbps), 0) : "--";
        const double w = pen.measure("ping ", 14) + pen.measure(ping, 16, true) + pen.measure(" ms · ", 14) +
                         pen.measure(mbps, 16, true) + pen.measure(" Mbps", 14);
        double cx = tx + innerW - 4 - w;
        cx += pen.text(cx, ty + 19, "ping ", 14, kTextMuted);
        cx += pen.text(cx, ty + 19, ping, 16, kText, true);
        cx += pen.text(cx, ty + 19, " ms · ", 14, kTextMuted);
        cx += pen.text(cx, ty + 19, mbps, 16, kText, true);
        pen.text(cx, ty + 19, " Mbps", 14, kTextMuted);
    }
    ty += kPcTitleH;

    // Total delay, big, with the worst 5 %; its last graph_seconds to the right
    const double total = f(ctx, kStreamTotalMs);
    double cx = tx + 4;
    cx += pen.text(cx, ty + 38, num(total, 0), 38, kText, true);
    pen.text(cx + 3, ty + 38, "ms", 17, kTextMuted);
    pen.text(tx + 4, ty + 58, "game to display", 14, kTextMuted);
    cx = tx + 4;
    cx += pen.text(cx, ty + 77, "worst 5 % ", 14, kTextMuted);
    cx += pen.text(cx, ty + 77, ok(ctx, kStreamTotalP95Ms) ? num(f(ctx, kStreamTotalP95Ms), 0) : "--", 16, kText, true);
    pen.text(cx, ty + 77, " ms", 14, kTextMuted);

    const double gx = tx + 148, gw = innerW - 148, gy = ty + 2, gh = kStTopH - 4;
    pen.color(kBg);
    pen.roundedRect(gx, gy, gw, gh, 6);
    cairo_fill(pen.cr);
    GraphArea area {gx, gy, gw, gh, 0.0, 120.0, ctx.now, static_cast<double>(std::max(1, ctx.graphSeconds))};
    const Color lc = hexColor(0xa371f7);
    drawSeriesFill(pen, area, h.a, lc, kGpuFillAlpha);
    drawLevelSeries(pen, area, h.a, lc, 1e9, 1e9);
    pen.text(gx + gw - 6, gy + 14, "last " + std::to_string(std::max(1, ctx.graphSeconds)) + " s", 12, kTextMuted,
             false, true);
    ty += kStTopH + 10;

    // Where the time goes: one bar, then the legend in three columns
    double sum = 0;
    for (const StreamPart& p : kStreamParts) {
        const double v = f(ctx, p.id);
        if (!std::isnan(v) && v > 0) sum += v;
    }
    if (sum > 0) {
        double bx = tx;
        const double gap = 2;
        for (const StreamPart& p : kStreamParts) {
            const double v = f(ctx, p.id);
            if (std::isnan(v) || v <= 0) continue;
            const double bw = (innerW - gap * 5) * v / sum;
            pen.color(p.color);
            pen.roundedRect(bx, ty, std::max(1.0, bw), kStBarH, 3);
            cairo_fill(pen.cr);
            bx += bw + gap;
        }
    }
    ty += kStBarH;
    const double colW = innerW / 3;
    for (size_t k = 0; k < std::size(kStreamParts); ++k) {
        const StreamPart& p = kStreamParts[k];
        const double lx = tx + 4 + (k % 3) * colW, base = ty + 20 + (k / 3) * 20;
        pen.color(p.color);
        pen.roundedRect(lx, base - 10, 10, 10, 3);
        cairo_fill(pen.cr);
        double cx2 = lx + 16;
        cx2 += pen.text(cx2, base, std::string(p.name) + " ", 14, kTextMuted);
        pen.text(cx2, base, ok(ctx, p.id) ? num(f(ctx, p.id), 1) : "--", 15, kText, true);
    }
}
