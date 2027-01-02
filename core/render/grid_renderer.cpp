#include "grid_renderer.h"

#include "theme.h"

#include <cairo.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace frame_perf_overlay {

namespace {

constexpr int kPanelPadY = 8;  ///< above the first card and below the last
constexpr int kCardInsetX = 8;  ///< card inside its column (the fixed panel's kCardInsetX)
constexpr int kCardGap = 12;   ///< between cards (their shadows reach ~5 px)
constexpr int kEmptyHeight = 48;
constexpr int kHalfGap = 8;    ///< between two half-width cards

void setFontOptions(cairo_t* cr) {
    // VR pixels have no fixed subpixel order, so no subpixel AA (the fixed panel's settings)
    cairo_font_options_t* options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
    cairo_set_font_options(cr, options);
    cairo_font_options_destroy(options);
}

}  // namespace

GridGeometry layoutGrid(const Layout& layout, const WidgetContext* ctx, bool slim) {
    GridGeometry g;
    const int padY = slim ? 3 : kPanelPadY, insetX = slim ? 3 : kCardInsetX, gapY = slim ? 3 : kCardGap;
    const int halfGap = slim ? 3 : kHalfGap;
    int shown = 0;  // columns with at least one visible card; an empty one takes no width
    int tallest = 0;
    for (size_t c = 0; c < layout.columns.size(); ++c) {
        int y = padY;
        bool first = true;
        int beside = -1;  // the slot of a half-width card that still has room next to it
        for (const WidgetInstance& w : layout.columns[c].widgets) {
            const int h = widgetHeight(w, ctx);
            if (h <= 0) continue;
            const int half = (kColumnWidth - 2 * insetX - halfGap) / 2;
            if (isHalfWidth(w.type) && beside >= 0) {
                WidgetSlot slot = g.slots[static_cast<size_t>(beside)];
                slot.widget = w;
                slot.x += half + halfGap;
                slot.h = h;
                y = std::max(y, slot.y + h);
                g.slots.push_back(slot);
                beside = -1;
                continue;
            }
            if (!first) y += gapY;
            first = false;
            WidgetSlot slot;
            slot.widget = w;
            slot.column = static_cast<int>(c);
            slot.x = shown * kColumnWidth + insetX;
            slot.y = y;
            slot.w = isHalfWidth(w.type) ? half : kColumnWidth - 2 * insetX;
            slot.h = h;
            beside = isHalfWidth(w.type) ? static_cast<int>(g.slots.size()) : -1;
            g.slots.push_back(slot);
            y += h;
        }
        if (!first) ++shown;
        tallest = std::max(tallest, y - padY);
    }
    g.columns = std::max(1, shown);
    g.width = g.columns * kColumnWidth;
    g.height = tallest > 0 ? tallest + 2 * padY : kEmptyHeight;
    g.scale = std::min({1.0, static_cast<double>(kMaxTextureSide) / g.width,
                        static_cast<double>(kMaxTextureSide) / g.height});
    g.textureWidth = std::min(kMaxTextureSide, static_cast<int>(std::ceil(g.width * g.scale - 1e-9)));
    g.textureHeight = std::min(kMaxTextureSide, static_cast<int>(std::ceil(g.height * g.scale - 1e-9)));
    return g;
}

GridRenderer::GridRenderer(const FontSet& fonts) : fonts_(fonts) {}

bool sameGridGeometry(const GridGeometry& a, const GridGeometry& b) {
    if (a.width != b.width || a.height != b.height || a.textureWidth != b.textureWidth ||
        a.textureHeight != b.textureHeight || a.slots.size() != b.slots.size()) return false;
    for (size_t i = 0; i < a.slots.size(); ++i) {
        const auto& x = a.slots[i];
        const auto& y = b.slots[i];
        if (x.widget.type != y.widget.type || x.column != y.column || x.x != y.x || x.y != y.y || x.w != y.w || x.h != y.h) return false;
    }
    return true;
}

