// The connection to OpenVR and the overlays.
#include "vr_overlay.h"

#include "render/theme.h"

#include "sane_ms.h"

#include "render/widgets.h"

#include <cairo.h>

#include "openvr.h"
#include "placement.h"

#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>

namespace {

constexpr const char* kOverlayKey = "sasaken.frame-perf-overlay";
constexpr const char* kOverlayName = "FPR";
constexpr const char* kFloorRingKey = "sasaken.frame-perf-overlay.floorring";
constexpr const char* kFloorRingName = "Floor center ring";
constexpr float kFloorRingDiameterM = 0.40f;
constexpr float kFloorRingAlpha = 0.1f;
constexpr int kFloorRingPx = 512;
constexpr float kFloorRingThicknessPx = 28.0f;  // about 2.8 cm at 40 cm across
constexpr const char* kDashboardKey = "sasaken.frame-perf-overlay.settings";
constexpr const char* kDashboardName = "FPR";
// The size of one px of the settings panel (m). The same as 1200px over 2.8m (and nearly the same as 1024px over 2.4m before).
// The width (m) follows from the image's width (px)
constexpr float kDashboardMetersPerPx = 2.0f / 1200.0f;  // 1600 px: 2.7 m wide (was 3.7 m, too wide to take in)
constexpr uint32_t kMaxTimings = 256;
// The wait between destroying the overlays and VR_Shutdown at exit (about 36 frames at 90Hz)
constexpr int kShutdownWaitMs = 400;
// --verbose: how many seconds after passing the transform the facing is checked
constexpr uint32_t kDetachedDevice = 0xfffffffeu;  ///< attachedDevice_ while pinned in the room
constexpr double kFacingCheckDelaySec = 0.5;
// Seconds until a refused opacity, visibility or transform of the performance panel is tried again
constexpr double kPlacementRetrySec = 0.1;
// How often the index of the controller it is on (looked up by role) is asked again (s)
constexpr double kWristRoleCheckSec = 1.0;

/**
 * Returns the time now in seconds, from a monotonic clock.
 * @return seconds
 */
double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

/**
 * Returns an overlay error's name.
 * @param error the error
 * @return the name (such as VROverlayError_None)
 */
const char* overlayErrorName(vr::EVROverlayError error) {
    return vr::VROverlay()->GetOverlayErrorNameFromEnum(error);
}

/**
 * Writes an overlay error to standard error, unless it is a success.
 * @param what what was being done
 * @param error the error
 * @return true on success
 */
bool checkOverlay(const char* what, vr::EVROverlayError error) {
    if (error == vr::VROverlayError_None) return true;
    std::fprintf(stderr, "[VR] %s failed: %s\n", what, overlayErrorName(error));
    return false;
}

/**
 * Looks up a process name from its PID (/proc/<pid>/comm), for diagnostics.
 * @param pid the process ID
 * @return the name, "?" if unknown
 */
std::string processName(uint32_t pid) {
    if (pid == 0) return "-";
    const std::string path = "/proc/" + std::to_string(pid) + "/comm";
    const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "?";
    char name[64] = {};
    const ssize_t n = ::read(fd, name, sizeof(name) - 1);
    ::close(fd);
    std::string text(name, n > 0 ? static_cast<size_t>(n) : 0);
    while (!text.empty() && text.back() == '\n') text.pop_back();
    return text;
}

/**
 * Logs the result of one shutdown step, good or bad (to check order and results later).
 * @param what what was done
 * @param error what it returned
 */
void logShutdownStep(const char* what, vr::EVROverlayError error) {
    std::fprintf(stderr, "[VR] shutdown %s -> %s\n", what, overlayErrorName(error));
}

}  // namespace

VrOverlay::VrOverlay() : timingBuffer_(sizeof(vr::Compositor_FrameTiming) * kMaxTimings) {}

VrOverlay::~VrOverlay() {
    shutdown();
}

int VrOverlay::findVrserverPid() {
    DIR* proc = ::opendir("/proc");
    if (proc == nullptr) return -1;
    int found = -1;
    while (const dirent* entry = ::readdir(proc)) {
        const char* name = entry->d_name;
        if (name[0] < '0' || name[0] > '9') continue;
        const std::string commPath = std::string("/proc/") + name + "/comm";
        const int fd = ::open(commPath.c_str(), O_RDONLY | O_CLOEXEC);
        if (fd < 0) continue;
        char comm[64] = {};
        const ssize_t n = ::read(fd, comm, sizeof(comm) - 1);
        ::close(fd);
        if (n > 0 && std::strncmp(comm, "vrserver\n", 9) == 0) {
            found = std::atoi(name);
            break;
        }
    }
    ::closedir(proc);
    return found;
}

VrOverlay::ConnectResult VrOverlay::connect(int panelWidth, int panelHeight, int settingsWidth, int settingsHeight,
                                            std::string& message) {
    if (connected_) return ConnectResult::Ok;

    // 1) Only checks whether SteamVR is running, as a background app (which never starts it)
    vr::EVRInitError error = vr::VRInitError_None;
    vr::VR_Init(&error, vr::VRApplication_Background);
    if (error != vr::VRInitError_None) {
        message = vr::VR_GetVRInitErrorAsEnglishDescription(error);
        return error == vr::VRInitError_Init_NoServerForBackgroundApp ? ConnectResult::NotRunning
                                                                        : ConnectResult::Error;
    }
    vr::VR_Shutdown();

    // 2) Connects again as an overlay app
    vr::VR_Init(&error, vr::VRApplication_Overlay);
    if (error != vr::VRInitError_None) {
        message = vr::VR_GetVRInitErrorAsEnglishDescription(error);
        return ConnectResult::Error;
    }
    connected_ = true;

    vr::VROverlayHandle_t handle = vr::k_ulOverlayHandleInvalid;
    const vr::EVROverlayError overlayError = vr::VROverlay()->CreateOverlay(kOverlayKey, kOverlayName, &handle);
    if (overlayError != vr::VROverlayError_None) {
        message = std::string("CreateOverlay: ") + overlayErrorName(overlayError);
        shutdown();
        return ConnectResult::Error;
    }
    panelHandle_ = handle;
    // Placement and presentation start over with every connection (the new overlay was given nothing yet)
    attachedDevice_ = vr::k_unTrackedDeviceIndexInvalid;
    transformDirty_ = true;
    panelInteractive_ = false;  // a new overlay's input method is None
    appliedDetached_ = DetachedPose {};
    wristFade_ = WristFadeState {};
    presentation_ = PanelPresentationState {};
    nextPlacementAt_ = std::numeric_limits<double>::infinity();
    wristDevice_ = vr::k_unTrackedDeviceIndexInvalid;
    wristDeviceCheckedAt_ = -1.0;
    panelTextureHeight_ = panelHeight;
    panelTexture_ = std::make_unique<OverlayTexture>();
    retiredPanelTextures_.freeAll();
    panelTextureWidth_ = panelWidth;
    // cairo's premultiplied ARGB32 goes up as it is (B8G8R8A8 + IsPremultiplied), which saves the per-redraw RGBA
    // conversion. FRAME_PERF_RGBA_UPLOAD=1 brings back the non-premultiplied RGBA path
    const char* rgbaEnv = std::getenv("FRAME_PERF_RGBA_UPLOAD");
    panelBgra_ = rgbaEnv == nullptr || rgbaEnv[0] == '\0' || rgbaEnv[0] == '0';
    checkOverlay("SetOverlayFlag(IsPremultiplied)",
                 vr::VROverlay()->SetOverlayFlag(panelHandle_, vr::VROverlayFlags_IsPremultiplied, panelBgra_));

    // 3) Vulkan and the performance panel's texture
    std::string vkMessage;
    if (!vulkan_.init(vkMessage) || !panelTexture_->create(vulkan_, panelWidth, panelHeight, vkMessage, panelBgra_)) {
        message = "Vulkan setup failed: " + vkMessage;
        shutdown();
        return ConnectResult::Error;
    }

    // 4) The settings panel in the dashboard (the performance panel runs even if this fails)
    createDashboard(settingsWidth, settingsHeight);
    createFloorRing();

    vrserverPid_ = findVrserverPid();
    lastFrameIndex_ = 0;
    haveFrameIndex_ = false;
    hzCheckedAt_ = -1.0;
    lastPanelError_.clear();
    lastSettingsError_.clear();
    return ConnectResult::Ok;
}

bool VrOverlay::connectReadOnly(std::string& message) {
    if (connected_) return true;
    vr::EVRInitError error = vr::VRInitError_None;
    vr::VR_Init(&error, vr::VRApplication_Background);
    if (error != vr::VRInitError_None) {
        message = vr::VR_GetVRInitErrorAsEnglishDescription(error);
        return false;
    }
    if (vr::VRCompositor() == nullptr || vr::VRSystem() == nullptr) {
        message = "VRCompositor / VRSystem are not available to a background app";
        vr::VR_Shutdown();
        return false;
    }
    connected_ = true;
    readOnly_ = true;
    hzCheckedAt_ = -1.0;
    return true;
}

