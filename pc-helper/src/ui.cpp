// frame-perf-redux PC helper: the window's drawing. Colours, sizes and icons follow the headset panel
// (core/render/panel_cards.inc and pc_cards.inc on the headset).
#include "ui.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <vector>

namespace {

// The panel's palette (GitHub dark)
constexpr uint32_t kBg = 0x0d1117, kCard = 0x161b22, kTile = 0x11161d, kControl = 0x21262d, kText = 0xe6edf3,
                   kMuted = 0x9198a1, kPink = 0xe27dfd, kBlue = 0x58a6ff, kPurple = 0xa371f7, kTeal = 0x39c5bb,
                   kGreen = 0x2d723b, kGrey = 0x30363d, kWarnFill = 0x7d6022, kWarn = 0xd29922, kCrit = 0xf85149;

constexpr float kPad = 14, kGap = 14;
constexpr float kLabelW = 28;  // the small ms labels right of the frame-time graphs

std::wstring num(double v, int decimals) {
    if (!std::isfinite(v)) return L"--";
    wchar_t b[32];
    std::swprintf(b, 32, L"%.*f", decimals, v);
    return b;
}

std::wstring thousands(double v) {
    if (!std::isfinite(v)) return L"--";
    std::wstring s = std::to_wstring(static_cast<long long>(std::llround(v)));
    for (int k = static_cast<int>(s.size()) - 3; k > 0; k -= 3) s.insert(static_cast<size_t>(k), L",");
    return s;
}

// The panel's load colours: yellow from 85 %, red from 95 %
uint32_t loadColor(double pct) {
    if (!std::isfinite(pct)) return kText;
    return pct >= 95 ? kCrit : pct >= 85 ? kWarn : kText;
}

template <class T> void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

}  // namespace

View::~View() {
    dropTarget();
    for (auto& f : formats_) f.second->Release();
    for (auto& p : paths_) p.second->Release();
    release(dash_);
    release(round_);
    release(dw_);
    release(factory_);
}

bool View::init(HWND hwnd) {
    hwnd_ = hwnd;
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &factory_))) return false;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown**>(&dw_))))
        return false;
    const float dashes[] = {4.0f, 4.0f};
    factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT,
                                                            D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10.0f,
                                                            D2D1_DASH_STYLE_CUSTOM, 0.0f),
                                dashes, 2, &dash_);
    factory_->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
                                                            D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND),
                                nullptr, 0, &round_);
    dpi_ = static_cast<float>(GetDpiForWindow(hwnd));
    return true;
}

bool View::ensureTarget() {
    if (rt_) return true;
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT, D2D1::PixelFormat(), dpi_, dpi_);
    const auto hwndProps = D2D1::HwndRenderTargetProperties(
        hwnd_, D2D1::SizeU(static_cast<UINT32>(rc.right - rc.left), static_cast<UINT32>(rc.bottom - rc.top)));
    if (FAILED(factory_->CreateHwndRenderTarget(props, hwndProps, &rt_))) return false;
    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    return true;
}

void View::dropTarget() {
    for (auto& b : brushes_) b.second->Release();
    brushes_.clear();
    release(rt_);
}

void View::resize(UINT w, UINT h) {
    if (rt_) rt_->Resize(D2D1::SizeU(w, h));
}

void View::setDpi(float dpi) {
    dpi_ = dpi;
    if (rt_) rt_->SetDpi(dpi, dpi);
}

ID2D1SolidColorBrush* View::brush(uint32_t rgb, float alpha) {
    const uint64_t key = (static_cast<uint64_t>(rgb) << 16) | static_cast<uint64_t>(alpha * 1000);
    auto it = brushes_.find(key);
    if (it != brushes_.end()) return it->second;
    ID2D1SolidColorBrush* b = nullptr;
    rt_->CreateSolidColorBrush(D2D1::ColorF(rgb, alpha), &b);
    brushes_[key] = b;
    return b;
}