GridRenderer::~GridRenderer() {
    if (cr_ != nullptr) cairo_destroy(cr_);
    if (surface_ != nullptr) cairo_surface_destroy(surface_);
    if (static_ != nullptr) cairo_surface_destroy(static_);
}

bool GridRenderer::setLayout(const Layout& layout) {
    if (haveLayout_ && layout.sameWidgets(layout_)) {
        layout_.version = layout.version;
        return false;
    }
    const GridGeometry next = layoutGrid(layout, nullptr, slim_);
    layout_ = layout;
    haveLayout_ = true;
    applyGeometry(next);
    return true;
}

bool GridRenderer::updateGeometry(const WidgetContext& ctx) {
    if (!haveLayout_) setLayout(defaultLayout());
    const auto next = layoutGrid(layout_, &ctx, slim_);
    if (sameGridGeometry(next, geometry_)) return false;
    applyGeometry(next);
    return true;
}

void GridRenderer::applyGeometry(const GridGeometry& next) {
    // Keep each card's graph by its type and occurrence (the 2nd Frame card keeps the 2nd Frame graph), not by
    // slot index: a card that drops out at height 0 (Streaming with no stream) would otherwise shift the others
    // and lose its own graph
    const auto key = [](WidgetType type, uint32_t occurrence) { return static_cast<uint32_t>(type) * 256 + occurrence; };
    std::map<uint32_t, uint32_t> seen;
    for (size_t k = 0; k < geometry_.slots.size() && k < histories_.size(); ++k) {
        const WidgetType t = geometry_.slots[k].widget.type;
        parked_[key(t, seen[static_cast<uint32_t>(t)]++)] = std::move(histories_[k]);
    }
    seen.clear();
    std::vector<WidgetHistory> histories(next.slots.size());
    for (size_t k = 0; k < next.slots.size(); ++k) {
        const WidgetType t = next.slots[k].widget.type;
        const auto found = parked_.find(key(t, seen[static_cast<uint32_t>(t)]++));
        if (found != parked_.end()) {
            histories[k] = std::move(found->second);
            parked_.erase(found);
        }
    }
    const bool sizeChanged = next.textureWidth != geometry_.textureWidth || next.textureHeight != geometry_.textureHeight;
    geometry_ = next;
    histories_ = std::move(histories);
    signatures_.assign(geometry_.slots.size(), 0);
    drawn_.assign(geometry_.slots.size(), false);
    staticDirty_ = true;
    if (sizeChanged) {
        if (cr_ != nullptr) cairo_destroy(cr_);
        if (surface_ != nullptr) cairo_surface_destroy(surface_);
        if (static_ != nullptr) cairo_surface_destroy(static_);
        cr_ = nullptr;
        surface_ = nullptr;
        static_ = nullptr;
    }
}

void GridRenderer::ensureSurfaces() {
    if (!haveLayout_) setLayout(defaultLayout());
    if (surface_ != nullptr) return;
    surface_ = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, geometry_.textureWidth, geometry_.textureHeight);
    cr_ = cairo_create(surface_);
    setFontOptions(cr_);
    static_ = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, geometry_.textureWidth, geometry_.textureHeight);
    staticDirty_ = true;
}