void VrOverlay::createFloorRing() {
    vr::IVROverlay* overlay = vr::VROverlay();
    vr::VROverlayHandle_t handle = vr::k_ulOverlayHandleInvalid;
    if (!checkOverlay("CreateOverlay(ring)", overlay->CreateOverlay(kFloorRingKey, kFloorRingName, &handle))) return;

    // white ring, soft one-pixel edges, plain (non-premultiplied) RGBA; the transparency comes from the overlay alpha
    const int n = kFloorRingPx;
    std::vector<uint8_t> px(static_cast<size_t>(n) * n * 4, 0);
    const float c = (n - 1) / 2.0f;
    const float outer = n / 2.0f - 1.0f;
    const float inner = outer - kFloorRingThicknessPx;
    for (int y = 0; y < n; ++y) {
        for (int x = 0; x < n; ++x) {
            const float d = std::sqrt((x - c) * (x - c) + (y - c) * (y - c));
            const float a = std::clamp(std::min(outer - d, d - inner) + 0.5f, 0.0f, 1.0f);
            uint8_t* p = &px[(static_cast<size_t>(y) * n + x) * 4];
            p[0] = p[1] = p[2] = 255;
            p[3] = static_cast<uint8_t>(a * 255.0f + 0.5f);
        }
    }
    bool ok = checkOverlay("SetOverlayRaw(ring)", overlay->SetOverlayRaw(handle, px.data(), n, n, 4));
    ok = checkOverlay("SetOverlayWidthInMeters(ring)", overlay->SetOverlayWidthInMeters(handle, kFloorRingDiameterM)) && ok;
    ok = checkOverlay("SetOverlayAlpha(ring)", overlay->SetOverlayAlpha(handle, kFloorRingAlpha)) && ok;

    // Flat on the floor: turn the overlay's face (+Z) to point up (+Y), 5 mm above the origin to stay clear of the floor
    vr::HmdMatrix34_t m = {{{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.005f}, {0.0f, -1.0f, 0.0f, 0.0f}}};
    ok = checkOverlay("SetOverlayTransformAbsolute(ring)",
                      overlay->SetOverlayTransformAbsolute(handle, vr::TrackingUniverseStanding, &m)) && ok;
    ok = checkOverlay("ShowOverlay(ring)", overlay->ShowOverlay(handle)) && ok;
    floorRingHandle_ = handle;
    std::fprintf(stderr, "[VR] floor ring %s\n", ok ? "shown" : "had errors (see above)");
}

void VrOverlay::updateTouchDot(int hand, int state, uint32_t device, const vr::HmdMatrix34_t& devicePose,
                               const vr::HmdMatrix34_t& head) {
    vr::IVROverlay* overlay = vr::VROverlay();
    uint64_t& handle = dotHandle_[hand];
    if (state == 0) {
        if (handle != 0 && dotState_[hand] != 0) overlay->HideOverlay(handle);
        dotState_[hand] = 0;
        return;
    }
    if (handle == 0) {
        vr::VROverlayHandle_t made = vr::k_ulOverlayHandleInvalid;
        const char* key = hand == 0 ? "fpr.touch.dot.left" : "fpr.touch.dot.right";
        if (!checkOverlay("CreateOverlay(dot)", overlay->CreateOverlay(key, "FPR touch dot", &made))) return;
        handle = made;
        overlay->SetOverlayWidthInMeters(handle, static_cast<float>(2 * kTouchBallM));
        overlay->SetOverlayAlpha(handle, 0.7f);
        // One picture per eye, so the ball has a front that stands out from its edge
        checkOverlay("SetOverlayFlag(dot)", overlay->SetOverlayFlag(handle, vr::VROverlayFlags_SideBySide_Parallel, true));
        overlay->SetOverlaySortOrder(handle, 2);  // drawn over the card
    }
    if (dotState_[hand] != state || dotColors_[hand] != ballRgb_) {
        dotColors_[hand] = ballRgb_;
        // A lit ball, drawn once for each eye. Each half is square: half-width halves showed as an egg.
        // kBulge: how far the front shifts between the eyes, for a viewer about 40 cm away
        constexpr int n = 128;  // one eye's picture is n x n
        constexpr float kBulge = 0.08f;
        std::vector<uint8_t> px(static_cast<size_t>(2 * n) * n * 4, 0);
        for (int eye = 0; eye < 2; ++eye) {
            paintTouchBall(&px[static_cast<size_t>(eye) * n * 4], 2 * n * 4, n, eye == 0 ? -kBulge : kBulge, ballRgb_);
        }
        if (!checkOverlay("SetOverlayRaw(dot)", overlay->SetOverlayRaw(handle, px.data(), 2 * n, n, 4))) return;
    }
    // Fixed ahead of the controller, so SteamVR moves it with no lag; only its facing is updated here
    DetachedPose at;
    at.valid = true;
    const TouchTip ball = touchTip(hand, ballMm_);
    for (int r = 0; r < 3; ++r) {
        at.m[r][3] = devicePose.m[r][3] + devicePose.m[r][0] * ball.x + devicePose.m[r][1] * ball.y +
                     devicePose.m[r][2] * ball.z;
    }
    const vr::HmdMatrix34_t faced = toHmdMatrix(faceTowards(at, head.m[0][3], head.m[1][3], head.m[2][3]));
    vr::HmdMatrix34_t local = composeTransform(invertRigid(devicePose), faced);
    local.m[0][3] = static_cast<float>(ball.x);
    local.m[1][3] = static_cast<float>(ball.y);
    local.m[2][3] = static_cast<float>(ball.z);
    overlay->SetOverlayTransformTrackedDeviceRelative(handle, device, &local);
    if (dotState_[hand] == 0) overlay->ShowOverlay(handle);
    dotState_[hand] = state;
}

void VrOverlay::addPcFrames(const std::vector<PcFrame>& frames, bool helperSends, double now) {
    touchCard_.setPcFrames(helperSends);
    Benchmark& bench = touchCard_.bench();
    if (!touchCard_.benchOnPc() || bench.state() != Benchmark::State::Running) return;
    // The run lasts on the boot clock. A packet holds the half second before it, so early ones are left out
    timespec boot {};
    clock_gettime(CLOCK_BOOTTIME, &boot);
    const double ran = bench.seconds(boot.tv_sec + boot.tv_nsec / 1e9);
    for (const PcFrame& f : frames) {
        if (ran - (now - f.at) >= 0.5) bench.add({f.intervalMs, f.cpuMs, f.gpuMs, f.reprojected});
    }
}

void VrOverlay::feedBenchmark() {
    Benchmark& bench = touchCard_.bench();
    if (bench.state() != Benchmark::State::Running || touchCard_.benchOnPc()) {
        benchFrame_ = 0;
        return;
    }
    auto* timings = reinterpret_cast<vr::Compositor_FrameTiming*>(timingBuffer_.data());
    std::memset(timings, 0, timingBuffer_.size());
    timings[0].m_nSize = sizeof(vr::Compositor_FrameTiming);
    const uint32_t count = vr::VRCompositor()->GetFrameTimings(timings, kMaxTimings);
    if (count < 2) return;
    if (benchFrame_ == 0) {  // the run starts with the next frame, not with what is already in the history
        benchFrame_ = timings[count - 2].m_nFrameIndex;
        return;
    }
    for (uint32_t i = 0; i + 1 < count; ++i) {  // the newest one isn't finished yet
        const vr::Compositor_FrameTiming& t = timings[i];
        if (t.m_nFrameIndex <= benchFrame_) continue;
        benchFrame_ = t.m_nFrameIndex;
        if (t.m_nNumFramePresents == 0 || i == 0) continue;  // never shown, as in measureWindow
        // Time since the last frame that was shown, on the compositor's own clock. m_flClientFrameIntervalMs
        // read far too short on the headset (132 fps at 90 Hz)
        uint32_t prev = i - 1;
        while (prev > 0 && timings[prev].m_nNumFramePresents == 0) --prev;
        const double intervalMs = 1000.0 * (t.m_flSystemTimeInSeconds - timings[prev].m_flSystemTimeInSeconds);
        const double appCpu = std::max(0.0, static_cast<double>(t.m_flNewFrameReadyMs - t.m_flNewPosesReadyMs));
        bench.add({intervalMs, appCpu + t.m_flCompositorRenderCpuMs, t.m_flTotalRenderGpuMs,
                   t.m_nNumFramePresents > 1});
    }
}

bool VrOverlay::uploadSurface(OverlayTexture& texture, uint64_t handle, cairo_surface_t* surface, int w, int h) {
    std::string message;
    std::vector<uint8_t> rgba;
    const uint8_t* pixels = cairo_image_surface_get_data(surface);
    if (!panelBgra_) {
        rgba.resize(static_cast<size_t>(w) * h * 4);
        const size_t stride = static_cast<size_t>(cairo_image_surface_get_stride(surface));
        for (size_t y = 0; y < static_cast<size_t>(h); ++y) {
            for (size_t x = 0; x < static_cast<size_t>(w); ++x) {
                const uint8_t* s = pixels + y * stride + x * 4;
                uint8_t* d = &rgba[(y * w + x) * 4];
                d[0] = s[2], d[1] = s[1], d[2] = s[0], d[3] = s[3];
            }
        }
        pixels = rgba.data();
    }
    const bool ok = texture.update(handle, pixels, message);
    if (!ok) std::fprintf(stderr, "[touch] %s\n", message.c_str());
    return ok;
}