IDWriteTextFormat* View::format(float size, bool bold) {
    const int key = static_cast<int>(size * 10) * 2 + (bold ? 1 : 0);
    auto it = formats_.find(key);
    if (it != formats_.end()) return it->second;
    IDWriteTextFormat* f = nullptr;
    dw_->CreateTextFormat(L"Segoe UI", nullptr, bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                          DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"en-us", &f);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    formats_[key] = f;
    return f;
}

// A small SVG path reader (absolute M L H V Q C Z), so the icons use the panel mockups' path data as is
ID2D1PathGeometry* View::svg(const char* d) {
    auto it = paths_.find(d);
    if (it != paths_.end()) return it->second;
    ID2D1PathGeometry* g = nullptr;
    ID2D1GeometrySink* sink = nullptr;
    factory_->CreatePathGeometry(&g);
    g->Open(&sink);
    sink->SetFillMode(D2D1_FILL_MODE_WINDING);
    const char* p = d;
    char cmd = 0;
    float cx = 0, cy = 0;
    bool open = false;
    const auto skip = [&] { while (*p == ' ' || *p == ',') ++p; };
    const auto n = [&] {
        skip();
        char* end = nullptr;
        const float v = std::strtof(p, &end);
        p = end;
        return v;
    };
    for (;;) {
        skip();
        if (!*p) break;
        if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) cmd = *p++;
        if (cmd == 'M') {
            const float x = n(), y = n();
            if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->BeginFigure(D2D1::Point2F(x, y), D2D1_FIGURE_BEGIN_FILLED);
            open = true;
            cx = x;
            cy = y;
            cmd = 'L';
        } else if (cmd == 'L') {
            cx = n();
            cy = n();
            sink->AddLine(D2D1::Point2F(cx, cy));
        } else if (cmd == 'H') {
            cx = n();
            sink->AddLine(D2D1::Point2F(cx, cy));
        } else if (cmd == 'V') {
            cy = n();
            sink->AddLine(D2D1::Point2F(cx, cy));
        } else if (cmd == 'Q') {
            const float x1 = n(), y1 = n();
            cx = n();
            cy = n();
            sink->AddQuadraticBezier(D2D1::QuadraticBezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(cx, cy)));
        } else if (cmd == 'C') {
            const float x1 = n(), y1 = n(), x2 = n(), y2 = n();
            cx = n();
            cy = n();
            sink->AddBezier(D2D1::BezierSegment(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), D2D1::Point2F(cx, cy)));
        } else if (cmd == 'Z' || cmd == 'z') {
            if (open) sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            open = false;
            cmd = 0;
        } else {
            break;
        }
    }
    if (open) sink->EndFigure(D2D1_FIGURE_END_OPEN);
    sink->Close();
    sink->Release();
    paths_[d] = g;
    return g;
}

float View::measure(const std::wstring& s, float size, bool bold) {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dw_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format(size, bold), 4096, 400, &layout)))
        return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    layout->Release();
    return m.widthIncludingTrailingWhitespace;
}

float View::text(float x, float baseline, const std::wstring& s, float size, uint32_t color, bool bold, bool right) {
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dw_->CreateTextLayout(s.c_str(), static_cast<UINT32>(s.size()), format(size, bold), 4096, 400, &layout)))
        return 0;
    DWRITE_TEXT_METRICS m{};
    layout->GetMetrics(&m);
    DWRITE_LINE_METRICS lm{};
    UINT32 lines = 0;
    layout->GetLineMetrics(&lm, 1, &lines);
    const float w = m.widthIncludingTrailingWhitespace;
    rt_->DrawTextLayout(D2D1::Point2F(right ? x - w : x, baseline - lm.baseline), layout, brush(color));
    layout->Release();
    return w;
}

void View::fillRound(float x, float y, float w, float h, float r, uint32_t color, float alpha) {
    rt_->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), r, r), brush(color, alpha));
}

