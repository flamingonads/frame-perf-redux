// Keeps the headset's microphone Windows' default while the headset streams ("headset_mic=1" in the settings file).
// SteamVR chooses it when it starts and puts the earlier one back when it ends, but another program can change it in
// between, and a game started after that records from the wrong microphone.
#pragma once

#include "default_mic.h"

namespace redux {

/** When to put it back. Never outside a stream, and not at once: SteamVR changes the default itself while it closes */
class MicGuard {
public:
    /** @param streaming the stream is live right now @param ownMic as pcOwnMic() @return true to put it back now */
    bool due(bool streaming, int ownMic, double now) {
        if (!streaming || ownMic != 1) {
            since_ = -1;
            return false;
        }
        if (since_ < 0) since_ = now;
        if (now - since_ < kWaitSec || now < pausedTo_) return false;
        since_ = now;
        if (now - firstAt_ > kSpanSec) firstAt_ = now, times_ = 0;
        if (++times_ >= kMostTimes) pausedTo_ = now + kPauseSec, times_ = 0;  // something insists: don't fight it
        return true;
    }

private:
    static constexpr double kWaitSec = 5, kSpanSec = 120, kPauseSec = 600;
    static constexpr int kMostTimes = 3;
    double since_ = -1, firstAt_ = -1e9, pausedTo_ = -1e9;
    int times_ = 0;
};

/** Windows' own interface behind the Sound settings. Not documented, the same since Windows 7, and what SteamVR uses */
struct __declspec(uuid("f8679f50-850a-41cf-9c72-430f290290c8")) IPolicyConfig : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE unused1() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused2() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused3() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused4() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused5() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused6() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused7() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused8() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused9() = 0;
    virtual HRESULT STDMETHODCALLTYPE unused10() = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDefaultEndpoint(PCWSTR device, ERole role) = 0;
};

/** Makes the headset's microphone the default for everything. @return false when there is none or Windows refuses */
inline bool useStreamMic() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool done = false;
    IMMDeviceEnumerator* all = nullptr;
    IMMDeviceCollection* list = nullptr;
    UINT count = 0;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&all))) &&
        SUCCEEDED(all->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &list)))
        list->GetCount(&count);
    const PROPERTYKEY friendly = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
    for (UINT k = 0; k < count && !done; ++k) {
        IMMDevice* device = nullptr;
        IPropertyStore* props = nullptr;
        PROPVARIANT name;
        PropVariantInit(&name);
        LPWSTR id = nullptr;
        if (SUCCEEDED(list->Item(k, &device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) &&
            SUCCEEDED(props->GetValue(friendly, &name)) && name.vt == VT_LPWSTR && isStreamMic(name.pwszVal) &&
            SUCCEEDED(device->GetId(&id))) {
            const CLSID client = {0x870af99c, 0x171d, 0x4f9e, {0xaf, 0x0d, 0xe6, 0x3d, 0xf4, 0x0c, 0x2b, 0xc9}};
            IPolicyConfig* config = nullptr;
            if (SUCCEEDED(CoCreateInstance(client, nullptr, CLSCTX_ALL, __uuidof(IPolicyConfig), reinterpret_cast<void**>(&config)))) {
                done = true;
                for (ERole role : {eConsole, eMultimedia, eCommunications})
                    done = SUCCEEDED(config->SetDefaultEndpoint(id, role)) && done;
                config->Release();
            }
        }
        CoTaskMemFree(id);
        PropVariantClear(&name);
        if (props != nullptr) props->Release();
        if (device != nullptr) device->Release();
    }
    if (list != nullptr) list->Release();
    if (all != nullptr) all->Release();
    if (SUCCEEDED(init)) CoUninitialize();
    return done;
}

}  // namespace redux