void VrOverlay::updatePops(const Config& config, bool show, double panelH, const vr::HmdMatrix34_t& panel, double now) {
    vr::IVROverlay* overlay = vr::VROverlay();
    using Pop = TouchCard::Pop;
    const std::vector<Pop> pops = show ? touchCard_.pops() : std::vector<Pop>{};
    const auto wanted = [&](std::initializer_list<Pop> any) {
        return std::any_of(any.begin(), any.end(), [&](Pop p) { return std::find(pops.begin(), pops.end(), p) != pops.end(); });
    };
    for (int p = 0; p < TouchCard::kPops; ++p) {
        PopView& view = popViews_[p];
        if (!view.shown || wanted({static_cast<Pop>(p)})) continue;
        overlay->HideOverlay(view.handle);
        view.shown = false;
    }
    constexpr double kPopListSec = 2;  // as the PC's lists. Every second the figures jumped about
    // Processes are only read while the lists show. CPU use is a difference of two readings, so the second comes soon
    const bool lists = wanted({TouchCard::PopList, TouchCard::PopMemory});
    if (lists && !popListShown_) {
        popScanner_.reset();
        popNextScan_ = 0;
    }
    popListShown_ = lists;
    if (lists && now >= popNextScan_) {
        ProcessListOptions options;
        options.cpuMax = options.ramMax = kTouchPopRows;
        options.sumSameName = true;
        const ProcessLists& found = popScanner_.scan(now, options);
        std::vector<PopRow> cpu, ram;
        for (const ProcessRow& r : found.byCpu) cpu.push_back({r.name, r.cpuCorePct});
        for (const ProcessRow& r : found.byRam) ram.push_back({r.name, r.rssMiB});
        if (!found.cpuValid) {  // names for now, figures with the next reading
            for (const ProcessRow& r : found.byRam) cpu.push_back({r.name, 0});
        }
        touchCard_.setProcesses(std::move(cpu), std::move(ram), found.cpuValid);
        popNextScan_ = now + (found.cpuValid ? kPopListSec : 0.3);
    }
    if (wanted({TouchCard::PopPower, TouchCard::PopNet, TouchCard::PopSignal})) {
        BelowData data;
        data.used = &popData_.used();
        data.in = &popData_.in();
        data.down = &popData_.down();
        data.up = &popData_.up();
        for (int k = 0; k < 2; ++k) data.signal[k] = &popData_.signal(k);
        data.power = popData_.power();
        data.usage = popData_.usage();
        data.now = now;
        data.version = popData_.version();
        touchCard_.setBelow(data);
    }
    // Above the panel, in its plane (under it the controller hand would cover them), the oldest at the foot. A column
    // that gets too tall goes on right of the panel, then left of it, clear of the tools beside the panel
    constexpr double kGapPx = 3, kColumnPx = 900;
    const double pxM = config.widthM / kTouchPanelPx, panelPx = panelH / pxM;
    int column = 0;
    double foot = panelPx / 2 + kGapPx, start = foot;
    for (const Pop p : pops) {
        PopView& view = popViews_[p];
        const int fullH = TouchCard::popMaxHeight(p);
        if (view.handle == 0) {
            vr::VROverlayHandle_t handle = vr::k_ulOverlayHandleInvalid;
            const std::string key = "fpr.touch.pop" + std::to_string(static_cast<int>(p));
            if (!checkOverlay("CreateOverlay(pop)", overlay->CreateOverlay(key.c_str(), "FPR pop-out", &handle))) continue;
            view.handle = handle;
            overlay->SetOverlaySortOrder(handle, 1);
            checkOverlay("SetOverlayFlag(pop)", overlay->SetOverlayFlag(handle, vr::VROverlayFlags_IsPremultiplied, panelBgra_));
            view.texture = std::make_unique<OverlayTexture>();
            std::string message;
            if (!view.texture->create(vulkan_, kTouchPopW, fullH, message, panelBgra_)) {
                std::fprintf(stderr, "[touch] no pop-out texture: %s\n", message.c_str());
                view.texture.reset();
            }
            view.surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, kTouchPopW, fullH);
        }
        if (!view.texture) continue;
        const bool redrawn = touchCard_.drawPop(p, view.surface);
        if (redrawn || !view.shown) uploadSurface(*view.texture, view.handle, view.surface, kTouchPopW, fullH);
        const double h = touchCard_.popHeight(p);
        if (foot > start && foot + h > start + kColumnPx) {
            ++column;
            foot = start = std::max(panelPx / 2, touchCard_.height() - panelPx / 2) + kGapPx;
        }
        const double side = (column + 1) / 2 * (column % 2 ? 1 : -1);  // 0, then right, left, further right...
        vr::HmdMatrix34_t offset {};
        offset.m[0][0] = offset.m[1][1] = offset.m[2][2] = 1.0f;
        offset.m[0][3] = static_cast<float>(side * (kTouchPopW + kGapPx) * pxM);
        offset.m[1][3] = static_cast<float>((foot + fullH / 2.0) * pxM);  // the picture's cards stand at its foot
        foot += h + kGapPx;
        const vr::HmdMatrix34_t local = composeTransform(panel, offset);
        overlay->SetOverlayWidthInMeters(view.handle, static_cast<float>(config.widthM));
        overlay->SetOverlayAlpha(view.handle, static_cast<float>(shownAlpha_));
        if (config.attachment == Attachment::Detached) {
            overlay->SetOverlayTransformAbsolute(view.handle, vr::TrackingUniverseStanding, &local);
        } else {
            overlay->SetOverlayTransformTrackedDeviceRelative(view.handle, attachedDevice_, &local);
        }
        if (!view.shown) view.shown = checkOverlay("ShowOverlay(pop)", overlay->ShowOverlay(view.handle));
    }
}

double VrOverlay::updateTouch(const Config& config, bool worn, double now) {
    const double never = std::numeric_limits<double>::infinity();
    if (!connected_ || panelHandle_ == 0 || panelTextureWidth_ <= 0) return never;
    vr::IVROverlay* overlay = vr::VROverlay();
    if (touchHandle_ == 0) {
        vr::VROverlayHandle_t handle = vr::k_ulOverlayHandleInvalid;
        if (!checkOverlay("CreateOverlay(touch)", overlay->CreateOverlay("fpr.touch.tools", "FPR tools", &handle))) return never;
        touchHandle_ = handle;
        touchShown_ = false;
        overlay->SetOverlaySortOrder(handle, 1);
        checkOverlay("SetOverlayFlag(touch)", overlay->SetOverlayFlag(handle, vr::VROverlayFlags_IsPremultiplied, panelBgra_));
    }
    retiredTouchTextures_.freeDue(now);
    // The picture grows with the panel's columns and with what the tray holds: a new texture when it does
    if (touchSurface_ == nullptr || cairo_image_surface_get_width(touchSurface_) != touchCard_.width() ||
        cairo_image_surface_get_height(touchSurface_) != touchCard_.height()) {
        if (touchShown_) overlay->HideOverlay(touchHandle_);
        touchShown_ = false;
        if (touchSurface_ != nullptr) cairo_surface_destroy(touchSurface_);
        touchSurface_ = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, touchCard_.width(), touchCard_.height());
        if (touchSent_) retiredTouchTextures_.add(std::move(touchTexture_));  // SteamVR may still be drawing from it
        touchSent_ = false;
        touchTexture_ = std::make_unique<OverlayTexture>();
        std::string message;
        if (!touchTexture_->create(vulkan_, touchCard_.width(), touchCard_.height(), message, panelBgra_)) {
            std::fprintf(stderr, "[touch] no texture: %s\n", message.c_str());
            touchTexture_.reset();
        }
        touchCard_.redraw();
    }
    if (!touchTexture_) return never;
    touchCard_.loadFonts(config.fontPath, config.boldFontPath);
    touchCard_.setSource(pcStreaming_, displayHz(now), pcNoHelper_, pcGame_);
    touchCard_.setStayOpen(config.popoutsStay);
    // The tools run on the boot clock, which keeps counting while the headset sleeps: a running time is always
    // worked out from when it was started
    timespec boot {};
    clock_gettime(CLOCK_BOOTTIME, &boot);
    const double since = boot.tv_sec + boot.tv_nsec / 1e9;
    feedBenchmark();
    if (touchCard_.tick(since)) {
        buzzUntil_ = now + 1.5;
        timerEnded_ = true;
        std::fprintf(stderr, "[touch] timer ended\n");
    }
    // One pulse is only a few thousandths of a second, too short to feel: a buzz is many of them in a row
    const bool buzzing = now < buzzUntil_ && static_cast<int>((buzzUntil_ - now) / 0.25) % 2 == 1;
    if (buzzing) {
        for (int hand = 0; hand < 2; ++hand) {
            const vr::TrackedDeviceIndex_t device = vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(
                hand == 0 ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand);
            if (device < vr::k_unMaxTrackedDeviceCount) vr::VRSystem()->TriggerHapticPulse(device, 0, 3999);
        }
    }
    const double buzzAgain = now < buzzUntil_ ? now + 0.005 : never;
    const bool room = config.attachment == Attachment::Detached;
    const bool shown = presentation_.shown() && attachedDevice_ != vr::k_unTrackedDeviceIndexInvalid;
    if (!shown) {
        if (touchShown_) overlay->HideOverlay(touchHandle_);
        for (int hand = 0; hand < 2; ++hand) updateTouchDot(hand, 0, 0, {}, {});
        touchShown_ = false;
        if (!config.toolsStay) touchCard_.close();  // or the tools are still open when the panel comes back
        mic_.want(false);
        micLevels_.want(false);
        updatePops(config, false, 0, {}, now);
        return std::min(buzzAgain, now + (touchCard_.anythingRunning() ? 0.2 : 0.5));
    }
    if (!worn) {
        // Nobody wears the headset, and a panel on the head or in the room still counts as shown. The tools stay as
        // they are for when it is back on, but the microphone and the processes are not read and nothing is drawn
        for (int hand = 0; hand < 2; ++hand) updateTouchDot(hand, 0, 0, {}, {});
        mic_.want(false);
        micLevels_.want(false);
        popListShown_ = false;  // the lists start over, or their first figures would cover the whole break
        return std::min(buzzAgain, now + (touchCard_.anythingRunning() ? 0.2 : 0.5));
    }
    // Around the panel's foot, in the panel's own plane: bottom edges level, the panel's place left clear
    const double widthM = config.widthM;
    const double panelH = widthM * panelColumns_ * panelTextureHeight_ / panelTextureWidth_;
    const int pictureW = touchCard_.width(), pictureH = touchCard_.height();
    const double cardsM = widthM * pictureW / kTouchPanelPx;  // the picture is wider than the panel
    const double cardH = widthM * pictureH / kTouchPanelPx;
    vr::HmdMatrix34_t offset {};
    offset.m[0][0] = offset.m[1][1] = offset.m[2][2] = 1.0f;
    offset.m[1][3] = static_cast<float>(cardH / 2 - panelH / 2);
    const vr::HmdMatrix34_t local = composeTransform(room ? toHmdMatrix(config.detachedPose) : panelTransform_, offset);
    overlay->SetOverlayWidthInMeters(touchHandle_, static_cast<float>(cardsM));
    overlay->SetOverlayAlpha(touchHandle_, static_cast<float>(shownAlpha_));
    if (room) {
        overlay->SetOverlayTransformAbsolute(touchHandle_, vr::TrackingUniverseStanding, &local);
    } else {
        overlay->SetOverlayTransformTrackedDeviceRelative(touchHandle_, attachedDevice_, &local);
    }

    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount] {};
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0.0f, poses, vr::k_unMaxTrackedDeviceCount);
    bool placed = true;
    vr::HmdMatrix34_t world = local;
    if (!room) {
        placed = attachedDevice_ < vr::k_unMaxTrackedDeviceCount && poses[attachedDevice_].bPoseIsValid;
        if (placed) world = composeTransform(poses[attachedDevice_].mDeviceToAbsoluteTracking, local);
    }
    const vr::HmdMatrix34_t toCard = invertRigid(world);
    for (int hand = 0; hand < 2; ++hand) {
        const vr::TrackedDeviceIndex_t device = vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(
            hand == 0 ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand);
        double u = 0, v = 0, z = 0;
        // The hand wearing the panel can't tap it
        const bool tracked = placed && device < vr::k_unMaxTrackedDeviceCount && device != attachedDevice_ &&
                             poses[device].bPoseIsValid;
        if (tracked) {
            const vr::HmdMatrix34_t& m = poses[device].mDeviceToAbsoluteTracking;
            double tip[3], p[3];
            const TouchTip ball = touchTip(hand, ballMm_);
            for (int r = 0; r < 3; ++r) tip[r] = m.m[r][3] + m.m[r][0] * ball.x + m.m[r][1] * ball.y + m.m[r][2] * ball.z;
            for (int r = 0; r < 3; ++r) p[r] = toCard.m[r][0] * tip[0] + toCard.m[r][1] * tip[1] + toCard.m[r][2] * tip[2] + toCard.m[r][3];
            u = (p[0] / cardsM + 0.5) * pictureW;
            v = (0.5 - p[1] / cardH) * pictureH;
            z = p[2];
        }
        if (touchCard_.update(hand, tracked, u, v, z, widthM, since, pictureH - panelH / widthM * kTouchPanelPx)) {
            vr::VRSystem()->TriggerHapticPulse(device, 0, 3000);
            std::fprintf(stderr, "[touch] tap, hand %d, side %d\n", hand, static_cast<int>(touchCard_.open()));
        }
        const int dot = tracked && touchCard_.near(hand) ? 1 : 0;
        updateTouchDot(hand, dot, device, tracked ? poses[device].mDeviceToAbsoluteTracking : vr::HmdMatrix34_t {},
                       poses[vr::k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking);
    }
    // The microphone is only read while a mic card is on screen, or while the Game mic card waits for a game
    mic_.want(touchCard_.micShown() || (gameMicPlaced_ && !pcStreaming_));
    for (MicCommand c; touchCard_.takeMicCommand(c);) {
        mic_.send(c);
        std::fprintf(stderr, "[touch] %s %s %d\n", c.out ? "out" : c.feed ? "mic pc" : c.game ? "mic game" : "mic all",
                     c.next ? "next" : c.mute ? "mute" : "volume", c.value);
    }
    touchCard_.setMic(mic_.state(), since);
    // Listened to only while a card that shows it is on screen
    const bool levels = touchCard_.micLevelsShown();
    micLevels_.want(levels);
    if (levels) {
        const PcMic pc = pcStreaming_ && pcMic_ && touchCard_.pcMicLevelsShown() ? pcMic_(now) : PcMic();
        touchCard_.addMicLevels(micLevels_.take(), pc.peaks, since);
    }
    if (touchCard_.draw(touchSurface_, since)) {
        touchCard_.takePanelPart(touchSurface_, panelTools_);
        sendPanel();
        if (touchCard_.besideChanged() &&
            uploadSurface(*touchTexture_, touchHandle_, touchSurface_, pictureW, pictureH)) {
            touchSent_ = true;
            retiredTouchTextures_.replaced(now);
        }
    }
    updatePops(config, true, panelH, room ? toHmdMatrix(config.detachedPose) : panelTransform_, now);
    if (!touchShown_) touchShown_ = checkOverlay("ShowOverlay(touch)", overlay->ShowOverlay(touchHandle_));
    return std::min(buzzAgain, now + (touchCard_.near() ? 1.0 / 72.0 : 1.0 / 30.0));
}