// Icons: the panel's, 22 x 16 (PC, headset), 18 x 14 (Wi-Fi), 12 x 12 (fan); x is the left edge, cy the middle
void View::iconPc(float x, float cy, uint32_t c) {
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(x, cy - 8) * old);
    auto* b = brush(c);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(1, 2, 13, 10.5f), 1.3f, 1.3f), b, 1.5f);
    rt_->DrawLine(D2D1::Point2F(4.5f, 14.5f), D2D1::Point2F(9.5f, 14.5f), b, 1.5f, round_);
    rt_->DrawLine(D2D1::Point2F(7, 10.5f), D2D1::Point2F(7, 14), b, 1.5f, round_);
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(15, 1, 21, 15), 1.2f, 1.2f), b, 1.5f);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(18, 11.5f), 1, 1), b);
    rt_->SetTransform(old);
}

void View::iconHmd(float x, float cy, uint32_t c) {
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(x, cy - 8) * old);
    rt_->DrawGeometry(svg("M2 4 Q2 2 4 2 H18 Q20 2 20 4 V10 Q20 13 17 13 H14.5 L12.5 10.5 H9.5 L7.5 13 H5 Q2 13 2 10 Z"),
                      brush(c), 1.8f, round_);
    rt_->SetTransform(old);
}

void View::iconWifi(float x, float cy, uint32_t c) {
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(x, cy - 7) * old);
    rt_->DrawGeometry(svg("M1.5 5 Q9 -1.5 16.5 5 M4.5 8 Q9 4 13.5 8"), brush(c), 1.7f, round_);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(9, 11.5f), 1.6f, 1.6f), brush(c));
    rt_->SetTransform(old);
}

void View::iconFan(float x, float cy, uint32_t c) {
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    rt_->SetTransform(D2D1::Matrix3x2F::Translation(x, cy - 6) * old);
    rt_->FillGeometry(svg("M6 4.6 C5 2 6.5 0.5 8 1.2 C9 1.8 8 3.8 6.6 4.8 Z "
                          "M7.4 6 C10 5 11.5 6.5 10.8 8 C10.2 9 8.2 8 7.2 6.6 Z "
                          "M6 7.4 C7 10 5.5 11.5 4 10.8 C3 10.2 4 8.2 5.4 7.2 Z "
                          "M4.6 6 C2 7 0.5 5.5 1.2 4 C1.8 3 3.8 4 4.8 5.4 Z"),
                      brush(c));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(6, 6), 1.3f, 1.3f), brush(c));
    rt_->SetTransform(old);
}

float View::gpuChip(float x, float cy, uint32_t c) {
    const float w = measure(L"GPU", 8, true) + 5;
    rt_->DrawRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, cy - 6, x + w, cy + 6), 2.5f, 2.5f), brush(c), 1.2f);
    text(x + 2.5f, cy + 3, L"GPU", 8, c, true);
    return w;
}

