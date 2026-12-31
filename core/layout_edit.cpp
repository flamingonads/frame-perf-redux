// Layout edits.
#include "layout_edit.h"

#include <algorithm>

namespace frame_perf_overlay {

bool isRepeatable(WidgetType /*type*/) {
    return false;  // every widget shows one thing, so a second copy would only repeat it
}

namespace {
bool gAllWidgets = false;  // the original's widgets are not used, except by the tests of the engine behind them
bool gTools = true;
}

void allowAllWidgets(bool all, bool tools) {
    gAllWidgets = all;
    gTools = tools;
}

bool isOfferedInPalette(WidgetType type) {
    // Only this fork's own cards. The PC card repeats what the PC performance card shows while streaming, so it
    // is not offered; a layout that already has it keeps it.
    return type != WidgetType::PcStats && widgetKey(type) != nullptr && (gTools || !isTool(type)) && (gAllWidgets || isReduxCard(type));
}

bool isReduxCard(WidgetType type) {
    switch (type) {
        case WidgetType::TimeGame:
        case WidgetType::Overview:
        case WidgetType::FramePerf:
        case WidgetType::PcPerf:
        case WidgetType::Memory:
        case WidgetType::LinkAudio:
        case WidgetType::PowerBattery:
        case WidgetType::PcStats:
        case WidgetType::Streaming: return true;
        default: return isTool(type);
    }
}

bool keepOwnWidgets(Layout& layout) {
    if (gAllWidgets) return false;
    bool dropped = false;
    for (LayoutColumn& column : layout.columns) {
        const auto end = std::remove_if(column.widgets.begin(), column.widgets.end(),
                                        [](const WidgetInstance& w) { return !isReduxCard(w.type); });
        dropped = dropped || end != column.widgets.end();
        column.widgets.erase(end, column.widgets.end());
    }
    pruneEmptyColumns(layout);
    const auto end = std::remove_if(layout.hidden.begin(), layout.hidden.end(),
                                    [](const WidgetInstance& w) { return !isReduxCard(w.type); });
    dropped = dropped || end != layout.hidden.end();
    layout.hidden.erase(end, layout.hidden.end());
    // A layout from before the tools: they start hidden
    if (!layout.hasHidden) {
        for (const WidgetInstance& tool : defaultTools()) {
            if (countType(layout, tool.type) == 0) layout.hidden.push_back(tool);
        }
        layout.hasHidden = true;
    }
    // Nothing of the old layout is left: a blank panel would look broken
    if (dropped && layout.columns.empty() && layout.hidden.empty()) {
        const uint32_t version = layout.version;
        layout = reduxLayout();
        layout.version = version;
    }
    return dropped;
}

int countType(const Layout& layout, WidgetType type) {
    int n = 0;
    for (const LayoutColumn& column : layout.columns) {
        for (const WidgetInstance& w : column.widgets) n += w.type == type ? 1 : 0;
    }
    for (const WidgetInstance& w : layout.hidden) n += w.type == type ? 1 : 0;
    return n;
}

namespace {

/** @return the list a column number means, or nullptr */
std::vector<WidgetInstance>* listAt(Layout& layout, int column) {
    if (column == kHiddenColumn) return &layout.hidden;
    if (column < 0 || column >= static_cast<int>(layout.columns.size())) return nullptr;
    return &layout.columns[static_cast<size_t>(column)].widgets;
}

}  // namespace

const WidgetInstance* widgetAt(const Layout& layout, WidgetRef ref) {
    const std::vector<WidgetInstance>* widgets = listAt(const_cast<Layout&>(layout), ref.column);
    if (widgets == nullptr || ref.index < 0 || ref.index >= static_cast<int>(widgets->size())) return nullptr;
    return &(*widgets)[static_cast<size_t>(ref.index)];
}

WidgetInstance newInstance(WidgetType type, const Layout& /*layout*/) {
    WidgetInstance w;
    w.type = type;
    return w;
}

namespace {

bool hasRoomSomewhere(const Layout& layout) {
    if (layout.columns.size() < kMaxColumns) return true;
    for (const LayoutColumn& column : layout.columns) {
        if (column.widgets.size() < kMaxWidgetsPerColumn) return true;
    }
    return false;
}

}  // namespace

bool canAdd(const Layout& layout, WidgetType type) {
    if (!isOfferedInPalette(type)) return false;
    if (!isRepeatable(type) && countType(layout, type) > 0) return false;
    return hasRoomSomewhere(layout);
}

bool insertWidget(Layout& layout, const WidgetInstance& widget, int toColumn, int toIndex) {
    if (widget.type == WidgetType::None) return false;
    if (!isRepeatable(widget.type) && countType(layout, widget.type) > 0) return false;
    const int columns = static_cast<int>(layout.columns.size());
    if (toColumn != kHiddenColumn && (toColumn < 0 || toColumn > columns)) return false;
    const std::vector<WidgetInstance>* there = listAt(layout, toColumn);
    if (there != nullptr && there->size() >= kMaxWidgetsPerColumn) return false;  // full: unchanged
    if (toColumn == columns) {
        if (layout.columns.size() >= kMaxColumns) return false;
        layout.columns.emplace_back();
    }
    std::vector<WidgetInstance>& widgets = *listAt(layout, toColumn);
    const int at = std::clamp(toIndex, 0, static_cast<int>(widgets.size()));
    widgets.insert(widgets.begin() + at, widget);
    if (toColumn == kHiddenColumn) layout.hasHidden = true;
    pruneEmptyColumns(layout);
    return true;
}

bool moveWidget(Layout& layout, WidgetRef from, int toColumn, int toIndex) {
    const WidgetInstance* found = widgetAt(layout, from);
    if (found == nullptr) return false;
    const int columns = static_cast<int>(layout.columns.size());
    if (toColumn != kHiddenColumn && (toColumn < 0 || toColumn > columns)) return false;
    const WidgetInstance widget = *found;
    if (toColumn == from.column) {
        std::vector<WidgetInstance>& widgets = *listAt(layout, toColumn);
        int at = std::clamp(toIndex, 0, static_cast<int>(widgets.size()));
        if (at == from.index || at == from.index + 1) return false;  // its own slot: no change
        if (at > from.index) --at;  // the slots below shift up once it's taken out
        widgets.erase(widgets.begin() + from.index);
        widgets.insert(widgets.begin() + at, widget);
        return true;
    }
    if (toColumn == columns) {
        // A new column for a widget that's alone in its column would just move the same column: no change
        if (from.column == columns - 1 && layout.columns[static_cast<size_t>(from.column)].widgets.size() == 1) {
            return false;
        }
        if (layout.columns.size() >= kMaxColumns) return false;
    } else if (listAt(layout, toColumn)->size() >= kMaxWidgetsPerColumn) {
        return false;
    }
    Layout next = layout;
    std::vector<WidgetInstance>& source = *listAt(next, from.column);
    source.erase(source.begin() + from.index);
    if (toColumn == columns) next.columns.emplace_back();
    std::vector<WidgetInstance>& target = *listAt(next, toColumn);
    target.insert(target.begin() + std::clamp(toIndex, 0, static_cast<int>(target.size())), widget);
    if (toColumn == kHiddenColumn) next.hasHidden = true;
    pruneEmptyColumns(next);
    layout = std::move(next);
    return true;
}

bool removeWidget(Layout& layout, WidgetRef ref) {
    if (widgetAt(layout, ref) == nullptr) return false;
    std::vector<WidgetInstance>& widgets = *listAt(layout, ref.column);
    widgets.erase(widgets.begin() + ref.index);
    pruneEmptyColumns(layout);
    return true;
}

bool pruneEmptyColumns(Layout& layout) {
    const size_t before = layout.columns.size();
    layout.columns.erase(std::remove_if(layout.columns.begin(), layout.columns.end(),
                                        [](const LayoutColumn& c) { return c.widgets.empty(); }),
                         layout.columns.end());
    return layout.columns.size() != before;
}

int shortestColumn(const Layout& layout, const std::function<int(const WidgetInstance&)>& height) {
    int best = -1;
    long bestHeight = 0;
    for (size_t c = 0; c < layout.columns.size(); ++c) {
        const LayoutColumn& column = layout.columns[c];
        if (column.widgets.size() >= kMaxWidgetsPerColumn) continue;
        long total = 0;
        for (const WidgetInstance& w : column.widgets) total += height(w);
        if (best < 0 || total < bestHeight) {
            best = static_cast<int>(c);
            bestHeight = total;
        }
    }
    if (best < 0 && layout.columns.size() < kMaxColumns) best = static_cast<int>(layout.columns.size());
    return best;
}

int dropSlot(const std::vector<double>& centers, double y) {
    int slot = 0;
    for (const double c : centers) {
        if (y > c) ++slot;
    }
    return slot;
}

}  // namespace frame_perf_overlay