void VrOverlay::createDashboard(int width, int height) {
    vr::IVROverlay* overlay = vr::VROverlay();
    vr::VROverlayHandle_t main = vr::k_ulOverlayHandleInvalid;
    vr::VROverlayHandle_t thumbnail = vr::k_ulOverlayHandleInvalid;
    const vr::EVROverlayError error = overlay->CreateDashboardOverlay(kDashboardKey, kDashboardName, &main, &thumbnail);
    std::fprintf(stderr, "[VR] CreateDashboardOverlay -> %s\n", overlayErrorName(error));
    if (error != vr::VROverlayError_None) return;
    dashboardHandle_ = main;
    thumbnailHandle_ = thumbnail;
    settingsHeight_ = height;

    checkOverlay("SetOverlayWidthInMeters(settings)", overlay->SetOverlayWidthInMeters(main, kDashboardMetersPerPx * static_cast<float>(width)));
    checkOverlay("SetOverlayInputMethod(settings)", overlay->SetOverlayInputMethod(main, vr::VROverlayInputMethod_Mouse));
    // Makes mouse coordinates the image's px
    const vr::HmdVector2_t scale = {{static_cast<float>(width), static_cast<float>(height)}};
    checkOverlay("SetOverlayMouseScale(settings)", overlay->SetOverlayMouseScale(main, &scale));
    // Shows Close when the icon below the dashboard is hovered. SteamVR's dashboard gives overlays
    // with this flag a close button, and sends VREvent_OverlayClosed when it is pressed.
    const vr::EVROverlayError closeError =
        overlay->SetOverlayFlag(main, vr::VROverlayFlags_EnableControlBarClose, true);
    // Reads the flag back from vrserver to check it (logged)
    bool closeEnabled = false;
    const vr::EVROverlayError readError =
        overlay->GetOverlayFlag(main, vr::VROverlayFlags_EnableControlBarClose, &closeEnabled);
    std::fprintf(stderr, "[VR] SetOverlayFlag(EnableControlBarClose) -> %s (read back: %s, %s)\n",
                 overlayErrorName(closeError), overlayErrorName(readError), closeEnabled ? "true" : "false");
    // Thumbstick / trackpad scrolling over the tab (VREvent_ScrollSmooth; needs the Mouse input method)
    checkOverlay("SetOverlayFlag(SendVRSmoothScrollEvents)",
                 overlay->SetOverlayFlag(main, vr::VROverlayFlags_SendVRSmoothScrollEvents, true));

    std::string message;
    if (!settingsTexture_.create(vulkan_, width, height, message)) {
        std::fprintf(stderr, "[Vulkan] couldn't create the settings texture: %s\n", message.c_str());
    }
}

void VrOverlay::shutdown() {
    if (!connected_) return;
    if (readOnly_) {
        // No overlay and no Vulkan were made, so just close
        vr::VR_Shutdown();
        connected_ = false;
        readOnly_ = false;
        return;
    }
    vr::IVROverlay* overlay = vr::VROverlay();
    std::fprintf(stderr, "[VR] shutting down\n");

    // 1) Hides the performance panel
    if (panelHandle_ != 0) logShutdownStep("HideOverlay(panel)", overlay->HideOverlay(panelHandle_));
    for (int hand = 0; hand < 2; ++hand) {
        if (dotHandle_[hand] != 0) overlay->DestroyOverlay(dotHandle_[hand]);
        dotHandle_[hand] = 0;
        dotState_[hand] = 0;
    }
    for (PopView& view : popViews_) {
        if (view.handle != 0) {
            overlay->HideOverlay(view.handle);
            overlay->ClearOverlayTexture(view.handle);
            overlay->DestroyOverlay(view.handle);
        }
        if (view.surface != nullptr) cairo_surface_destroy(view.surface);
        retiredTouchTextures_.add(std::move(view.texture));  // freed in step 6, as all pictures SteamVR was given
        view = PopView();
    }
    if (touchHandle_ != 0) {
        overlay->HideOverlay(touchHandle_);
        overlay->ClearOverlayTexture(touchHandle_);
        overlay->DestroyOverlay(touchHandle_);
        touchHandle_ = 0;
    }
    retiredTouchTextures_.add(std::move(touchTexture_));
    touchSent_ = false;
    if (floorRingHandle_ != 0) {
        logShutdownStep("HideOverlay(ring)", overlay->HideOverlay(floorRingHandle_));
        logShutdownStep("ClearOverlayTexture(ring)", overlay->ClearOverlayTexture(floorRingHandle_));
        logShutdownStep("DestroyOverlay(ring)", overlay->DestroyOverlay(floorRingHandle_));
        floorRingHandle_ = 0;
    }
    // 2) Takes the textures off (so the compositor no longer refers to our images)
    if (panelHandle_ != 0) logShutdownStep("ClearOverlayTexture(panel)", overlay->ClearOverlayTexture(panelHandle_));
    if (dashboardHandle_ != 0) {
        logShutdownStep("ClearOverlayTexture(settings)", overlay->ClearOverlayTexture(dashboardHandle_));
        logShutdownStep("ClearOverlayTexture(thumbnail)", overlay->ClearOverlayTexture(thumbnailHandle_));
    }
    // 3) Destroys the overlays (the thumbnail goes with the settings panel)
    if (panelHandle_ != 0) logShutdownStep("DestroyOverlay(panel)", overlay->DestroyOverlay(panelHandle_));
    if (dashboardHandle_ != 0) logShutdownStep("DestroyOverlay(settings)", overlay->DestroyOverlay(dashboardHandle_));
    panelHandle_ = 0;
    dashboardHandle_ = 0;
    thumbnailHandle_ = 0;

    // 4) Waits a few compositor frames, until it lets go of the textures
    std::this_thread::sleep_for(std::chrono::milliseconds(kShutdownWaitMs));
    std::fprintf(stderr, "[VR] shutdown waited %d ms\n", kShutdownWaitMs);

    // 5) Closes OpenVR (its rule: the Vulkan images are destroyed only after this)
    vr::VR_Shutdown();
    connected_ = false;
    std::fprintf(stderr, "[VR] shutdown VR_Shutdown done\n");

    // 6) Destroys the Vulkan images and device
    thumbnailTexture_.destroy();
    settingsTexture_.destroy();
    retiredTouchTextures_.freeAll();
    retiredPanelTextures_.freeAll();
    if (panelTexture_) panelTexture_->destroy();
    panelTexture_.reset();
    vulkan_.destroy();
    std::fprintf(stderr, "[VR] shutdown Vulkan released\n");
}