// A 60 s graph: filled, line on top, empty where readings are missing; the dashed budget line when there is one (frame times).
// warnAboveBudget paints the line yellow past the budget and red past 1.5x, as the panel does.
void View::graph(float x, float y, float w, float h, const Series& s, double now, double maxV, double budget,
                 uint32_t color, bool warnAboveBudget) {
    fillRound(x, y, w, h, 6, kBg);
    if (budget > 0 && budget < maxV) {
        const float by = std::round(y + h - static_cast<float>(budget / maxV) * h) + 0.5f;
        rt_->DrawLine(D2D1::Point2F(x + 4, by), D2D1::Point2F(x + w - 4, by), brush(kMuted, 0.8f), 1.0f, dash_);
    }
    rt_->PushAxisAlignedClip(D2D1::RectF(x, y, x + w, y + h), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
    for (const auto& run : s.runs(now)) {
        if (run.size() < 2) continue;
        std::vector<D2D1_POINT_2F> pts;
        for (const auto& p : run) {
            const float px = x + w * static_cast<float>(1.0 - (now - p.first) / 60.0);
            const double v = std::clamp(p.second, 0.0, maxV);
            pts.push_back(D2D1::Point2F(px, y + h - static_cast<float>(v / maxV) * h));
        }
        ID2D1PathGeometry* fill = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        factory_->CreatePathGeometry(&fill);
        fill->Open(&sink);
        sink->BeginFigure(D2D1::Point2F(pts.front().x, y + h), D2D1_FIGURE_BEGIN_FILLED);
        for (const auto& p : pts) sink->AddLine(p);
        sink->AddLine(D2D1::Point2F(pts.back().x, y + h));
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        sink->Release();
        rt_->FillGeometry(fill, brush(color, 0.22f));
        fill->Release();
        for (size_t k = 1; k < pts.size(); ++k) {
            uint32_t c = color;
            const double v = std::max(run[k - 1].second, run[k].second);
            if (warnAboveBudget && budget > 0) c = v > budget * 1.5 ? kCrit : v > budget ? kWarn : color;
            rt_->DrawLine(pts[k - 1], pts[k], brush(c), 2.0f, round_);
        }
    }
    rt_->PopAxisAlignedClip();
}

bool View::begin() {
    if (!ensureTarget()) return false;
    rt_->BeginDraw();
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    rt_->Clear(D2D1::ColorF(kBg));
    return true;
}

void View::end() {
    if (rt_->EndDraw() == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) dropTarget();
}

// The "Redux" app icon (res/make-icon.ps1 draws the same for the .ico), 64-unit design scaled to size
void View::appIcon(float x, float y, float size, bool label) {
    D2D1_MATRIX_3X2_F old;
    rt_->GetTransform(&old);
    const float k = size / 64.0f;
    rt_->SetTransform(D2D1::Matrix3x2F::Scale(k, k) * D2D1::Matrix3x2F::Translation(x, y) * old);
    const auto rr = [](float a, float b, float w, float h, float r) {
        return D2D1::RoundedRect(D2D1::RectF(a, b, a + w, b + h), r, r);
    };
    rt_->FillRoundedRectangle(rr(2, 2, 60, 60, 14), brush(kBg));
    rt_->DrawRoundedRectangle(rr(2, 2, 60, 60, 14), brush(kGrey), 1.5f);
    rt_->FillRoundedRectangle(rr(8, 8, 48, label ? 31.0f : 48.0f, 6), brush(kCard));
    const float w = label ? 3.2f : 4.5f, r = label ? 2.8f : 3.6f;
    rt_->DrawGeometry(svg(label ? "M13 22 L22 17 L30 20 L39 13 L50 15" : "M14 26 L23 18 L31 22 L40 13 L50 16"), brush(kPink), w, round_);
    rt_->DrawGeometry(svg(label ? "M13 34 L22 30 L30 32 L39 27 L50 29" : "M14 46 L23 40 L31 43 L40 35 L50 38"), brush(kBlue), w, round_);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(50, label ? 15.0f : 16.0f), r, r), brush(kPink));
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(50, label ? 29.0f : 38.0f), r, r), brush(kBlue));
    if (label) {
        const float tw = measure(L"Redux", 12.5f, true);
        text(32 - tw / 2, 54.5f, L"Redux", 12.5f, kText, true);
    }
    rt_->SetTransform(old);
}

// The On / Off switch used in Settings; x, y is its top-left, 108 x 32
void View::toggle(float x, float y, bool on, D2D1_RECT_F& onRect, D2D1_RECT_F& offRect) {
    const float sw = 108, sh = 32;
    fillRound(x, y, sw, sh, sh / 2, kControl);
    const float half = (sw - 6) / 2, onX = x + 3, offX = x + 3 + half;
    fillRound(on ? onX : offX, y + 3, half, sh - 6, (sh - 6) / 2, kPink);
    text(onX + half / 2 - measure(L"On", 14, on) / 2, y + sh / 2 + 5, L"On", 14, on ? kBg : kMuted, on);
    text(offX + half / 2 - measure(L"Off", 14, !on) / 2, y + sh / 2 + 5, L"Off", 14, on ? kMuted : kBg, !on);
    onRect = D2D1::RectF(onX, y, onX + half, y + sh);
    offRect = D2D1::RectF(offX, y, offX + half, y + sh);
}

void View::button(float x, float y, float w, float h, const std::wstring& label, bool primary) {
    fillRound(x, y, w, h, h / 2, primary ? kPink : kControl);
    const float tw = measure(label, 14, primary);
    text(x + w / 2 - tw / 2, y + h / 2 + 5, label, 14, primary ? kBg : kText, primary);
}

