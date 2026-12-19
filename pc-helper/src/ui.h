// frame-perf-redux PC helper: the window's drawing (Direct2D + DirectWrite), in the headset panel's look.
#pragma once

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <cmath>
#include <cstdint>
#include <deque>
#include <map>
#include <string>
#include <utility>

/** Timed values for a 60 s graph. */
struct Series {
    std::deque<std::pair<double, double>> pts;
    void push(double t, double v, double keep = 60.0) {
        pts.emplace_back(t, v);
        while (!pts.empty() && pts.front().first < t - keep) pts.pop_front();
    }
    double last() const { return pts.empty() ? NAN : pts.back().second; }
};

/** Everything the window shows, filled by the sampler twice a second. */
struct Snapshot {
    enum class Status { NoSteamVR, NoStream, Streaming, NoHeadset } status = Status::NoSteamVR;
    std::wstring ip;
    std::wstring game;
    double fps = NAN, hz = NAN;
    double lat = NAN, ping = NAN, mbps = NAN;
    double stage[6] = {NAN, NAN, NAN, NAN, NAN, NAN};  // game, encode, send, network, decode, waiting
    double cpu = NAN, cpuTemp = NAN, gpu = NAN, gpuTemp = NAN, fan = NAN;
    double vram = NAN, vramTotal = NAN, ram = NAN, ramTotal = NAN;
};

/** Clickable places, in DIPs. */
struct HitRects {
    D2D1_RECT_F autoOn{}, autoOff{}, host{}, download{};
};

class View {
public:
    static constexpr float kW = 980, kH = 534;  // client size in DIPs
    static constexpr float kBannerH = 52 + 14;  // the update banner and its gap, added to kH while it shows

    bool init(HWND hwnd);
    void resize(UINT w, UINT h);
    void setDpi(float dpi);
    void paint(const Snapshot& s, const Series& lat, const Series& cpuMs, const Series& gpuMs, double now,
               const std::wstring& host, bool autostart, bool autostartPending, bool editingHost,
               const std::wstring& updateVersion, const std::wstring& haveVersion);
    HitRects hit;
    ~View();

private:
    HWND hwnd_ = nullptr;
    float dpi_ = 96;
    ID2D1Factory* factory_ = nullptr;
    IDWriteFactory* dw_ = nullptr;
    ID2D1HwndRenderTarget* rt_ = nullptr;
    ID2D1StrokeStyle* dash_ = nullptr;
    ID2D1StrokeStyle* round_ = nullptr;
    std::map<uint64_t, ID2D1SolidColorBrush*> brushes_;
    std::map<int, IDWriteTextFormat*> formats_;
    std::map<std::string, ID2D1PathGeometry*> paths_;

    bool ensureTarget();
    void dropTarget();
    ID2D1SolidColorBrush* brush(uint32_t rgb, float alpha = 1.0f);
    IDWriteTextFormat* format(float size, bool bold);
    ID2D1PathGeometry* svg(const char* d);

public:
    // Drawing helpers, shared with the installer (installer.cpp). Text is placed by its baseline, like the
    // panel's pen.text. Call begin() / end() around them when not inside paint().
    bool begin();
    void end();
    void appIcon(float x, float y, float size, bool label);
    void toggle(float x, float y, bool on, D2D1_RECT_F& onRect, D2D1_RECT_F& offRect);
    void button(float x, float y, float w, float h, const std::wstring& label, bool primary);
    float measure(const std::wstring& s, float size, bool bold);
    float text(float x, float baseline, const std::wstring& s, float size, uint32_t color, bool bold = false,
               bool right = false);
    void fillRound(float x, float y, float w, float h, float r, uint32_t color, float alpha = 1.0f);
    void iconPc(float x, float cy, uint32_t color);
    void iconHmd(float x, float cy, uint32_t color);
    void iconWifi(float x, float cy, uint32_t color);
    void iconFan(float x, float cy, uint32_t color);
    float gpuChip(float x, float cy, uint32_t color);
    void graph(float x, float y, float w, float h, const Series& s, double now, double maxV, double budget,
               uint32_t color, bool warnAboveBudget);

private:
    void drawStatus(float x, float y, float w, float h, const Snapshot& s, const std::wstring& host);
    void drawStreaming(float x, float y, float w, float h, const Snapshot& s, const Series& lat, double now);
    void drawPc(float x, float y, float w, float h, const Snapshot& s, const Series& cpuMs, const Series& gpuMs,
                double now);
    void drawUpdate(float x, float y, float w, float h, const std::wstring& newVersion, const std::wstring& have);
    void drawSettings(float x, float y, float w, float h, const std::wstring& host, bool autostart, bool pending,
                      bool editingHost);
};