void VrOverlay::applyConfig(const Config& config) {
    setPanelColors({config.colorCpu, config.colorGpu, config.colorFrame});
    ballRgb_ = config.colorBall;
    ballMm_ = config.touchBallMm;
    if (connected_ && floorRingHandle_ != 0) {
        vr::IVROverlay* overlay = vr::VROverlay();
        checkOverlay("floor ring show/hide", config.floorRing ? overlay->ShowOverlay(floorRingHandle_)
                                                               : overlay->HideOverlay(floorRingHandle_));
    }
    if (!connected_ || panelHandle_ == 0) return;
    // width_m is one column's width, so the text keeps its size whatever the layout
    configWidthM_ = config.widthM;
    checkOverlay("SetOverlayWidthInMeters", vr::VROverlay()->SetOverlayWidthInMeters(
                                                panelHandle_, static_cast<float>(config.widthM * panelColumns_)));
    panelTransform_ = attachmentTransform(config);
    transformDirty_ = true;
    updatePlacement(config, nowSeconds());
    // Right after passing a transform SteamVR still answers with the old one (seen on the headset), so it waits a little before asking.
    // Only checked while attached to the head (the direction is worked out from the head's center)
    facingCheckAt_ = 0;
    if (verbose_ && config.attachment == Attachment::Head) {
        facingCheckConfig_ = config;
        facingCheckAt_ = nowSeconds() + kFacingCheckDelaySec;
    }
}

uint32_t VrOverlay::wristDeviceIndex(bool left, double now) {
    // Asking for a role's index (left, right hand) is IPC, so it isn't done every time: only when the hand changes and once a
    // second (a controller that reconnects with a new index is caught up within a second). Hiding goes by the pose and never waits for this
    if (left != wristDeviceLeft_ || wristDeviceCheckedAt_ < 0 || now - wristDeviceCheckedAt_ >= kWristRoleCheckSec) {
        wristDevice_ = vr::VRSystem()->GetTrackedDeviceIndexForControllerRole(
            left ? vr::TrackedControllerRole_LeftHand : vr::TrackedControllerRole_RightHand);
        wristDeviceLeft_ = left;
        wristDeviceCheckedAt_ = now;
    }
    return wristDevice_;
}

bool VrOverlay::setAlphas(double value) {
    vr::IVROverlay* overlay = vr::VROverlay();
    if (!checkOverlay("SetOverlayAlpha", overlay->SetOverlayAlpha(panelHandle_, static_cast<float>(value)))) return false;
    shownAlpha_ = value;
    // The tools and pop-outs fade in the same step, tilted away or not
    if (touchHandle_ != 0) overlay->SetOverlayAlpha(touchHandle_, static_cast<float>(value));
    for (const PopView& view : popViews_) {
        if (view.handle != 0) overlay->SetOverlayAlpha(view.handle, static_cast<float>(value));
    }
    return true;
}

void VrOverlay::updatePlacement(const Config& config, double now) {
    if (!connected_ || panelHandle_ == 0) {
        nextPlacementAt_ = std::numeric_limits<double>::infinity();
        return;
    }
    vr::IVROverlay* overlay = vr::VROverlay();
    if (config.attachment == Attachment::Detached) {
        // A fixed spot in the room. Until it has been placed, the panel stays hidden
        bool shown = config.visible && config.detachedPose.valid;
        bool retry = false;
        if (shown && (transformDirty_ || attachedDevice_ != kDetachedDevice || appliedDetached_ != config.detachedPose)) {
            const vr::HmdMatrix34_t m = toHmdMatrix(config.detachedPose);
            if (checkOverlay("SetOverlayTransformAbsolute",
                             overlay->SetOverlayTransformAbsolute(panelHandle_, vr::TrackingUniverseStanding, &m))) {
                attachedDevice_ = kDetachedDevice;
                appliedDetached_ = config.detachedPose;
                transformDirty_ = false;
            } else {
                shown = false;
                retry = true;
            }
        }
        const double fade = wristFade_.update(false, shown, kDetachedDevice, 1.0, now);
        retry |= presentation_.apply(
            config.alpha * fade,
            [&](double value) {
                return setAlphas(value);
            },
            [&](bool show) {
                return checkOverlay(show ? "ShowOverlay" : "HideOverlay",
                                    show ? overlay->ShowOverlay(panelHandle_) : overlay->HideOverlay(panelHandle_));
            });
        nextPlacementAt_ = retry ? now + kPlacementRetrySec : std::numeric_limits<double>::infinity();
        return;
    }
    const bool wrist = config.attachment != Attachment::Head;
    vr::TrackedDeviceIndex_t device = vr::k_unTrackedDeviceIndex_Hmd;
    bool tracked = true;
    double target = 1.0;
    if (wrist && config.visible) {
        // The transform from the controller. How much is shown depends on how far the panel faces the eyes, from both poses now
        device = wristDeviceIndex(config.attachment == Attachment::LeftWrist, now);
        vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount] {};
        vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0, poses,
                                                        vr::k_unMaxTrackedDeviceCount);
        tracked = wristTrackingValid(device, poses);
        if (tracked && config.wristFade) {
            target = wristFacingAlpha(composeTransform(poses[device].mDeviceToAbsoluteTracking, panelTransform_),
                                      poses[vr::k_unTrackedDeviceIndex_Hmd].mDeviceToAbsoluteTracking,
                                      config.wristFadeStartDeg, config.wristFadeEndDeg);
        }
    }
    bool retry = false;
    if (tracked && config.visible && (transformDirty_ || attachedDevice_ != device)) {
        const vr::EVROverlayError error = overlay->SetOverlayTransformTrackedDeviceRelative(panelHandle_, device, &panelTransform_);
        if (checkOverlay("SetOverlayTransformTrackedDeviceRelative", error)) {
            attachedDevice_ = device;
            transformDirty_ = false;
        } else {
            // A panel whose place couldn't be passed on isn't shown (never left in the old place). The next call tries again
            tracked = false;
            retry = true;
        }
    }
    // If tracking is lost it hides at once, without fading (no panel floating where the controller stopped)
    const double shown = wristFade_.update(wrist, tracked && config.visible, device, target, now);
    retry |= presentation_.apply(
        config.alpha * shown,
        [&](double value) {
            return setAlphas(value);
        },
        [&](bool show) {
            return checkOverlay(show ? "ShowOverlay" : "HideOverlay",
                                show ? overlay->ShowOverlay(panelHandle_) : overlay->HideOverlay(panelHandle_));
        });
    // The next check: a refused action is tried again shortly. While on a wrist, often during the fade and
    // seldom when fully shown or gone (which is also how lost tracking is noticed). On the head it isn't called when all is well
    double interval = std::numeric_limits<double>::infinity();
    if (wrist && config.visible) interval = wristPollInterval(shown, tracked ? target : 0.0);
    if (retry) interval = std::min(interval, kPlacementRetrySec);
    nextPlacementAt_ = now + interval;
}