void View::paint(const Snapshot& s, const Series& lat, const Series& cpuMs, const Series& gpuMs, double now,
                 const std::wstring& host, bool autostart, bool autostartPending, bool editingHost,
                 const std::wstring& updateVersion, const std::wstring& haveVersion) {
    if (!ensureTarget()) return;
    rt_->BeginDraw();
    rt_->SetTransform(D2D1::Matrix3x2F::Identity());
    rt_->Clear(D2D1::ColorF(kBg));

    const float colW = (kW - 2 * kPad - kGap) / 2;
    float y = kPad;
    drawStatus(kPad, y, kW - 2 * kPad, 52, s, host);
    y += 52 + kGap;
    hit.download = D2D1::RectF(0, 0, 0, 0);
    if (!updateVersion.empty()) {
        drawUpdate(kPad, y, kW - 2 * kPad, 52, updateVersion, haveVersion);
        y += 52 + kGap;
    }
    const float midH = 292;
    drawStreaming(kPad, y, colW, midH, s, lat, now);
    drawPc(kPad + colW + kGap, y, colW, midH, s, cpuMs, gpuMs, now);
    y += midH + kGap;
    drawSettings(kPad, y, kW - 2 * kPad, 134, host, autostart, autostartPending, editingHost);

    if (rt_->EndDraw() == static_cast<HRESULT>(D2DERR_RECREATE_TARGET)) dropTarget();
}

void View::drawStatus(float x, float y, float w, float h, const Snapshot& s, const std::wstring& host) {
    fillRound(x, y, w, h, 14, kCard);
    const float cy = y + h / 2;
    std::wstring pill;
    uint32_t pillColor = kGrey;
    switch (s.status) {
        case Snapshot::Status::Streaming: pill = L"Streaming"; pillColor = kGreen; break;
        case Snapshot::Status::NoHeadset: pill = L"No headset"; pillColor = kWarnFill; break;
        case Snapshot::Status::NoStream: pill = L"Ready"; break;
        case Snapshot::Status::NoSteamVR: pill = L"Waiting"; break;
    }
    const float pw = measure(pill, 14, true) + 28;
    fillRound(x + 20, cy - 13, pw, 26, 13, pillColor);
    text(x + 20 + 14, cy + 5, pill, 14, kText, true);

    float tx = x + 20 + pw + 16;
    const float base = cy + 6;
    switch (s.status) {
        case Snapshot::Status::Streaming:
            tx += text(tx, base, L"Sending to ", 16, kText);
            tx += text(tx, base, host, 16, kText, true);
            if (!s.ip.empty()) tx += text(tx, base, L" (" + s.ip + L")", 16, kMuted);
            break;
        case Snapshot::Status::NoHeadset:
            tx += text(tx, base, L"Can't find " + host + L" on the network", 16, kText);
            break;
        case Snapshot::Status::NoStream:
            tx += text(tx, base, L"SteamVR is running. Sends to ", 16, kText);
            tx += text(tx, base, host, 16, kText, true);
            tx += text(tx, base, L" while you stream.", 16, kText);
            break;
        case Snapshot::Status::NoSteamVR:
            tx += text(tx, base, L"Starts sending when SteamVR runs and you stream to the headset.", 16, kMuted);
            break;
    }
    if (!s.game.empty()) {
        std::wstring fps, name = s.game, right = name;
        if (std::isfinite(s.fps)) fps = L" · " + num(s.fps, 0) + L" fps";
        // A long title ends in "…" before it reaches the text on the left
        const float room = x + w - 20 - 24 - tx;
        while (!name.empty() && measure(right + fps, 15, false) > room) {
            name.pop_back();
            if (!name.empty() && IS_HIGH_SURROGATE(name.back())) name.pop_back();
            while (!name.empty() && name.back() == L' ') name.pop_back();
            right = name.empty() ? L"" : name + L"…";
        }
        right += fps;
        text(x + w - 20, base, right, 15, kMuted, false, true);
    }
}