void GridRenderer::buildStatic() {
    cairo_t* cr = cairo_create(static_);
    setFontOptions(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_scale(cr, geometry_.scale, geometry_.scale);
    const Pen pen {cr, &fonts_};
    // Opaque background (contrast is checked on an opaque one; the overlay's alpha fades the whole panel)
    pen.color(kBg);
    pen.roundedRect(0, 0, geometry_.width, geometry_.height, slim_ ? 5 : 16);
    cairo_fill(cr);
    for (const WidgetSlot& slot : geometry_.slots) {
        // Slim: the panel's cards paint their own flat backgrounds
        const WidgetType t = slot.widget.type;
        if (slim_ && (t == WidgetType::TimeGame || t == WidgetType::Overview || t == WidgetType::FramePerf || t == WidgetType::PcPerf || t == WidgetType::Memory || t == WidgetType::LinkAudio ||
                      t == WidgetType::PowerBattery || t == WidgetType::Streaming))
            continue;
        if (slim_ && isTool(t)) {  // a tool: its overlay draws the rest
            pen.color(kPanelCard);
            pen.roundedRect(slot.x, slot.y, slot.w, slot.h, 5);
            cairo_fill(cr);
            continue;
        }
        drawWidgetStatic(pen, slot.x, slot.y, slot.widget, slot.h, slot.w);
    }
    cairo_destroy(cr);
    cairo_surface_flush(static_);
    staticDirty_ = false;
    ++staticBuilds_;
}

void GridRenderer::recordHistory(const WidgetContext& ctx) {
    // A card can appear while hidden (a stream starts): give it its slot now, so its graph records from the start
    updateGeometry(ctx);
    for (size_t k = 0; k < geometry_.slots.size() && k < histories_.size(); ++k) {
        if (pushBackgroundHistory(geometry_.slots[k].widget, ctx, histories_[k]) && k < drawn_.size()) {
            drawn_[k] = false;
        }
    }
}

bool GridRenderer::render(const WidgetContext& ctx) {
    updateGeometry(ctx);
    ensureSurfaces();
    bool full = allDirty_;
    if (staticDirty_) {
        buildStatic();
        full = true;
    }
    allDirty_ = false;
    if (full) {
        // Background and every card from the static layer; then every widget below
        cairo_save(cr_);
        cairo_set_operator(cr_, CAIRO_OPERATOR_SOURCE);
        cairo_set_source_surface(cr_, static_, 0, 0);
        cairo_paint(cr_);
        cairo_restore(cr_);
        std::fill(drawn_.begin(), drawn_.end(), false);
    }
    lastRedrawn_ = 0;
    const Pen pen {cr_, &fonts_};
    for (size_t k = 0; k < geometry_.slots.size(); ++k) {
        const WidgetSlot& slot = geometry_.slots[k];
        const uint64_t signature = widgetSignature(slot.widget, ctx);
        if (drawn_[k] && signature == signatures_[k]) continue;  // same inputs → same pixels
        signatures_[k] = signature;
        drawn_[k] = true;
        ++lastRedrawn_;
        pushWidgetHistory(slot.widget, ctx, histories_[k]);
        cairo_save(cr_);
        cairo_scale(cr_, geometry_.scale, geometry_.scale);
        // Only this card: put its static pixels back, then draw its values
        cairo_rectangle(cr_, slot.x - 1, slot.y - 1, slot.w + 2, slot.h + 2);
        cairo_clip(cr_);
        if (!full) {
            cairo_save(cr_);
            cairo_identity_matrix(cr_);
            cairo_set_operator(cr_, CAIRO_OPERATOR_SOURCE);
            cairo_set_source_surface(cr_, static_, 0, 0);
            cairo_paint(cr_);
            cairo_restore(cr_);
        }
        drawWidgetDynamic(pen, slot.x, slot.y, slot.widget, ctx, histories_[k]);
        cairo_restore(cr_);
    }
    cairo_surface_flush(surface_);
    // A full repaint changed pixels even when no widget was drawn (e.g. the last widget was removed)
    return full || lastRedrawn_ > 0;
}

const uint8_t* GridRenderer::pixels() const {
    return surface_ != nullptr ? cairo_image_surface_get_data(surface_) : nullptr;
}

const std::vector<uint8_t>& GridRenderer::toRgba() {
    ensureSurfaces();
    surfaceToRgba(surface_, rgba_);
    return rgba_;
}

bool GridRenderer::writePng(const std::string& path) const {
    return surface_ != nullptr && cairo_surface_write_to_png(surface_, path.c_str()) == CAIRO_STATUS_SUCCESS;
}

}  // namespace frame_perf_overlay