void VrOverlay::logFacingCheck(const Config& config) const {
    vr::TrackedDevicePose_t pose {};
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0.0f, &pose, 1);
    if (!pose.bPoseIsValid) {
        std::fprintf(stderr, "[facing] no headset pose, can't check\n");
        return;
    }
    const vr::HmdMatrix34_t& hmd = pose.mDeviceToAbsoluteTracking;
    double r[3][3];
    panelRotation(config, r);
    const double pos[3] = {config.posX, config.posY, config.posZ};
    const double distance = std::sqrt(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
    std::fprintf(stderr,
                 "[facing] position (%.3f, %.3f, %.3f) yaw %.1f pitch %.1f roll %.1f | computed front (%.3f, %.3f, %.3f), "
                 "dot product with the way to the head %.4f | computed panel +x axis (%.3f, %.3f, %.3f)\n",
                 pos[0], pos[1], pos[2], config.yawDeg, config.pitchDeg, config.rollDeg, r[0][2], r[1][2], r[2][2],
                 distance > 0 ? -(r[0][2] * pos[0] + r[1][2] * pos[1] + r[2][2] * pos[2]) / distance : 0.0, r[0][0],
                 r[1][0], r[2][0]);

    // the points to aim at (from the HMD): the center, 2cm along the panel's own +x, 2cm along +y
    const char* names[3] = {"center", "panel +x 2cm", "panel +y 2cm"};
    const double offsets[3][2] = {{0.0, 0.0}, {0.02, 0.0}, {0.0, 0.02}};
    for (int i = 0; i < 3; ++i) {
        double target[3];
        for (int k = 0; k < 3; ++k) target[k] = pos[k] + r[k][0] * offsets[i][0] + r[k][1] * offsets[i][1];
        const double length = std::sqrt(target[0] * target[0] + target[1] * target[1] + target[2] * target[2]);
        if (length <= 0) continue;
        // From the HMD to the world (standing): directions only rotate, the start is the HMD's position
        vr::VROverlayIntersectionParams_t params {};
        for (int k = 0; k < 3; ++k) {
            params.vSource.v[k] = hmd.m[k][3];
            params.vDirection.v[k] = static_cast<float>(
                (hmd.m[k][0] * target[0] + hmd.m[k][1] * target[1] + hmd.m[k][2] * target[2]) / length);
        }
        params.eOrigin = vr::TrackingUniverseStanding;
        vr::VROverlayIntersectionResults_t hit {};
        if (!vr::VROverlay()->ComputeOverlayIntersection(panelHandle_, &params, &hit)) {
            std::fprintf(stderr, "[facing] %s: no hit\n", names[i]);
            continue;
        }
        // UV: u grows to the right, v grows upward. Both are divided by the width (the height too, checked on the headset).
        // Turns the normal back to the HMD's axes (multiplied by the transposed rotation)
        double normal[3];
        for (int k = 0; k < 3; ++k) {
            normal[k] = hmd.m[0][k] * hit.vNormal.v[0] + hmd.m[1][k] * hit.vNormal.v[1] + hmd.m[2][k] * hit.vNormal.v[2];
        }
        const double dotComputed = normal[0] * r[0][2] + normal[1] * r[1][2] + normal[2] * r[2][2];
        std::fprintf(stderr,
                     "[facing] %s: UV (%.3f, %.3f) (expected %.3f, %.3f) distance %.3fm (expected %.3f) "
                     "SteamVR normal (headset space) (%.3f, %.3f, %.3f), dot product with the computed front %.4f\n",
                     names[i], hit.vUVs.v[0], hit.vUVs.v[1], 0.5 + offsets[i][0] / config.widthM,
                     0.5 + offsets[i][1] / config.widthM, hit.fDistance, length, normal[0], normal[1], normal[2], dotComputed);
    }
}

void VrOverlay::pollEvents(VrEvents& result, bool includeSystem) {
    result.clear();
    if (!connected_) return;
    vr::VREvent_t event {};
    if (includeSystem) {
        while (vr::VRSystem()->PollNextEvent(&event, sizeof(event))) {
            if (event.eventType == vr::VREvent_Quit) result.quit = true;
            if (event.eventType == vr::VREvent_SceneApplicationChanged) result.sceneAppChanged = true;
            if (event.eventType == vr::VREvent_DashboardDeactivated) result.dashboardClosed = true;
        }
    }
    // The panel's own events: at the input rate while it takes the laser, else on the tick
    if (includeSystem || panelInteractive_) {
        while (vr::VROverlay()->PollNextOverlayEvent(panelHandle_, &event, sizeof(event))) {
            if (event.eventType == vr::VREvent_ImageFailed) std::fprintf(stderr, "[VR] loading an image failed\n");
            const bool down = event.eventType == vr::VREvent_MouseButtonDown;
            if ((down || event.eventType == vr::VREvent_MouseButtonUp) && event.data.mouse.button == vr::VRMouseButton_Left) {
                // Some events don't name the laser's controller: use the dashboard's pointing device then
                uint32_t device = event.trackedDeviceIndex;
                if (device == vr::k_unTrackedDeviceIndexInvalid || device == vr::k_unTrackedDeviceIndex_Hmd) {
                    device = vr::VROverlay()->GetPrimaryDashboardDevice();
                }
                result.grab.push_back({down, device});
            }
        }
    }
    if (dashboardHandle_ != 0) {
        while (vr::VROverlay()->PollNextOverlayEvent(dashboardHandle_, &event, sizeof(event))) {
            // Mouse coordinates start at the lower left, so flip them to start at the top
            const double x = event.data.mouse.x;
            const double y = settingsHeight_ - event.data.mouse.y;
            switch (event.eventType) {
                case vr::VREvent_MouseMove: result.pointer.push_back({PointerInput::Type::Move, x, y}); break;
                case vr::VREvent_MouseButtonDown:
                    if (event.data.mouse.button == vr::VRMouseButton_Left) {
                        result.pointer.push_back({PointerInput::Type::Down, x, y});
                    }
                    break;
                case vr::VREvent_MouseButtonUp:
                    if (event.data.mouse.button == vr::VRMouseButton_Left) {
                        result.pointer.push_back({PointerInput::Type::Up, x, y});
                    }
                    break;
                case vr::VREvent_FocusLeave: result.pointer.push_back({PointerInput::Type::Leave, 0, 0}); break;
                case vr::VREvent_ScrollSmooth: {
                    PointerInput scroll {PointerInput::Type::Scroll, 0, 0};
                    scroll.scrollDy = event.data.scroll.ydelta;
                    result.pointer.push_back(scroll);
                    break;
                }
                case vr::VREvent_KeyboardDone: {  // a profile name
                    char text[256] = {};
                    vr::VROverlay()->GetKeyboardText(text, sizeof(text));
                    result.keyboardDone = true;
                    result.keyboardText = text;
                    break;
                }
                case vr::VREvent_KeyboardClosed: result.keyboardClosed = true; break;
                // Close, from hovering the dashboard icon (VROverlayFlags_EnableControlBarClose).
                // Only this overlay, which has the flag, gets VREvent_OverlayClosed.
                // Not the same event as SteamVR itself quitting (VREvent_Quit from VRSystem)
                case vr::VREvent_OverlayClosed:
                    std::fprintf(stderr, "[VR] Close was pressed in the dashboard\n");
                    result.closeRequested = true;
                    break;
                default: break;
            }
        }
    }
    if (includeSystem && facingCheckAt_ > 0 && nowSeconds() >= facingCheckAt_) {
        facingCheckAt_ = 0;
        logFacingCheck(facingCheckConfig_);
    }
    if (result.quit) {
        std::fprintf(stderr, "[VR] SteamVR is quitting\n");
        vr::VRSystem()->AcknowledgeQuit_Exiting();
    }
}

void VrOverlay::setPanelInteractive(bool interactive) {
    if (!connected_ || panelHandle_ == 0 || interactive == panelInteractive_) return;
    const vr::EVROverlayError error = vr::VROverlay()->SetOverlayInputMethod(
        panelHandle_, interactive ? vr::VROverlayInputMethod_Mouse : vr::VROverlayInputMethod_None);
    std::fprintf(stderr, "[room] panel input method -> %s: %s\n", interactive ? "Mouse" : "None", overlayErrorName(error));
    if (error == vr::VROverlayError_None) panelInteractive_ = interactive;  // refused: try again next time
}

bool VrOverlay::devicePose(uint32_t device, vr::HmdMatrix34_t& pose) const {
    if (!connected_ || device >= vr::k_unMaxTrackedDeviceCount) return false;
    vr::TrackedDevicePose_t poses[vr::k_unMaxTrackedDeviceCount] {};
    vr::VRSystem()->GetDeviceToAbsoluteTrackingPose(vr::TrackingUniverseStanding, 0.0f, poses, device + 1);
    if (!poses[device].bPoseIsValid) return false;
    pose = poses[device].mDeviceToAbsoluteTracking;
    return true;
}

uint32_t VrOverlay::dashboardLaserDevice() const {
    if (!connected_) return vr::k_unTrackedDeviceIndexInvalid;
    return vr::VROverlay()->GetPrimaryDashboardDevice();
}

void VrOverlay::setDetachedTransform(const DetachedPose& pose) {
    if (!connected_ || panelHandle_ == 0 || !pose.valid) return;
    const vr::HmdMatrix34_t m = toHmdMatrix(pose);
    if (checkOverlay("SetOverlayTransformAbsolute",
                     vr::VROverlay()->SetOverlayTransformAbsolute(panelHandle_, vr::TrackingUniverseStanding, &m))) {
        attachedDevice_ = kDetachedDevice;
        appliedDetached_ = pose;
    }
}

int VrOverlay::hmdActivityLevel() const {
    if (!connected_) return vr::k_EDeviceActivityLevel_Unknown;
    return vr::VRSystem()->GetTrackedDeviceActivityLevel(vr::k_unTrackedDeviceIndex_Hmd);
}

bool VrOverlay::steamVrAlive() const {
    if (vrserverPid_ <= 0) return true;  // counts as alive if it can't be checked
    return ::kill(vrserverPid_, 0) == 0 || errno == EPERM;
}

bool VrOverlay::dashboardOpen() const {
    return connected_ && !readOnly_ && vr::VROverlay()->IsDashboardVisible();
}

SettingsVisibility VrOverlay::settingsVisibility() const {
    SettingsVisibility result;
    if (!connected_ || readOnly_ || dashboardHandle_ == 0) return result;
    vr::IVROverlay* overlay = vr::VROverlay();
    result.dashboardVisible = overlay->IsDashboardVisible();
    // if the dashboard is closed the rest isn't asked (less IPC)
    if (!result.dashboardVisible) return result;
    result.activeTab = overlay->IsActiveDashboardOverlay(dashboardHandle_);
    result.overlayVisible = overlay->IsOverlayVisible(dashboardHandle_);
    return result;
}

bool VrOverlay::submitThumbnail(const uint8_t* rgba, int size) {
    if (!connected_ || thumbnailHandle_ == 0) return false;
    std::string message;
    if (!thumbnailTexture_.ready() && !thumbnailTexture_.create(vulkan_, size, size, message)) {
        std::fprintf(stderr, "[Vulkan] couldn't create the thumbnail texture: %s\n", message.c_str());
        return false;
    }
    if (!thumbnailTexture_.update(thumbnailHandle_, rgba, message)) {
        std::fprintf(stderr, "[VR] couldn't send the thumbnail: %s\n", message.c_str());
        return false;
    }
    return true;
}