void View::drawStreaming(float x, float y, float w, float h, const Snapshot& s, const Series& lat, double now) {
    fillRound(x, y, w, h, 14, kCard);
    text(x + 16, y + 30, L"Streaming", 17, kMuted);
    const float tx = x + 12, ty = y + 42, tw = w - 24, th = 214;
    fillRound(tx, ty, tw, th, 10, kTile);

    // "56 ms latency" beside its graph, the PC / Wi-Fi / Frame bar under the graph (the panel's Streaming card)
    const float gx = tx + 150, gw = tw - 150 - 10, gy = ty + 10, gh = 42;
    const float b1 = gy + gh / 2 + 9;
    const float nw = text(tx + 12, b1, num(s.lat, 0), 25, kText, true);
    text(tx + 12 + nw + 4, b1, L"ms latency", 14, kMuted);
    graph(gx, gy, gw, gh, lat, now, 120.0, 0, kPurple, false);

    const float by = gy + gh + 6, bh = 22;
    const double groups[3] = {s.stage[0] + s.stage[1], s.stage[2] + s.stage[3], s.stage[4] + s.stage[5]};
    const uint32_t colors[3] = {kPink, kBlue, kTeal};
    const double sum = groups[0] + groups[1] + groups[2];
    if (std::isfinite(sum) && sum > 0) {
        const float gap = 2, minW = 56, avail = gw - 2 * gap, spare = std::max(0.0f, avail - 3 * minW);
        float bx = gx;
        for (int k = 0; k < 3; ++k) {
            const float pw = minW + spare * static_cast<float>(groups[k] / sum);
            const float r = 6;
            // rounded only on the bar's outer ends
            rt_->PushAxisAlignedClip(D2D1::RectF(bx, by, bx + pw, by + bh), D2D1_ANTIALIAS_MODE_ALIASED);
            fillRound(k == 0 ? bx : bx - r, by, pw + (k == 0 || k == 2 ? r : 2 * r), bh, r, colors[k]);
            rt_->PopAxisAlignedClip();
            const float icx = bx + 8, icy = by + bh / 2;
            if (k == 0) iconPc(icx, icy, kBg);
            else if (k == 1) iconWifi(icx + 2, icy, kBg);
            else iconHmd(icx, icy, kBg);
            text(icx + 26, icy + 4.5f, num(groups[k], 0), 13, kBg, true);
            bx += pw + gap;
        }
    } else {
        fillRound(gx, by, gw, bh, 6, kControl);
    }

    // The six stages in the bar's three groups, each number right after its name
    const float g0 = by + bh + 26;
    const wchar_t* names[6] = {L"Game", L"Encode", L"Send", L"Network", L"Decode", L"Waiting"};
    const wchar_t* heads[3] = {L"PC", L"Wi-Fi", L"Frame"};
    const float colW = (tw - 24) / 3;
    for (int k = 0; k < 3; ++k) {
        const float cx = tx + 12 + colW * k;
        if (k == 0) iconPc(cx, g0 - 4, kMuted);
        else if (k == 1) iconWifi(cx + 2, g0 - 4, kMuted);
        else iconHmd(cx, g0 - 4, kMuted);
        text(cx + 28, g0, heads[k], 13, kMuted);
        for (int j = 0; j < 2; ++j) {
            const int i = k * 2 + j;
            const float base = g0 + 24 + 22 * j;
            float ix = cx + text(cx, base, names[i], 14, kMuted) + 6;
            const double v = s.stage[i];
            ix += text(ix, base, num(v, std::isfinite(v) && v < 1 ? 1 : 0), 14, kText, true) + 3;
            text(ix, base, L"ms", 12, kMuted);
        }
    }
    std::wstring quiet = L"Ping " + num(s.ping, 1) + L" ms · " + num(s.mbps, 0) + L" Mibit/s";
    text(tx + 12, g0 + 24 + 44 + 26, quiet, 13, kMuted);
}

