// How loud the headset's microphone arrives on this PC, for the panel's mic cards. Only while the panel asks:
// it shows the card, and asks again every second. The sound itself is neither kept nor sent, only its peaks.
#pragma once

#include <windows.h>
#include <audioclient.h>
#include <audiopolicy.h>

#include "default_mic.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace redux {

/** Sound in, one peak (0 to 1000) per 50 ms out */
class PeakBins {
public:
    explicit PeakBins(unsigned rate = 48000) : perBin_(rate / 20 > 0 ? rate / 20 : 1) {}
    void add(double sample) {
        peak_ = (std::max)(peak_, std::fabs(sample));
        if (++count_ >= perBin_) close();
    }
    void silence(unsigned samples) {
        for (unsigned k = 0; k < samples; ++k) add(0);
    }
    std::vector<int> take() {
        std::vector<int> out;
        out.swap(done_);
        return out;
    }

private:
    void close() {
        done_.push_back(static_cast<int>(std::lround((std::min)(peak_, 1.0) * 1000)));
        peak_ = 0;
        count_ = 0;
    }
    unsigned perBin_, count_ = 0;
    double peak_ = 0;
    std::vector<int> done_;
};

/**
 * Takes what the device has heard since the last call, each sample as loud as its loudest channel.
 * @param heard counts the samples
 * @return false when the device is gone. Windows resets it now and then, and then this client never hears again
 */
inline bool hear(IAudioCaptureClient* capture, const WAVEFORMATEX& format, PeakBins& bins, unsigned long long& heard) {
    const unsigned channels = format.nChannels, bytes = format.wBitsPerSample / 8;  // Windows mixes in float, 32 bit
    for (;;) {
        UINT32 next = 0;
        if (FAILED(capture->GetNextPacketSize(&next))) return false;
        if (next == 0) return true;
        BYTE* data = nullptr;
        UINT32 frames = 0;
        DWORD flags = 0;
        if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr))) return false;
        for (UINT32 k = 0; k < frames; ++k) {
            double loudest = 0;
            for (unsigned c = 0; c < channels && !(flags & AUDCLNT_BUFFERFLAGS_SILENT); ++c) {
                const BYTE* at = data + (static_cast<size_t>(k) * channels + c) * bytes;
                const double v = bytes == 4 ? *reinterpret_cast<const float*>(at)
                                 : bytes == 2 ? *reinterpret_cast<const int16_t*>(at) / 32768.0 : 0;
                if (std::fabs(v) > loudest) loudest = std::fabs(v);
            }
            bins.add(loudest);
        }
        heard += frames;
        capture->ReleaseBuffer(frames);
    }
}

/** @param game 1 the game records from the headset's microphone, 0 it doesn't, -1 no game */
inline std::string micPacket(const std::vector<int>& peaks, int game) {
    std::string p = "{\"redux_mic\":1,\"game\":" + std::to_string(game) + ",\"peaks\":[";
    for (size_t k = 0; k < peaks.size(); ++k) p += (k ? "," : "") + std::to_string(peaks[k]);
    return p + "]}";
}

/** @return true if a packet is the panel asking for the levels */
inline bool asksForMic(const std::string& packet) { return packet == "{\"redux_panel\":1,\"mic\":1}"; }

class MicLevels {
public:
    using Send = std::function<void(const std::string&)>;
    MicLevels(Send send, std::function<uint32_t()> gamePid) : send_(std::move(send)), gamePid_(std::move(gamePid)) {}
    ~MicLevels() { stop(); }
    /** The panel asked. @param now the caller's clock */
    void asked(double now) {
        askedAt_ = now;
        if (running_) return;
        if (thread_.joinable()) thread_.join();
        quit_ = false;
        running_ = true;
        thread_ = std::thread([this] {
            record();
            running_ = false;
        });
    }
    /** Ends it a few seconds after the last time the panel asked */
    void tick(double now) {
        if (running_ && now - askedAt_ > kKeepSec) stop();
    }
    void stop() {
        quit_ = true;
        if (thread_.joinable()) thread_.join();
    }
    bool running() const { return running_; }

private:
    static constexpr double kKeepSec = 3;