double VrOverlay::displayHz(double now) {
    if (hzCheckedAt_ < 0 || now - hzCheckedAt_ > 5.0) {
        hzCheckedAt_ = now;
        vr::ETrackedPropertyError error = vr::TrackedProp_Success;
        const float hz = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd,
                                                                        vr::Prop_DisplayFrequency_Float, &error);
        displayHz_ = (error == vr::TrackedProp_Success && hz > 1.0f) ? hz : 0.0;
    }
    return displayHz_;
}

namespace {

/** Counted from the last second's frame timings. */
struct WindowStats {
    double fps = std::numeric_limits<double>::quiet_NaN();  ///< new frames from the app that were shown (per second)
    double reprojectedPct = 0.0;  ///< % of the displayed frames that showed the same frame again (filled by reprojection)
    uint32_t dropped = 0;         ///< the sum of m_nNumDroppedFrames
    int throttledFrames = 0;      ///< VRCompositor_ThrottleMask's level (from the newest settled frame)
};

/**
 * Counts the last second's frame timings. One entry = one new frame from the app (m_nFrameIndex never repeats,
 * and m_nNumFramePresents says how often it was shown), so:
 * - fps: frames shown at least once, divided by the span of their times (m_flSystemTimeInSeconds, aligned to vsync)
 * - reprojected: (all presents - new frames) / all presents. Shown twice each is 50%
 * The newest entry isn't counted, its number of presents may not be settled yet.
 * @param timings the frame timings, oldest first
 * @param count how many
 * @return the figures (fps is NaN if it can't be counted)
 */
WindowStats measureWindow(const vr::Compositor_FrameTiming* timings, uint32_t count) {
    WindowStats result;
    if (count < 3) return result;
    const uint32_t last = count - 2;  // without the newest entry
    const double end = timings[last].m_flSystemTimeInSeconds;
    int shown = 0;
    uint32_t presents = 0;
    double first = end;
    for (int i = static_cast<int>(last); i >= 0; --i) {
        const vr::Compositor_FrameTiming& t = timings[i];
        if (t.m_flSystemTimeInSeconds <= end - 1.0) break;
        result.dropped += t.m_nNumDroppedFrames;
        if (t.m_nNumFramePresents == 0) continue;  // never shown (nobody saw it)
        ++shown;
        presents += t.m_nNumFramePresents;
        first = t.m_flSystemTimeInSeconds;
    }
    // under 2 frames a second (while loading and so on), the count itself is the per second value
    result.fps = (shown < 2 || end <= first) ? shown : (shown - 1) / (end - first);
    result.reprojectedPct = presents > 0 ? 100.0 * (presents - shown) / presents : 0.0;
    result.throttledFrames = static_cast<int>(VR_COMPOSITOR_NUMBER_OF_THROTTLED_FRAMES(timings[last]));
    return result;
}

}  // namespace

FrameStats VrOverlay::readFrameStats() {
    FrameStats stats;
    if (!connected_) return stats;

    stats.displayHz = displayHz(nowSeconds());
    stats.targetMs = stats.displayHz > 0 ? 1000.0 / stats.displayHz : 0.0;

    // Gets the recent frames, oldest first, and sums up only those newer than last time
    auto* timings = reinterpret_cast<vr::Compositor_FrameTiming*>(timingBuffer_.data());
    std::memset(timings, 0, timingBuffer_.size());
    timings[0].m_nSize = sizeof(vr::Compositor_FrameTiming);
    const uint32_t count = vr::VRCompositor()->GetFrameTimings(timings, kMaxTimings);

    double gpuSum = 0.0;
    double cpuSum = 0.0;
    int timed = 0;  // frames with believable times
    uint32_t newest = lastFrameIndex_;
    for (uint32_t i = 0; i < count; ++i) {
        const vr::Compositor_FrameTiming& t = timings[i];
        if (lastFrameIndex_ != 0 && t.m_nFrameIndex <= lastFrameIndex_) continue;
        const double gpu = t.m_flTotalRenderGpuMs;
        // The app's CPU time (from getting the poses to the 2nd Submit) + the compositor's CPU time
        const double appCpu = std::max(0.0, static_cast<double>(t.m_flNewFrameReadyMs - t.m_flNewPosesReadyMs));
        const double cpu = appCpu + t.m_flCompositorRenderCpuMs;
        ++stats.frames;
        newest = std::max(newest, t.m_nFrameIndex);
        if (!saneMs(gpu) || !saneMs(cpu)) continue;  // the frame counts, its times don't
        ++timed;
        gpuSum += gpu;
        cpuSum += cpu;
        stats.gpuMaxMs = std::max(stats.gpuMaxMs, gpu);
        stats.cpuMaxMs = std::max(stats.cpuMaxMs, cpu);
    }
    const bool firstRead = !haveFrameIndex_;
    lastFrameIndex_ = newest;
    haveFrameIndex_ = count > 0;
    stats.valid = count > 0;
    if (timed > 0) {
        stats.gpuMs = gpuSum / timed;
        stats.cpuMs = cpuSum / timed;
        stats.haveTimes = true;
    }
    if (count > 0) {
        // fps, reprojected, dropped and throttle level all come from the same last second of frame timings
        // (no longer from differences of the running totals in GetCumulativeStats, so that all count the same frames)
        const WindowStats window = measureWindow(timings, count);
        // No new frame since last time means the app has stopped (0 fps)
        stats.appFps = (!firstRead && stats.frames == 0) ? 0.0 : window.fps;
        stats.reprojectedPct = window.reprojectedPct;
        stats.dropped = window.dropped;
        stats.throttledFrames = window.throttledFrames;
        if (stats.haveTimes) stats.gpuBusyPct = estimateGpuBusyPct(stats.gpuMs, stats.appFps);
    }
    return stats;
}

namespace {

/**
 * Reads the battery of a role's controller (left, right hand).
 * @param role the role
 * @return the battery's state
 */
ControllerBattery readControllerBattery(vr::ETrackedControllerRole role) {
    ControllerBattery battery;
    vr::IVRSystem* system = vr::VRSystem();
    const vr::TrackedDeviceIndex_t index = system->GetTrackedDeviceIndexForControllerRole(role);
    if (index == vr::k_unTrackedDeviceIndexInvalid || !system->IsTrackedDeviceConnected(index)) return battery;
    battery.present = true;
    vr::ETrackedPropertyError error = vr::TrackedProp_Success;
    const float fraction = system->GetFloatTrackedDeviceProperty(index, vr::Prop_DeviceBatteryPercentage_Float, &error);
    if (error == vr::TrackedProp_Success) battery.pct = std::clamp(fraction * 100.0, 0.0, 100.0);  // comes as 0 to 1
    error = vr::TrackedProp_Success;
    const bool charging = system->GetBoolTrackedDeviceProperty(index, vr::Prop_DeviceIsCharging_Bool, &error);
    battery.charging = error == vr::TrackedProp_Success && charging;
    return battery;
}

}  // namespace

double VrOverlay::hmdBatteryPct() {
    if (!connected_) return std::numeric_limits<double>::quiet_NaN();
    vr::ETrackedPropertyError error = vr::TrackedProp_Success;
    const float hmd = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd,
                                                                    vr::Prop_DeviceBatteryPercentage_Float, &error);
    if (error != vr::TrackedProp_Success || !(hmd > 0.0f)) return std::numeric_limits<double>::quiet_NaN();
    return std::clamp(hmd * 100.0, 0.0, 100.0);
}

ControllerStatus VrOverlay::readControllers() {
    ControllerStatus status;
    if (!connected_) return status;
    status.left = readControllerBattery(vr::TrackedControllerRole_LeftHand);
    status.right = readControllerBattery(vr::TrackedControllerRole_RightHand);
    // The headset's battery as SteamVR shows it. The kernel's capacity reads several points lower on the Frame.
    vr::ETrackedPropertyError error = vr::TrackedProp_Success;
    const float hmd = vr::VRSystem()->GetFloatTrackedDeviceProperty(vr::k_unTrackedDeviceIndex_Hmd,
                                                                    vr::Prop_DeviceBatteryPercentage_Float, &error);
    if (error == vr::TrackedProp_Success && hmd > 0.0f) status.hmdPct = std::clamp(hmd * 100.0, 0.0, 100.0);
    return status;
}

bool VrOverlay::readSessionCounts(SessionCounts& counts) const {
    counts = SessionCounts();
    if (!connected_ || vr::VRCompositor() == nullptr) return false;
    vr::Compositor_CumulativeStats s {};
    vr::VRCompositor()->GetCumulativeStats(&s, sizeof(s));
    const auto minus = [](uint64_t total, uint64_t a, uint64_t b) { return total > a + b ? total - a - b : 0; };
    counts.pid = s.m_nPid;
    // SteamVR keeps the last session's totals (and its pid) after the game quits, and a stream from a PC counts
    // as one long fully reprojected session. Only a game running here now counts: otherwise no session ("--")
    if (vr::VRApplications() == nullptr || vr::VRApplications()->GetCurrentSceneProcessId() != s.m_nPid) counts.pid = 0;
    // The Steam Link client is the scene app for as long as the Frame streams: not a game either
    char key[vr::k_unMaxApplicationKeyLength] = {};
    if (counts.pid != 0 &&
        vr::VRApplications()->GetApplicationKeyByProcessId(s.m_nPid, key, sizeof(key)) == vr::VRApplicationError_None &&
        std::strncmp(key, "vrlink.", 7) == 0)
        counts.pid = 0;
    counts.presents = minus(s.m_nNumFramePresents, s.m_nNumFramePresentsOnStartup, s.m_nNumFramePresentsLoading);
    counts.reprojected =
        minus(s.m_nNumReprojectedFrames, s.m_nNumReprojectedFramesOnStartup, s.m_nNumReprojectedFramesLoading);
    counts.dropped = minus(s.m_nNumDroppedFrames, s.m_nNumDroppedFramesOnStartup, s.m_nNumDroppedFramesLoading);
    return true;
}

