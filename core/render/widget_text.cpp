#include "widget_text.h"

#include <cstdio>

namespace frame_perf_overlay {

namespace {

const WidgetText kEnglish = {
    "N/A: ",
    // Titles
    "Frame",
    "CPU",
    "GPU & RAM",
    "Power",
    "Battery",
    "Temp",
    "Network",
    "General",
    // Frame
    "Measuring",
    "No SteamVR",
    "Reproj ",
    "Dropped ",
    // CPU
    " (max core ",
    ")",
    // GPU & RAM
    "load",
    "Clock ",
    "RAM ",
    // Power
    "Rails ",
    // Battery
    "Real gauge %. Steam shows a higher number",
    "Into battery",
    "From battery",
    "Charging",
    "On battery",
    "Full",
    "Plugged",
    "Idle",
    // Temp
    "°C CPU",
    "°C",
    "Fan ",
    "Thermal limit ",
    "CPU+GPU",
    "DDR",
    "Battery",
    "Display",
    "Exhaust",
    "Heatsink",
    // Network
    "Dongle",
    "Wi-Fi",
    "Not connected",
    "Link ",
    // General
    "Controllers",
    "L ",
    "R ",
    "Time",
    // The full (non-compact) rows and the process lists
    "CPU items",
    "RAM items",
    " ms  ·  max ",
    "capped from ",
    "Unmeasured",
    "Charge",
    "design",
    "To full",
    "To empty",
    "Health",
    "cycles",
    "Charger",
    "Set current",
    "USB",
    "Unplugged",
    "PD offered",
    "Arriving",
    "Sag",
    " high",
    "NPU",
    "Camera",
    "Video",
    "Wi-Fi",
    "Flash",
    "nRF",
    "Connector",
    "CPU % of one core",
    "RSS",
    "IP ",
    "Uptime",
    "App",
    "none (SteamVR home)",
    "HUD cost",
    "hide_rules.json has an error, using the last rules",
};

}  // namespace

const WidgetText& widgetText() { return kEnglish; }

std::string throttleBadgeText(double hz, int throttled) {
    char hzText[16];
    std::snprintf(hzText, sizeof(hzText), "%.0f", hz);
    return "Throttled to 1/" + std::to_string(throttled + 1) + " of " + hzText + "Hz (reproj)";
}

}  // namespace frame_perf_overlay
