// Whether Windows records from a microphone of the PC's own instead of the headset's stream. Only the default devices'
// names are read.
#ifndef FPR_DEFAULT_MIC_H
#define FPR_DEFAULT_MIC_H

#include <windows.h>
#include <mmdeviceapi.h>
#include <propidl.h>

#include <cwchar>
#include <initializer_list>

#pragma comment(lib, "ole32.lib")

namespace redux {

inline bool isStreamMic(const wchar_t* name) { return wcsstr(name, L"Steam Streaming Microphone") != nullptr; }

/** @return 1 when either default recording device is not the stream's, 0 when both are, -1 when it can't be read */
inline int pcOwnMic() {
    const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int result = -1;
    IMMDeviceEnumerator* all = nullptr;
    if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                   reinterpret_cast<void**>(&all)))) {
        const PROPERTYKEY friendly = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
        for (ERole role : {eConsole, eCommunications}) {
            IMMDevice* device = nullptr;
            IPropertyStore* props = nullptr;
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(all->GetDefaultAudioEndpoint(eCapture, role, &device)) &&
                SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) && SUCCEEDED(props->GetValue(friendly, &name)) &&
                name.vt == VT_LPWSTR) {
                if (!isStreamMic(name.pwszVal)) result = 1;
                else if (result < 0) result = 0;
            }
            PropVariantClear(&name);
            if (props != nullptr) props->Release();
            if (device != nullptr) device->Release();
        }
        all->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return result;
}

}  // namespace redux
#endif