bool VrOverlay::readRenderRes(RenderRes& res) const {
    res = RenderRes();
    if (!connected_ || vr::VRSystem() == nullptr || vr::VRSettings() == nullptr) return false;
    uint32_t w = 0, h = 0;
    vr::VRSystem()->GetRecommendedRenderTargetSize(&w, &h);  // for this (background) process: SteamVR's % only
    if (w == 0 || h == 0) return false;
    vr::IVRSettings* settings = vr::VRSettings();
    vr::EVRSettingsError e = vr::VRSettingsError_None;
    const bool manual = settings->GetBool(vr::k_pch_SteamVR_Section, "supersampleManualOverride", &e);
    const bool manualOk = e == vr::VRSettingsError_None;
    const float scale = settings->GetFloat(vr::k_pch_SteamVR_Section, "supersampleScale", &e);
    if (manualOk && manual && e == vr::VRSettingsError_None && scale > 0) res.steamvrPct = scale * 100.0;

    double axis = 1.0;  // per-axis factor from the game's own setting
    if (vr::VRApplications() != nullptr) {
        const uint32_t pid = vr::VRApplications()->GetCurrentSceneProcessId();
        char key[vr::k_unMaxApplicationKeyLength] = {};
        if (pid != 0 &&
            vr::VRApplications()->GetApplicationKeyByProcessId(pid, key, sizeof(key)) == vr::VRApplicationError_None &&
            key[0] != '\0') {
            const float pct = settings->GetFloat(key, "resolutionScale", &e);
            if (e == vr::VRSettingsError_None && pct > 0) {
                res.gamePct = pct;
                axis = std::sqrt(pct / 100.0);  // SteamVR's % counts pixels
            } else {
                const int32_t fixed = settings->GetInt32(key, "resolutionOverride", &e);
                if (e == vr::VRSettingsError_None && fixed > 0) {
                    axis = static_cast<double>(fixed) / static_cast<double>(h);
                    res.gamePct = axis * axis * 100.0;
                }
            }
        }
    }
    res.width = std::round(w * axis);
    res.height = std::round(h * axis);
    return true;
}

bool VrOverlay::readSceneApp(SceneApp& app) const {
    app = SceneApp();
    if (!connected_ || vr::VRApplications() == nullptr) return false;
    vr::IVRApplications* apps = vr::VRApplications();
    app.pid = apps->GetCurrentSceneProcessId();
    if (app.pid == 0) return true;
    char key[vr::k_unMaxApplicationKeyLength] = {};
    if (apps->GetApplicationKeyByProcessId(app.pid, key, sizeof(key)) == vr::VRApplicationError_None && key[0] != '\0') {
        app.key = key;
        char name[256] = {};
        vr::EVRApplicationError error = vr::VRApplicationError_None;
        apps->GetApplicationPropertyString(key, vr::VRApplicationProperty_Name_String, name, sizeof(name), &error);
        if (error == vr::VRApplicationError_None) app.name = name;
        return true;
    }
    // A scene process SteamVR has no app key for (e.g. a sideloaded app): name it by its process
    const std::string comm = processName(app.pid);
    if (!comm.empty() && comm != "?") {
        app.key = "process." + comm;
        app.name = comm;
    }
    return true;
}

void VrOverlay::dumpFrameTimings(double seconds, const volatile int& stop) {
    if (!connected_) return;
    auto* timings = reinterpret_cast<vr::Compositor_FrameTiming*>(timingBuffer_.data());
    uint32_t last = 0;
    const double start = nowSeconds();
    std::printf("# t(s) index presents mispresented dropped reprojFlags systemTime(s) newFrameReady(ms) gpu(ms)\n");
    while (!stop && nowSeconds() - start < seconds) {
        std::memset(timings, 0, timingBuffer_.size());
        timings[0].m_nSize = sizeof(vr::Compositor_FrameTiming);
        const uint32_t count = vr::VRCompositor()->GetFrameTimings(timings, kMaxTimings);
        const uint32_t focus = vr::VRCompositor()->GetCurrentSceneFocusProcess();
        const uint32_t renderer = vr::VRCompositor()->GetLastFrameRenderer();
        const WindowStats window = measureWindow(timings, count);
        std::printf("# t=%.2f frames returned=%u display %.1fHz app %.1ffps reprojected %.1f%% dropped %u throttled %d "
                    "scene process=%u(%s) last renderer=%u(%s)\n",
                    nowSeconds() - start, count, displayHz(nowSeconds()), window.fps, window.reprojectedPct,
                    window.dropped, window.throttledFrames, focus, processName(focus).c_str(), renderer,
                    processName(renderer).c_str());
        for (uint32_t i = 0; i < count; ++i) {
            const vr::Compositor_FrameTiming& t = timings[i];
            if (last != 0 && t.m_nFrameIndex <= last) continue;
            if (last == 0 && i + 12 < count) continue;  // the first time only the last 12
            std::printf("%.2f %u %u %u %u 0x%x %.4f %.2f %.2f\n", nowSeconds() - start, t.m_nFrameIndex,
                        t.m_nNumFramePresents, t.m_nNumMisPresented, t.m_nNumDroppedFrames, t.m_nReprojectionFlags,
                        t.m_flSystemTimeInSeconds, t.m_flNewFrameReadyMs, t.m_flTotalRenderGpuMs);
        }
        if (count > 0) last = std::max(last, timings[count - 1].m_nFrameIndex);
        std::fflush(stdout);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
}

bool VrOverlay::submitPanel(const uint8_t* pixels, int width, int height, int columns) {
    if (!connected_ || panelHandle_ == 0 || !panelTexture_) return false;
    std::string message;
    retiredPanelTextures_.freeDue(nowSeconds());
    if (width != panelTextureWidth_ || height != panelTextureHeight_) {
        auto next = std::make_unique<OverlayTexture>();
        if (!next->create(vulkan_, width, height, message, panelBgra_)) {
            std::fprintf(stderr, "[VR] can't make a %dx%d panel texture: %s\n", width, height, message.c_str());
            return false;
        }
        std::fprintf(stderr, "[VR] panel texture %dx%d -> %dx%d (%d column%s)\n", panelTextureWidth_,
                     panelTextureHeight_, width, height, columns, columns == 1 ? "" : "s");
        retiredPanelTextures_.add(std::move(panelTexture_));
        panelTexture_ = std::move(next);
        panelTextureWidth_ = width;
        panelTextureHeight_ = height;
    }
    if (columns != panelColumns_) {
        panelColumns_ = std::max(1, columns);
        checkOverlay("SetOverlayWidthInMeters", vr::VROverlay()->SetOverlayWidthInMeters(
                                                    panelHandle_, static_cast<float>(configWidthM_ * panelColumns_)));
    }
    if (panelBase_ == nullptr || cairo_image_surface_get_width(panelBase_) != width ||
        cairo_image_surface_get_height(panelBase_) != height) {
        for (cairo_surface_t** s : {&panelBase_, &panelMix_}) {
            if (*s != nullptr) cairo_surface_destroy(*s);
            *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
        }
    }
    cairo_surface_flush(panelBase_);
    std::memcpy(cairo_image_surface_get_data(panelBase_), pixels, static_cast<size_t>(width) * height * 4);
    cairo_surface_mark_dirty(panelBase_);
    return sendPanel();
}

bool VrOverlay::sendPanel() {
    if (panelBase_ == nullptr || !panelTexture_) return false;  // nothing rendered yet
    cairo_t* cr = cairo_create(panelMix_);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, panelBase_, 0, 0);
    cairo_paint(cr);
    if (panelTools_ != nullptr) {
        const double scale = static_cast<double>(panelTextureWidth_) / cairo_image_surface_get_width(panelTools_);
        // Just after a layout change the tools are still the old panel's: left out until they are drawn again
        if (std::abs(cairo_image_surface_get_height(panelTools_) * scale - panelTextureHeight_) < 1.5) {
            cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
            cairo_scale(cr, scale, scale);
            cairo_set_source_surface(cr, panelTools_, 0, 0);
            cairo_paint(cr);
        }
    }
    cairo_destroy(cr);
    cairo_surface_flush(panelMix_);
    const uint8_t* pixels = cairo_image_surface_get_data(panelMix_);
    if (!panelBgra_) {
        surfaceToRgba(panelMix_, panelRgba_);
        pixels = panelRgba_.data();
    }
    std::string message;
    const bool ok = panelTexture_->update(panelHandle_, pixels, message);
    if (ok) retiredPanelTextures_.replaced(nowSeconds());
    // doesn't repeat the same error every time
    if (message != lastPanelError_) {
        if (!ok) std::fprintf(stderr, "[VR] couldn't send the panel: %s\n", message.c_str());
        lastPanelError_ = message;
    }
    return ok;
}

bool VrOverlay::showKeyboard(const std::string& description, const std::string& existing, uint32_t maxChars,
                             std::string& error) {
    if (!connected_ || dashboardHandle_ == 0) {
        error = "no dashboard tab";
        return false;
    }
    const vr::EVROverlayError e = vr::VROverlay()->ShowKeyboardForOverlay(
        dashboardHandle_, vr::k_EGamepadTextInputModeNormal, vr::k_EGamepadTextInputLineModeSingleLine,
        vr::KeyboardFlag_Modal, description.c_str(), maxChars, existing.c_str(), 0);
    if (e != vr::VROverlayError_None) {
        error = overlayErrorName(e);
        return false;
    }
    return true;
}

bool VrOverlay::submitSettings(const uint8_t* rgba) {
    if (!connected_ || dashboardHandle_ == 0 || !settingsTexture_.ready()) return false;
    std::string message;
    const bool ok = settingsTexture_.update(dashboardHandle_, rgba, message);
    if (message != lastSettingsError_) {
        if (!ok) std::fprintf(stderr, "[VR] couldn't send the settings panel: %s\n", message.c_str());
        lastSettingsError_ = message;
    }
    return ok;
}
