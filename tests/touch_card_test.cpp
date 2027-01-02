#include "fake_noise.h"
#include "touch_card.h"
#include "outputs.h"
#include "render/theme.h"
#include "render/grid_renderer.h"

#include <cairo.h>

#include <cmath>
#include <cstdio>
#include <string>

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)

namespace {
const double w = 0.12;
/** Hover in front of the button, then push in */
bool tapAt(TouchCard& c, double u, double v, double t) {
    c.update(0, true, u, v, 0.05, w, t);
    return c.update(0, true, u, v, 0.0, w, t);
}
bool tap(TouchCard& c, TouchCard::Button b, double t) {
    const TouchCard::Rect r = c.rect(b, c.open());
    return tapAt(c, r.x + r.w / 2, r.y + r.h / 2, t);
}
}  // namespace

int main(int argc, char** argv) {
    TouchCard c;
    // Closed: only the arrows answer
    CHECK(c.open() == TouchCard::Closed);
    CHECK(!tapAt(c, 1300, 450, 0.5));
    CHECK(tap(c, TouchCard::ArrowRight, 1) && c.open() == TouchCard::Right);
    CHECK(tap(c, TouchCard::ArrowRight, 2) && c.open() == TouchCard::Closed);
    CHECK(tap(c, TouchCard::ArrowLeft, 3) && c.open() == TouchCard::Left);
    CHECK(tap(c, TouchCard::ArrowRight, 4) && c.open() == TouchCard::Right);

    CHECK(tap(c, TouchCard::SwStart, 5) && c.stopwatch(7) > 1.9);
    CHECK(tap(c, TouchCard::SwStart, 8) && std::fabs(c.stopwatch(20) - 3) < 0.01);
    CHECK(tap(c, TouchCard::SwReset, 9) && c.stopwatch(20) == 0);
    CHECK(tap(c, TouchCard::Add1m, 10) && tap(c, TouchCard::Add10s, 11) && c.timer(12) == 70);
    CHECK(tap(c, TouchCard::TmStart, 13) && std::fabs(c.timer(23) - 60) < 0.01);
    CHECK(tap(c, TouchCard::TmStart, 23) && !c.timerRunning() && std::fabs(c.timer(99) - 60) < 0.01);
    CHECK(tap(c, TouchCard::TmStart, 100) && !c.tick(159) && c.tick(160.5) && c.timer(162) == 0);
    for (int i = 0; i < 20; ++i) tap(c, TouchCard::Add10m, 200 + i);
    CHECK(c.timer(300) == 200 * 60);  // hours are fine
    CHECK(tap(c, TouchCard::TmReset, 301) && c.timer(302) == 0);

    // Between two buttons presses neither
    const TouchCard::Rect a = c.rect(TouchCard::Add10m, TouchCard::Right);
    CHECK(!tapAt(c, a.x + a.w, a.y + 30, 310));  // the seam of two joined buttons
    CHECK(!tapAt(c, a.x + 30, a.y + a.h + 1.5, 311));
    CHECK(c.timer(312) == 0);

    // The ball shows within reach of what is on screen, and no further
    const double pxPerM = kTouchPanelPx / w;
    c.close();
    c.update(0, true, kTouchPanelX - 72 - 0.10 * pxPerM, 500, 0.02, w, 320, -80);
    CHECK(c.near(0));
    c.update(0, true, kTouchPanelX - 72 - 0.20 * pxPerM, 500, 0.02, w, 320, -80);
    CHECK(!c.near(0));

    CHECK(tap(c, TouchCard::ArrowLeft, 330) && tap(c, TouchCard::BenchStart, 331));
    CHECK(c.bench().state() == Benchmark::State::Running);
    for (int i = 0; i < 990; ++i) c.bench().add({10, 2, 5, false});
    for (int i = 0; i < 10; ++i) c.bench().add({25, 4, 14, true});
    const BenchResult r = c.bench().result();
    c.bench().add({11, 350000, 5, false});  // SteamVR's odd readings leave no trace
    c.bench().add({11, 4, 350000, false});
    CHECK(c.bench().result().frames == 1000 && c.bench().result().cpuHigh == 4 && c.bench().result().gpuHigh == 14);
    CHECK(std::fabs(r.fps - 1000000.0 / 10150) < 0.01 && std::fabs(r.reprojectedPct - 1) < 0.01);
    CHECK(r.gpuHigh == 14 && r.gpuLow == 5 && std::fabs(r.gpuAvg - 5.09) < 0.001 && r.cpuHigh == 4);
    CHECK(!c.tick(360) && c.bench().state() == Benchmark::State::Running);
    c.tick(392);
    CHECK(c.bench().state() == Benchmark::State::Done && c.bench().seconds(999) == 60);
    CHECK(tap(c, TouchCard::BenchReset, 400) && c.bench().state() == Benchmark::State::Idle);
    CHECK(tap(c, TouchCard::BenchStart, 401) && tap(c, TouchCard::BenchStart, 411) && c.bench().seconds(420) == 10);
    // Streaming: the headset's figures are dropped and Start does nothing
    c.setSource(true, 90);
    CHECK(c.bench().state() == Benchmark::State::Idle);
    CHECK(tap(c, TouchCard::BenchStart, 430) && c.bench().state() == Benchmark::State::Idle);

    // The pop-up shows only with the ball in front of the Frame box, and goes when it leaves
    TouchCard h;
    const double top = -80, x = kTouchPanelX + 250, y = top + 149 + 50;
    h.update(0, true, x, y, 0.008, w, 1, top);
    CHECK(h.hovering());
    h.update(0, true, x, y - 150, 0.008, w, 2, top);  // above the Frame box
    CHECK(!h.hovering());
    h.update(0, true, x, y, 0.09, w, 3, top);
    CHECK(!h.hovering());

    // A mic key asks for a mute, and a slider follows the ball
    TouchCard m;
    m.setMic({true, false, true, false, 80, 100}, 0);
    const auto arrow = m.rect(TouchCard::ArrowRight, TouchCard::Closed);
    m.update(0, true, arrow.x + 20, arrow.y + 20, 0.05, w, 1);
    m.update(0, true, arrow.x + 20, arrow.y + 20, 0.0, w, 1);
    const auto key = m.rect(TouchCard::MicGame, TouchCard::Right);
    m.update(0, true, key.x + 50, key.y + 30, 0.05, w, 2);
    m.update(0, true, key.x + 50, key.y + 30, 0.0, w, 2);
    MicCommand mc;
    CHECK(m.takeMicCommand(mc) && mc.game && mc.mute && mc.value == 1);
    const auto track = m.slider(0, TouchCard::Right);
    m.update(0, true, track.x + track.w / 2, track.y + 8, 0.05, w, 3);
    m.update(0, true, track.x + track.w / 2, track.y + 8, 0.0, w, 3);
    CHECK(m.takeMicCommand(mc) && !mc.game && !mc.mute && mc.value == 50);
    m.update(0, true, track.x + track.w / 4, track.y + 60, 0.0, w, 3.1);
    CHECK(m.takeMicCommand(mc) && mc.value == 25);

    // Muted everywhere covers the game: its key and slider then ask for nothing
    TouchCard g;
    g.setMic({true, true, true, false, 80, 100}, 0);
    g.update(0, true, arrow.x + 20, arrow.y + 20, 0.05, w, 1);
    g.update(0, true, arrow.x + 20, arrow.y + 20, 0.0, w, 1);
    g.update(0, true, key.x + 50, key.y + 30, 0.05, w, 2);
    g.update(0, true, key.x + 50, key.y + 30, 0.0, w, 2);
    CHECK(!g.takeMicCommand(mc));

    // A tool moved to the panel works with the tray closed, and the tray holds the rest
    {
        frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();
        layout.hidden.erase(layout.hidden.begin() + 2);  // the stopwatch
        frame_perf_overlay::WidgetInstance watch;
        watch.type = frame_perf_overlay::WidgetType::Stopwatch;
        layout.columns[0].widgets.push_back(watch);
        TouchCard t;
        t.setArrangement(frame_perf_overlay::layoutGrid(layout, nullptr, true),
                         frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(layout), nullptr, true), nullptr, 1);
        CHECK(t.open() == TouchCard::Closed && t.rect(TouchCard::Add1m, TouchCard::Closed).w == 0);
        CHECK(tap(t, TouchCard::SwStart, 1) && t.stopwatch(3) > 1.9);
        // Nothing hidden: no arrows
        layout.hidden.clear();
        t.setArrangement(frame_perf_overlay::layoutGrid(layout, nullptr, true),
                         frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(layout), nullptr, true), nullptr, 2);
        CHECK(t.rect(TouchCard::ArrowRight, TouchCard::Closed).w == 0);
    }

    // The numbers and the Memory card bring up the lists, a graph the long graphs
    {
        TouchCard p;
        const double top = -80, y = top + 149 + 50;
        p.update(0, true, kTouchPanelX + 80, y, 0.012, w, 0.5, top);
        CHECK(p.pop() == TouchCard::NoPop);  // further than 10 mm
        p.update(0, true, kTouchPanelX + 80, y, 0.008, w, 1, top);
        CHECK(p.pop() == TouchCard::PopList);
        p.update(0, true, kTouchPanelX + 300, y, 0.008, w, 2, top);
        CHECK(p.pop() == TouchCard::PopGraphs);
        const frame_perf_overlay::GridGeometry g = frame_perf_overlay::layoutGrid(frame_perf_overlay::reduxLayout(), nullptr, true);
        for (const frame_perf_overlay::WidgetSlot& slot : g.slots) {
            if (slot.widget.type != frame_perf_overlay::WidgetType::Memory) continue;
            p.update(0, true, kTouchPanelX + 250, top + slot.y + slot.h / 2, 0.008, w, 3, top);
            CHECK(p.pop() == TouchCard::PopList);
        }
    }

    // "Stay open": resting on a spot opens it, several at once, and a tap on the same spot closes it
    {
        TouchCard p;
        p.setStayOpen(true);
        const double top = -80, y = top + 149 + 50, list = kTouchPanelX + 80, graph = kTouchPanelX + 300;
        const auto at = [&](double u, double z, double t) { return p.update(0, true, u, y, z, w, t, top); };
        at(list, 0.05, 1);
        at(list, 0.008, 1.1);
        CHECK(p.pops().empty());  // only passing by
        at(list, 0.008, 1.3);
        CHECK(p.pops().size() == 1);
        CHECK(!at(list, 0.0, 1.4) && p.pops().size() == 1);  // the push that opened it doesn't close it
        at(list, 0.05, 2);
        CHECK(p.pops().size() == 1);  // it stays when the ball leaves
        at(graph, 0.05, 3);
        CHECK(at(graph, 0.0, 3.1));  // a quick tap opens at once
        CHECK((p.pops() == std::vector<TouchCard::Pop>{TouchCard::PopList, TouchCard::PopGraphs}));
        at(list, 0.05, 4);
        CHECK(at(list, 0.0, 4.5) && p.pops().size() == 1 && p.pops()[0] == TouchCard::PopGraphs);
        at(list, 0.008, 5);
        CHECK(p.pops().size() == 1);  // closed for good until the ball comes back
        // The PC's pop-outs go with the stream, the headset's stay
        p.setSource(true, 90);
        const double pcY = top + 149 + kTouchFrameBoxH + 8 + 70;
        p.update(0, true, graph, pcY, 0.05, w, 6, top);
        p.update(0, true, graph, pcY, 0.0, w, 7, top);
        CHECK(p.pops().size() == 2);
        p.setSource(false, 90);
        CHECK(p.pops().size() == 1);
        p.setSource(true, 90);
        p.update(0, true, graph, pcY, 0.05, w, 8, top);
        p.update(0, true, graph, pcY, 0.0, w, 9, top);
        CHECK(p.pops().size() == 2);
        p.setSource(true, 90, true);  // still streaming, but the helper is gone
        CHECK(p.pops().size() == 1);
        p.setSource(true, 90);
        p.update(0, true, graph, pcY, 0.05, w, 10, top);
        p.update(0, true, graph, pcY, 0.0, w, 11, top);
        CHECK(p.pops().size() == 2);
        p.setSource(true, 90, false, false);  // still connected, but the game closed
        CHECK(p.pops().size() == 1);
        p.setStayOpen(false);
        CHECK(p.pops().size() == (p.hovering() ? 1u : 0u));
    }

    // The PC's lists go gray while its numbers are held up, and get their colors back
    {
        TouchCard p;
        p.setSource(true, 90);
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, kTouchPopH);
        const auto colored = [&](bool old) {
            p.setPcProcesses({{"game", 90}, {"other", 40}}, {{"game", 4000}, {"other", 900}}, old);
            CHECK(p.drawPop(TouchCard::PopPcList, s));
            cairo_surface_flush(s);
            int n = 0;
            for (int y = 0; y < kTouchPopH; ++y) {
                const unsigned char* row = cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s);
                for (int x = 0; x < kTouchPopW; ++x) n += std::abs(row[x * 4] - row[x * 4 + 1]) > 30;
            }
            return n;
        };
        CHECK(colored(false) > 2000);
        CHECK(colored(true) == 0);
        CHECK(colored(false) > 2000);
        cairo_surface_destroy(s);
    }

    // Every button is the same size, wherever it is, and none overlap
    {
        TouchCard p;
        for (int a = TouchCard::Add10m; a < TouchCard::kButtons; ++a) {
            const auto r = p.rect(static_cast<TouchCard::Button>(a), TouchCard::Right);
            CHECK(r.w == 72 && r.h == 56);
            for (int b = TouchCard::Add10m; b < a; ++b) {
                const auto q = p.rect(static_cast<TouchCard::Button>(b), TouchCard::Right);
                CHECK(r.x >= q.x + q.w || q.x >= r.x + r.w || r.y >= q.y + q.h || q.y >= r.y + r.h);
            }
        }
    }

    // Power on the Power card, the network on the upload and download tile, both below
    {
        TouchCard p;
        const frame_perf_overlay::GridGeometry g = frame_perf_overlay::layoutGrid(frame_perf_overlay::reduxLayout(), nullptr, true);
        for (const frame_perf_overlay::WidgetSlot& slot : g.slots) {
            if (slot.widget.type == frame_perf_overlay::WidgetType::PowerBattery) {
                p.update(0, true, kTouchPanelX + 250, slot.y + slot.h / 2, 0.008, w, 1);
                CHECK(p.pop() == TouchCard::PopPower);
            }
            if (slot.widget.type == frame_perf_overlay::WidgetType::LinkAudio) {
                p.update(0, true, kTouchPanelX + slot.x + 60, slot.y + slot.h / 2, 0.008, w, 2);
                CHECK(p.pop() == TouchCard::PopNet);
                p.update(0, true, kTouchPanelX + slot.x + 230, slot.y + slot.h / 2, 0.008, w, 2.5);
                CHECK(p.pop() == TouchCard::PopSignal);
                p.update(0, true, kTouchPanelX + slot.x + 400, slot.y + slot.h / 2, 0.008, w, 3);
                CHECK(p.pop() == TouchCard::NoPop);
            }
        }
        // Two interfaces that count the same traffic are one figure, not twice that
        const NetCounters before = {{"wlan0", {0, 0}}, {"wlanap", {1000, 1000}}};
        const NetCounters after = {{"wlan0", {17500000, 1000000}}, {"wlanap", {17501000, 1001000}}, {"new", {5, 5}}};
        const auto rate = busiestRate(before, after, 1.0);
        CHECK(std::fabs(rate.first - 140) < 0.1 && std::fabs(rate.second - 8) < 0.1);
        std::vector<UsageRow> rows = {{"a", 30, -1, 0}, {"b", 10, 20, 0}};
        const double shared = shareWatts(rows, 2.0, 1.0);
        CHECK(std::fabs(shared - 3.0) < 1e-9 && rows[0].name == "a" && std::fabs(rows[0].watts - 1.5) < 1e-9);
        std::deque<UsageSample> samples = {{3, 3, 2, 0, 5, {{"a", 40, -1}}}, {6, 3, 2, 0, 7, {{"b", 40, -1}}}};
        const Usage u = summarize(samples);  // each busy for half of the time
        CHECK(u.rows.size() == 2 && std::fabs(u.seconds - 6) < 1e-9 && std::fabs(u.usedW - 6) < 1e-9);
        CHECK(std::fabs(u.rows[0].cpu - 20) < 1e-9 && std::fabs(u.rows[0].watts - 1) < 1e-9);
    }

    // An edit on the Layout page reaches the hidden tools as well as the panel
    {
        FontSet fonts;
        frame_perf_overlay::GridRenderer panel(fonts), tray(fonts);
        frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();
        layout.hidden = frame_perf_overlay::defaultTools();
        frame_perf_overlay::showLayout(layout, panel, tray);
        CHECK(tray.geometry().slots.front().widget.type == frame_perf_overlay::WidgetType::Benchmark);
        std::swap(layout.hidden[0], layout.hidden[3]);  // the volume first
        CHECK(frame_perf_overlay::showLayout(layout, panel, tray));
        CHECK(tray.geometry().slots.front().widget.type == frame_perf_overlay::WidgetType::Volume);
    }

    // Volume: mute, the slider, and switching only when there is somewhere to go
    {
        TouchCard v;
        frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();
        v.setArrangement(frame_perf_overlay::layoutGrid(layout, nullptr, true),
                         frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(layout), nullptr, true), nullptr, 1);
        MicState m;
        m.outKnown = true;
        m.outVolume = 70;
        m.outCount = 1;
        m.outName = "Frame speaker";
        v.setMic(m, 0);
        MicCommand c;
        CHECK(tap(v, TouchCard::ArrowRight, 1) && v.micShown());
        tap(v, TouchCard::OutDevice, 2);
        CHECK(!v.takeMicCommand(c));
        CHECK(tap(v, TouchCard::OutMute, 3));
        CHECK(v.takeMicCommand(c) && c.out && c.mute && c.value == 1);
        m.outCount = 2;
        v.setMic(m, 4);
        CHECK(tap(v, TouchCard::OutDevice, 5));
        CHECK(v.takeMicCommand(c) && c.out && c.next);
    }

    if (argc > 1) {  // the pop-outs below, with made-up figures
        History used, in, down, up;
        for (int i = 0; i < 90; ++i) {
            used.push(i * 2, 7 + 0.6 * fakeWander(i * 2, 31) + 1.5 * fakeSpike(i * 2, 32, 45), 200);
            in.push(i * 2, 9 + 2 * fakeWander(i * 2, 33), 200);
            down.push(i * 2, 6 + 40 * std::exp(-std::pow((i - 30) / 6.0, 2)), 200);
            up.push(i * 2, 2 + 9 * std::exp(-std::pow((i - 60) / 5.0, 2)), 200);
        }
        BelowData d;
        d.used = &used, d.in = &in, d.down = &down, d.up = &up;
        d.power = {7.1, 27.4, 19.9, 1.38, 100, 20, 5, -1.5, 96, 8.82, 2992, 2700, 28, 35};
        d.usage.seconds = 42;
        d.usage.usedW = 7.1;
        const char* names[] = {"vrcompositor", "XRServiceLoopTh", "vrserver", "wireplumber", "steamwebhelper", "pipewire-pulse",
                               "vrwebhelper", "rcu_preempt", "kworker/6:0H-events_highpri", "steam"};
        for (int i = 0; i < 10; ++i) d.usage.rows.push_back({names[i], 26.0 / (i + 1), i % 3 ? -1.0 : 14.0 / (i + 1), 0.4 / (i + 1)});
        d.usage.sharedW = 1.4;
        d.now = 178;
        d.version = 1;
        const std::string prefix = argv[1];
        History dongle, home, off;
        for (int i = 0; i < 90; ++i) {
            dongle.push(i * 2, i > 60 && i < 68 ? NAN : -49 + 3 * fakeWander(i * 2, 34) - 6 * fakeSpike(i * 2, 35, 50), 200);
            home.push(i * 2, -38 - 9 * std::exp(-std::pow((i - 40) / 6.0, 2)), 200);
            off.push(i * 2, NAN, 200);
        }
        const frame_perf_overlay::GridGeometry g = frame_perf_overlay::layoutGrid(frame_perf_overlay::reduxLayout(), nullptr, true);
        for (const frame_perf_overlay::WidgetSlot& slot : g.slots) {
            const bool power = slot.widget.type == frame_perf_overlay::WidgetType::PowerBattery;
            if (!power && slot.widget.type != frame_perf_overlay::WidgetType::LinkAudio) continue;
            TouchCard p;
            p.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            p.update(0, true, kTouchPanelX + (power ? 250 : 60), slot.y + slot.h / 2, 0.008, w, 1);
            p.setBelow(d);
            cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchBelowW, power ? kTouchPowerH : kTouchPopH);
            p.drawPop(p.pop(), s);
            cairo_surface_write_to_png(s, (prefix + (power ? "-power.png" : "-net.png")).c_str());
            for (int links = 1; !power && links <= 2; ++links) {
                p.update(0, true, kTouchPanelX + 230, slot.y + slot.h / 2, 0.008, w, 2);
                d.signal[0] = &dongle, d.signal[1] = links == 2 ? &home : &off;
                ++d.version;
                p.setBelow(d);
                p.drawPop(p.pop(), s);
                cairo_surface_write_to_png(s, (prefix + "-signal" + std::to_string(links) + ".png").c_str());
            }
            cairo_surface_destroy(s);
        }
    }

    {  // A slider at or near 0 shows no fill to the right of its knob
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1680, TouchCard().height());
        for (int volume : {0, 1, 2, 5, 50}) {
            TouchCard p;
            p.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            MicState m;
            m.known = m.outKnown = true;
            m.outVolume = m.allVolume = volume;
            p.setMic(m, 0);
            tap(p, TouchCard::ArrowRight, 1);
            p.draw(s, 5);
            cairo_surface_flush(s);
            const TouchCard::Rect r = p.slider(2, p.open());
            const int y = static_cast<int>(r.y + r.h / 2);
            const unsigned char* row = cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s);
            const auto green = [&](double x) {
                const unsigned char* px = row + static_cast<int>(x) * 4;
                return px[1] > px[2] + 20 && px[1] > px[0] + 10;
            };
            const double knob = r.x + r.w * volume / 100.0;
            for (double x = knob + 14; x < r.x + r.w; ++x) CHECK(!green(x));
            if (volume == 50) CHECK(green(knob - 20));
        }
        cairo_surface_destroy(s);
    }

    {  // The countdown's Start is gray at 00:00 and green once there is time on it
        TouchCard p;
        p.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1680, p.height());
        const auto green = [&](double now) {
            p.draw(s, now);
            cairo_surface_flush(s);
            const TouchCard::Rect r = p.rect(TouchCard::TmStart, p.open());
            int n = 0;
            for (int y = static_cast<int>(r.y); y < r.y + r.h; ++y) {
                const unsigned char* row = cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s);
                for (int x = static_cast<int>(r.x); x < r.x + r.w; ++x)
                    n += row[x * 4 + 1] > row[x * 4 + 2] + 60 && row[x * 4 + 1] > row[x * 4] + 60;
            }
            return n > 20;
        };
        CHECK(tap(p, TouchCard::ArrowRight, 1) && !green(3));
        tap(p, TouchCard::TmStart, 4);
        CHECK(!p.timerRunning());
        tap(p, TouchCard::Add1m, 5);
        CHECK(green(7));
        tap(p, TouchCard::TmStart, 8);
        CHECK(green(10));  // Pause
        tap(p, TouchCard::TmReset, 11);
        CHECK(!green(13));
        cairo_surface_destroy(s);
    }

    if (argc > 1) {  // pictures: <prefix>-closed, -idle, -running, -result, -streaming .png
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1680, TouchCard().height());
        const std::string prefix = argv[1];
        TouchCard p;
        p.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
        auto save = [&](const char* name, double now) {
            p.draw(s, now);
            cairo_surface_write_to_png(s, (prefix + "-" + name + ".png").c_str());
        };
        save("closed", 0.1);
        tap(p, TouchCard::ArrowRight, 1);
        save("idle", 2);
        for (int i = 0; i < 5; ++i) tap(p, TouchCard::Add1m, 3 + i);
        tap(p, TouchCard::TmStart, 9);
        tap(p, TouchCard::SwStart, 10);
        tap(p, TouchCard::BenchStart, 11);
        auto frames = [&](int from, int to) {
            for (int i = from; i < to; ++i) {
                const double wave = std::sin(i / 300.0);
                p.bench().add({i % 450 ? 11.1 : 22.2, 7.5 + wave + (i % 11) * 0.1 + (i % 1300 == 700 ? 5 : 0),
                               9.0 + wave + (i % 7) * 0.2 + (i % 1700 == 400 ? 5 : 0), i % 450 == 0});
            }
        };
        frames(0, 2000);
        save("running", 34);
        frames(2000, 5200);
        p.tick(80);
        save("result", 80);
        p.setSource(true, 90);
        save("streaming", 81);
        p.setPcFrames(true);
        save("streaming-ready", 82);
        tap(p, TouchCard::BenchStart, 100);  // the widest figures
        for (int i = 0; i < 300; ++i) p.bench().add({1000.0 / 144.4, 5, 7, true});
        p.tick(200);
        save("widest", 200);
        cairo_surface_destroy(s);
        auto micPicture = [&](const char* name, const MicState& state, bool streaming) {
            TouchCard v;
            v.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            v.setSource(streaming, 90);
            MicState named = state;
            if (named.known) named.inName = "Frame mic";
            v.setMic(named, 0);
            v.update(0, true, arrow.x + 20, arrow.y + 20, 0.05, w, 1);
            v.update(0, true, arrow.x + 20, arrow.y + 20, 0.0, w, 1);
            cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1680, TouchCard().height());
            v.draw(pic, 5);
            cairo_surface_write_to_png(pic, (prefix + name).c_str());
            cairo_surface_destroy(pic);
        };
        micPicture("-mic-live.png", {true, false, true, false, 80, 65}, false);
        MicState zero{true, false, true, false, 50, 100};
        zero.outKnown = true, zero.outName = "Frame speaker", zero.outVolume = 0;
        micPicture("-volume-zero.png", zero, false);
        micPicture("-mic-global.png", {true, true, true, false, 80, 65}, false);
        micPicture("-mic-none.png", {true, false, false, false, 80, 0}, false);
        MicState feed{true, false, false, false, 80, 0};
        feed.feed = true;
        feed.feedMuted = true;
        feed.feedVolume = 100;
        micPicture("-mic-stream.png", feed, true);
        feed.feedMuted = false;
        micPicture("-mic-stream-live.png", feed, true);
        {
            TouchCard v;  // the PC records from its own mic: the card is off
            v.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            v.setSource(true, 90);
            v.setPcOwnMic(true);
            feed.inName = "Frame mic";
            v.setMic(feed, 0);
            v.update(0, true, arrow.x + 20, arrow.y + 20, 0.05, w, 1);
            v.update(0, true, arrow.x + 20, arrow.y + 20, 0.0, w, 1);
            cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1680, TouchCard().height());
            v.draw(pic, 5);
            cairo_surface_write_to_png(pic, (prefix + "-mic-stream-own.png").c_str());
            cairo_surface_destroy(pic);
        }
        cairo_surface_t* pop = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, kTouchPopH);
        p.setProcesses({{"vrcompositor", 41.2}, {"vrlink", 33.5}, {"vrserver", 18.4}, {"XRService", 9.7},
                        {"steamwebhelper", 4.1}, {"pipewire", 2.2}, {"fp-redux", 1.4}, {"Xwayland", 0.9}, {"plasmashell", 0.6}, {"steam", 0.4}},
                       {{"vrcompositor", 412}, {"vrserver", 296}, {"steamwebhelper", 238}, {"steam", 221},
                        {"vrlink", 188}, {"XRService", 131}, {"plasmashell", 96}, {"Xwayland", 64}, {"pipewire", 31}, {"fp-redux", 24}}, true);
        p.drawPop(p.pop(), pop);
        cairo_surface_write_to_png(pop, (prefix + "-pop.png").c_str());
        cairo_surface_destroy(pop);
        History cpu, gpu;
        for (int i = 0; i < 360; ++i) {
            const double t = i * 0.5;
            cpu.push(t, 6 + 0.8 * fakeWander(t, 41) + 6 * fakeSpike(t, 42, 40), 180);
            gpu.push(t, 8.5 + 1.2 * fakeWander(t, 43) + 5 * fakeSpike(t, 44, 55), 180);
        }
        TouchCard g2;
        g2.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
        g2.setGraphs(&cpu, &gpu, nullptr, nullptr, 179.5);
        g2.update(0, true, kTouchPanelX + 300, 149 + 50 - 80, 0.008, w, 1, -80);
        cairo_surface_t* lines = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, kTouchPopH);
        g2.drawPop(g2.pop(), lines);
        cairo_surface_write_to_png(lines, (prefix + "-graphs.png").c_str());
        cairo_surface_destroy(lines);
        TouchCard g3;
        g3.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
        g3.setSource(true, 90);
        g3.setGraphs(nullptr, nullptr, &cpu, &gpu, 179.5);
        g3.update(0, true, kTouchPanelX + 300, 149 + kTouchFrameBoxH + 8 + 70 - 80, 0.008, w, 1, -80);
        CHECK(g3.pop() == TouchCard::PopPcGraphs);
        cairo_surface_t* pcLines = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, kTouchPopH);
        g3.drawPop(g3.pop(), pcLines);
        cairo_surface_write_to_png(pcLines, (prefix + "-graphs-pc.png").c_str());
        cairo_surface_destroy(pcLines);
        const std::vector<PopRow> pcCpu = {{"WalkaboutMiniGolf", 121.4}, {"vrcompositor", 38.2}, {"vrserver", 22.6}, {"firefox", 14.1},
                                           {"steamwebhelper", 6.3}, {"dwm", 4.8}, {"claude", 3.9}, {"audiodg", 2.0}, {"fpr-helper", 0.6}, {"explorer", 0.4}};
        const std::vector<PopRow> pcRam = {{"WalkaboutMiniGolf", 3870}, {"firefox", 2140}, {"claude", 1320}, {"steamwebhelper", 690},
                                           {"dwm", 410}, {"vrcompositor", 305}, {"explorer", 190}, {"vrserver", 170}, {"steam", 160}, {"audiodg", 40}};
        auto popPicture = [&](const char* name, TouchCard& card, TouchCard::Pop want, double v) -> int {  // CHECK returns from it
            card.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            card.setSource(true, 90);
            card.update(0, true, kTouchPanelX + 60, v - 80, 0.008, w, 1, -80);
            CHECK(card.pop() == want);
            cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, kTouchPopH);
            card.drawPop(card.pop(), pic);
            cairo_surface_write_to_png(pic, (prefix + name).c_str());
            cairo_surface_destroy(pic);
            return 0;
        };
        TouchCard l1;
        l1.setPcProcesses(pcCpu, pcRam);
        popPicture("-pop-pc.png", l1, TouchCard::PopPcList, 149 + kTouchFrameBoxH + 8 + 70);
        const frame_perf_overlay::GridGeometry g = frame_perf_overlay::layoutGrid(frame_perf_overlay::reduxLayout(), nullptr, true);
        History lat, mbps;
        for (int i = 0; i < 360; ++i) {
            lat.push(i * 0.5, 62 + 5 * fakeWander(i * 0.5, 45) + 30 * fakeSpike(i * 0.5, 46, 50), 180);
            mbps.push(i * 0.5, 140 + 12 * fakeWander(i * 0.5, 47) - 60 * fakeSpike(i * 0.5, 48, 70), 180);
        }
        for (const frame_perf_overlay::WidgetSlot& slot : g.slots) {
            const double v = slot.y + slot.h / 2.0;
            if (slot.widget.type == frame_perf_overlay::WidgetType::Memory) {
                TouchCard m;
                m.setPcProcesses(pcCpu, pcRam);
                m.setProcesses({}, {{"vrcompositor", 412}, {"vrserver", 296}, {"steamwebhelper", 238}, {"steam", 221},
                                    {"vrlink", 188}, {"XRService", 131}, {"plasmashell", 96}, {"Xwayland", 64}, {"pipewire", 31}, {"fp-redux", 24}}, true);
                popPicture("-pop-memory.png", m, TouchCard::PopMemory, v);
            }
            if (slot.widget.type == frame_perf_overlay::WidgetType::Streaming) {
                TouchCard st;
                st.setStreamGraphs(&lat, &mbps);
                st.setGraphs(nullptr, nullptr, nullptr, nullptr, 179.5);
                popPicture("-stream.png", st, TouchCard::PopStream, v);
            }
        }
    }
    if (argc > 1) {
        const std::string prefix = argv[1];
        setPanelColors({0xff9f43, 0x2ee6a6, 0xf6e05e});
        TouchCard p;
        p.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
        tap(p, TouchCard::ArrowRight, 1);
        for (int i = 0; i < 8; ++i) tap(p, TouchCard::Add10m, 2 + i);
        tap(p, TouchCard::SwStart, 20);
        MicState m;
        m.known = m.outKnown = true;
        m.outCount = 2;
        m.outVolume = 100, m.allVolume = 80;
        m.outName = "Frame speaker", m.inName = "Frame mic";
        p.setMic(m, 21);
        cairo_surface_t* s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, p.width(), p.height());
        p.draw(s, 20 + 36754.3);
        cairo_surface_write_to_png(s, (prefix + "-colors.png").c_str());
        cairo_surface_destroy(s);
        setPanelColors({});
    }
    {   // Only real devices are offered: the spatial sound step of an Android app is none
        const std::string speaker = "alsa_loopback_device.stereo.alsa_output.platform-sound.HiFi__Speaker__sink";
        const std::string game = "Waydroid.230349.spatialize_filter_chain.capture", buds = "bluez_output.00_11_22_33_44_55.1";
        const std::string tail = "\tPipeWire\tfloat32le 2ch 48000Hz\tRUNNING\n";
        const auto alone = outputsIn("141\t" + speaker + tail + "230351\t" + game + tail);
        CHECK(alone == std::vector<std::string>({speaker}) && nextOutput(alone, speaker).empty());
        CHECK(nextOutput(alone, game) == speaker);  // the way back
        const auto two = outputsIn("141\t" + speaker + tail + "230351\t" + game + tail + "300\t" + buds + tail);
        CHECK(two.size() == 2 && nextOutput(two, speaker) == buds && nextOutput(two, buds) == speaker);
        CHECK(nextOutput({}, "").empty());
        for (const char* yes : {"Event 'change' on sink #89", "Event 'new' on source-output #7", "Event 'change' on source #3",
                                "Event 'change' on server #0", "Event 'remove' on card #2"})
            CHECK(audioEvent(yes));
        for (const char* no : {"Event 'new' on client #7", "Event 'change' on sink-input #5", "Event 'new' on module #1", ""})
            CHECK(!audioEvent(no));
    }

    // The microphone levels: the headset and the game or PC, and the mute that is really set on the game's recording
    {
        frame_perf_overlay::Layout layout = frame_perf_overlay::reduxLayout();
        layout.hidden.clear();
        for (const auto& tool : frame_perf_overlay::defaultTools())
            if (tool.type == frame_perf_overlay::WidgetType::MicGlobal || tool.type == frame_perf_overlay::WidgetType::MicGame) layout.hidden.push_back(tool);
        const auto fresh = [&](TouchCard& c, bool streaming) {
            c.setArrangement(frame_perf_overlay::layoutGrid(layout, nullptr, true),
                             frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(layout), nullptr, true), nullptr, 1);
            c.setSource(streaming, 90);
        };
        const auto voice = [](int from, int count) {
            std::vector<float> out;
            for (int i = from; i < from + count; ++i)
                out.push_back(static_cast<float>(0.004 + 0.35 * std::pow(std::fabs(std::sin(i * 0.9) * std::sin(i * 0.13)), 2)));
            return out;
        };
        const auto save = [&](TouchCard& c, const char* name, double at) {
            if (argc < 2) return;
            c.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
            cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, c.width(), c.height());
            c.redraw();  // onto a fresh picture
            c.draw(pic, at);
            cairo_surface_write_to_png(pic, (std::string(argv[1]) + name).c_str());
            cairo_surface_destroy(pic);
        };
        MicState m{true, false, true, false, 90, 100};
        m.inName = "Frame mic", m.gameHears = true, m.gameGets = 1;
        TouchCard c;
        fresh(c, false);
        c.setMic(m, 0);
        CHECK(!c.micLevelsShown());
        {  // The Game mic card goes when there is nothing to control, and the arrows with it if it was the only one
            frame_perf_overlay::WidgetContext idle;
            idle.gameMicIdle = true;
            const auto arrange = [&](TouchCard& t, const frame_perf_overlay::Layout& l, const frame_perf_overlay::WidgetContext* ctx) {
                t.setArrangement(frame_perf_overlay::layoutGrid(l, nullptr, true),
                                 frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(l), ctx, true), nullptr, 1);
            };
            TouchCard t;
            fresh(t, false);
            CHECK(t.gameMicIdle());  // not read yet
            t.setMic(m, 0);
            CHECK(!t.gameMicIdle());
            MicState none = m;
            none.game = false;
            t.setMic(none, 0);
            CHECK(t.gameMicIdle());
            CHECK(tap(t, TouchCard::ArrowRight, 1) && t.rect(TouchCard::MicGame, TouchCard::Right).w > 0);
            const int before = t.height();
            arrange(t, layout, &idle);
            CHECK(t.rect(TouchCard::MicGame, TouchCard::Right).w == 0 && t.rect(TouchCard::MicAll, TouchCard::Right).w > 0);
            CHECK(t.open() == TouchCard::Right && t.height() <= before);
            save(t, "-game-mic-gone.png", 2);
            arrange(t, layout, nullptr);  // a game records again
            CHECK(t.rect(TouchCard::MicGame, TouchCard::Right).w > 0);
            frame_perf_overlay::Layout only = layout;
            only.hidden.clear();
            for (const auto& tool : layout.hidden)
                if (tool.type == frame_perf_overlay::WidgetType::MicGame) only.hidden.push_back(tool);
            arrange(t, only, nullptr);
            CHECK(t.rect(TouchCard::ArrowRight, TouchCard::Closed).w > 0);
            arrange(t, only, &idle);
            CHECK(t.rect(TouchCard::ArrowRight, TouchCard::Closed).w == 0 && t.open() == TouchCard::Closed);
            only.hidden.clear();  // nothing on the side panel at all
            arrange(t, only, nullptr);
            CHECK(t.rect(TouchCard::ArrowLeft, TouchCard::Closed).w == 0 && t.rect(TouchCard::ArrowRight, TouchCard::Closed).w == 0);
            t.setSource(true, 90);  // streaming: the card is the PC's microphone
            CHECK(!t.gameMicIdle());
            t.setPcOwnMic(true);
            CHECK(t.gameMicIdle());
        }
        CHECK(tap(c, TouchCard::ArrowRight, 1) && c.micLevelsShown() && c.micShown());
        c.addMicLevels({0.5f, 0.2f}, {}, 2);
        CHECK(c.micWave(0) == std::vector<float>({0.5f, 0.2f}) && c.micWave(1) == c.micWave(0));
        MicState quiet = m;  // half the level is an eighth of the sound
        quiet.gameVolume = 50, quiet.gameGets = 0.125;
        c.setMic(quiet, 2);
        c.addMicLevels({0.4f}, {}, 2.1);
        CHECK(std::fabs(c.micWave(1).back() - 0.05f) < 1e-6);
        MicState wrong = m;  // a press on its way: the key says muted, the game still hears
        wrong.gameMuted = true;
        c.setMic(wrong, 2.2);
        c.addMicLevels({0.4f}, {}, 2.2);
        CHECK(c.micWave(1).back() > 0.39f);
        MicState gameOff = wrong;
        gameOff.gameGets = 0;
        c.setMic(gameOff, 2.3);
        c.addMicLevels(voice(0, 200), {}, 3);
        CHECK(c.micWave(0).size() == TouchCard::kWaveBins && c.micWave(0).back() > 0 && c.micWave(1).back() < 0);
        c.setMic({true, false, false, false, 90, 0}, 3.1);  // no game recording
        c.addMicLevels({0.4f}, {}, 3.1);
        CHECK(c.micWave(1).empty() && !c.micWave(0).empty());
        save(c, "-levels-nogame.png", 40);
        c.setMic(m, 4);
        c.addMicLevels(voice(0, 55), {}, 4);
        c.setMic(gameOff, 4.1);
        c.addMicLevels(voice(55, 40), {}, 5);
        save(c, "-levels-game.png", 40);

        TouchCard s;
        fresh(s, true);
        MicState feed{true, false, false, false, 90, 0};
        feed.inName = "Frame mic", feed.feed = true, feed.feedVolume = 100;
        s.setMic(feed, 0);
        CHECK(tap(s, TouchCard::ArrowRight, 1) && s.micLevelsShown());
        s.addMicLevels(voice(0, 60), {}, 2);
        CHECK(s.micWave(1).empty());  // nothing from the helper: never made up from the headset's own level
        save(s, "-levels-nohelper.png", 2.1);
        s.addMicLevels({}, voice(0, 60), 2.5);
        CHECK(s.micWave(1).size() == 60);
        feed.feedMuted = true;
        s.setMic(feed, 2.6);
        s.addMicLevels(voice(60, 35), std::vector<float>(35, 0.0f), 3);
        CHECK(s.micWave(1).back() < 0 && s.micWave(0).back() >= 0);
        save(s, "-levels-pc.png", 3.1);
        s.addMicLevels({}, {0.3f}, 3.2);
        CHECK(s.micWave(1).back() > 0.29f);  // sound through a mute is shown
        save(s, "-levels-alone.png", 3.3);
        s.addMicLevels({0.1f}, {}, 6);
        CHECK(s.micWave(1).empty());

        {   // The tools on the panel move into the panel's own picture: nothing of them stays behind, nothing is lost
            frame_perf_overlay::Layout onPanel = layout;
            onPanel.columns[0].widgets.push_back(layout.hidden.back());
            onPanel.hidden.pop_back();
            TouchCard t;
            t.setArrangement(frame_perf_overlay::layoutGrid(onPanel, nullptr, true),
                             frame_perf_overlay::layoutGrid(frame_perf_overlay::hiddenColumn(onPanel), nullptr, true), nullptr, 1);
            t.setMic(feed, 0);
            cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, t.width(), t.height());
            CHECK(t.draw(pic, 1) && t.besideChanged());
            const int w = t.width(), h = t.height(), ph = t.panelHeight(), pw = w - 1680 + kTouchPanelPx;
            const auto at = [](cairo_surface_t* s, int x, int y) {
                return *reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(s) + y * cairo_image_surface_get_stride(s) + x * 4);
            };
            std::vector<uint32_t> before;
            for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) before.push_back(at(pic, x, y));
            cairo_surface_t* part = nullptr;
            t.takePanelPart(pic, part);
            bool left = false, moved = true, any = false, others = true;
            for (int y = 0; y < h; ++y) {
                for (int x = 0; x < w; ++x) {
                    const uint32_t was = before[static_cast<size_t>(y) * w + x];
                    const int px = x - static_cast<int>(kTouchPanelX), py = y - (h - ph);
                    if (px >= 0 && px < pw && py >= 0) {
                        left = left || at(pic, x, y) != 0;
                        moved = moved && at(part, px, py) == was;
                        any = any || was != 0;
                    } else {
                        others = others && at(pic, x, y) == was;
                    }
                }
            }
            CHECK(!left);
            CHECK(moved);
            CHECK(any);
            CHECK(others);
            cairo_surface_destroy(part);
            MicState turned = feed;  // a slider on the panel moves: the picture beside it stays as it is
            turned.allVolume = turned.feedVolume = turned.gameVolume = 20;
            t.setMic(turned, 2);
            CHECK(t.draw(pic, 2) && !t.besideChanged());
            cairo_surface_destroy(pic);
        }
        {   // A long Bluetooth name is cut before the slider, on every card
            TouchCard t;
            fresh(t, false);
            CHECK(tap(t, TouchCard::ArrowRight, 1));
            for (const bool streaming : {false, true}) {
                t.setSource(streaming, 90);
                MicState far = feed;
                far.feedMuted = far.allMuted = far.gameMuted = false;
                far.game = true, far.allVolume = far.gameVolume = far.feedVolume = 100;
                far.inName = "Sennheiser MOMENTUM True Wireless 4 Hands-Free";
                t.setMic(far, 2);
                cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, t.width(), t.height());
                t.loadFonts("/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc", "/usr/share/fonts/noto-cjk/NotoSansCJK-Bold.ttc");
                t.redraw();
                t.draw(pic, 60);
                for (int which = 0; which < 2; ++which) {
                    const TouchCard::Rect r = t.slider(which, t.open());
                    CHECK(r.w > 0);
                    const int y0 = static_cast<int>(r.y) - 6;
                    const auto px = [&](int x, int y) {
                        return *reinterpret_cast<const uint32_t*>(cairo_image_surface_get_data(pic) + y * cairo_image_surface_get_stride(pic) + x * 4);
                    };
                    const uint32_t card = px(static_cast<int>(r.x) - 5, y0);
                    bool clear = true, text = false;
                    for (int y = y0; y < y0 + 26; ++y) {
                        for (int x = static_cast<int>(r.x) - 13; x < static_cast<int>(r.x) - 1; ++x) clear = clear && px(x, y) == card;
                        for (int x = static_cast<int>(r.x) - 40; x < static_cast<int>(r.x) - 13; ++x) text = text || px(x, y) != card;
                    }
                    CHECK(clear);
                    CHECK(text);
                }
                if (argc > 1) cairo_surface_write_to_png(pic, (std::string(argv[1]) + (streaming ? "-long-pc.png" : "-long-game.png")).c_str());
                cairo_surface_destroy(pic);
            }
        }

        // The voice line on the mic cards themselves: not there until someone speaks, gone a second after
        TouchCard v;
        fresh(v, true);
        feed.feedMuted = false, feed.allVolume = 60;
        v.setMic(feed, 0);
        CHECK(!v.micLevelsShown());
        CHECK(tap(v, TouchCard::ArrowRight, 1) && v.micLevelsShown() && v.pcMicLevelsShown());
        cairo_surface_t* pic = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, v.width(), v.height());
        v.draw(pic, 5);
        const auto noise = std::vector<float>(20, 0.002f);  // quiet: nothing shows, and nothing is drawn again
        v.addMicLevels(noise, noise, 5.1);
        CHECK(v.voice(0) == 0 && v.voice(1) == 0 && !v.draw(pic, 5.1));
        save(v, "-voice-quiet.png", 5.1);
        v.addMicLevels({0.0f, 0.012f, 0.0f, 0.0f}, {0.0f, 0.012f, 0.0f, 0.0f}, 5.15);
        CHECK(v.voice(0) == 0 && v.voice(1) == 0);  // a bump
        auto talk = voice(-7, 20);  // ends in the middle of a word
        for (float& t : talk) t *= 0.216f;  // 60 % of volume
        v.addMicLevels(talk, talk, 5.2);
        CHECK(v.voice(0) == 1 && v.voice(1) == 1 && v.draw(pic, 5.2));
        save(v, "-voice-speaking.png", 5.2);
        v.addMicLevels({0.0f}, {0.0f}, 5.8);
        CHECK(v.voice(0) == 1);  // a pause between words
        v.addMicLevels({0.0f}, {0.0f}, 6.1);
        CHECK(v.voice(0) > 0.1 && v.voice(0) < 0.9);
        v.addMicLevels({0.0f}, {0.0f}, 6.4);
        CHECK(v.voice(0) == 0 && v.draw(pic, 6.4));  // drawn once more, without it
        v.addMicLevels({0.0f}, {0.0f}, 6.5);
        CHECK(!v.draw(pic, 6.5));
        feed.feedMuted = true;
        v.setMic(feed, 7);
        v.addMicLevels(talk, std::vector<float>(20, 0.0f), 7.1);
        CHECK(v.voice(0) == 1 && v.voice(1) == 0);
        save(v, "-voice-pcmuted.png", 7.1);
        v.addMicLevels({}, std::vector<float>(5, 0.002f), 7.15);
        CHECK(v.voice(1) == 1);  // muted, even faint sound counts
        v.addMicLevels({}, {0.0f}, 7.4);
        CHECK(v.voice(1) == 0);
        v.addMicLevels({}, talk, 7.5);
        save(v, "-voice-leak.png", 7.5);
        CHECK(v.voice(1) == 1);  // it comes through the mute: that has to be seen
        // The Frame's own mute failing, on both
        feed.allMuted = true;
        v.setMic(feed, 8);
        v.addMicLevels(std::vector<float>(3, 0.0f), std::vector<float>(3, 0.0f), 9);
        CHECK(v.voice(0) == 0 && v.voice(1) == 0);
        v.addMicLevels({0.01f}, {0.01f}, 9.1);
        CHECK(v.voice(0) == 1 && v.voice(1) == 1);
        v.setPcOwnMic(true);
        CHECK(!v.pcMicLevelsShown());
        cairo_surface_destroy(pic);
    }
    std::puts("touch card passed");
    return 0;
}