    static IMMDevice* streamMic(IMMDeviceEnumerator* all) {
        const PROPERTYKEY friendly = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
        IMMDeviceCollection* list = nullptr;
        UINT count = 0;
        if (SUCCEEDED(all->EnumAudioEndpoints(eCapture, DEVICE_STATE_ACTIVE, &list))) list->GetCount(&count);
        IMMDevice* found = nullptr;
        for (UINT k = 0; k < count && found == nullptr; ++k) {
            IMMDevice* device = nullptr;
            IPropertyStore* props = nullptr;
            PROPVARIANT name;
            PropVariantInit(&name);
            if (SUCCEEDED(list->Item(k, &device)) && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)) &&
                SUCCEEDED(props->GetValue(friendly, &name)) && name.vt == VT_LPWSTR && isStreamMic(name.pwszVal))
                found = device;
            PropVariantClear(&name);
            if (props != nullptr) props->Release();
            if (device != nullptr && device != found) device->Release();
        }
        if (list != nullptr) list->Release();
        return found;
    }

    /** @return as micPacket's game */
    static int gameRecords(IMMDevice* mic, uint32_t pid) {
        if (pid == 0) return -1;
        IAudioSessionManager2* manager = nullptr;
        IAudioSessionEnumerator* sessions = nullptr;
        int records = 0, count = 0;
        if (SUCCEEDED(mic->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&manager))) &&
            SUCCEEDED(manager->GetSessionEnumerator(&sessions)))
            sessions->GetCount(&count);
        for (int k = 0; k < count; ++k) {
            IAudioSessionControl* one = nullptr;
            IAudioSessionControl2* more = nullptr;
            DWORD owner = 0;
            AudioSessionState state = AudioSessionStateInactive;
            if (SUCCEEDED(sessions->GetSession(k, &one)) &&
                SUCCEEDED(one->QueryInterface(__uuidof(IAudioSessionControl2), reinterpret_cast<void**>(&more))) &&
                SUCCEEDED(more->GetProcessId(&owner)) && SUCCEEDED(one->GetState(&state)) && owner == pid &&
                state == AudioSessionStateActive)
                records = 1;
            if (more != nullptr) more->Release();
            if (one != nullptr) one->Release();
        }
        if (sessions != nullptr) sessions->Release();
        if (manager != nullptr) manager->Release();
        return records;
    }

    void record() {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* all = nullptr;
        IMMDevice* mic = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;
        WAVEFORMATEX* format = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, __uuidof(IMMDeviceEnumerator),
                                       reinterpret_cast<void**>(&all))))
            mic = streamMic(all);
        if (mic != nullptr && SUCCEEDED(mic->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client))) &&
            SUCCEEDED(client->GetMixFormat(&format)) &&
            SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, format, nullptr)) &&
            SUCCEEDED(client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture))) &&
            SUCCEEDED(client->Start()))
            listen(mic, capture, *format);
        if (client != nullptr) client->Stop();
        CoTaskMemFree(format);
        if (capture != nullptr) capture->Release();
        if (client != nullptr) client->Release();
        if (mic != nullptr) mic->Release();
        if (all != nullptr) all->Release();
        if (SUCCEEDED(init)) CoUninitialize();
    }

    void listen(IMMDevice* mic, IAudioCaptureClient* capture, const WAVEFORMATEX& format) {
        using Clock = std::chrono::steady_clock;
        PeakBins bins(format.nSamplesPerSec);
        const auto began = Clock::now();
        auto looked = began - std::chrono::seconds(5);
        unsigned long long heard = 0;
        int game = -1;
        while (!quit_) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            if (!hear(capture, format, bins, heard)) return;  // opened again the next time the panel asks, in a second
            // Nothing at all from the device is silence too, so the picture keeps moving
            const double ran = std::chrono::duration<double>(Clock::now() - began).count();
            const double behind = ran * format.nSamplesPerSec - static_cast<double>(heard);
            if (behind > format.nSamplesPerSec / 2.0) {
                bins.silence(static_cast<unsigned>(behind));
                heard += static_cast<unsigned long long>(behind);
            }
            if (Clock::now() - looked > std::chrono::seconds(1)) looked = Clock::now(), game = gameRecords(mic, gamePid_());
            const std::vector<int> peaks = bins.take();
            if (!peaks.empty()) send_(micPacket(peaks, game));
        }
    }

    Send send_;
    std::function<uint32_t()> gamePid_;
    std::thread thread_;
    std::atomic<bool> quit_{false}, running_{false};
    double askedAt_ = -1e9;
};

}  // namespace redux
