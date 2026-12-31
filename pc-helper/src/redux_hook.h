// The one hook the redux PC helper adds to frame-perf-hud's streaming service: called from its worker thread on
// every sample while its OpenVR background session is up, so our OpenVR reads share that session safely.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace redux {
using GetInterface = void*(__cdecl*)(const char* version, int* error);
extern void (*g_vrSample)(GetInterface getInterface, double now);
/** Where each 32-bit column of a stream record sits, by its name in SteamVR's own CSV header (derived layouts) */
extern std::map<std::string, uint32_t> g_recordColumns;
/** The newest records of SteamVR's stream frame ring, oldest first, as read twice a second (raw bytes) */
extern void (*g_frameRecords)(const unsigned char* records, size_t count, size_t stride, double now);
}  // namespace redux