void View::drawPc(float x, float y, float w, float h, const Snapshot& s, const Series& cpuMs, const Series& gpuMs,
                  double now) {
    fillRound(x, y, w, h, 14, kCard);
    text(x + 16, y + 30, L"This PC", 17, kMuted);
    const float px = x + 12, pw = w - 24;
    float py = y + 42;
    const double budget = std::isfinite(s.hz) && s.hz > 0 ? 1000.0 / s.hz : 0.0;

    // CPU and GPU lanes, as the panel's Overview strips: icon, load %, temperature, frame-time graph, ms labels
    for (int lane = 0; lane < 2; ++lane) {
        const bool gpu = lane == 1;
        const float th = 78;
        fillRound(px, py, pw, th, 10, kTile);
        text(px + 10, py + 21, gpu ? L"GPU" : L"CPU", 15, gpu ? kBlue : kPink, true);
        const float gx = px + 150, gw = pw - 150 - 10 - kLabelW, gy = py + 30, gh = 40;
        const float cy = gy + gh / 2;
        iconPc(px + 10, cy, kMuted);
        const double load = gpu ? s.gpu : s.cpu;
        float lx = px + 40;
        lx += text(lx, cy + 9, num(load, 0), 25, loadColor(load), true) + 3;
        lx += text(lx, cy + 9, L"%", 14, kMuted);
        const double temp = gpu ? s.gpuTemp : s.cpuTemp;
        if (std::isfinite(temp)) text(lx + 10, cy + 9, num(temp, 0) + L"°", 15, kMuted);
        const Series& ms = gpu ? gpuMs : cpuMs;
        const double maxV = budget > 0 ? budget * 1.5 : 16.7;
        graph(gx, gy, gw, gh, ms, now, maxV, budget, gpu ? kBlue : kPink, true);
        const float labX = gx + gw + 4;
        if (budget > 0)
            text(labX, std::round(gy + gh - static_cast<float>(budget / maxV) * gh) + 4, num(budget, 1), 10, kMuted);
        if (std::isfinite(ms.last())) text(labX, gy + gh, num(ms.last(), 1), 10, kMuted);
        py += th + 8;
    }

    // Fan tile: [PC][GPU] [fan] 1,450 rpm
    fillRound(px, py, pw, 28, 10, kTile);
    {
        const float cy = py + 14;
        iconPc(px + 10, cy, kMuted);
        const float cw = gpuChip(px + 36, cy, kMuted);
        iconFan(px + 36 + cw + 8, cy, kMuted);
        text(px + 36 + cw + 26, cy + 4.5f, thousands(s.fan) + L" rpm", 13, kMuted);
    }
    py += 28 + 8;

    // Memory: PC RAM over VRAM, two thin bars; text dark over the fill, light over the empty part
    fillRound(px, py, pw, 38, 10, kTile);
    iconPc(px + 10, py + 19, kMuted);
    const float mx = px + 40, mw = pw - 40 - 10;
    const struct {
        const wchar_t* name;
        double used, total;
        uint32_t color;
    } bars[2] = {{L"RAM", s.ram, s.ramTotal, kPink}, {L"VRAM", s.vram, s.vramTotal, kBlue}};
    for (int k = 0; k < 2; ++k) {
        const float by = py + 7 + 13 * k, bh = 11;
        fillRound(mx, by, mw, bh, 3, kBg);
        const double ratio = std::isfinite(bars[k].used) && std::isfinite(bars[k].total) && bars[k].total > 0 ? std::clamp(bars[k].used / bars[k].total, 0.0, 1.0) : 0.0;
        const float fx = mx + mw * static_cast<float>(ratio);
        if (ratio > 0) fillRound(mx, by, fx - mx, bh, 3, bars[k].color);
        const std::wstring right = num(bars[k].used, 1) + L" / " + num(bars[k].total, 0) + L" GB";
        const uint32_t pct = loadColor(ratio * 100);
        for (int pass = 0; pass < 2; ++pass) {
            const bool overFill = pass == 0;
            rt_->PushAxisAlignedClip(overFill ? D2D1::RectF(mx, by, fx, by + bh) : D2D1::RectF(fx, by, mx + mw, by + bh),
                                     D2D1_ANTIALIAS_MODE_ALIASED);
            text(mx + 6, by + 8.5f, bars[k].name, 9, overFill ? kBg : kText, true);
            text(mx + mw - 6, by + 8.5f, right, 9, overFill ? kBg : (pct == kText ? kText : pct), true, true);
            rt_->PopAxisAlignedClip();
        }
    }
}

