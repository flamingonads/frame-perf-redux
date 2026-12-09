// The one hook the redux PC helper adds to frame-perf-hud's streaming service: called from its worker thread on
// every sample while its OpenVR background session is up, so our OpenVR reads share that session safely.
#pragma once

namespace redux {
using GetInterface = void*(__cdecl*)(const char* version, int* error);
extern void (*g_vrSample)(GetInterface getInterface, double now);
}  // namespace redux