// Only while a newer release is out: "Update  PC helper 1.1.3 is available. You have 1.1.2.  [Download]"
void View::drawUpdate(float x, float y, float w, float h, const std::wstring& newVersion, const std::wstring& have) {
    fillRound(x, y, w, h, 14, kCard);
    const float cy = y + h / 2, base = cy + 6;
    const std::wstring pill = L"Update";
    const float pw = measure(pill, 14, true) + 28;
    fillRound(x + 20, cy - 13, pw, 26, 13, kPink);
    text(x + 20 + 14, cy + 5, pill, 14, kBg, true);
    float tx = x + 20 + pw + 16;
    tx += text(tx, base, L"PC helper " + newVersion + L" is available. ", 16, kText);
    text(tx, base, L"You have " + have + L".", 16, kMuted);
    const float bw = 116, bh = 32, bx = x + w - 20 - bw;
    button(bx, cy - bh / 2, bw, bh, L"Download", true);
    hit.download = D2D1::RectF(bx, cy - bh / 2, bx + bw, cy + bh / 2);
}

void View::drawSettings(float x, float y, float w, float h, const std::wstring& host, bool autostart, bool pending,
                        bool editingHost) {
    fillRound(x, y, w, h, 14, kCard);
    text(x + 16, y + 30, L"Settings", 17, kMuted);
    const float r1 = y + 42, rowH = 44;
    // Row 1: Start with SteamVR  [On | Off]
    float lx = x + 20 + text(x + 20, r1 + rowH / 2 + 6, L"Start with SteamVR", 16, kText) + 10;
    text(lx, r1 + rowH / 2 + 5, pending ? L"saved; SteamVR picks it up next time it runs"
                                         : L"opens with SteamVR, closes when it quits",
         14, kMuted);
    const float sw = 108, sh = 32, sx = x + w - 20 - sw, sy = r1 + (rowH - sh) / 2;
    fillRound(sx, sy, sw, sh, sh / 2, kControl);
    const float half = (sw - 6) / 2;
    const float onX = sx + 3, offX = sx + 3 + half;
    fillRound(autostart ? onX : offX, sy + 3, half, sh - 6, (sh - 6) / 2, kPink);
    text(onX + half / 2 - measure(L"On", 14, autostart) / 2, sy + sh / 2 + 5, L"On", 14, autostart ? kBg : kMuted, autostart);
    text(offX + half / 2 - measure(L"Off", 14, !autostart) / 2, sy + sh / 2 + 5, L"Off", 14, autostart ? kMuted : kBg, !autostart);
    hit.autoOn = D2D1::RectF(onX, sy, onX + half, sy + sh);
    hit.autoOff = D2D1::RectF(offX, sy, offX + half, sy + sh);

    rt_->DrawLine(D2D1::Point2F(x + 12, r1 + rowH + 0.5f), D2D1::Point2F(x + w - 12, r1 + rowH + 0.5f), brush(kControl), 1);

    // Row 2: Headset  frame.local (click to change)
    const float r2 = r1 + rowH;
    text(x + 20, r2 + rowH / 2 + 6, L"Headset", 16, kText);
    const float hw = 220;
    hit.host = D2D1::RectF(x + w - 20 - hw, r2 + 6, x + w - 20, r2 + rowH - 6);
    if (!editingHost) {
        const float ax = x + w - 20;
        const float aw = text(ax, r2 + rowH / 2 + 5, L"▾", 13, kMuted, false, true);
        text(ax - aw - 6, r2 + rowH / 2 + 6, host, 16, kMuted, false, true);
    } else {
        fillRound(hit.host.left, hit.host.top, hw, hit.host.bottom - hit.host.top, 6, kControl);
    }
}
